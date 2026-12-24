// LightExplorer 試作: 1 タブ分のファイル一覧（IExplorerBrowser を包むクラス）
#pragma once
#include "common.h"

class MainWindow;
struct Tab;

class TabView final : public IExplorerBrowserEvents,
                      public IServiceProvider,
                      public IExplorerPaneVisibility,
                      public IDispatch {
public:
    TabView(MainWindow* owner, Tab* tab, bool frames);

    static void RegisterHostClass();

    HRESULT Create(HWND parent, const RECT& rc);
    void Destroy();
    HRESULT BrowseTo(PCIDLIST_ABSOLUTE pidl);
    HRESULT BrowseCommand(UINT sbspFlags);  // SBSP_NAVIGATEBACK / SBSP_NAVIGATEFORWARD / SBSP_PARENT
    void Show(bool show);
    void SetRect(const RECT& rc);
    void Refresh();
    bool TranslateAccel(MSG* msg);
    int ItemCount();
    HWND Container() const { return container_; }
    Tab* GetTab() const { return tab_; }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;

    // IExplorerBrowserEvents
    STDMETHODIMP OnNavigationPending(PCIDLIST_ABSOLUTE pidlFolder) override;
    STDMETHODIMP OnViewCreated(IShellView* psv) override;
    STDMETHODIMP OnNavigationComplete(PCIDLIST_ABSOLUTE pidlFolder) override;
    STDMETHODIMP OnNavigationFailed(PCIDLIST_ABSOLUTE pidlFolder) override;

    // IServiceProvider
    STDMETHODIMP QueryService(REFGUID guidService, REFIID riid, void** ppv) override;

    // IExplorerPaneVisibility
    STDMETHODIMP GetPaneState(REFEXPLORERPANE ep, EXPLORERPANESTATE* peps) override;

    // IDispatch（DShellFolderViewEvents の受信用）
    STDMETHODIMP GetTypeInfoCount(UINT* pctinfo) override;
    STDMETHODIMP GetTypeInfo(UINT iTInfo, LCID lcid, ITypeInfo** ppTInfo) override;
    STDMETHODIMP GetIDsOfNames(REFIID riid, LPOLESTR* rgszNames, UINT cNames, LCID lcid, DISPID* rgDispId) override;
    STDMETHODIMP Invoke(DISPID dispIdMember, REFIID riid, LCID lcid, WORD wFlags, DISPPARAMS* pDispParams,
                        VARIANT* pVarResult, EXCEPINFO* pExcepInfo, UINT* puArgErr) override;

private:
    ~TabView();
    void UnhookViewEvents();
    static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    LONG ref_ = 1;
    MainWindow* owner_;
    Tab* tab_;
    bool frames_;
    HWND container_ = nullptr;
    ComPtr<IExplorerBrowser> browser_;
    DWORD browserCookie_ = 0;
    ComPtr<IConnectionPoint> viewCP_;
    DWORD viewCookie_ = 0;
};
