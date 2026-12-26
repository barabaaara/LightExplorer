// LightExplorer UI テスト：共通処理
#include "UiTestCommon.h"

#include <shellapi.h>
#include <commctrl.h>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace uitest {

namespace {

int g_anchor = 0;
const wchar_t kMainClass[] = L"LightExplorer.Main";
const wchar_t kHostClass[] = L"LightExplorer.ViewHost";
const wchar_t kInstanceProp[] = L"LightExplorer.InstanceKey";

void Fail(const std::wstring& m) { Assert::Fail(m.c_str()); }

std::wstring ClassOf(HWND hwnd) {
    wchar_t buf[256] = {};
    GetClassNameW(hwnd, buf, 256);
    return buf;
}

DWORD PidOf(HWND hwnd) {
    DWORD pid = 0;
    if (hwnd) GetWindowThreadProcessId(hwnd, &pid);
    return pid;
}

// 他のプロセスの部品の文字列（GetWindowText は他のプロセスの部品の文字列を返さないため WM_GETTEXT を送る）
std::wstring TextOf(HWND hwnd) {
    if (!hwnd) return std::wstring();
    DWORD_PTR len = 0;
    if (!SendMessageTimeoutW(hwnd, WM_GETTEXTLENGTH, 0, 0, SMTO_ABORTIFHUNG, 2000, &len)) return std::wstring();
    std::vector<wchar_t> buf(len + 2, L'\0');
    DWORD_PTR got = 0;
    SendMessageTimeoutW(hwnd, WM_GETTEXT, buf.size(), reinterpret_cast<LPARAM>(buf.data()), SMTO_ABORTIFHUNG, 2000, &got);
    return buf.data();
}

std::wstring DllDir() {
    HMODULE self = nullptr;
    wchar_t buf[MAX_PATH * 4] = {};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&g_anchor), &self)) {
        GetModuleFileNameW(self, buf, MAX_PATH * 4);
    }
    return le::ParentDirectory(buf);
}

// テスト用の exe（テストの DLL と同じフォルダ）
std::wstring ExePath() {
    std::wstring exe = DllDir() + L"\\LightExplorer.exe";
    if (!le::FileExists(exe)) Fail(L"LightExplorer.exe が見つかりません：" + exe);
    return exe;
}

// 起動中のテスト用 LightExplorer の目印（本体の SingleInstance と同じ計算。普段使いの LightExplorer とは値が違う）
HANDLE InstanceValue() {
    std::wstring key = le::HashHex(le::ToLower(P().profile));
    unsigned long v = 2166136261u;
    for (wchar_t c : key) {
        v ^= static_cast<unsigned long>(c);
        v *= 16777619u;
    }
    if (v == 0) v = 1;
    return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(v));
}

struct EnumCtx {
    std::function<bool(HWND)> match;
    std::vector<HWND> found;
};

BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lp) {
    auto* c = reinterpret_cast<EnumCtx*>(lp);
    if (c->match(hwnd)) c->found.push_back(hwnd);
    return TRUE;
}

std::vector<HWND> TopWindows(const std::function<bool(HWND)>& match) {
    EnumCtx c{match, {}};
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&c));
    return c.found;
}

std::vector<HWND> ChildWindows(HWND parent, const std::function<bool(HWND)>& match) {
    EnumCtx c{match, {}};
    EnumChildWindows(parent, EnumProc, reinterpret_cast<LPARAM>(&c));
    return c.found;
}

// 前のテストで残ったテスト用の LightExplorer を終了する（普段使いのものには触れない）
void CloseLeftoverApps() {
    HANDLE value = InstanceValue();
    std::vector<HWND> wins = TopWindows([&](HWND h) { return ClassOf(h) == kMainClass && GetPropW(h, kInstanceProp) == value; });
    for (HWND h : wins) {
        DWORD pid = PidOf(h);
        HANDLE proc = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
        PostMessageW(h, WM_CLOSE, 0, 0);
        if (proc) {
            if (WaitForSingleObject(proc, 8000) != WAIT_OBJECT_0) TerminateProcess(proc, 1);
            WaitForSingleObject(proc, 3000);
            CloseHandle(proc);
        }
    }
}

void WriteText(const std::wstring& path, const std::wstring& text) {
    letest::WriteBytes(path, "\xEF\xBB\xBF" + le::ToUtf8(text));
}

// testdata\nav を用意する（毎回は作り直さない。検索の索引に載るまで時間がかかるため）
void PrepareNav() {
    const Paths& p = P();
    if (le::DirectoryExists(p.nav + L"\\tabs\\t30") && le::FileExists(p.nav + L"\\a\\b\\report_old.txt")) return;
    letest::MakeDir(p.nav + L"\\a\\b\\c");
    for (int i = 1; i <= 30; ++i) letest::MakeDir(le::Fmt(L"%ls\\tabs\\t%02d", p.nav.c_str(), i));
    WriteText(p.nav + L"\\report_2026.txt", L"LightExplorer の検索のテスト用");
    WriteText(p.nav + L"\\memo.txt", L"LightExplorer のテスト用");
    WriteText(p.nav + L"\\a\\b\\report_old.txt", L"LightExplorer の検索のテスト用");
}

thread_local bool t_comReady = false;

}  // namespace

// ---- 準備・後片付け ----
void BeginTest() {
    if (!t_comReady) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        t_comReady = SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
    }
    // 座標を実際の画素で扱う（拡大率 125% の画面でも、UI Automation・マウスの座標をそろえる）
    SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CloseLeftoverApps();
    PrepareNav();
    const Paths& p = P();
    if (le::DirectoryExists(p.profile)) letest::RemoveTree(p.profile);
    letest::MakeDir(p.profile);
    letest::MakeDir(p.results);
    WriteSettings(TestSettings());
    // アドレスバーの環境変数のテスト用（起動する LightExplorer に引き継がれる）
    SetEnvironmentVariableW(L"LE_UITEST_NAV", p.nav.c_str());
}

void EndTest() { CloseLeftoverApps(); }

