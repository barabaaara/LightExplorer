// LightExplorer 試作: サイドパネル（INameSpaceTreeControl を全タブで 1 つ共有する方式）
#include "sidepanel.h"
#include "mainwindow.h"

SidePanel::SidePanel(MainWindow* owner) : owner_(owner) {}

HRESULT SidePanel::Create(HWND parent, const RECT& rc) {
    HRESULT hr = CoCreateInstance(CLSID_NamespaceTreeControl, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(INameSpaceTreeControl), tree_.put_void());
    if (FAILED(hr)) return hr;
    RECT r = rc;
    NSTCSTYLE style = NSTCS_HASEXPANDOS | NSTCS_ROOTHASEXPANDO | NSTCS_FADEINOUTEXPANDOS | NSTCS_NOINFOTIP |
                      NSTCS_ALLOWJUNCTIONS | NSTCS_SHOWSELECTIONALWAYS | NSTCS_FULLROWSELECT | NSTCS_TABSTOP;
    hr = tree_->Initialize(parent, &r, style);
    if (FAILED(hr)) return hr;
    tree_->TreeAdvise(static_cast<INameSpaceTreeControlEvents*>(this), &cookie_);

    initializing_ = true;
    // Windows 11 の「ホーム」。使えない環境では「クイック アクセス」
    ComPtr<IShellItem> home;
    if (SUCCEEDED(SHCreateItemFromParsingName(L"::{f874310e-b6b7-47dc-bc84-b9e6b38f5903}", nullptr,
                                              __uuidof(IShellItem), home.put_void()))) {
        tree_->AppendRoot(home.get(), SHCONTF_FOLDERS, NSTCRS_VISIBLE, nullptr);
    } else {
        AddRoot(L"::{679f85cb-0220-4080-b29b-5540cc05aab6}", NSTCRS_VISIBLE);
    }
    AddRoot(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", NSTCRS_EXPANDED);  // PC
    AddRoot(L"::{F02C1A0D-BE21-4350-88B0-7367FC96EF3C}", NSTCRS_VISIBLE);   // ネットワーク
    initializing_ = false;

    ComPtr<IOleWindow> ow;
    if (SUCCEEDED(tree_.As(ow))) ow->GetWindow(&hwnd_);
    return S_OK;
}

void SidePanel::AddRoot(const wchar_t* parsingName, NSTCROOTSTYLE style) {
    ComPtr<IShellItem> item;
    if (SUCCEEDED(SHCreateItemFromParsingName(parsingName, nullptr, __uuidof(IShellItem), item.put_void()))) {
        tree_->AppendRoot(item.get(), SHCONTF_FOLDERS, style, nullptr);
    }
}

void SidePanel::Destroy() {
    owner_ = nullptr;
    if (tree_) {
        if (cookie_) tree_->TreeUnadvise(cookie_);
        cookie_ = 0;
        tree_->RemoveAllRoots();
        tree_.reset();
    }
    if (hwnd_ && IsWindow(hwnd_)) DestroyWindow(hwnd_);
    hwnd_ = nullptr;
}

void SidePanel::SetRect(const RECT& rc) {
    if (hwnd_) {
        SetWindowPos(hwnd_, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
}

// ---- IUnknown ----
STDMETHODIMP SidePanel::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    *ppv = nullptr;
    if (riid == IID_IUnknown || riid == __uuidof(INameSpaceTreeControlEvents)) {
        *ppv = static_cast<INameSpaceTreeControlEvents*>(this);
        AddRef();
        return S_OK;
    }
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) SidePanel::AddRef() { return InterlockedIncrement(&ref_); }

STDMETHODIMP_(ULONG) SidePanel::Release() {
    LONG r = InterlockedDecrement(&ref_);
    if (r == 0) delete this;
    return r;
}

// ---- INameSpaceTreeControlEvents ----
// 利用者が項目を左クリックしたときだけ移動する（自動で選択が変わったときに移動しないように）
STDMETHODIMP SidePanel::OnItemClick(IShellItem* psi, NSTCEHITTEST nstceHitTest, NSTCECLICKTYPE nstceClickType) {
    if (initializing_ || !owner_ || !psi) return S_FALSE;
    bool left = (nstceClickType & NSTCECT_BUTTON) == NSTCECT_LBUTTON;
    bool onItem = (nstceHitTest & NSTCEHT_ONITEM) != 0 && (nstceHitTest & NSTCEHT_ONITEMBUTTON) == 0;
    if (left && onItem) owner_->OnTreeSelect(psi);
    return S_FALSE;  // 既定の処理（選択表示など）はそのまま行わせる
}

STDMETHODIMP SidePanel::OnSelectionChanged(IShellItemArray*) { return S_OK; }
STDMETHODIMP SidePanel::OnPropertyItemCommit(IShellItem*) { return S_FALSE; }
STDMETHODIMP SidePanel::OnItemStateChanging(IShellItem*, NSTCITEMSTATE, NSTCITEMSTATE) { return S_OK; }
STDMETHODIMP SidePanel::OnItemStateChanged(IShellItem*, NSTCITEMSTATE, NSTCITEMSTATE) { return S_OK; }
STDMETHODIMP SidePanel::OnKeyboardInput(UINT, WPARAM, LPARAM) { return S_FALSE; }
STDMETHODIMP SidePanel::OnBeforeExpand(IShellItem*) { return S_OK; }
STDMETHODIMP SidePanel::OnAfterExpand(IShellItem*) { return S_OK; }
STDMETHODIMP SidePanel::OnBeginLabelEdit(IShellItem*) { return S_OK; }
STDMETHODIMP SidePanel::OnEndLabelEdit(IShellItem*) { return S_OK; }
STDMETHODIMP SidePanel::OnGetToolTip(IShellItem*, LPWSTR, int) { return E_NOTIMPL; }
STDMETHODIMP SidePanel::OnBeforeItemDelete(IShellItem*) { return E_NOTIMPL; }
STDMETHODIMP SidePanel::OnItemAdded(IShellItem*, BOOL) { return E_NOTIMPL; }
STDMETHODIMP SidePanel::OnItemDeleted(IShellItem*, BOOL) { return E_NOTIMPL; }
STDMETHODIMP SidePanel::OnBeforeContextMenu(IShellItem*, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return E_NOTIMPL;
}
STDMETHODIMP SidePanel::OnAfterContextMenu(IShellItem*, IContextMenu*, REFIID, void** ppv) {
    if (ppv) *ppv = nullptr;
    return E_NOTIMPL;
}
STDMETHODIMP SidePanel::OnBeforeStateImageChange(IShellItem*) { return S_OK; }
STDMETHODIMP SidePanel::OnGetDefaultIconIndex(IShellItem*, int*, int*) { return E_NOTIMPL; }
