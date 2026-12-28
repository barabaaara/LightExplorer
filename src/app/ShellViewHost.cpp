// LightExplorer: 表示部品（IExplorerBrowser 1 つ分：ファイル一覧＋ナビゲーション ウィンドウ）
#include "ShellViewHost.h"

static const wchar_t kHostClass[] = L"LightExplorer.ViewHost";

ShellViewHost::ShellViewHost(IHostEvents* events, const PaneConfig& panes) : events_(events), panes_(panes) {}

void ShellViewHost::RegisterWindowClass() {
    RegisterSimpleClass(kHostClass, HostProc, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
}

LRESULT CALLBACK ShellViewHost::HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SIZE) {
        auto* self = reinterpret_cast<ShellViewHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && self->browser_) {
            RECT rc = {0, 0, LOWORD(lp), HIWORD(lp)};
            self->browser_->SetRect(nullptr, rc);
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HRESULT ShellViewHost::Create(HWND parent, const RECT& rc) {
    container_ = CreateWindowExW(0, kHostClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, rc.left, rc.top,
                                 rc.right - rc.left, rc.bottom - rc.top, parent, nullptr, g_hInst, nullptr);
    if (!container_) return HRESULT_FROM_WIN32(GetLastError());
    SetWindowLongPtrW(container_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    HRESULT hr = CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IExplorerBrowser),
                                  browser_.put_void());
    if (FAILED(hr)) return hr;
    ComPtr<IObjectWithSite> site;
    if (SUCCEEDED(browser_.As(site))) site->SetSite(static_cast<IServiceProvider*>(this));

    EXPLORER_BROWSER_OPTIONS opts =
        static_cast<EXPLORER_BROWSER_OPTIONS>(EBO_SHOWFRAMES | EBO_NOTRAVELLOG | EBO_NOBORDER);
    browser_->SetOptions(opts);
    FOLDERSETTINGS fs{};
    fs.ViewMode = FVM_DETAILS;
    fs.fFlags = 0;
    RECT rcClient = {0, 0, rc.right - rc.left, rc.bottom - rc.top};
    hr = browser_->Initialize(container_, &rcClient, &fs);
    if (FAILED(hr)) return hr;
    browser_->SetOptions(opts);  // 環境によって初期化後でないと効かないため再指定
    browser_->SetPropertyBag(L"LightExplorer");
    hr = browser_->Advise(static_cast<IExplorerBrowserEvents*>(this), &browserCookie_);
    return hr;
}

void ShellViewHost::Destroy() {
    events_ = nullptr;  // 破棄中に届く通知は無視する
    UnhookViewEvents();
    if (browser_) {
        if (browserCookie_) {
            browser_->Unadvise(browserCookie_);
            browserCookie_ = 0;
        }
        ComPtr<IObjectWithSite> site;
        if (SUCCEEDED(browser_.As(site))) site->SetSite(nullptr);
        browser_->Destroy();
        browser_.reset();
    }
    if (container_) {
        SetWindowLongPtrW(container_, GWLP_USERDATA, 0);
        DestroyWindow(container_);
        container_ = nullptr;
    }
}

HRESULT ShellViewHost::Navigate(PCIDLIST_ABSOLUTE pidl) {
    if (!browser_) return E_UNEXPECTED;
    ourNavigation_ = true;
    HRESULT hr = browser_->BrowseToIDList(pidl, SBSP_ABSOLUTE);
    if (FAILED(hr)) ourNavigation_ = false;
    return hr;
}

void ShellViewHost::Refresh() {
    stale_ = false;
    ComPtr<IShellView> sv;
    if (CurrentView(sv)) sv->Refresh();
}

