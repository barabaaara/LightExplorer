// LightExplorer: 表示部品（IExplorerBrowser 1 つ分：ファイル一覧＋ナビゲーション ウィンドウ）
#pragma once
#include "AppCommon.h"

class ShellViewHost;

// 表示部品からの通知を受ける側（TabController）
struct IHostEvents {
    // ours: 本アプリが要求した移動か。false を返すと移動を取り消す
    virtual bool OnHostNavigationPending(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) = 0;
    virtual void OnHostNavigationComplete(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) = 0;
    virtual void OnHostNavigationFailed(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) = 0;
    virtual void OnHostEnumDone(ShellViewHost* host) = 0;

protected:
    ~IHostEvents() = default;
};

struct PaneConfig {
    bool navPane = true;
    bool previewPane = false;
    bool detailsPane = false;
};

class ShellViewHost final : public IExplorerBrowserEvents,
                            public IServiceProvider,
                            public IExplorerPaneVisibility,
                            public IDispatch {
public:
    ShellViewHost(IHostEvents* events, const PaneConfig& panes);
    static void RegisterWindowClass();

    HRESULT Create(HWND parent, const RECT& rc);
    // 通知の登録・サイトを解除してから破棄する（相互参照を残さない）
    void Destroy();
    HRESULT Navigate(PCIDLIST_ABSOLUTE pidl);
    void Refresh();
    // Windows のエクスプローラーの設定が変わって、一覧の更新が必要か（LST-05。更新するか、別のフォルダへ移動すると false に戻る）
    void MarkStale() { stale_ = true; }
    bool Stale() const { return stale_; }
    void SetBounds(const RECT& rc);
    void SetVisible(bool visible);
    // SetVisible(true) の状態か（メイン ウィンドウが最小化されていても true）
    bool Shown() const;
    void BringToTop();
    void SendToBottom();
    bool TranslateAccel(MSG* msg);
    // 新しいフォルダを作り、名前の入力を始める（背景の右クリックメニューの「新規作成 > フォルダー」と同じ）
    bool NewFolder();
    bool FocusInView() const;
    void FocusView();
    PidlPtr CurrentFolder() const;
    int ItemCount() const;
    HWND Window() const { return container_; }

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
    STDMETHODIMP GetTypeInfo(UINT, LCID, ITypeInfo** ppTInfo) override;
    STDMETHODIMP GetIDsOfNames(REFIID, LPOLESTR*, UINT, LCID, DISPID*) override;
    STDMETHODIMP Invoke(DISPID dispIdMember, REFIID, LCID, WORD, DISPPARAMS*, VARIANT* pVarResult, EXCEPINFO*,
                        UINT*) override;

private:
    ~ShellViewHost() = default;
    void UnhookViewEvents();
    HWND ViewWindow() const;
    // 今のファイル一覧（IShellView、IFolderView など）を取得する。なければ false
    template <class T>
    bool CurrentView(ComPtr<T>& view) const {
        return browser_ && SUCCEEDED(browser_->GetCurrentView(__uuidof(T), view.put_void()));
    }
    static LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

    LONG ref_ = 1;
    IHostEvents* events_;
    PaneConfig panes_;
    HWND container_ = nullptr;
    ComPtr<IExplorerBrowser> browser_;
    DWORD browserCookie_ = 0;
    ComPtr<IConnectionPoint> viewCP_;
    DWORD viewCookie_ = 0;
    bool ourNavigation_ = false;
    bool stale_ = false;
};