// ---- テスト用のフォルダ ----
const Paths& P() {
    static Paths p = [] {
        Paths r;
        std::wstring root = letest::TestDataRoot();
        r.profile = root + L"\\profile";
        r.nav = root + L"\\nav";
        r.work = root + L"\\work";
        r.work2 = root + L"\\work2";
        r.results = root + L"\\results";
        return r;
    }();
    return p;
}

std::wstring Nav(const std::wstring& sub) { return sub.empty() ? P().nav : P().nav + L"\\" + sub; }

void ResetWork() {
    const Paths& p = P();
    if (le::DirectoryExists(p.work)) letest::RemoveTree(p.work);
    letest::MakeDir(p.work);
    WriteText(p.work + L"\\src.txt", L"LightExplorer のファイル操作のテスト用");
}

void WriteSession(const std::vector<std::wstring>& paths, int active, const std::vector<int>& locked) {
    le::SessionData s;
    for (size_t i = 0; i < paths.size(); ++i) {
        le::TabSnapshot t;
        t.location.parsingName = paths[i];
        size_t pos = paths[i].find_last_of(L'\\');
        t.location.title = (paths[i].compare(0, 3, L"::{") == 0) ? L"PC" : paths[i].substr(pos == std::wstring::npos ? 0 : pos + 1);
        for (int k : locked) {
            if (k == static_cast<int>(i)) t.locked = true;
        }
        s.tabs.push_back(t);
    }
    s.activeIndex = active;
    std::wstring path = P().profile + L"\\session.ini";
    letest::GuardPath(path);
    if (!le::SaveSession(path, s)) Fail(L"タブ情報を書けません");
}

std::wstring TabHistoryPath() { return P().profile + L"\\tabhistory.ini"; }

void WriteTabHistory(const le::SessionData& s) {
    std::wstring path = TabHistoryPath();
    letest::GuardPath(path);
    if (!le::SaveTabHistory(path, s)) Fail(L"戻る/進む履歴を書けません");
}

void WriteSettings(const le::Settings& s) {
    std::wstring path = P().profile + L"\\settings.ini";
    letest::GuardPath(path);
    if (!le::SaveSettings(path, s)) Fail(L"設定を書けません");
}

le::SessionData ReadSession() {
    le::SessionData s;
    le::LoadSession(P().profile + L"\\session.ini", &s);
    return s;
}

le::Settings TestSettings() {
    le::Settings s;
    s.sidePanelVisible = false;
    return s;
}

le::Settings ReadSettings() {
    le::Settings s;
    le::LoadSettings(P().profile + L"\\settings.ini", &s);
    return s;
}

std::wstring ReadLogs() {
    std::wstring all;
    std::wstring dir = P().profile + L"\\logs";
    for (const auto& name : letest::ListFiles(dir)) {
        std::wstring text;
        if (le::ReadTextFile(dir + L"\\" + name, &text) == le::ReadResult::Ok) all += text;
    }
    return all;
}

bool ClipboardIsTestdataOnly() {
    std::wstring root = letest::TestDataRoot() + L"\\";
    if (!OpenClipboard(nullptr)) return false;
    bool ok = false;
    HANDLE h = GetClipboardData(CF_HDROP);
    if (h) {
        HDROP drop = static_cast<HDROP>(h);
        UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        ok = n > 0;
        for (UINT i = 0; i < n && ok; ++i) {
            wchar_t path[MAX_PATH * 4] = {};
            DragQueryFileW(drop, i, path, MAX_PATH * 4);
            ok = le::IStartsWith(path, root);
        }
    }
    CloseClipboard();
    return ok;
}

POINT Center(const RECT& r) { return POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2}; }

std::wstring WindowTextOf(HWND hwnd) { return TextOf(hwnd); }

// ---- 待ち ----
bool WaitFor(const std::function<bool()>& cond, int timeoutMs, int intervalMs) {
    ULONGLONG end = GetTickCount64() + static_cast<ULONGLONG>(timeoutMs);
    for (;;) {
        if (cond()) return true;
        if (GetTickCount64() >= end) return false;
        Sleep(static_cast<DWORD>(intervalMs));
    }
}

void WaitOrFail(const std::function<bool()>& cond, int timeoutMs, const wchar_t* what) {
    if (!WaitFor(cond, timeoutMs)) Fail(le::Fmt(L"%d ミリ秒待っても、次の状態になりませんでした：%ls", timeoutMs, what));
}

// ---- UI Automation ----
IUIAutomation* Uia() {
    static Com<IUIAutomation> uia;
    if (!uia) {
        HRESULT hr = CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUIAutomation),
                                      reinterpret_cast<void**>(uia.Put()));
        if (FAILED(hr)) Fail(le::Fmt(L"UI Automation を使えません（0x%08lX）", static_cast<unsigned long>(hr)));
    }
    return uia.Get();
}

static std::wstring TakeBstr(BSTR b) {
    std::wstring s = b ? std::wstring(b, SysStringLen(b)) : std::wstring();
    if (b) SysFreeString(b);
    return s;
}

std::wstring NameOf(IUIAutomationElement* e) {
    BSTR b = nullptr;
    if (!e || FAILED(e->get_CurrentName(&b))) return std::wstring();
    return TakeBstr(b);
}

std::wstring AutomationIdOf(IUIAutomationElement* e) {
    BSTR b = nullptr;
    if (!e || FAILED(e->get_CurrentAutomationId(&b))) return std::wstring();
    return TakeBstr(b);
}

RECT RectOf(IUIAutomationElement* e) {
    RECT r{};
    if (e) e->get_CurrentBoundingRectangle(&r);
    return r;
}

Com<IUIAutomationElement> ElementOf(HWND hwnd) {
    Com<IUIAutomationElement> e;
    if (hwnd) Uia()->ElementFromHandle(reinterpret_cast<UIA_HWND>(hwnd), e.Put());
    return e;
}

