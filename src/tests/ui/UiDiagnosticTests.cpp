// 診断（テスト設計書 4.5）：耐久テストで見つかった資源（GDI オブジェクトなど）の増加の原因を切り分けるための測定。
// 合否は判定せず、測った値を testdata\results\diag_summary.txt に記録する。
//   DG-01：Windows の右クリックメニュー（シェル拡張を含む）を、テストのプロセスの中で作って表示する（LightExplorer は使わない）
//   DG-02：LightExplorer の操作ごとの増え方
//   DG-03：Windows のエクスプローラーとの比較（エクスプローラーのウィンドウを 1 つ開いて、testdata\work を表示して閉じる）
// 安全のための決まりは UI テストと同じ（testdata の中だけ。入力は、操作するウィンドウが前面にあることを確かめてから送る）
#include "UiTestCommon.h"

#include <exdisp.h>
#include <shlobj.h>
#include <shlwapi.h>

#include <memory>
#include <thread>

#pragma comment(lib, "version.lib")

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerDiagnostics {

namespace {

const wchar_t kSummary[] = L"diag_summary.txt";

// {9BA05972-F6A8-11CF-A442-00A0C90A8F39}
const CLSID kClsidShellWindows = {0x9BA05972, 0xF6A8, 0x11CF, {0xA4, 0x42, 0x00, 0xA0, 0xC9, 0x0A, 0x8F, 0x39}};
// SID_STopLevelBrowser {4C96BE40-915C-11CF-99D3-00AA004AE837}
const GUID kSidTopLevelBrowser = {0x4C96BE40, 0x915C, 0x11CF, {0x99, 0xD3, 0x00, 0xAA, 0x00, 0x4A, 0xE8, 0x37}};

// 結果のファイルにだけ書く（別のスレッドからも呼べるように、テストの出力には書かない）
void AppendSummary(const std::wstring& line) {
    std::wstring path = ResultPath(kSummary);
    letest::GuardPath(path);
    std::string bytes = le::FileExists(path) ? std::string() : std::string("\xEF\xBB\xBF");
    bytes += le::ToUtf8(line + L"\r\n");
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(h);
}

void Line(const std::wstring& s) { Report(kSummary, s); }

double GdiPerOp(const Resources& a, const Resources& b, int n) {
    return (static_cast<double>(b.gdi) - static_cast<double>(a.gdi)) / n;
}

std::wstring Growth(const Resources& a, const Resources& b, int n) {
    long gdi = static_cast<long>(b.gdi) - static_cast<long>(a.gdi);
    long user = static_cast<long>(b.user) - static_cast<long>(a.user);
    long handles = static_cast<long>(b.handles) - static_cast<long>(a.handles);
    double kb = (b.privateMB - a.privateMB) * 1024.0;
    return le::Fmt(L"GDI %+ld（1 回あたり %+.2f）／USER %+ld／ハンドル %+ld／コミット %+.0f KB（1 回あたり %+.1f KB）", gdi,
                   GdiPerOp(a, b, n), user, handles, kb, kb / n);
}

std::wstring ClassOfWindow(HWND hwnd) {
    wchar_t buf[256] = {};
    GetClassNameW(hwnd, buf, 256);
    return buf;
}

DWORD PidOfWindow(HWND hwnd) {
    DWORD pid = 0;
    if (hwnd) GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

std::vector<HWND> VisibleTopWindows(const std::function<bool(HWND)>& match) {
    struct Ctx {
        const std::function<bool(HWND)>* match;
        std::vector<HWND> found;
    } ctx{&match, {}};
    EnumWindows(
        [](HWND h, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(lp);
            if (IsWindowVisible(h) && (*c->match)(h)) c->found.push_back(h);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

HWND FindChildOfClass(HWND parent, const wchar_t* cls) {
    struct Ctx {
        const wchar_t* cls;
        HWND found;
    } ctx{cls, nullptr};
    EnumChildWindows(
        parent,
        [](HWND h, LPARAM lp) -> BOOL {
            auto* c = reinterpret_cast<Ctx*>(lp);
            if (IsWindowVisible(h) && ClassOfWindow(h) == c->cls) {
                c->found = h;
                return FALSE;
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

// ---------------------------------------------------------------------------
// DG-01：テストのプロセスの中で右クリックメニューを作り、画面に表示して閉じる（入力は送らない）
// ---------------------------------------------------------------------------
const DWORD kShowMs = 150;  // 1 回の表示の長さ
const int kTimerClose = 1;

struct MenuHost {
    HWND owner = nullptr;
    IContextMenu* current = nullptr;  // 表示中のメニュー（メニューのメッセージを渡す先）
    DWORD shownAt = 0;
    POINT pt{};
};

LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* host = reinterpret_cast<MenuHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (host && host->current) {
        switch (msg) {
        case WM_INITMENUPOPUP:
        case WM_DRAWITEM:
        case WM_MEASUREITEM:
        case WM_MENUCHAR: {
            // DefView（Windows のファイル一覧）と同じく、メニューのメッセージをメニューの持ち主に渡す（項目の絵の描画など）
            Com<IContextMenu3> cm3;
            if (SUCCEEDED(host->current->QueryInterface(IID_PPV_ARGS(cm3.Put())))) {
                LRESULT result = 0;
                if (SUCCEEDED(cm3->HandleMenuMsg2(msg, wp, lp, &result))) return result;
            } else if (msg != WM_MENUCHAR) {
                Com<IContextMenu2> cm2;
                if (SUCCEEDED(host->current->QueryInterface(IID_PPV_ARGS(cm2.Put()))) &&
                    SUCCEEDED(cm2->HandleMenuMsg(msg, wp, lp))) {
                    return msg == WM_INITMENUPOPUP ? 0 : TRUE;
                }
            }
            break;
        }
        case WM_TIMER:
            if (wp == static_cast<WPARAM>(kTimerClose) && GetTickCount() - host->shownAt >= kShowMs) EndMenu();
            return 0;
        case WM_ENTERIDLE:
            if (wp == MSGF_MENU && GetTickCount() - host->shownAt >= kShowMs) EndMenu();
            break;
        default:
            break;
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void Pump() {
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
}

// 遅れて解放されるものを待つ（メッセージは処理し続ける）
void Settle(DWORD ms = 1500) {
    DWORD start = GetTickCount();
    while (GetTickCount() - start < ms) {
        Pump();
        Sleep(30);
    }
}

using MenuMaker = std::function<Com<IContextMenu>()>;

// 1 回分：作る → （表示して閉じる）→ 破棄する
bool OneMenu(MenuHost& host, const MenuMaker& make, UINT flags, bool show) {
    Com<IContextMenu> cm = make();
    if (!cm) return false;
    HMENU menu = CreatePopupMenu();
    HRESULT hr = cm->QueryContextMenu(menu, 0, 1, 0x7FFF, flags);
    if (SUCCEEDED(hr) && show && GetMenuItemCount(menu) > 0) {
        host.current = cm.Get();
        host.shownAt = GetTickCount();
        SetTimer(host.owner, kTimerClose, 30, nullptr);
        TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, host.pt.x, host.pt.y, host.owner, nullptr);
        KillTimer(host.owner, kTimerClose);
        host.current = nullptr;
    }
    DestroyMenu(menu);
    cm.Reset();
    Pump();
    return SUCCEEDED(hr);
}

struct MenuCase {
    bool ok = false;
    Resources before, after;
};

MenuCase MeasureMenus(MenuHost& host, const MenuMaker& make, UINT flags, bool show, int warmUp, int count) {
    MenuCase c;
    c.ok = true;
    for (int i = 0; i < warmUp; ++i) c.ok = OneMenu(host, make, flags, show) && c.ok;
    if (!c.ok) return c;
    Settle();
    c.before = MeasureResources(GetCurrentProcess());
    for (int i = 0; i < count; ++i) c.ok = OneMenu(host, make, flags, show) && c.ok;
    Settle();
    c.after = MeasureResources(GetCurrentProcess());
    return c;
}

// レジストリに登録されている右クリックメニューのシェル拡張（読むだけ）
struct HandlerInfo {
    std::wstring name;  // 登録名
    std::wstring key;   // 登録されている種類（* や Directory\Background など）
    CLSID clsid{};
    std::wstring dll;   // DLL のファイル名
};

std::wstring RegString(HKEY root, const std::wstring& sub, const wchar_t* value) {
    wchar_t buf[2048] = {};
    DWORD size = sizeof(buf);
    if (RegGetValueW(root, sub.c_str(), value, RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, buf, &size) !=
        ERROR_SUCCESS) {
        return std::wstring();
    }
    return buf;
}

std::vector<HandlerInfo> HandlersOf(const std::vector<std::wstring>& keys) {
    std::vector<HandlerInfo> out;
    for (const auto& key : keys) {
        HKEY h = nullptr;
        if (RegOpenKeyExW(HKEY_CLASSES_ROOT, (key + L"\\shellex\\ContextMenuHandlers").c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) {
            continue;
        }
        for (DWORD i = 0;; ++i) {
            wchar_t name[256] = {};
            DWORD len = 256;
            if (RegEnumKeyExW(h, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            std::wstring value = RegString(h, name, nullptr);
            CLSID clsid{};
            bool parsed = (!value.empty() && value[0] == L'{' && SUCCEEDED(CLSIDFromString(value.c_str(), &clsid))) ||
                          (name[0] == L'{' && SUCCEEDED(CLSIDFromString(name, &clsid)));
            if (!parsed) continue;
            bool dup = false;
            for (const auto& o : out) dup = dup || IsEqualCLSID(o.clsid, clsid);
            if (dup) continue;
            HandlerInfo info;
            info.name = name;
            info.key = key;
            info.clsid = clsid;
            wchar_t g[64] = {};
            StringFromGUID2(clsid, g, 64);
            std::wstring dll = RegString(HKEY_CLASSES_ROOT, std::wstring(L"CLSID\\") + g + L"\\InprocServer32", nullptr);
            while (!dll.empty() && (dll.back() == L'"' || dll.back() == L' ')) dll.pop_back();
            size_t pos = dll.find_last_of(L"\\/");
            info.dll = dll.empty() ? std::wstring(L"（DLL の登録なし）") : (pos == std::wstring::npos ? dll : dll.substr(pos + 1));
            out.push_back(info);
        }
        RegCloseKey(h);
    }
    return out;
}

// シェル拡張を 1 つだけ作る（Windows のメニューが作るときと同じ初期化）
MenuMaker HandlerMaker(const CLSID& clsid, PCIDLIST_ABSOLUTE folder, IDataObject* data, const std::wstring& key) {
    return [clsid, folder, data, key]() -> Com<IContextMenu> {
        Com<IShellExtInit> init;
        if (FAILED(CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(init.Put())))) return Com<IContextMenu>();
        HKEY progKey = nullptr;
        RegOpenKeyExW(HKEY_CLASSES_ROOT, key.c_str(), 0, KEY_READ, &progKey);
        HRESULT hr = init->Initialize(folder, data, progKey);
        if (progKey) RegCloseKey(progKey);
        Com<IContextMenu> cm;
        if (SUCCEEDED(hr)) init->QueryInterface(IID_PPV_ARGS(cm.Put()));
        return cm;
    };
}

// DLL の場所と、ファイルの「詳細」に書かれている会社名・製品名・版（読むだけ）
std::wstring DllDetails(const CLSID& clsid) {
    wchar_t g[64] = {};
    StringFromGUID2(clsid, g, 64);
    std::wstring raw = RegString(HKEY_CLASSES_ROOT, std::wstring(L"CLSID\\") + g + L"\\InprocServer32", nullptr);
    while (!raw.empty() && (raw.back() == L'"' || raw.back() == L' ')) raw.pop_back();
    if (!raw.empty() && raw.front() == L'"') raw.erase(0, 1);
    if (raw.empty()) return L"DLL の登録なし";
    wchar_t expanded[MAX_PATH * 4] = {};
    ExpandEnvironmentStringsW(raw.c_str(), expanded, MAX_PATH * 4);
    std::wstring path = expanded;
    std::wstring s = L"場所：" + path;
    DWORD dummy = 0;
    DWORD size = GetFileVersionInfoSizeW(path.c_str(), &dummy);
    if (size == 0) return s + L"（版の情報なし）";
    std::vector<BYTE> buf(size);
    if (!GetFileVersionInfoW(path.c_str(), 0, size, buf.data())) return s + L"（版の情報なし）";
    struct LangCp {
        WORD lang;
        WORD cp;
    };
    LangCp* tr = nullptr;
    UINT trLen = 0;
    if (!VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&tr), &trLen) || trLen < sizeof(LangCp)) {
        return s + L"（版の情報なし）";
    }
    auto field = [&](const wchar_t* name) {
        wchar_t key[128];
        swprintf(key, 128, L"\\StringFileInfo\\%04x%04x\\%ls", tr[0].lang, tr[0].cp, name);
        wchar_t* value = nullptr;
        UINT len = 0;
        if (VerQueryValueW(buf.data(), key, reinterpret_cast<void**>(&value), &len) && value && len > 0) return std::wstring(value);
        return std::wstring(L"―");
    };
    return s + L"／会社：" + field(L"CompanyName") + L"／製品：" + field(L"ProductName") + L"／説明：" + field(L"FileDescription") +
           L"／版：" + field(L"FileVersion");
}

// 同じ DLL が、右クリックメニュー以外にも登録されているか（コピー・移動のときに呼ばれるものなど。読むだけ）
std::wstring OtherRegistrations(const std::wstring& dllName, const std::vector<std::wstring>& extraKeys) {
    std::vector<std::wstring> keys = {L"*", L"AllFilesystemObjects", L"Directory", L"Folder", L"Directory\\Background", L"Drive"};
    for (const auto& k : extraKeys) keys.push_back(k);
    const wchar_t* kinds[] = {L"ContextMenuHandlers", L"DragDropHandlers", L"CopyHookHandlers", L"PropertySheetHandlers"};
    std::wstring found;
    auto add = [&](const std::wstring& where) { found += (found.empty() ? L"" : L"、") + where; };
    auto dllOf = [](const std::wstring& clsidText) {
        CLSID c{};
        if (clsidText.empty() || clsidText[0] != L'{' || FAILED(CLSIDFromString(clsidText.c_str(), &c))) return std::wstring();
        std::wstring d = RegString(HKEY_CLASSES_ROOT, L"CLSID\\" + clsidText + L"\\InprocServer32", nullptr);
        while (!d.empty() && (d.back() == L'"' || d.back() == L' ')) d.pop_back();
        size_t pos = d.find_last_of(L"\\/");
        return pos == std::wstring::npos ? d : d.substr(pos + 1);
    };
    auto scan = [&](HKEY root, const std::wstring& sub, const std::wstring& label) {
        HKEY h = nullptr;
        if (RegOpenKeyExW(root, sub.c_str(), 0, KEY_READ, &h) != ERROR_SUCCESS) return;
        for (DWORD i = 0;; ++i) {
            wchar_t name[256] = {};
            DWORD len = 256;
            if (RegEnumKeyExW(h, i, name, &len, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            std::wstring value = RegString(h, name, nullptr);
            std::wstring dll = dllOf(value.empty() ? std::wstring(name) : value);
            if (dll.empty()) dll = dllOf(name);
            if (le::IEquals(dll, dllName)) add(label + L"（" + name + L"）");
        }
        RegCloseKey(h);
    };
    for (const auto& k : keys) {
        for (const wchar_t* kind : kinds) scan(HKEY_CLASSES_ROOT, k + L"\\shellex\\" + kind, k + L" の " + kind);
    }
    scan(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellIconOverlayIdentifiers",
         L"アイコンの重ね表示");
    scan(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\ShellExecuteHooks", L"ShellExecuteHooks");
    return found.empty() ? std::wstring(L"なし") : found;
}

using PutLine = std::function<void(const std::wstring&)>;

// メニュー全体を短く測る（作るだけ・表示あり）
void MeasureShort(MenuHost& host, const std::wstring& label, const MenuMaker& make, UINT flags, bool show, const PutLine& put) {
    const int count = 30;
    MenuCase c = MeasureMenus(host, make, flags, show, 5, count);
    if (!c.ok) {
        put(L"  " + label + L"：メニューを作れませんでした");
        return;
    }
    put(le::Fmt(L"  %ls（%d 回）：", label.c_str(), count) + Growth(c.before, c.after, count));
}

// 長く繰り返して、メモリの増え方が落ち着くか（上限があるか）を見る（作るだけ。100 回ごとに記録）
void MeasureLong(MenuHost& host, const std::wstring& label, const MenuMaker& make, UINT flags, const PutLine& put) {
    const int count = 500;
    const int step = 100;
    bool ok = true;
    for (int i = 0; i < 20; ++i) ok = OneMenu(host, make, flags, false) && ok;
    if (!ok) {
        put(L"  " + label + L"：メニューを作れませんでした");
        return;
    }
    Settle();
    Resources first = MeasureResources(GetCurrentProcess());
    Resources prev = first;
    std::wstring steps;
    for (int done = 0; done < count;) {
        for (int i = 0; i < step; ++i, ++done) OneMenu(host, make, flags, false);
        Settle(800);
        Resources r = MeasureResources(GetCurrentProcess());
        steps += le::Fmt(L"%ls%+.0f KB（GDI %+ld）", steps.empty() ? L"" : L"、", (r.privateMB - prev.privateMB) * 1024.0,
                         static_cast<long>(r.gdi) - static_cast<long>(prev.gdi));
        prev = r;
    }
    put(le::Fmt(L"  %ls（%d 回）：", label.c_str(), count) + Growth(first, prev, count));
    put(L"    100 回ごとのコミットの増加：" + steps);
}

// 登録されているシェル拡張を 1 つずつ作って測る（作るだけ。GDI が増えたものに ★、メモリが増え続けるものに ☆）
void MeasureHandlers(MenuHost& host, const std::wstring& label, const std::vector<std::wstring>& keys, PCIDLIST_ABSOLUTE folder,
                     IDataObject* data, UINT flags, const std::vector<std::wstring>& extraKeys, const PutLine& put) {
    put(L"  " + label + L"：登録されているシェル拡張を 1 つずつ（作るだけ、100 回。GDI が増えたものに ★、メモリが 1 回あたり 10 KB 以上増えたものに ☆）");
    const int each = 100;
    for (const auto& h : HandlersOf(keys)) {
        AppendSummary(L"    測定中：" + h.name);  // 測定中に止まった場合に、どれで止まったか分かるように先に書く
        MenuCase c = MeasureMenus(host, HandlerMaker(h.clsid, folder, data, h.key), flags, false, 5, each);
        std::wstring who = h.name + L"（" + h.key + L"、" + h.dll + L"）";
        if (!c.ok) {
            put(L"    　 " + who + L"：作れないため測定なし");
            continue;
        }
        double gdi = GdiPerOp(c.before, c.after, each);
        double kb = (c.after.privateMB - c.before.privateMB) * 1024.0 / each;
        std::wstring mark = gdi >= 0.5 ? L"★" : (kb >= 10 ? L"☆" : L"　");
        put(L"    " + mark + L" " + who + L"：" + Growth(c.before, c.after, each));
        if (gdi >= 0.5 || kb >= 10) {
            put(L"    　 　 " + DllDetails(h.clsid));
            put(L"    　 　 右クリックメニュー以外の登録：" + OtherRegistrations(h.dll, extraKeys));
        }
    }
}

PIDLIST_ABSOLUTE ParsePath(const std::wstring& path) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr))) return nullptr;
    return pidl;
}

// DG-01 の本体（STA のスレッドで動かす。結果の行を out に入れる。失敗したときは error に理由を入れる）
void RunShellMenus(const std::wstring& work, std::vector<std::wstring>* out, std::wstring* error) {
    PutLine put = [out](const std::wstring& s) {
        AppendSummary(s);
        out->push_back(s);
    };
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OwnerProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"LightExplorer.DiagMenuOwner";
    RegisterClassExW(&wc);
    MenuHost host;
    host.owner = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, wc.hInstance, nullptr);
    if (!host.owner) {
        *error = L"メニューの持ち主のウィンドウを作れません";
        return;
    }
    SetWindowLongPtrW(host.owner, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&host));
    RECT area{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0);
    host.pt = POINT{(area.left + area.right) / 2, (area.top + area.bottom) / 2};

    PIDLIST_ABSOLUTE folderPidl = ParsePath(work);
    Com<IShellFolder> desktop;
    Com<IShellFolder> folder;
    PIDLIST_RELATIVE file = nullptr;
    PIDLIST_RELATIVE dir = nullptr;
    if (folderPidl && SUCCEEDED(SHGetDesktopFolder(desktop.Put())) &&
        SUCCEEDED(desktop->BindToObject(folderPidl, nullptr, IID_PPV_ARGS(folder.Put())))) {
        folder->ParseDisplayName(nullptr, nullptr, const_cast<LPWSTR>(L"src.txt"), nullptr, &file, nullptr);
        folder->ParseDisplayName(nullptr, nullptr, const_cast<LPWSTR>(L"dest"), nullptr, &dir, nullptr);
    }
    if (!folder || !file || !dir) {
        *error = L"testdata\\work の src.txt・dest を開けません";
    } else {
        auto itemMenu = [&](PIDLIST_RELATIVE child) -> MenuMaker {
            return [&host, &folder, child]() -> Com<IContextMenu> {
                PCUITEMID_CHILD items[1] = {reinterpret_cast<PCUITEMID_CHILD>(child)};
                Com<IContextMenu> cm;
                folder->GetUIObjectOf(host.owner, 1, items, __uuidof(IContextMenu), nullptr, reinterpret_cast<void**>(cm.Put()));
                return cm;
            };
        };
        auto dataOf = [&](PIDLIST_RELATIVE child) {
            PCUITEMID_CHILD items[1] = {reinterpret_cast<PCUITEMID_CHILD>(child)};
            Com<IDataObject> d;
            folder->GetUIObjectOf(host.owner, 1, items, __uuidof(IDataObject), nullptr, reinterpret_cast<void**>(d.Put()));
            return d;
        };
        MenuMaker background = [&]() -> Com<IContextMenu> {
            Com<IContextMenu> cm;
            folder->CreateViewObject(host.owner, __uuidof(IContextMenu), reinterpret_cast<void**>(cm.Put()));
            return cm;
        };
        // 比較用：Windows の基本部分だけのメニュー（シェル拡張を読み込まない）。withAssoc なら、ファイルの種類の操作（開く・編集など）も含める
        auto coreMenu = [&](PIDLIST_RELATIVE child, bool withAssoc) -> MenuMaker {
            return [&host, &folder, folderPidl, child, withAssoc]() -> Com<IContextMenu> {
                PCUITEMID_CHILD items[1] = {reinterpret_cast<PCUITEMID_CHILD>(child)};
                Com<IQueryAssociations> assoc;
                if (withAssoc) {
                    folder->GetUIObjectOf(host.owner, 1, items, __uuidof(IQueryAssociations), nullptr, reinterpret_cast<void**>(assoc.Put()));
                    if (!assoc) return Com<IContextMenu>();
                }
                DEFCONTEXTMENU dcm{};
                dcm.hwnd = host.owner;
                dcm.pidlFolder = folderPidl;
                dcm.psf = folder.Get();
                dcm.cidl = 1;
                dcm.apidl = items;
                dcm.punkAssociationInfo = assoc.Get();
                Com<IContextMenu> cm;
                SHCreateDefaultContextMenu(&dcm, __uuidof(IContextMenu), reinterpret_cast<void**>(cm.Put()));
                return cm;
            };
        };

        // .txt に登録されているシェル拡張の場所（読むだけ）
        std::wstring progId = RegString(HKEY_CLASSES_ROOT, L".txt", nullptr);
        std::wstring perceived = RegString(HKEY_CLASSES_ROOT, L".txt", L"PerceivedType");
        std::vector<std::wstring> fileKeys = {L"*", L"AllFilesystemObjects", L".txt", L"SystemFileAssociations\\.txt"};
        std::vector<std::wstring> extraKeys;
        if (!progId.empty()) {
            fileKeys.push_back(progId);
            extraKeys.push_back(progId);
        }
        if (!perceived.empty()) fileKeys.push_back(L"SystemFileAssociations\\" + perceived);
        std::vector<std::wstring> backKeys = {L"Directory\\Background"};

        Com<IDataObject> fileData = dataOf(file);
        const UINT itemFlags = CMF_NORMAL | CMF_CANRENAME | CMF_ITEMMENU;

        put(L" ① メニュー全体（短く）");
        MeasureShort(host, L"ファイル（src.txt）のメニュー：作るだけ", itemMenu(file), itemFlags, false, put);
        MeasureShort(host, L"ファイル（src.txt）のメニュー：表示あり", itemMenu(file), itemFlags, true, put);
        MeasureShort(host, L"フォルダ（dest）のメニュー：表示あり", itemMenu(dir), itemFlags, true, put);
        MeasureShort(host, L"背景（何もないところ）のメニュー：表示あり", background, CMF_NORMAL, true, put);

        put(L" ② 長く繰り返す（作るだけ）：メモリの増え方が落ち着くか");
        MeasureLong(host, L"ファイル（src.txt）のメニュー：全体", itemMenu(file), itemFlags, put);
        MeasureLong(host, L"ファイル（src.txt）のメニュー：Windows の基本部分＋ファイルの種類の操作（シェル拡張なし）", coreMenu(file, true),
                    itemFlags, put);
        MeasureLong(host, L"ファイル（src.txt）のメニュー：Windows の基本部分だけ", coreMenu(file, false), itemFlags, put);
        MeasureLong(host, L"背景（何もないところ）のメニュー：全体", background, CMF_NORMAL, put);

        put(L" ③ シェル拡張ごと");
        MeasureHandlers(host, L"ファイル（src.txt）", fileKeys, folderPidl, fileData.Get(), itemFlags, extraKeys, put);
        MeasureHandlers(host, L"背景（何もないところ）", backKeys, folderPidl, nullptr, CMF_NORMAL, extraKeys, put);
    }
    if (file) CoTaskMemFree(file);
    if (dir) CoTaskMemFree(dir);
    folder.Reset();
    desktop.Reset();
    if (folderPidl) CoTaskMemFree(folderPidl);
    DestroyWindow(host.owner);
    Pump();
}

// ---------------------------------------------------------------------------
// DG-02・DG-03 の共通
// ---------------------------------------------------------------------------
void EmptyClipboardNow() {
    for (int i = 0; i < 10; ++i) {
        if (OpenClipboard(nullptr)) {
            EmptyClipboard();
            CloseClipboard();
            return;
        }
        Sleep(100);
    }
}

// LightExplorer の操作を、ならし運転 3 回のあと 20 回繰り返して、増え方を記録する
void RunAppOp(App& app, const wchar_t* label, const std::function<void()>& op) {
    for (int i = 0; i < 3; ++i) op();
    Sleep(2000);
    Resources a = MeasureResources(app.Process());
    const int count = 20;
    for (int i = 0; i < count; ++i) op();
    Sleep(2000);
    Resources b = MeasureResources(app.Process());
    Line(le::Fmt(L"  %ls：", label) + Growth(a, b, count));
}

// ---- DG-05・06：ほかのアプリ（ここではテスト）によるファイルの作成・削除が、一覧に反映されるまでの時間 ----
std::wstring Seconds(double t) { return t < 0 ? std::wstring(L"15 秒以内に反映されず") : le::Fmt(L"%.1f 秒", t); }

// cond が成り立つまでの秒数（timeoutMs までに成り立たなければ -1）
double TimeUntil(const std::function<bool()>& cond, int timeoutMs) {
    ULONGLONG start = GetTickCount64();
    if (WaitFor(cond, timeoutMs, 100)) return static_cast<double>(GetTickCount64() - start) / 1000.0;
    return -1;
}

// テスト側で testdata\work にファイルを作り、消す。それぞれ一覧に反映されるまでの時間を記録する（反映されなければ F5 で戻す）
struct ReflectProbe {
    std::function<bool(const std::wstring&)> listed;  // 一覧にその名前の項目があるか
    std::function<void()> refresh;                    // F5（反映されなかったときの後片付け）
    int seq = 0;
    int missed = 0;

    std::wstring Run(int times) {
        std::wstring s;
        for (int i = 0; i < times; ++i) {
            std::wstring name = le::Fmt(L"dg05_%03d", seq++);
            std::wstring path = P().work + L"\\" + name + L".txt";
            letest::GuardPath(path);
            letest::WriteBytes(path, "x");
            double created = TimeUntil([&] { return listed(name); }, 15000);
            if (created < 0) {
                ++missed;
                refresh();
                WaitOrFail([&] { return listed(name); }, 10000, L"F5 で更新すると一覧に表示される");
            }
            WaitOrFail([&] { DeleteFileW(path.c_str()); return !le::FileExists(path); }, 5000, L"テスト側でファイルを削除できる");
            double deleted = TimeUntil([&] { return !listed(name); }, 15000);
            if (deleted < 0) {
                ++missed;
                refresh();
                WaitOrFail([&] { return !listed(name); }, 10000, L"F5 で更新すると一覧から消える");
            }
            s += (s.empty() ? L"" : L"、") + std::wstring(L"作成 ") + Seconds(created) + L"／削除 " + Seconds(deleted);
        }
        return s;
    }
};

// testdata\work（src.txt と空のフォルダ dest）を作り直す
void PrepareWork() {
    ResetWork();
    letest::MakeDir(P().work + L"\\dest");
}

// ---------------------------------------------------------------------------
// DG-03：Windows のエクスプローラー（テストが開いたウィンドウだけを操作して閉じる）
// ---------------------------------------------------------------------------
std::vector<HWND> ExplorerWindows() {
    return VisibleTopWindows([](HWND h) { return ClassOfWindow(h) == L"CabinetWClass"; });
}

// エクスプローラーのウィンドウに表示中のフォルダ（読むだけ）
std::wstring ExplorerLocation(HWND win) {
    Com<IShellWindows> windows;
    if (FAILED(CoCreateInstance(kClsidShellWindows, nullptr, CLSCTX_ALL, IID_PPV_ARGS(windows.Put())))) return std::wstring();
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT index;
        VariantInit(&index);
        index.vt = VT_I4;
        index.lVal = i;
        Com<IDispatch> disp;
        if (FAILED(windows->Item(index, disp.Put())) || !disp) continue;
        Com<IWebBrowser2> browser;
        if (FAILED(disp->QueryInterface(IID_PPV_ARGS(browser.Put())))) continue;
        SHANDLE_PTR h = 0;
        if (FAILED(browser->get_HWND(&h)) || reinterpret_cast<HWND>(h) != win) continue;
        Com<IServiceProvider> sp;
        Com<IShellBrowser> sb;
        Com<IShellView> sv;
        Com<IFolderView> fv;
        Com<IPersistFolder2> pf;
        if (FAILED(browser->QueryInterface(IID_PPV_ARGS(sp.Put()))) ||
            FAILED(sp->QueryService(kSidTopLevelBrowser, IID_PPV_ARGS(sb.Put()))) || FAILED(sb->QueryActiveShellView(sv.Put())) ||
            FAILED(sv->QueryInterface(IID_PPV_ARGS(fv.Put()))) || FAILED(fv->GetFolder(IID_PPV_ARGS(pf.Put())))) {
            continue;
        }
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(pf->GetCurFolder(&pidl)) || !pidl) continue;
        wchar_t path[MAX_PATH * 4] = {};
        BOOL ok = SHGetPathFromIDListEx(pidl, path, MAX_PATH * 4, GPFIDL_DEFAULT);
        CoTaskMemFree(pidl);
        if (ok) return path;
    }
    return std::wstring();
}

// キーの同時押し（送る前に、前面のウィンドウを呼び出し側で確かめる）
void SendKeysNow(std::initializer_list<WORD> keys) {
    std::vector<INPUT> ins;
    auto key = [&](WORD vk, bool up) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        if (up) in.ki.dwFlags |= KEYEVENTF_KEYUP;
        if (vk == VK_DELETE || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
        ins.push_back(in);
    };
    for (WORD vk : keys) key(vk, false);
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it) key(*it, true);
    SendInput(static_cast<UINT>(ins.size()), ins.data(), sizeof(INPUT));
    Sleep(200);
}

// テストが開いたエクスプローラーのウィンドウ（途中で失敗しても閉じる）
class ExplorerWindow {
public:
    ~ExplorerWindow() { Close(); }

    void Open(const std::wstring& folder) {
        letest::GuardPath(folder);
        // 安全のため：開いたウィンドウだけを操作して閉じられるよう、ほかにエクスプローラーのウィンドウがないことを確かめる
        if (!ExplorerWindows().empty()) {
            Assert::Fail(L"エクスプローラーのウィンドウが開いているため、DG-03 を中止しました（ほかのウィンドウに触れないため）。"
                         L"エクスプローラーのウィンドウをすべて閉じてから、もう一度実行してください");
        }
        wchar_t windir[MAX_PATH] = {};
        GetWindowsDirectoryW(windir, MAX_PATH);
        std::wstring exe = std::wstring(windir) + L"\\explorer.exe";
        std::wstring cmd = L"\"" + exe + L"\" \"" + folder + L"\"";
        std::vector<wchar_t> buf(cmd.begin(), cmd.end());
        buf.push_back(L'\0');
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            Assert::Fail(le::Fmt(L"エクスプローラーを起動できません（エラー %lu）", GetLastError()).c_str());
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        // 開く前にはエクスプローラーのウィンドウがなかったので、新しく開いたものがテストのウィンドウ。
        // 表示中のフォルダ（読めないときはウィンドウの題名）で、testdata\work であることを確かめる
        std::wstring name = folder.substr(folder.find_last_of(L'\\') + 1);
        WaitOrFail(
            [&] {
                for (HWND h : ExplorerWindows()) {
                    std::wstring loc = ExplorerLocation(h);
                    if (le::IEquals(loc, folder) || (loc.empty() && le::IStartsWith(WindowTextOf(h), name))) {
                        win_ = h;
                        return true;
                    }
                }
                return false;
            },
            20000, L"エクスプローラーのウィンドウに testdata\\work が表示される");
        pid_ = PidOfWindow(win_);
        process_ = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid_);
        if (!process_) Assert::Fail(L"エクスプローラーのプロセスの資源を読めません");
        // ウィンドウの大きさ・位置は変えない（エクスプローラーが次に開くウィンドウの大きさとして覚えるため）
        Sleep(1500);
    }

    void Close() {
        if (process_) {
            CloseHandle(process_);
            process_ = nullptr;
        }
        if (win_ && IsWindow(win_)) {
            PostMessageW(win_, WM_CLOSE, 0, 0);
            WaitFor([&] { return !IsWindow(win_) || !IsWindowVisible(win_); }, 5000);
        }
        win_ = nullptr;
    }

    HANDLE Process() const { return process_; }

    void Activate() {
        auto fg = [&] { return GetAncestor(GetForegroundWindow(), GA_ROOT) == win_; };
        if (fg()) return;
        SetForegroundWindow(win_);
        if (!WaitFor(fg, 1000)) {
            DWORD fgThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
            DWORD self = GetCurrentThreadId();
            if (fgThread && fgThread != self) AttachThreadInput(self, fgThread, TRUE);
            BringWindowToTop(win_);
            SetForegroundWindow(win_);
            if (fgThread && fgThread != self) AttachThreadInput(self, fgThread, FALSE);
        }
        if (!WaitFor(fg, 2000)) Assert::Fail(L"エクスプローラーのウィンドウを前面に出せないため、操作を中止しました");
    }

    // ファイル一覧の何もないところ（右下）
    POINT BlankPoint() const {
        HWND view = FindChildOfClass(win_, L"SHELLDLL_DefView");
        if (!view) Assert::Fail(L"エクスプローラーのファイル一覧が見つかりません");
        RECT r;
        GetWindowRect(view, &r);
        return POINT{r.right - 80, r.bottom - 80};
    }

    HWND View() const { return FindChildOfClass(win_, L"SHELLDLL_DefView"); }

    bool Listed(const std::wstring& name) const {
        return static_cast<bool>(FindByName(ElementOf(View()).Get(), UIA_ListItemControlTypeId, name, true));
    }

    // 表示中の場所が folder でなければ、操作をせずに中止する（ファイル操作の前の確認）
    void RequireLocation(const std::wstring& folder) const {
        std::wstring loc = ExplorerLocation(win_);
        if (!le::IEquals(loc, folder)) {
            Assert::Fail((L"エクスプローラーの表示中の場所が testdata\\work ではないため、操作を中止しました（今：「" + loc + L"」）").c_str());
        }
    }

    void Keys(std::initializer_list<WORD> keys) {
        Activate();
        if (GetAncestor(GetForegroundWindow(), GA_ROOT) != win_) Assert::Fail(L"エクスプローラーが前面にないため、操作を中止しました");
        SendKeysNow(keys);
    }

    void Click(POINT pt) {
        Activate();
        if (GetAncestor(WindowFromPoint(pt), GA_ROOT) != win_) {
            Assert::Fail(L"操作する位置にテスト用のエクスプローラー以外のウィンドウがあるため、操作を中止しました");
        }
        SetCursorPos(pt.x, pt.y);
        Sleep(60);
        INPUT in[2] = {};
        in[0].type = INPUT_MOUSE;
        in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
        in[1].type = INPUT_MOUSE;
        in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        SendInput(1, &in[0], sizeof(INPUT));
        Sleep(15);
        SendInput(1, &in[1], sizeof(INPUT));
        Sleep(200);
    }

    // 完全に削除の確認に「はい」で答える（確認のダイアログはテストが開いたエクスプローラーのもの）。
    // 確認を出さない設定で、すでに削除されていれば何もしない
    void ConfirmDelete(const std::wstring& path) {
        HWND dlg = nullptr;
        WaitOrFail(
            [&] {
                std::vector<HWND> v = VisibleTopWindows([&](HWND h) { return PidOfWindow(h) == pid_ && ClassOfWindow(h) == L"#32770"; });
                if (!v.empty()) dlg = v.front();
                return dlg != nullptr || !le::FileExists(path);
            },
            5000, L"エクスプローラーの削除の確認が表示される");
        if (!dlg) return;
        Com<IUIAutomationElement> yes = FindByName(ElementOf(dlg).Get(), UIA_ButtonControlTypeId, L"はい", true);
        if (yes) {
            InvokeElement(yes.Get());
        } else if (GetForegroundWindow() == dlg) {
            SendKeysNow({VK_RETURN});
        } else {
            Assert::Fail(L"エクスプローラーの削除の確認に答えられません");
        }
        WaitOrFail([&] { return !IsWindow(dlg) || !IsWindowVisible(dlg); }, 5000, L"エクスプローラーの削除の確認が閉じる");
    }

    // ファイル一覧の項目（名前の列のあたり）
    POINT ItemPoint(const std::wstring& name) const {
        Com<IUIAutomationElement> item;
        WaitFor(
            [&] {
                item = FindByName(ElementOf(FindChildOfClass(win_, L"SHELLDLL_DefView")).Get(), UIA_ListItemControlTypeId, name, true);
                return static_cast<bool>(item);
            },
            10000, 200);
        if (!item) Assert::Fail((L"エクスプローラーのファイル一覧に「" + name + L"」が見つかりません").c_str());
        RECT r = RectOf(item.Get());
        return POINT{r.left + 40, (r.top + r.bottom) / 2};
    }

    bool MenuShown() const {
        return !VisibleTopWindows([&](HWND h) { return PidOfWindow(h) == pid_ && ClassOfWindow(h) == L"#32768"; }).empty();
    }

    // Shift＋右クリック（Windows 11 でも従来のメニューが出る）
    void OpenClassicMenu(POINT pt) {
        Activate();
        HWND at = WindowFromPoint(pt);
        if (GetAncestor(at, GA_ROOT) != win_) Assert::Fail(L"操作する位置にテスト用のエクスプローラー以外のウィンドウがあるため、操作を中止しました");
        SetCursorPos(pt.x, pt.y);
        Sleep(60);
        INPUT in[4] = {};
        in[0].type = INPUT_KEYBOARD;
        in[0].ki.wVk = VK_SHIFT;
        in[0].ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_SHIFT, MAPVK_VK_TO_VSC));
        in[1].type = INPUT_MOUSE;
        in[1].mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
        in[2].type = INPUT_MOUSE;
        in[2].mi.dwFlags = MOUSEEVENTF_RIGHTUP;
        in[3] = in[0];
        in[3].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(1, &in[0], sizeof(INPUT));
        Sleep(30);
        SendInput(1, &in[1], sizeof(INPUT));
        Sleep(60);
        SendInput(1, &in[2], sizeof(INPUT));
        Sleep(30);
        SendInput(1, &in[3], sizeof(INPUT));
        if (!WaitFor([&] { return MenuShown(); }, 5000, 100)) {
            Assert::Fail(L"エクスプローラーで Shift＋右クリックのメニューが表示されません");
        }
    }

    void CloseMenu() {
        for (int i = 0; i < 3 && MenuShown(); ++i) {
            if (GetAncestor(GetForegroundWindow(), GA_ROOT) != win_) Assert::Fail(L"エクスプローラーが前面にないため、操作を中止しました");
            INPUT in[2] = {};
            in[0].type = INPUT_KEYBOARD;
            in[0].ki.wVk = VK_ESCAPE;
            in[0].ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_ESCAPE, MAPVK_VK_TO_VSC));
            in[1] = in[0];
            in[1].ki.dwFlags = KEYEVENTF_KEYUP;
            SendInput(2, in, sizeof(INPUT));
            WaitFor([&] { return !MenuShown(); }, 1000, 50);
        }
        if (MenuShown()) Assert::Fail(L"エクスプローラーのメニューが閉じません");
    }

private:
    HWND win_ = nullptr;
    DWORD pid_ = 0;
    HANDLE process_ = nullptr;
};

}  // namespace

