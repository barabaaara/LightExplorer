// LightExplorer 試作: 1 タブ分のファイル一覧（IExplorerBrowser を包むクラス）
#include "tabview.h"
#include "mainwindow.h"

static const wchar_t kHostClass[] = L"LightExplorerPoC.ViewHost";

TabView::TabView(MainWindow* owner, Tab* tab, bool frames) : owner_(owner), tab_(tab), frames_(frames) {}

TabView::~TabView() = default;

void TabView::RegisterHostClass() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = HostProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
}

LRESULT CALLBACK TabView::HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_SIZE) {
        auto* self = reinterpret_cast<TabView*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self && self->browser_) {
            RECT rc = {0, 0, LOWORD(lp), HIWORD(lp)};
            self->browser_->SetRect(nullptr, rc);
        }
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HRESULT TabView::Create(HWND parent, const RECT& rc) {
    container_ = CreateWindowExW(0, kHostClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, rc.left, rc.top,
                                 rc.right - rc.left, rc.bottom - rc.top, parent, nullptr, g_hInst, nullptr);
    if (!container_) return HRESULT_FROM_WIN32(GetLastError());
    SetWindowLongPtrW(container_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));

    HRESULT hr = CoCreateInstance(CLSID_ExplorerBrowser, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IExplorerBrowser), browser_.put_void());
    if (FAILED(hr)) return hr;

    // サイト（IServiceProvider）を渡しておくと、内蔵ペインの表示可否を問い合わせてくる
    ComPtr<IObjectWithSite> site;
    if (SUCCEEDED(browser_.As(site))) site->SetSite(static_cast<IServiceProvider*>(this));

    EXPLORER_BROWSER_OPTIONS opts = EBO_NOBORDER;
    if (frames_) opts = static_cast<EXPLORER_BROWSER_OPTIONS>(opts | EBO_SHOWFRAMES);
    browser_->SetOptions(opts);  // 初期化前に指定（環境によっては初期化後でないと効かないため、後でも再指定する）

    FOLDERSETTINGS fs{};
    fs.ViewMode = FVM_DETAILS;
    fs.fFlags = 0;
    RECT rcClient = {0, 0, rc.right - rc.left, rc.bottom - rc.top};
    hr = browser_->Initialize(container_, &rcClient, &fs);
    if (FAILED(hr)) return hr;

    browser_->SetOptions(opts);
    browser_->SetPropertyBag(L"LightExplorerPoC");
    browser_->Advise(static_cast<IExplorerBrowserEvents*>(this), &browserCookie_);
    return S_OK;
}

void TabView::Destroy() {
    owner_ = nullptr;  // 破棄中に届く通知は無視する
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

HRESULT TabView::BrowseTo(PCIDLIST_ABSOLUTE pidl) {
    if (!browser_) return E_UNEXPECTED;
    return browser_->BrowseToIDList(pidl, SBSP_ABSOLUTE);
}

HRESULT TabView::BrowseCommand(UINT sbspFlags) {
    if (!browser_) return E_UNEXPECTED;
    return browser_->BrowseToIDList(nullptr, sbspFlags);
}

void TabView::Show(bool show) {
    if (container_) ShowWindow(container_, show ? SW_SHOW : SW_HIDE);
}

void TabView::SetRect(const RECT& rc) {
    if (container_) {
        SetWindowPos(container_, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

void TabView::Refresh() {
    if (!browser_) return;
    ComPtr<IShellView> sv;
    if (SUCCEEDED(browser_->GetCurrentView(__uuidof(IShellView), sv.put_void()))) sv->Refresh();
}

bool TabView::TranslateAccel(MSG* msg) {
    if (!browser_ || !container_) return false;
    if (msg->message < WM_KEYFIRST || msg->message > WM_KEYLAST) return false;
    HWND focus = GetFocus();
    if (!focus || !IsChild(container_, focus)) return false;
    ComPtr<IShellView> sv;
    if (FAILED(browser_->GetCurrentView(__uuidof(IShellView), sv.put_void()))) return false;
    return sv->TranslateAccelerator(msg) == S_OK;
}

int TabView::ItemCount() {
    if (!browser_) return -1;
    ComPtr<IFolderView> fv;
    if (FAILED(browser_->GetCurrentView(__uuidof(IFolderView), fv.put_void()))) return -1;
    int n = -1;
    if (FAILED(fv->ItemCount(SVGIO_ALLVIEW, &n))) return -1;
    return n;
}

void TabView::UnhookViewEvents() {
    if (viewCP_) {
        if (viewCookie_) viewCP_->Unadvise(viewCookie_);
        viewCookie_ = 0;
        viewCP_.reset();
    }
}

// ---- IUnknown ----
STDMETHODIMP TabView::QueryInterface(REFIID riid, void** ppv) {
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

STDMETHODIMP_(ULONG) TabView::AddRef() { return InterlockedIncrement(&ref_); }

STDMETHODIMP_(ULONG) TabView::Release() {
    LONG r = InterlockedDecrement(&ref_);
    if (r == 0) delete this;
    return r;
}

// ---- IExplorerBrowserEvents ----
STDMETHODIMP TabView::OnNavigationPending(PCIDLIST_ABSOLUTE) { return S_OK; }

STDMETHODIMP TabView::OnViewCreated(IShellView* psv) {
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

STDMETHODIMP TabView::OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder) {
    if (owner_) owner_->OnNavComplete(this, pidlFolder);
    return S_OK;
}

STDMETHODIMP TabView::OnNavigationFailed(PCIDLIST_ABSOLUTE pidlFolder) {
    if (owner_) owner_->OnNavFailed(this, pidlFolder);
    return S_OK;
}

// ---- IServiceProvider ----
STDMETHODIMP TabView::QueryService(REFGUID guidService, REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (frames_ && guidService == __uuidof(IExplorerPaneVisibility)) return QueryInterface(riid, ppv);
    return E_NOINTERFACE;
}

// ---- IExplorerPaneVisibility ----
STDMETHODIMP TabView::GetPaneState(REFEXPLORERPANE ep, EXPLORERPANESTATE* peps) {
    if (!peps) return E_POINTER;
    if (IsEqualGUID(ep, kEP_NavPane)) {
        *peps = EPS_DEFAULT_ON;
    } else {
        *peps = static_cast<EXPLORERPANESTATE>(EPS_DEFAULT_OFF | EPS_FORCE);
    }
    return S_OK;
}

// ---- IDispatch ----
STDMETHODIMP TabView::GetTypeInfoCount(UINT* pctinfo) {
    if (pctinfo) *pctinfo = 0;
    return S_OK;
}

STDMETHODIMP TabView::GetTypeInfo(UINT, LCID, ITypeInfo** ppTInfo) {
    if (ppTInfo) *ppTInfo = nullptr;
    return E_NOTIMPL;
}

STDMETHODIMP TabView::GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) { return E_NOTIMPL; }

STDMETHODIMP TabView::Invoke(DISPID dispIdMember, REFIID, LCID, WORD, DISPPARAMS*, VARIANT* pVarResult, EXCEPINFO*,
                             UINT*) {
    if (pVarResult) VariantInit(pVarResult);
    if (dispIdMember == DISPID_FILELISTENUMDONE && owner_) owner_->OnEnumDone(this);
    return S_OK;
}