namespace {
Com<IUIAutomationCondition> TypeCondition(long controlType) {
    Com<IUIAutomationCondition> c;
    if (controlType == 0) {
        Uia()->CreateTrueCondition(c.Put());
    } else {
        VARIANT v;
        VariantInit(&v);
        v.vt = VT_I4;
        v.lVal = controlType;
        Uia()->CreatePropertyCondition(UIA_ControlTypePropertyId, v, c.Put());
    }
    return c;
}

std::vector<Com<IUIAutomationElement>> FindAllWith(IUIAutomationElement* parent, IUIAutomationCondition* cond, TreeScope scope) {
    std::vector<Com<IUIAutomationElement>> result;
    if (!parent || !cond) return result;
    Com<IUIAutomationElementArray> arr;
    if (FAILED(parent->FindAll(scope, cond, arr.Put())) || !arr) return result;
    int n = 0;
    arr->get_Length(&n);
    for (int i = 0; i < n; ++i) {
        Com<IUIAutomationElement> e;
        if (SUCCEEDED(arr->GetElement(i, e.Put())) && e) result.push_back(e);
    }
    return result;
}
}  // namespace

std::vector<Com<IUIAutomationElement>> FindAllOfType(IUIAutomationElement* parent, long controlType, TreeScope scope) {
    Com<IUIAutomationCondition> c = TypeCondition(controlType);
    return FindAllWith(parent, c.Get(), scope);
}

Com<IUIAutomationElement> FindByName(IUIAutomationElement* parent, long controlType, const std::wstring& name, bool prefix,
                                     TreeScope scope) {
    for (auto& e : FindAllOfType(parent, controlType, scope)) {
        std::wstring n = NameOf(e.Get());
        if (prefix ? le::IStartsWith(n, name) : le::IEquals(n, name)) return e;
    }
    return Com<IUIAutomationElement>();
}

Com<IUIAutomationElement> FindById(IUIAutomationElement* parent, const std::wstring& automationId, TreeScope scope) {
    Com<IUIAutomationElement> e;
    if (!parent) return e;
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_BSTR;
    v.bstrVal = SysAllocString(automationId.c_str());
    Com<IUIAutomationCondition> c;
    Uia()->CreatePropertyCondition(UIA_AutomationIdPropertyId, v, c.Put());
    VariantClear(&v);
    if (c) parent->FindFirst(scope, c.Get(), e.Put());
    return e;
}

void InvokeElement(IUIAutomationElement* e) {
    if (!e) Fail(L"操作する要素がありません");
    Com<IUIAutomationInvokePattern> inv;
    if (FAILED(e->GetCurrentPatternAs(UIA_InvokePatternId, __uuidof(IUIAutomationInvokePattern),
                                      reinterpret_cast<void**>(inv.Put()))) ||
        !inv) {
        Fail(L"押せない要素です：" + NameOf(e));
    }
    inv->Invoke();
}

// ---- App ----
App::App(const std::wstring& args) {
    std::wstring exe = ExePath();
    std::wstring cmd = L"\"" + exe + L"\" \"/profile:" + P().profile + L"\"";
    if (!args.empty()) cmd += L" " + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_SHOWNORMAL;
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi_)) {
        Fail(le::Fmt(L"LightExplorer を起動できません（エラー %lu）", GetLastError()));
    }
    DWORD pid = pi_.dwProcessId;
    WaitOrFail(
        [&] {
            std::vector<HWND> w = TopWindows([&](HWND h) { return ClassOf(h) == kMainClass && PidOf(h) == pid && IsWindowVisible(h); });
            if (!w.empty()) main_ = w.front();
            return main_ != nullptr;
        },
        15000, L"LightExplorer のウィンドウが表示される");
    WaitForInputIdle(pi_.hProcess, 10000);
    // 起動直後のメッセージ（M10 など）が出ている場合は、前面に出す処理をテスト側に任せる
    if (!WaitMessageBoxQuiet()) Activate();
    WaitOrFail([&] { return !Location().empty(); }, 15000, L"最初のフォルダが表示される");
}

App::~App() {
    if (pi_.hProcess) {
        if (WaitForSingleObject(pi_.hProcess, 0) != WAIT_OBJECT_0) {
            if (main_) PostMessageW(main_, WM_CLOSE, 0, 0);
            if (WaitForSingleObject(pi_.hProcess, 8000) != WAIT_OBJECT_0) TerminateProcess(pi_.hProcess, 1);
            WaitForSingleObject(pi_.hProcess, 3000);
        }
        CloseHandle(pi_.hProcess);
    }
    if (pi_.hThread) CloseHandle(pi_.hThread);
}

std::unique_ptr<App> App::Attach(DWORD excludePid, int timeoutMs) {
    std::unique_ptr<App> app(new App(AttachTag{}));
    HANDLE value = InstanceValue();
    WaitOrFail(
        [&] {
            std::vector<HWND> w = TopWindows([&](HWND h) {
                return ClassOf(h) == kMainClass && GetPropW(h, kInstanceProp) == value && PidOf(h) != excludePid && IsWindowVisible(h);
            });
            if (!w.empty()) app->main_ = w.front();
            return app->main_ != nullptr;
        },
        timeoutMs, L"テスト用の LightExplorer のウィンドウが表示される");
    app->pi_.dwProcessId = PidOf(app->main_);
    app->pi_.hProcess =
        OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE | PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, app->pi_.dwProcessId);
    if (!app->pi_.hProcess) Fail(L"テスト用の LightExplorer のプロセスを開けません");
    WaitForInputIdle(app->pi_.hProcess, 10000);
    if (!app->WaitMessageBoxQuiet()) app->Activate();
    WaitOrFail([&] { return !app->Location().empty(); }, 15000, L"最初のフォルダが表示される");
    return app;
}

bool App::WaitMessageBoxQuiet() const {
    return !TopWindows([&](HWND h) { return ClassOf(h) == L"#32770" && PidOf(h) == Pid() && IsWindowVisible(h); }).empty();
}

bool App::Running() const { return pi_.hProcess && WaitForSingleObject(pi_.hProcess, 0) != WAIT_OBJECT_0; }

void App::Close() {
    PostMessageW(main_, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(pi_.hProcess, 10000) != WAIT_OBJECT_0) Fail(L"LightExplorer が終了しません");
}