void ShellViewHost::SetBounds(const RECT& rc) {
    if (!container_) return;
    RECT cur;
    GetWindowRect(container_, &cur);
    MapWindowPoints(nullptr, GetParent(container_), reinterpret_cast<POINT*>(&cur), 2);
    if (EqualRect(&cur, &rc)) return;
    SetWindowPos(container_, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

void ShellViewHost::SetVisible(bool visible) {
    if (container_) ShowWindow(container_, visible ? SW_SHOWNA : SW_HIDE);
}

bool ShellViewHost::Shown() const { return container_ && (GetWindowLongPtrW(container_, GWL_STYLE) & WS_VISIBLE); }

void ShellViewHost::BringToTop() {
    if (container_) SetWindowPos(container_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

void ShellViewHost::SendToBottom() {
    if (container_) SetWindowPos(container_, HWND_BOTTOM, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

HWND ShellViewHost::ViewWindow() const {
    ComPtr<IShellView> sv;
    if (!CurrentView(sv)) return nullptr;
    HWND hwnd = nullptr;
    sv->GetWindow(&hwnd);
    return hwnd;
}

bool ShellViewHost::FocusInView() const {
    HWND view = ViewWindow();
    HWND focus = GetFocus();
    return view && focus && (focus == view || IsChild(view, focus));
}

void ShellViewHost::FocusView() {
    if (HWND view = ViewWindow()) SetFocus(view);
}

bool ShellViewHost::TranslateAccel(MSG* msg) {
    if (!browser_ || msg->message < WM_KEYFIRST || msg->message > WM_KEYLAST) return false;
    if (!FocusInView()) return false;
    ComPtr<IShellView> sv;
    return CurrentView(sv) && sv->TranslateAccelerator(msg) == S_OK;
}

bool ShellViewHost::NewFolder() {
    ComPtr<IShellView> sv;
    if (!CurrentView(sv)) return false;
    ComPtr<IContextMenu> cm;
    if (FAILED(sv->GetItemObject(SVGIO_BACKGROUND, __uuidof(IContextMenu), cm.put_void()))) return false;
    HMENU menu = CreatePopupMenu();
    if (!menu) return false;
    // ファイル一覧を「場所」として渡す（作ったフォルダを選択して名前の入力を始めるため。表示部品が自分の
    // 右クリックメニューを出すときと同じ）
    IUnknown_SetSite(cm.get(), sv.get());
    HRESULT hr = cm->QueryContextMenu(menu, 0, 1, 0x7FFF, CMF_NORMAL);
    if (SUCCEEDED(hr)) {
        CMINVOKECOMMANDINFOEX ici{};
        ici.cbSize = sizeof(ici);
        ici.fMask = CMIC_MASK_UNICODE;
        ici.hwnd = container_;
        ici.lpVerb = CMDSTR_NEWFOLDERA;
        ici.lpVerbW = CMDSTR_NEWFOLDERW;
        ici.nShow = SW_SHOWNORMAL;
        hr = cm->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&ici));
    }
    IUnknown_SetSite(cm.get(), nullptr);
    DestroyMenu(menu);
    if (FAILED(hr)) LE_LOG_WARN(L"View", L"新しいフォルダを作れません (hr=0x%08lX)", static_cast<unsigned long>(hr));
    return SUCCEEDED(hr);
}

PidlPtr ShellViewHost::CurrentFolder() const {
    ComPtr<IFolderView> fv;
    if (!CurrentView(fv)) return PidlPtr();
    ComPtr<IPersistFolder2> pf;
    if (FAILED(fv->GetFolder(__uuidof(IPersistFolder2), pf.put_void()))) return PidlPtr();
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(pf->GetCurFolder(&pidl))) return PidlPtr();
    return PidlPtr(pidl);
}

int ShellViewHost::ItemCount() const {
    ComPtr<IFolderView> fv;
    if (!CurrentView(fv)) return -1;
    int n = -1;
    if (FAILED(fv->ItemCount(SVGIO_ALLVIEW, &n))) return -1;
    return n;
}

void ShellViewHost::UnhookViewEvents() {
    if (viewCP_) {
        if (viewCookie_) viewCP_->Unadvise(viewCookie_);
        viewCookie_ = 0;
        viewCP_.reset();
    }
}

// ---- IUnknown ----
STDMETHODIMP ShellViewHost::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == __uuidof(IExplorerBrowserEvents)) {
        *ppv = static_cast<IExplorerBrowserEvents*>(this);
    } else if (riid == __uuidof(IServiceProvider)) {
        *ppv = static_cast<IServiceProvider*>(this);
    } else if (riid == __uuidof(IExplorerPaneVisibility)) {
        *ppv = static_cast<IExplorerPaneVisibility*>(this);
    } else if (riid == IID_IDispatch || riid == kDIID_DShellFolderViewEvents) {
        *ppv = static_cast<IDispatch*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

STDMETHODIMP_(ULONG) ShellViewHost::AddRef() { return static_cast<ULONG>(InterlockedIncrement(&ref_)); }

STDMETHODIMP_(ULONG) ShellViewHost::Release() {
    LONG r = InterlockedDecrement(&ref_);
    if (r == 0) delete this;
    return static_cast<ULONG>(r);
}

// ---- IExplorerBrowserEvents ----
STDMETHODIMP ShellViewHost::OnNavigationPending(PCIDLIST_ABSOLUTE pidlFolder) {
    if (!events_) return S_OK;
    // 失敗を返すと移動が取り消される（ロック中のタブで使う）
    return events_->OnHostNavigationPending(this, pidlFolder, ourNavigation_) ? S_OK : E_FAIL;
}

STDMETHODIMP ShellViewHost::OnViewCreated(IShellView* psv) {
    stale_ = false;  // 新しい一覧は、今の設定で表示される
    UnhookViewEvents();
    if (!psv) return S_OK;
    ComPtr<IDispatch> disp;
    if (FAILED(psv->GetItemObject(SVGIO_BACKGROUND, IID_IDispatch, disp.put_void()))) return S_OK;
    ComPtr<IConnectionPointContainer> cpc;
    if (FAILED(disp.As(cpc))) return S_OK;
    if (SUCCEEDED(cpc->FindConnectionPoint(kDIID_DShellFolderViewEvents, viewCP_.put()))) {
        if (FAILED(viewCP_->Advise(static_cast<IDispatch*>(this), &viewCookie_))) viewCP_.reset();
    }
    return S_OK;
}

STDMETHODIMP ShellViewHost::OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder) {
    bool ours = ourNavigation_;
    ourNavigation_ = false;
    if (events_) events_->OnHostNavigationComplete(this, pidlFolder, ours);
    return S_OK;
}

STDMETHODIMP ShellViewHost::OnNavigationFailed(PCIDLIST_ABSOLUTE pidlFolder) {
    bool ours = ourNavigation_;
    ourNavigation_ = false;
    if (events_) events_->OnHostNavigationFailed(this, pidlFolder, ours);
    return S_OK;
}

// ---- IServiceProvider ----
STDMETHODIMP ShellViewHost::QueryService(REFGUID guidService, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (guidService == __uuidof(IExplorerPaneVisibility)) return QueryInterface(riid, ppv);
    return E_NOINTERFACE;
}

// ---- IExplorerPaneVisibility ----
STDMETHODIMP ShellViewHost::GetPaneState(REFEXPLORERPANE ep, EXPLORERPANESTATE* peps) {
    if (!peps) return E_POINTER;
    bool on = false;
    if (IsEqualGUID(ep, kEP_NavPane)) on = panes_.navPane;
    // プレビュー／詳細ウィンドウは任意機能（VIEW-02・03）。現時点ではオフ
    *peps = on ? static_cast<EXPLORERPANESTATE>(EPS_DEFAULT_ON)
               : static_cast<EXPLORERPANESTATE>(EPS_DEFAULT_OFF | EPS_FORCE);
    return S_OK;
}

// ---- IDispatch ----
STDMETHODIMP ShellViewHost::GetTypeInfoCount(UINT* pctinfo) {
    if (pctinfo) *pctinfo = 0;
    return S_OK;
}

STDMETHODIMP ShellViewHost::GetTypeInfo(UINT, LCID, ITypeInfo** ppTInfo) {
    if (ppTInfo) *ppTInfo = nullptr;
    return E_NOTIMPL;
}

STDMETHODIMP ShellViewHost::GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) { return E_NOTIMPL; }

STDMETHODIMP ShellViewHost::Invoke(DISPID dispIdMember, REFIID, LCID, WORD, DISPPARAMS*, VARIANT* pVarResult,
                                   EXCEPINFO*, UINT*) {
    if (pVarResult) VariantInit(pVarResult);
    if (dispIdMember == DISPID_FILELISTENUMDONE && events_) events_->OnHostEnumDone(this);
    return S_OK;
}
