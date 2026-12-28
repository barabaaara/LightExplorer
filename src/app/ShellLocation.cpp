// LightExplorer: 場所（解析名・PIDL・表示名）の変換と、シェルの補助処理
#include "ShellLocation.h"

#if defined(_MSC_VER)
#include <structuredquery.h>
#endif

PidlPtr ClonePidl(PCIDLIST_ABSOLUTE pidl) { return PidlPtr(pidl ? ILCloneFull(pidl) : nullptr); }

PidlPtr ParseLocation(const std::wstring& parsingName, HRESULT* hr) {
    PIDLIST_ABSOLUTE pidl = nullptr;
    HRESULT r = parsingName.empty() ? E_INVALIDARG : SHParseDisplayName(parsingName.c_str(), nullptr, &pidl, 0, nullptr);
    if (hr) *hr = r;
    if (FAILED(r)) return PidlPtr();
    return PidlPtr(pidl);
}

namespace {
// シェルの関数が返した文字列を受け取り、元のメモリを解放する
std::wstring TakeString(HRESULT hr, PWSTR psz) {
    std::wstring r;
    if (SUCCEEDED(hr) && psz) r = psz;
    if (psz) CoTaskMemFree(psz);
    return r;
}

std::wstring NameOf(PCIDLIST_ABSOLUTE pidl, SIGDN sigdn) {
    if (!pidl) return std::wstring();
    PWSTR psz = nullptr;
    HRESULT hr = SHGetNameFromIDList(pidl, sigdn, &psz);
    return TakeString(hr, psz);
}
}  // namespace

std::wstring KnownFolderPath(REFKNOWNFOLDERID id, DWORD flags) {
    PWSTR psz = nullptr;
    HRESULT hr = SHGetKnownFolderPath(id, flags, nullptr, &psz);
    return TakeString(hr, psz);
}

le::Location LocationFromPidl(PCIDLIST_ABSOLUTE pidl) {
    le::Location loc;
    loc.parsingName = NameOf(pidl, SIGDN_DESKTOPABSOLUTEPARSING);
    loc.title = NameOf(pidl, SIGDN_NORMALDISPLAY);
    if (loc.title.empty()) loc.title = loc.parsingName;
    return loc;
}

le::Location LocationFromPath(const std::wstring& path) { return le::Location{path, le::LastSegment(path), L""}; }

le::Location PcLocation() { return le::Location{kPcParsingName, L"PC", L""}; }

le::Location WithoutSearch(le::Location loc) {
    if (!loc.IsSearch()) return loc;
    return LocationFromPath(loc.parsingName);
}

bool IsFileSystemPath(const std::wstring& p) {
    if (le::IsUncPath(p)) return true;
    return p.size() >= 3 && iswalpha(p[0]) && p[1] == L':' && p[2] == L'\\';
}

bool IsNetworkLocation(const std::wstring& p) {
    if (le::IsUncPath(p)) return true;
    if (p.size() >= 2 && iswalpha(p[0]) && p[1] == L':') {
        wchar_t root[4] = {p[0], L':', L'\\', 0};
        UINT type = GetDriveTypeW(root);
        // 切断中のネットワーク ドライブは DRIVE_NO_ROOT_DIR になることがあるため、同じ扱いにする
        return type == DRIVE_REMOTE || type == DRIVE_NO_ROOT_DIR;
    }
    return false;
}

ItemKind GetItemKind(PCIDLIST_ABSOLUTE pidl) {
    if (!pidl) return ItemKind::Unknown;
    if (ILIsEmpty(pidl)) return ItemKind::Folder;  // デスクトップ
    ComPtr<IShellFolder> parent;
    PCUITEMID_CHILD child = nullptr;
    if (FAILED(SHBindToParent(pidl, __uuidof(IShellFolder), parent.put_void(), &child))) return ItemKind::Unknown;
    SFGAOF attrs = SFGAO_FOLDER | SFGAO_STREAM;
    if (FAILED(parent->GetAttributesOf(1, &child, &attrs))) return ItemKind::Unknown;
    // zip ファイルなど、Windows がフォルダとして扱うもの（FOLDER と STREAM の両方）はフォルダとして開く
    return (attrs & SFGAO_FOLDER) ? ItemKind::Folder : ItemKind::File;
}

PidlPtr ParentOf(PCIDLIST_ABSOLUTE pidl) {
    if (!pidl || ILIsEmpty(pidl)) return PidlPtr();
    PidlPtr parent = ClonePidl(pidl);
    if (!parent || !ILRemoveLastID(parent.get())) return PidlPtr();
    return parent;
}

std::vector<CrumbInfo> BuildCrumbs(PCIDLIST_ABSOLUTE pidl) {
    std::vector<CrumbInfo> crumbs;
    PidlPtr p = ClonePidl(pidl);
    for (int guard = 0; p && !ILIsEmpty(p.get()) && guard < 64; ++guard) {
        CrumbInfo c;
        c.location = LocationFromPidl(p.get());
        c.name = c.location.title;
        crumbs.push_back(std::move(c));  // 下の階層から順に入れ、最後に並びを逆にする
        if (!ILRemoveLastID(p.get())) break;
    }
    std::reverse(crumbs.begin(), crumbs.end());
    return crumbs;
}