void App::Kill() {
    TerminateProcess(pi_.hProcess, 1);
    WaitForSingleObject(pi_.hProcess, 5000);
}

bool App::Responsive(int timeoutMs) const {
    DWORD_PTR r = 0;
    return SendMessageTimeoutW(main_, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, static_cast<UINT>(timeoutMs), &r) != 0;
}

HWND App::Control(int id) const { return GetDlgItem(main_, id); }

HWND App::AddressEdit() const { return GetDlgItem(Control(kIdAddress), kIdAddressEdit); }

std::vector<TabInfo> App::Tabs() const {
    std::vector<TabInfo> tabs;
    Com<IUIAutomationElement> bar = ElementOf(Control(kIdTabBar));
    for (auto& e : FindAllOfType(bar.Get(), UIA_TabItemControlTypeId, TreeScope_Children)) {
        TabInfo t;
        t.name = NameOf(e.Get());
        VARIANT v;
        VariantInit(&v);
        if (SUCCEEDED(e->GetCurrentPropertyValue(UIA_SelectionItemIsSelectedPropertyId, &v)) && v.vt == VT_BOOL) {
            t.selected = v.boolVal == VARIANT_TRUE;
        }
        VariantClear(&v);
        BSTR status = nullptr;
        if (SUCCEEDED(e->get_CurrentItemStatus(&status))) {
            t.status = TakeBstr(status);
            t.locked = t.status.find(L"ロック中") != std::wstring::npos;
        }
        t.rect = RectOf(e.Get());
        tabs.push_back(t);
    }
    return tabs;
}

int App::ActiveIndex() const {
    std::vector<TabInfo> tabs = Tabs();
    for (size_t i = 0; i < tabs.size(); ++i) {
        if (tabs[i].selected) return static_cast<int>(i);
    }
    return -1;
}

std::wstring App::TabNames() const {
    std::wstring s;
    for (const auto& t : Tabs()) s += (s.empty() ? L"" : L",") + t.name;
    return s;
}

std::wstring App::Location() const {
    Com<IUIAutomationElement> e = ElementOf(Control(kIdAddress));
    if (!e) return std::wstring();
    VARIANT v;
    VariantInit(&v);
    std::wstring s;
    if (SUCCEEDED(e->GetCurrentPropertyValue(UIA_ValueValuePropertyId, &v)) && v.vt == VT_BSTR && v.bstrVal) s = v.bstrVal;
    VariantClear(&v);
    return s;
}

bool App::IsEditingAddress() const { return IsWindowVisible(AddressEdit()) != FALSE; }

void App::WaitTabCount(size_t count, int timeoutMs) const {
    WaitOrFail([&] { return Tabs().size() == count; }, timeoutMs, le::Fmt(L"タブが %u 個になる", static_cast<unsigned>(count)).c_str());
}

void App::WaitLocation(const std::wstring& path, int timeoutMs, int settleMs) const {
    if (!WaitFor([&] { return le::IEquals(Location(), path); }, timeoutMs)) {
        Fail(L"表示中の場所が「" + path + L"」になりません（今：「" + Location() + L"」）");
    }
    // 移動の直後は、ファイル一覧が作り直されてフォーカスが移ることがあるため、落ち着くまで少し待つ
    // （その間にボタンを押すと、押している途中でフォーカスが移り、押したことにならない）
    if (settleMs > 0) Sleep(static_cast<DWORD>(settleMs));
}

void App::WaitActive(int index, int timeoutMs) const {
    if (!WaitFor([&] { return ActiveIndex() == index; }, timeoutMs)) {
        Fail(le::Fmt(L"%d 番目のタブが選択されません（今：%d 番目）", index, ActiveIndex()));
    }
}

Com<IUIAutomationElement> App::TabElement(const std::wstring& automationId) const {
    return FindById(ElementOf(Control(kIdTabBar)).Get(), automationId);
}

Com<IUIAutomationElement> App::AddressElement(const std::wstring& automationId) const {
    return FindById(ElementOf(Control(kIdAddress)).Get(), automationId, TreeScope_Children);
}

HWND App::ActiveViewHost() const {
    std::vector<HWND> hosts = ChildWindows(main_, [](HWND h) { return ClassOf(h) == kHostClass && IsWindowVisible(h); });
    return hosts.empty() ? nullptr : hosts.front();
}

Com<IUIAutomationElement> App::WaitListItem(const std::wstring& name, int timeoutMs, bool prefix) const {
    Com<IUIAutomationElement> item;
    WaitFor(
        [&] {
            item = FindByName(ElementOf(ActiveViewHost()).Get(), UIA_ListItemControlTypeId, name, prefix);
            return static_cast<bool>(item);
        },
        timeoutMs, 200);
    if (!item) Fail(L"ファイル一覧に「" + name + L"」が見つかりません");
    return item;
}

Com<IUIAutomationElement> App::FindTreeItem(const std::wstring& name) const {
    return FindByName(ElementOf(ActiveViewHost()).Get(), UIA_TreeItemControlTypeId, name);
}

// ---- 操作 ----
void App::Activate() {
    auto fg = [&] { return PidOf(GetForegroundWindow()) == Pid(); };
    if (fg()) return;
    if (IsIconic(main_)) ShowWindow(main_, SW_RESTORE);
    SetForegroundWindow(main_);
    if (!WaitFor(fg, 500)) {
        Com<IUIAutomationElement> e = ElementOf(main_);
        if (e) e->SetFocus();
    }
    if (!WaitFor(fg, 1000)) {
        // 前面のウィンドウの入力処理と一時的につないでから、前面に出す（キー入力は送らない）
        DWORD fgThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
        DWORD self = GetCurrentThreadId();
        if (fgThread && fgThread != self) AttachThreadInput(self, fgThread, TRUE);
        BringWindowToTop(main_);
        SetForegroundWindow(main_);
        if (fgThread && fgThread != self) AttachThreadInput(self, fgThread, FALSE);
    }
    if (!WaitFor(fg, 2000)) Fail(L"LightExplorer を前面に出せないため、操作を中止しました");
}