TEST_CLASS(ShellMenuDiagnostics) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) {
        EndTest();
        EmptyClipboardNow();  // 切り取りの状態を残さない
    }

    // DG-01：Windows の右クリックメニューを、テストのプロセスの中で作って（表示して）破棄する
    // LightExplorer を使わずに増えるなら、原因は Windows またはシェル拡張の側
    TEST_METHOD(DG01_ShellMenusInTestProcess) {
        PrepareWork();
        Line(L"DG-01 Windows の右クリックメニュー（テストのプロセスの中で作る。LightExplorer は使わない）");
        std::vector<std::wstring> lines;
        std::wstring error;
        std::wstring work = P().work;
        letest::GuardPath(work);
        std::thread t([&] {
            // シェル拡張は STA で動かす（Windows のファイル一覧と同じ）
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            RunShellMenus(work, &lines, &error);
            CoUninitialize();
        });
        t.join();
        for (const auto& s : lines) Logger::WriteMessage(s.c_str());
        if (!error.empty()) Assert::Fail(error.c_str());
    }

    // DG-02：LightExplorer の操作ごとの増え方（どの操作で GDI が増えるか）
    TEST_METHOD(DG02_AppOperations) {
        PrepareWork();
        EmptyClipboardNow();
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        Sleep(2000);
        const std::wstring work = P().work;
        const std::wstring dest = work + L"\\dest";
        Line(L"DG-02 LightExplorer の操作ごとの増え方（testdata\\work。ならし運転 3 回のあと 20 回）");

        auto run = [&](const wchar_t* label, const std::function<void()>& op) { RunAppOp(app, label, op); };
        auto closeMenu = [&] {
            app.CloseMenus();
            WaitOrFail([&] { return !app.MenuShown(); }, 3000, L"メニューが閉じる");
        };
        auto select = [&](const std::wstring& name) {
            app.ClickElement(app.WaitListItem(name, 10000, true).Get());
            app.RequireLocation(work);
        };
        auto openDestAndBack = [&](bool backButton) {
            app.ClickElement(app.WaitListItem(L"dest").Get(), 0, true);
            app.WaitLocation(dest, 10000, 300);
            if (backButton) {
                app.ClickControl(kIdBack);
            } else {
                app.Keys({VK_MENU, VK_LEFT});
            }
            app.WaitLocation(work, 10000, 300);
            app.WaitListItem(L"src", 10000, true);
        };

        run(L"背景の右クリックメニュー（クリップボードは空）", [&] {
            app.OpenViewMenu();
            closeMenu();
        });
        run(L"背景の Shift＋右クリックメニュー（DG-03 のエクスプローラーと同じ操作）", [&] {
            app.OpenViewMenu(true);
            closeMenu();
        });
        run(L"ファイル（src.txt）の右クリックメニュー", [&] {
            app.ClickElement(app.WaitListItem(L"src", 10000, true).Get(), 1);
            app.WaitMenu(5000);
            closeMenu();
        });
        run(L"ファイル（src.txt）の Shift＋右クリックメニュー（DG-03 のエクスプローラーと同じ操作）", [&] {
            app.ClickAt(Center(RectOf(app.WaitListItem(L"src", 10000, true).Get())), 1, false, true);
            app.WaitMenu(5000);
            closeMenu();
        });
        run(L"フォルダを開いて戻る（ダブルクリック、戻るボタン）", [&] { openDestAndBack(true); });
        run(L"フォルダを開いて戻る（ダブルクリック、Alt＋←）", [&] { openDestAndBack(false); });
        run(L"コピー（Ctrl＋C）", [&] {
            select(L"src");
            app.Keys({VK_CONTROL, 'C'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
        });
        run(L"背景の右クリックメニュー（クリップボードにファイルあり）", [&] {
            app.OpenViewMenu();
            closeMenu();
        });
        run(L"切り取り（Ctrl＋X。貼り付けはしない）", [&] {
            select(L"src");
            app.Keys({VK_CONTROL, 'X'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
        });
        EmptyClipboardNow();
    }

    // DG-04：切り取りと貼り付け（ED-07c）で GDI が増える原因の切り分け
    TEST_METHOD(DG04_CutPaste) {
        PrepareWork();
        EmptyClipboardNow();
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        Sleep(2000);
        const std::wstring work = P().work;
        const std::wstring dest = work + L"\\dest";
        const std::wstring inWork = work + L"\\src.txt";
        const std::wstring inDest = dest + L"\\src.txt";
        letest::GuardPath(inWork);
        letest::GuardPath(inDest);
        Line(L"DG-04 切り取りと貼り付け（ED-07c）の切り分け（testdata\\work。ならし運転 3 回のあと 20 回）");

        auto moveByTest = [&](const std::wstring& from, const std::wstring& to) {
            WaitOrFail([&] { return MoveFileExW(from.c_str(), to.c_str(), 0) != FALSE || (le::FileExists(to) && !le::FileExists(from)); },
                       5000, L"テスト側でファイルを移動できる");
        };
        auto listed = [&](const wchar_t* name) {
            return static_cast<bool>(FindByName(ElementOf(app.ActiveViewHost()).Get(), UIA_ListItemControlTypeId, name, true));
        };
        auto waitListed = [&](const wchar_t* name, bool present) {
            if (WaitFor([&] { return listed(name) == present; }, 5000, 100)) return;
            app.Keys({VK_F5});  // 変更の通知が遅れたとき
            WaitOrFail([&] { return listed(name) == present; }, 10000, L"ファイル一覧に反映される");
        };

        RunAppOp(app, L"テスト側でファイルを出し入れするだけ（一覧から src が消えて、また現れる）", [&] {
            app.RequireLocation(work);
            moveByTest(inWork, inDest);
            waitListed(L"src", false);
            moveByTest(inDest, inWork);
            waitListed(L"src", true);
        });
        RunAppOp(app, L"切り取りと貼り付け（ED-07c と同じ手順。戻るは戻るボタン、元に戻すのはテスト側）", [&] {
            app.ClickElement(app.WaitListItem(L"src", 10000, true).Get());
            app.RequireLocation(work);
            app.Keys({VK_CONTROL, 'X'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
            app.ClickElement(app.WaitListItem(L"dest").Get(), 0, true);
            app.WaitLocation(dest, 10000, 300);
            RECT host;
            GetWindowRect(app.ActiveViewHost(), &host);
            app.ClickAt(Center(host));  // 空のフォルダの何もないところ（ファイル一覧にフォーカスを移す）
            app.RequireLocation(dest);
            app.Keys({VK_CONTROL, 'V'});
            WaitOrFail([&] { return le::FileExists(inDest); }, 10000, L"ファイルが移動する");
            app.ClickControl(kIdBack);
            app.WaitLocation(work, 10000, 300);
            moveByTest(inDest, inWork);
            waitListed(L"src", true);
        });
        EmptyClipboardNow();
    }

    // DG-05：LightExplorer で、ほかのアプリによる変更（テスト側でのファイルの作成・削除）が一覧に反映されるか。
    // 本アプリでファイル操作をする前と後で比べる
    TEST_METHOD(DG05_ExternalChangesInApp) {
        PrepareWork();
        EmptyClipboardNow();
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        Sleep(2000);
        const std::wstring work = P().work;
        Line(L"DG-05 LightExplorer：テスト側で作ったファイル・消したファイルが一覧に反映されるまでの時間（testdata\\work。各 3 回）");
        ReflectProbe probe;
        probe.listed = [&](const std::wstring& name) {
            return static_cast<bool>(FindByName(ElementOf(app.ActiveViewHost()).Get(), UIA_ListItemControlTypeId, name, true));
        };
        probe.refresh = [&] { app.Keys({VK_F5}); };
        auto select = [&](const std::wstring& name) {
            app.ClickElement(app.WaitListItem(name, 10000, true).Get());
            app.RequireLocation(work);
        };

        Line(L"  ① 起動直後（本アプリでのファイル操作なし）：" + probe.Run(3));

        select(L"src");
        app.Keys({VK_CONTROL, VK_SHIFT, 'N'});
        WaitOrFail([&] { return app.FocusedClass() == L"Edit"; }, 5000, L"新しいフォルダの名前の入力欄が出る");
        app.RequireLocation(work);
        app.Type(L"dg05_folder");
        app.Keys({VK_RETURN});
        WaitOrFail([&] { return le::DirectoryExists(work + L"\\dg05_folder"); }, 5000, L"新しいフォルダができる");
        app.WaitListItem(L"dg05_folder", 10000);
        Line(L"  ② 本アプリで新しいフォルダを作った後：" + probe.Run(3));

        app.ClickElement(app.WaitListItem(L"dest").Get(), 0, true);
        app.WaitLocation(work + L"\\dest", 10000, 300);
        app.Keys({VK_MENU, VK_LEFT});
        app.WaitLocation(work, 10000, 300);
        app.WaitListItem(L"src", 10000, true);
        Line(L"  ③ フォルダを開いて戻った後：" + probe.Run(3));

        const std::wstring target = work + L"\\dg05_target.txt";
        letest::GuardPath(target);
        letest::WriteBytes(target, "x");
        if (!WaitFor([&] { return probe.listed(L"dg05_target"); }, 5000)) app.Keys({VK_F5});
        select(L"dg05_target");
        app.Keys({VK_SHIFT, VK_DELETE});
        HWND confirm = app.WaitDialog([](HWND) { return true; }, 5000);
        if (confirm) {
            Com<IUIAutomationElement> yes = FindByName(ElementOf(confirm).Get(), UIA_ButtonControlTypeId, L"はい", true);
            if (yes) {
                InvokeElement(yes.Get());
            } else {
                app.Keys({VK_RETURN});
            }
        } else if (le::FileExists(target)) {
            Assert::Fail(L"削除の確認が表示されません");
        }
        WaitOrFail([&] { return !le::FileExists(target); }, 5000, L"ファイルが削除される");
        WaitOrFail([&] { return !probe.listed(L"dg05_target"); }, 5000, L"一覧から消える");
        Line(L"  ④ 本アプリで完全に削除した後：" + probe.Run(3));

        app.ClickElement(app.WaitListItem(L"dest").Get(), 0, true);
        app.WaitLocation(work + L"\\dest", 10000, 300);
        app.Keys({VK_MENU, VK_LEFT});
        app.WaitLocation(work, 10000, 300);
        app.WaitListItem(L"src", 10000, true);
        Line(L"  ⑤ ④の後、フォルダを開いて戻った後：" + probe.Run(3));

        select(L"src");
        app.Keys({VK_CONTROL, 'C'});
        WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
        app.RequireLocation(work);
        app.Keys({VK_CONTROL, 'V'});
        WaitOrFail([&] { return letest::ListFiles(work).size() >= 2; }, 10000, L"コピーができる");
        Line(L"  ⑥ 本アプリでコピーと貼り付けをした後：" + probe.Run(3));
        Line(le::Fmt(L"  （15 秒以内に反映されなかった回数：%d／36）", probe.missed));
        EmptyClipboardNow();
    }

    // DG-06：Windows のエクスプローラーで同じことを確かめる（エクスプローラーで完全に削除・コピーと貼り付けをする前と後）
    // エクスプローラーのウィンドウを 1 つ開いて testdata\work を表示し、終わったら閉じる（ほかのウィンドウには触れない）
    TEST_METHOD(DG06_ExternalChangesInExplorer) {
        PrepareWork();
        EmptyClipboardNow();
        const std::wstring work = P().work;
        Line(L"DG-06 エクスプローラー：テスト側で作ったファイル・消したファイルが一覧に反映されるまでの時間（testdata\\work。各 3 回）");
        ExplorerWindow ex;
        ex.Open(work);
        ReflectProbe probe;
        probe.seq = 100;
        probe.listed = [&](const std::wstring& name) { return ex.Listed(name); };
        probe.refresh = [&] { ex.Keys({VK_F5}); };
        WaitOrFail([&] { return ex.Listed(L"src"); }, 10000, L"エクスプローラーに src が表示される");

        Line(L"  ① 開いた直後（エクスプローラーでのファイル操作なし）：" + probe.Run(3));

        const std::wstring target = work + L"\\dg06_target.txt";
        letest::GuardPath(target);
        letest::WriteBytes(target, "x");
        if (!WaitFor([&] { return ex.Listed(L"dg06_target"); }, 5000)) ex.Keys({VK_F5});
        ex.Click(ex.ItemPoint(L"dg06_target"));
        ex.RequireLocation(work);
        ex.Keys({VK_SHIFT, VK_DELETE});
        ex.ConfirmDelete(target);
        WaitOrFail([&] { return !le::FileExists(target); }, 5000, L"ファイルが削除される");
        Line(L"  ② エクスプローラーで完全に削除した後：" + probe.Run(3));

        ex.Click(ex.ItemPoint(L"src"));
        ex.RequireLocation(work);
        ex.Keys({VK_CONTROL, 'C'});
        WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
        ex.RequireLocation(work);
        ex.Keys({VK_CONTROL, 'V'});
        WaitOrFail([&] { return letest::ListFiles(work).size() >= 2; }, 10000, L"コピーができる");
        Line(L"  ③ エクスプローラーでコピーと貼り付けをした後：" + probe.Run(3));
        Line(le::Fmt(L"  （15 秒以内に反映されなかった回数：%d／18）", probe.missed));
        ex.Close();
        EmptyClipboardNow();
    }

    // DG-03：Windows のエクスプローラーで同じ操作（Shift＋右クリックの従来のメニュー）をしたときの増え方
    // エクスプローラーのウィンドウを 1 つ開いて testdata\work を表示し、終わったら閉じる（ほかのウィンドウには触れない）
    TEST_METHOD(DG03_ExplorerComparison) {
        PrepareWork();
        Line(L"DG-03 Windows のエクスプローラーとの比較（testdata\\work。Shift＋右クリックの従来のメニュー。ならし運転 3 回のあと 20 回）");
        ExplorerWindow ex;
        ex.Open(P().work);
        auto measure = [&](const wchar_t* label, const std::function<POINT()>& where) {
            auto op = [&] {
                ex.OpenClassicMenu(where());
                ex.CloseMenu();
            };
            for (int i = 0; i < 3; ++i) op();
            Sleep(2000);
            Resources a = MeasureResources(ex.Process());
            const int count = 20;
            for (int i = 0; i < count; ++i) op();
            Sleep(2000);
            Resources b = MeasureResources(ex.Process());
            Line(le::Fmt(L"  エクスプローラー：%ls：", label) + Growth(a, b, count));
        };
        measure(L"ファイル（src.txt）のメニュー", [&] { return ex.ItemPoint(L"src"); });
        measure(L"背景（何もないところ）のメニュー", [&] { return ex.BlankPoint(); });
        Line(L"  （explorer.exe はタスク バーなども動かしているため、少しの増減はそちらの分を含みます）");
        ex.Close();
    }
};

}  // namespace LightExplorerDiagnostics