HRESULT OpenItem(HWND owner, PCIDLIST_ABSOLUTE pidl) {
    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_IDLIST | SEE_MASK_FLAG_LOG_USAGE;
    sei.hwnd = owner;
    sei.lpIDList = const_cast<void*>(static_cast<const void*>(pidl));
    sei.nShow = SW_SHOWNORMAL;
    return ShellExecuteExW(&sei) ? S_OK : HRESULT_FROM_WIN32(GetLastError());
}

HRESULT OpenExplorerOptions() {
    ComPtr<IOpenControlPanel> panel;
    HRESULT hr = CoCreateInstance(CLSID_OpenControlPanel, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IOpenControlPanel),
                                  panel.put_void());
    if (FAILED(hr)) return hr;
    AllowSetForegroundWindow(ASFW_ANY);  // 画面は別のプロセスで開くため、前面に出られるようにしておく
    return panel->Open(L"Microsoft.FolderOptions", nullptr, nullptr);
}

bool LaunchProcess(const wchar_t* exe, std::wstring& commandLine, const wchar_t* directory, DWORD* pid) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, &commandLine[0], nullptr, nullptr, FALSE, 0, nullptr, directory, &si, &pi)) return false;
    if (pid) *pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

#if defined(_MSC_VER)
namespace {
// 検索条件の解析器（IQueryParser）。作るたびに Windows の検索の定義（スキーマ）を読み込み、
// そのメモリが解放されずに増え続けるため（耐久テスト ED-05c で検索 1 回あたり約 1 MB）、
// 最初の検索で 1 つだけ作り、以降は使い回す。UI スレッドからだけ使う
IQueryParserManager* g_queryManager = nullptr;
IQueryParser* g_queryParser = nullptr;

HRESULT SharedQueryParser(IQueryParser** parser) {
    *parser = nullptr;
    if (!g_queryParser) {
        HRESULT hr = CoCreateInstance(__uuidof(QueryParserManager), nullptr, CLSCTX_INPROC_SERVER,
                                      __uuidof(IQueryParserManager), reinterpret_cast<void**>(&g_queryManager));
        if (FAILED(hr)) return hr;
        hr = g_queryManager->CreateLoadedParser(L"SystemIndex", LOCALE_USER_DEFAULT, __uuidof(IQueryParser),
                                                reinterpret_cast<void**>(&g_queryParser));
        if (SUCCEEDED(hr)) hr = g_queryManager->InitializeOptions(FALSE, TRUE, g_queryParser);
        if (FAILED(hr)) {
            ReleaseSearchResources();
            return hr;
        }
    }
    *parser = g_queryParser;
    (*parser)->AddRef();
    return S_OK;
}
}  // namespace

// Windows SDK のサンプル「Explorer Browser Search」と同じ方式で検索条件を作る（解析器は使い回す）
static HRESULT BuildCondition(const std::wstring& keyword, ICondition** result) {
    *result = nullptr;
    ComPtr<IQueryParser> qp;
    HRESULT hr = SharedQueryParser(qp.put());
    if (FAILED(hr)) return hr;
    ComPtr<IQuerySolution> qs;
    hr = qp->Parse(keyword.c_str(), nullptr, qs.put());
    if (FAILED(hr)) return hr;
    ComPtr<ICondition> cond;
    hr = qs->GetQuery(cond.put(), nullptr);
    if (FAILED(hr)) return hr;
    SYSTEMTIME st;
    GetLocalTime(&st);
    return qs->Resolve(cond.get(), SQRO_DONT_SPLIT_WORDS, &st, result);
}
#endif

void ReleaseSearchResources() {
#if defined(_MSC_VER)
    if (g_queryParser) {
        g_queryParser->Release();
        g_queryParser = nullptr;
    }
    if (g_queryManager) {
        g_queryManager->Release();
        g_queryManager = nullptr;
    }
#endif
}

HRESULT CreateSearchFolder(PCIDLIST_ABSOLUTE scope, const std::wstring& keyword, const std::wstring& displayName,
                           PidlPtr* result) {
    result->reset();
#if defined(_MSC_VER)
    ICondition* rawCond = nullptr;
    HRESULT hr = BuildCondition(keyword, &rawCond);
    if (FAILED(hr)) return hr;
    ComPtr<ICondition> cond;
    *cond.put() = rawCond;
    ComPtr<ISearchFolderItemFactory> factory;
    hr = CoCreateInstance(CLSID_SearchFolderItemFactory, nullptr, CLSCTX_INPROC_SERVER,
                          __uuidof(ISearchFolderItemFactory), factory.put_void());
    if (FAILED(hr)) return hr;
    ComPtr<IShellItem> scopeItem;
    hr = SHCreateItemFromIDList(scope, __uuidof(IShellItem), scopeItem.put_void());
    if (FAILED(hr)) return hr;
    ComPtr<IShellItemArray> scopeArray;
    hr = SHCreateShellItemArrayFromShellItem(scopeItem.get(), __uuidof(IShellItemArray), scopeArray.put_void());
    if (FAILED(hr)) return hr;
    factory->SetDisplayName(displayName.c_str());
    hr = factory->SetScope(scopeArray.get());
    if (SUCCEEDED(hr)) hr = factory->SetCondition(cond.get());
    if (FAILED(hr)) return hr;
    PIDLIST_ABSOLUTE pidl = nullptr;
    hr = factory->GetIDList(&pidl);
    if (SUCCEEDED(hr)) result->reset(pidl);
    return hr;
#else
    // MinGW（構文確認用）には検索 API のヘッダーがないため、ここは Visual Studio でのみ有効
    (void)scope;
    (void)keyword;
    (void)displayName;
    return E_NOTIMPL;
#endif
}