void App::EnsureForeground() { Activate(); }

void App::EnsureOurs(POINT pt) {
    HWND w = WindowFromPoint(pt);
    if (PidOf(w) != Pid()) {
        Fail(le::Fmt(L"操作する位置（%ld, %ld）に LightExplorer 以外のウィンドウがあるため、操作を中止しました", pt.x, pt.y));
    }
}

namespace {
void SendMouse(DWORD flags) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = flags;
    SendInput(1, &in, sizeof(INPUT));
}

void SendShift(bool up) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = VK_SHIFT;
    in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(VK_SHIFT, MAPVK_VK_TO_VSC));
    if (up) in.ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(1, &in, sizeof(INPUT));
}
}  // namespace

void App::ClickAt(POINT pt, int button, bool doubleClick, bool shift) {
    EnsureForeground();
    EnsureOurs(pt);
    SetCursorPos(pt.x, pt.y);
    Sleep(60);
    DWORD down = button == 1 ? MOUSEEVENTF_RIGHTDOWN : button == 2 ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_LEFTDOWN;
    DWORD up = button == 1 ? MOUSEEVENTF_RIGHTUP : button == 2 ? MOUSEEVENTF_MIDDLEUP : MOUSEEVENTF_LEFTUP;
    if (shift) {
        SendShift(false);
        Sleep(30);
    }
    SendMouse(down);
    Sleep(button == 1 ? 60 : 15);  // 右クリックは少し長めに押す
    SendMouse(up);
    if (doubleClick) {
        Sleep(40);
        SendMouse(down);
        SendMouse(up);
    }
    if (shift) {
        Sleep(30);
        SendShift(true);
    }
    Sleep(150);
}

void App::ClickRect(const RECT& r, int button, bool doubleClick) {
    if (IsRectEmpty(&r)) Fail(L"押す位置が見つかりません（表示されていない部品です）");
    ClickAt(POINT{(r.left + r.right) / 2, (r.top + r.bottom) / 2}, button, doubleClick);
}

void App::ClickElement(IUIAutomationElement* e, int button, bool doubleClick) {
    if (!e) Fail(L"押す部品がありません");
    ClickRect(RectOf(e), button, doubleClick);
}

void App::ClickControl(int id) {
    HWND h = Control(id);
    if (!h || !IsWindowVisible(h)) Fail(le::Fmt(L"部品 %d が表示されていません", id));
    RECT r;
    GetWindowRect(h, &r);
    ClickRect(r);
}

void App::Drag(POINT from, POINT to) {
    EnsureForeground();
    EnsureOurs(from);
    EnsureOurs(to);
    SetCursorPos(from.x, from.y);
    Sleep(60);
    SendMouse(MOUSEEVENTF_LEFTDOWN);
    for (int i = 1; i <= 12; ++i) {
        SetCursorPos(from.x + (to.x - from.x) * i / 12, from.y + (to.y - from.y) * i / 12);
        Sleep(25);
    }
    Sleep(60);
    SendMouse(MOUSEEVENTF_LEFTUP);
    Sleep(200);
}

void App::MoveMouse(POINT pt) {
    EnsureOurs(pt);
    SetCursorPos(pt.x, pt.y);
}

void App::Keys(std::initializer_list<WORD> keys) {
    EnsureForeground();
    std::vector<INPUT> ins;
    auto key = [&](WORD vk, bool up) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = vk;
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        if (up) in.ki.dwFlags |= KEYEVENTF_KEYUP;
        switch (vk) {
        case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_DELETE: case VK_HOME: case VK_END:
        case VK_INSERT: case VK_PRIOR: case VK_NEXT:
            in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
            break;
        default:
            break;
        }
        ins.push_back(in);
    };
    for (WORD vk : keys) key(vk, false);
    for (auto it = std::rbegin(keys); it != std::rend(keys); ++it) key(*it, true);
    SendInput(static_cast<UINT>(ins.size()), ins.data(), sizeof(INPUT));
    Sleep(200);
}

void App::Type(const std::wstring& text) {
    EnsureForeground();
    std::vector<INPUT> ins;
    for (wchar_t c : text) {
        INPUT in{};
        in.type = INPUT_KEYBOARD;
        in.ki.wScan = c;
        in.ki.dwFlags = KEYEVENTF_UNICODE;
        ins.push_back(in);
        in.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        ins.push_back(in);
    }
    if (!ins.empty()) SendInput(static_cast<UINT>(ins.size()), ins.data(), sizeof(INPUT));
    Sleep(200);
}

void App::RequireLocation(const std::wstring& path) const {
    if (!le::IEquals(Location(), path)) Fail(L"表示中の場所が「" + path + L"」ではないため、操作を中止しました（今：「" + Location() + L"」）");
}

bool App::HasNavPane() const {
    HWND host = ActiveViewHost();
    return host && !ChildWindows(host, [](HWND h) { return ClassOf(h) == L"SysTreeView32" && IsWindowVisible(h); }).empty();
}

HWND App::OpenSettings() {
    ClickControl(kIdMenu);
    ChooseMenuItem(L"設定");
    HWND dlg = WaitDialog([](HWND h) { return GetDlgItem(h, kIdSetCategory) != nullptr; }, 5000);
    if (!dlg) Fail(L"設定画面が表示されません");
    return dlg;
}

HWND App::SettingsItem(HWND dlg, int id) {
    std::vector<HWND> found = ChildWindows(dlg, [id](HWND h) { return GetDlgCtrlID(h) == id; });
    return found.empty() ? nullptr : found.front();
}

void App::SelectSettingsPage(HWND dlg, int index) {
    HWND tree = GetDlgItem(dlg, kIdSetCategory);
    if (!tree) Fail(L"設定画面に分類の一覧がありません");
    DWORD_PTR item = 0;
    SendMessageTimeoutW(tree, TVM_GETNEXTITEM, TVGN_ROOT, 0, SMTO_ABORTIFHUNG, 2000, &item);
    for (int i = 0; i < index && item; ++i) {
        SendMessageTimeoutW(tree, TVM_GETNEXTITEM, TVGN_NEXT, static_cast<LPARAM>(item), SMTO_ABORTIFHUNG, 2000, &item);
    }
    if (!item) Fail(le::Fmt(L"設定画面の分類の一覧に %d 番目の項目がありません", index));
    DWORD_PTR r = 0;
    SendMessageTimeoutW(tree, TVM_SELECTITEM, TVGN_CARET, static_cast<LPARAM>(item), SMTO_ABORTIFHUNG, 2000, &r);
}

namespace {
// メニューになり得る、表示中のポップアップ（従来のメニュー #32768 と、Windows 11 の新しい右クリックメニュー）
std::vector<HWND> PopupWindows(DWORD pid, HWND main) {
    return TopWindows([&](HWND h) {
        if (h == main || PidOf(h) != pid || !IsWindowVisible(h)) return false;
        std::wstring c = ClassOf(h);
        return c != L"tooltips_class32" && c != L"#32770";
    });
}

// 失敗したときの手がかり：表示中のウィンドウのクラス名
std::wstring DescribeWindows(DWORD pid) {
    std::wstring s;
    for (HWND h : TopWindows([&](HWND w) { return PidOf(w) == pid && IsWindowVisible(w); })) {
        s += (s.empty() ? L"" : L"、") + ClassOf(h);
    }
    return s;
}
}  // namespace

int App::MenuItemCount() const {
    int n = 0;
    for (HWND h : PopupWindows(Pid(), main_)) n += static_cast<int>(FindAllOfType(ElementOf(h).Get(), UIA_MenuItemControlTypeId).size());
    return n;
}

bool App::MenuShown() const {
    for (HWND h : PopupWindows(Pid(), main_)) {
        if (ClassOf(h) == L"#32768" || !FindAllOfType(ElementOf(h).Get(), UIA_MenuItemControlTypeId).empty()) return true;
    }
    return false;
}

void App::CloseMenus() {
    for (int i = 0; i < 3 && MenuShown(); ++i) Keys({VK_ESCAPE});
}

HWND App::WaitMenu(int timeoutMs) const {
    HWND menu = nullptr;
    WaitFor(
        [&] {
            for (HWND h : PopupWindows(Pid(), main_)) {
                if (ClassOf(h) == L"#32768" || !FindAllOfType(ElementOf(h).Get(), UIA_MenuItemControlTypeId).empty()) {
                    menu = h;
                    return true;
                }
            }
            return false;
        },
        timeoutMs, 200);
    if (!menu) Fail(L"メニューが表示されません（表示中のウィンドウ：" + DescribeWindows(Pid()) + L"）");
    return menu;
}

namespace {
thread_local std::wstring t_lastMenuStep;  // 直前に選んだメニュー項目と、その結果（失敗したときの手がかり）

// 表示中のメニューの項目の名前（失敗したときの手がかり）
std::wstring MenuItemNames(DWORD pid, HWND main) {
    std::wstring s;
    int n = 0;
    for (HWND h : PopupWindows(pid, main)) {
        for (auto& e : FindAllOfType(ElementOf(h).Get(), UIA_MenuItemControlTypeId)) {
            if (++n > 40) return s + L"…";
            s += (s.empty() ? L"" : L"、") + NameOf(e.Get());
        }
    }
    return s.empty() ? std::wstring(L"なし") : s;
}

// マウスの下にメニューの項目があると、カーソルを合わせただけでサブメニューが開いたり閉じたりして、
// テストの操作とぶつかる。メニューの外（このウィンドウのタイトル バー）へ動かしておく（クリックはしない）
void ParkMouse(HWND main) {
    RECT r;
    GetWindowRect(main, &r);
    int y = r.top + GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CYCAPTION) / 2;
    const LONG xs[] = {r.left + 60, (r.left + r.right) / 2, r.right - 200};
    for (LONG x : xs) {
        POINT pt{x, y};
        if (WindowFromPoint(pt) == main) {
            SetCursorPos(pt.x, pt.y);
            Sleep(100);
            return;
        }
    }
}
}  // namespace

void App::ChooseMenuItem(const std::wstring& namePrefix) {
    WaitMenu(10000);  // 右クリックメニューは、ほかのアプリが追加した項目の読み込みで時間がかかることがある
    ParkMouse(main_);
    Com<IUIAutomationElement> item;
    WaitFor(
        [&] {
            // 表示中のメニュー（サブメニューを含む）から探す
            for (HWND h : PopupWindows(Pid(), main_)) {
                item = FindByName(ElementOf(h).Get(), UIA_MenuItemControlTypeId, namePrefix, true);
                if (item) return true;
            }
            return false;
        },
        5000, 150);
    if (!item) {
        Fail(L"メニューに「" + namePrefix + L"」がありません（表示中のウィンドウ：" + DescribeWindows(Pid()) + L"／表示中の項目：" +
             MenuItemNames(Pid(), main_) + L"／直前の操作：" + (t_lastMenuStep.empty() ? std::wstring(L"なし") : t_lastMenuStep) +
             L"）");
    }
    const std::wstring itemName = NameOf(item.Get());
    size_t before = PopupWindows(Pid(), main_).size();
    auto record = [&](const wchar_t* how) {
        t_lastMenuStep = le::Fmt(L"「%ls」を%ls（メニューの数 %u→%u）", itemName.c_str(), how, static_cast<unsigned>(before),
                                 static_cast<unsigned>(PopupWindows(Pid(), main_).size()));
    };
    auto settled = [&] {
        size_t n = PopupWindows(Pid(), main_).size();
        return n == 0 || n > before;  // メニューが閉じた（項目を実行した）か、サブメニューが開いた
    };
    // サブメニューを持つ項目（「表示」など）は、まず UI Automation の「展開」で開く（クリックより確実なため）
    Com<IUIAutomationExpandCollapsePattern> expand;
    if (SUCCEEDED(item->GetCurrentPatternAs(UIA_ExpandCollapsePatternId, __uuidof(IUIAutomationExpandCollapsePattern),
                                            reinterpret_cast<void**>(expand.Put()))) &&
        expand) {
        ExpandCollapseState state = ExpandCollapseState_LeafNode;
        if (SUCCEEDED(expand->get_CurrentExpandCollapseState(&state)) && state != ExpandCollapseState_LeafNode) {
            if (state == ExpandCollapseState_Expanded) {
                Sleep(400);
                record(L"展開済み");
                return;
            }
            if (SUCCEEDED(expand->Expand()) && WaitFor(settled, 2000)) {
                Sleep(400);
                record(L"展開");
                return;
            }
        }
    }
    // 押せる項目は押し、押せなければマウスでクリックする。
    // その後、メニューが閉じず、新しいメニュー（サブメニュー）も開かなければ、サブメニューを持つ項目なので
    // マウスでクリック → →キーの順に開く
    Com<IUIAutomationInvokePattern> invoke;
    if (SUCCEEDED(item->GetCurrentPatternAs(UIA_InvokePatternId, __uuidof(IUIAutomationInvokePattern),
                                            reinterpret_cast<void**>(invoke.Put()))) &&
        invoke) {
        invoke->Invoke();
    } else {
        ClickElement(item.Get());
    }
    const wchar_t* how = invoke ? L"押した" : L"クリックした";
    if (!WaitFor(settled, 1000)) {
        ClickElement(item.Get());
        how = L"クリックした（押した後）";
        if (!WaitFor(settled, 1500)) {
            Keys({VK_RIGHT});
            how = L"→キーで開いた";
            WaitFor(settled, 1500);
        }
    }
    Sleep(400);
    record(how);
}

std::wstring App::ClassAt(POINT pt) { return ClassOf(WindowFromPoint(pt)); }

std::wstring App::FocusedClass() const {
    GUITHREADINFO gti{};
    gti.cbSize = sizeof(gti);
    if (!GetGUIThreadInfo(GetWindowThreadProcessId(main_, nullptr), &gti) || !gti.hwndFocus) return std::wstring();
    return ClassOf(gti.hwndFocus);
}

HWND App::WaitDialog(const std::function<bool(HWND)>& match, int timeoutMs) const {
    HWND dlg = nullptr;
    WaitFor(
        [&] {
            std::vector<HWND> d = TopWindows([&](HWND h) {
                return ClassOf(h) == L"#32770" && PidOf(h) == Pid() && IsWindowVisible(h) && match(h);
            });
            dlg = d.empty() ? nullptr : d.front();
            return dlg != nullptr;
        },
        timeoutMs);
    return dlg;
}

HWND App::WaitMessageBox(int timeoutMs) const {
    // メッセージ ボックスは、本文の部品（ID 0xFFFF）を持つ（設定画面は除く）
    return WaitDialog([](HWND h) { return GetDlgItem(h, 0xFFFF) != nullptr && GetDlgItem(h, kIdSetCategory) == nullptr; },
                      timeoutMs);
}

std::wstring App::MessageText(HWND box) { return TextOf(GetDlgItem(box, 0xFFFF)); }

std::wstring App::ControlText(int id) const { return TextOf(Control(id)); }

void App::CloseDialog(HWND dlg, int id) {
    auto closed = [&] { return !IsWindow(dlg) || !IsWindowVisible(dlg); };
    HWND button = GetDlgItem(dlg, id);
    if (!button) {
        // メッセージ ボックスのボタンの ID は種類によって違うため、表示中の最初のボタンを使う
        std::vector<HWND> buttons = ChildWindows(dlg, [](HWND h) { return ClassOf(h) == L"Button" && IsWindowVisible(h); });
        if (!buttons.empty()) {
            button = buttons.front();
            id = GetDlgCtrlID(button);
        }
    }
    // 1. ボタンを押す（BM_CLICK）
    if (button) PostMessageW(button, BM_CLICK, 0, 0);
    if (WaitFor(closed, 2000)) return;
    // 2. ボタンを押したときの通知を直接送る
    PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(button));
    if (WaitFor(closed, 2000)) return;
    // 3. 閉じる（×ボタンと同じ）
    PostMessageW(dlg, WM_CLOSE, 0, 0);
    if (WaitFor(closed, 2000)) return;
    Fail(L"ダイアログを閉じられません：" + TextOf(dlg));
}

// ---- 性能・耐久テスト用の操作 ----
Com<IUIAutomationElement> App::FirstListItem(int timeoutMs) const {
    Com<IUIAutomationElement> item;
    WaitFor(
        [&] {
            std::vector<Com<IUIAutomationElement>> items =
                FindAllOfType(ElementOf(ActiveViewHost()).Get(), UIA_ListItemControlTypeId);
            if (!items.empty()) item = items.front();
            return static_cast<bool>(item);
        },
        timeoutMs, 200);
    if (!item) Fail(L"ファイル一覧に項目がありません");
    return item;
}

void App::OpenViewMenu(bool shift) {
    RECT host;
    GetWindowRect(ActiveViewHost(), &host);
    RECT item = RectOf(FirstListItem().Get());
    LONG y = item.bottom + (item.bottom - item.top) * 3;
    if (y > host.bottom - 20) y = host.bottom - 20;
    ClickAt(POINT{item.left + 10, y}, 1, false, shift);
    if (!WaitFor([&] { return MenuShown(); }, 10000, 100)) Fail(L"ファイル一覧の右クリックメニューが表示されません");
}

void App::PrepareClick(POINT pt) {
    EnsureForeground();
    EnsureOurs(pt);
    SetCursorPos(pt.x, pt.y);
}

void App::MouseDownUp(int button) {
    SendMouse(button == 1 ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_LEFTDOWN);
    SendMouse(button == 1 ? MOUSEEVENTF_RIGHTUP : MOUSEEVENTF_LEFTUP);
}

void App::KeyTap(WORD vk) {
    EnsureForeground();
    INPUT in[2] = {};
    for (int i = 0; i < 2; ++i) {
        in[i].type = INPUT_KEYBOARD;
        in[i].ki.wVk = vk;
        in[i].ki.wScan = static_cast<WORD>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        if (vk == VK_DOWN || vk == VK_UP || vk == VK_LEFT || vk == VK_RIGHT) in[i].ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    }
    in[1].ki.dwFlags |= KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof(INPUT));
}

// ---- 性能・耐久テスト ----
std::wstring Perf(const std::wstring& sub) { return letest::TestDataRoot() + L"\\perf" + (sub.empty() ? L"" : L"\\" + sub); }

std::vector<std::wstring> PerfFolders() {
    std::vector<std::wstring> v;
    for (int i = 1; i <= 20; ++i) v.push_back(Perf(le::Fmt(L"p%02d", i)));
    return v;
}

namespace {
void MakeFiles(const std::wstring& dir, int count) {
    std::wstring last = le::Fmt(L"%ls\\file%04d.txt", dir.c_str(), count);
    if (le::FileExists(last)) return;
    letest::MakeDir(dir);
    for (int i = 1; i <= count; ++i) {
        std::wstring f = le::Fmt(L"%ls\\file%04d.txt", dir.c_str(), i);
        if (!le::FileExists(f)) letest::WriteBytes(f, "x");
    }
}
}  // namespace

void PreparePerfData() {
    for (int i = 1; i <= 20; ++i) MakeFiles(Perf(le::Fmt(L"p%02d", i)), 10 * i);
    MakeFiles(Perf(L"files50"), 50);
    MakeFiles(Perf(L"files1000"), 1000);
}

std::wstring ResultPath(const std::wstring& name) { return P().results + L"\\" + name; }

void DeleteResult(const std::wstring& name) {
    std::wstring path = ResultPath(name);
    letest::GuardPath(path);
    DeleteFileW(path.c_str());
}

std::vector<PerfEntry> ReadPerfLog(const std::wstring& path) {
    std::vector<PerfEntry> entries;
    std::wstring text;
    if (le::ReadTextFile(path, &text) != le::ReadResult::Ok) return entries;
    size_t start = 0;
    bool header = true;
    while (start < text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        std::wstring line = le::Trim(text.substr(start, end - start));
        start = end + 1;
        if (line.empty()) continue;
        if (header) {
            header = false;
            continue;
        }
        std::vector<std::wstring> f;
        size_t p = 0;
        for (;;) {
            size_t c = line.find(L',', p);
            f.push_back(line.substr(p, c == std::wstring::npos ? std::wstring::npos : c - p));
            if (c == std::wstring::npos) break;
            p = c + 1;
        }
        if (f.size() < 4) continue;
        PerfEntry e;
        e.op = f[0];
        e.detail = f[1];
        e.ms = _wtof(f[2].c_str());
        e.items = _wtoi(f[3].c_str());
        entries.push_back(e);
    }
    return entries;
}

Stat Stats(std::vector<double> values) {
    Stat st;
    if (values.empty()) return st;
    std::sort(values.begin(), values.end());
    double sum = 0;
    for (double v : values) sum += v;
    st.count = static_cast<int>(values.size());
    st.avg = sum / values.size();
    size_t rank = (values.size() * 9 + 9) / 10;  // 90% の順位（切り上げ）
    st.p90 = values[rank - 1];
    st.max = values.back();
    return st;
}

void Report(const std::wstring& file, const std::wstring& line) {
    Logger::WriteMessage(line.c_str());
    std::wstring path = ResultPath(file);
    letest::GuardPath(path);
    std::string bytes = le::FileExists(path) ? std::string() : std::string("\xEF\xBB\xBF");
    bytes += le::ToUtf8(line + L"\r\n");
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(h);
}

namespace {
double PrivateWorkingSetMB(HANDLE process) {
    std::vector<ULONG_PTR> buf(1 << 16);
    for (int attempt = 0; attempt < 8; ++attempt) {
        if (QueryWorkingSet(process, buf.data(), static_cast<DWORD>(buf.size() * sizeof(ULONG_PTR)))) {
            auto* info = reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(buf.data());
            size_t privatePages = 0;
            for (ULONG_PTR i = 0; i < info->NumberOfEntries; ++i) {
                if (!info->WorkingSetInfo[i].Shared) ++privatePages;
            }
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            return static_cast<double>(privatePages) * si.dwPageSize / (1024.0 * 1024.0);
        }
        if (GetLastError() != ERROR_BAD_LENGTH) return -1;
        size_t need = static_cast<size_t>(reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(buf.data())->NumberOfEntries);
        buf.assign(need + need / 4 + 1024, 0);
    }
    return -1;
}
}  // namespace

Resources MeasureResources(HANDLE process) {
    Resources r;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(process, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        r.privateMB = pmc.PrivateUsage / (1024.0 * 1024.0);
    }
    r.privateWsMB = PrivateWorkingSetMB(process);
    GetProcessHandleCount(process, &r.handles);
    r.gdi = GetGuiResources(process, GR_GDIOBJECTS);
    r.user = GetGuiResources(process, GR_USEROBJECTS);
    return r;
}

double CpuSeconds(HANDLE process) {
    FILETIME c, e, k, u;
    if (!GetProcessTimes(process, &c, &e, &k, &u)) return 0;
    ULARGE_INTEGER kk, uu;
    kk.LowPart = k.dwLowDateTime;
    kk.HighPart = k.dwHighDateTime;
    uu.LowPart = u.dwLowDateTime;
    uu.HighPart = u.dwHighDateTime;
    return (kk.QuadPart + uu.QuadPart) / 1e7;
}

int RunSecondInstance(const std::wstring& args, int timeoutMs) {
    std::wstring exe = ExePath();
    std::wstring cmd = L"\"" + exe + L"\" \"/profile:" + P().profile + L"\" " + args;
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), buf.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return -2;
    int code = -1;
    if (WaitForSingleObject(pi.hProcess, static_cast<DWORD>(timeoutMs)) == WAIT_OBJECT_0) {
        DWORD c = 0;
        GetExitCodeProcess(pi.hProcess, &c);
        code = static_cast<int>(c);
    } else {
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code;
}

}  // namespace uitest
