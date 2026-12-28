// LightExplorer: タブ操作・移動・ロック・履歴の調停（TabModel と表示部品をつなぐ）
#pragma once
#include "AppCommon.h"
#include "LocationResolver.h"
#include "ShellViewHost.h"
#include "ViewPool.h"

#include <set>

// 画面側（MainWindow）が実装する
struct IControllerUi {
    virtual void OnTabsChanged() = 0;        // タブの一覧・名前・ロック・選択が変わった
    virtual void OnActiveViewChanged() = 0;  // 選択中のタブの場所が変わった（アドレスバー、ボタンなど）
    virtual void OnSessionDirty() = 0;       // タブ情報の保存が必要
    virtual RECT ViewRect() = 0;
    virtual void ShowNotice(const std::wstring& text, bool retry) = 0;
    virtual void HideNotice() = 0;

protected:
    ~IControllerUi() = default;
};

class TabController final : public IHostEvents {
public:
    TabController(HWND owner, IControllerUi* ui, const le::Settings* settings);
    TabController(const TabController&) = delete;
    TabController& operator=(const TabController&) = delete;

    // 起動時：保存しておいたタブを並べる（startupPath があれば新しいタブで開いて選択する）
    void LoadSession(const le::SessionData& session, const std::wstring& startupPath);
    // withHistory：各タブの戻る/進む履歴も入れる（tabhistory.ini 用。RST-07）
    le::SessionData Snapshot(bool withHistory = false) const;
    const le::TabModel& Model() const { return model_; }
    size_t ViewCount() const { return pool_.Count(); }

    bool CanBack() const;
    bool CanForward() const;
    bool CanUp() const;
    // 表示中で読み込み済みの表示部品（なければ nullptr）
    ShellViewHost* ActiveHost();
    PidlPtr ActiveFolderPidl();

    // タブの操作
    void ShowActive();
    void Activate(uint32_t id);
    void ActivateIndex(int index);
    void ActivateRelative(int delta);
    void NewTab();
    void OpenInNewTab(const std::wstring& path);
    void CloseTab(uint32_t id);
    // keepId 以外で、ロック中でないタブを閉じる（keepId を選択してから閉じる。TAB-10。確認は呼び出し元が行う）
    void CloseOthers(uint32_t keepId);
    void CloseActive();
    void ReopenClosed();
    void Duplicate(uint32_t id);
    void ToggleLock(uint32_t id);
    void MoveTab(uint32_t id, size_t insertBefore);

    // 移動
    void NavigateTo(const le::Location& target);
    bool SubmitAddress(const std::wstring& text);  // false: 入力を解析できない（編集モードのまま）
    void Back();
    void Forward();
    void Up();
    void Refresh();
    void Search(const std::wstring& keyword);
    void Retry();

    void ApplySettings();
    // 移動した場所を記録するアドレスバーの履歴（NAV-09。持ち主は呼び出し元）
    void SetAddressHistory(le::AddressHistory* history) { history_ = history; }
    // Windows のエクスプローラーの設定（拡張子の表示など）が変わった：表示中の一覧をすぐに更新し、ほかのタブは次に選んだ
    // ときに更新する（LST-05。設計書 4.22）
    void OnExplorerSettingsChanged();
    // 表示部品をすべて作り直す（ペインの表示設定を変えたとき）
    void RecreateViews();
    // 表示エリアの大きさが変わった。visibleOnly：見えている表示部品だけを合わせる（枠のドラッグ中。隠れている分は
    // ドラッグが終わったときか、表示するときに合わせる）
    void OnResize(bool visibleOnly);
    void OnResolved(std::unique_ptr<ResolveResult> result);
    // 接続できないタブの表示（TAB-12。設計書 4.16）
    void CheckConnections();  // ネットワーク上のフォルダのタブが接続できるかを、ワーカースレッドで確かめる
    void OnConnectionResult(std::unique_ptr<ConnectionCheckResult> result);
    bool IsOffline(uint32_t id) const;  // ×印を表示するか
    void OnLockedNavigation(uint32_t tabId, PidlPtr pidl);
    void OnLoadingTimer();
    void Shutdown();

    // IHostEvents
    bool OnHostNavigationPending(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) override;
    void OnHostNavigationComplete(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) override;
    void OnHostNavigationFailed(ShellViewHost* host, PCIDLIST_ABSOLUTE pidl, bool ours) override;
    void OnHostEnumDone(ShellViewHost* host) override;

private:
    struct Pending {
        bool active = false;
        le::Location target;
        le::NavKind kind = le::NavKind::Load;
        bool fromAddress = false;
        uint64_t resolveId = 0;
        ShellViewHost* host = nullptr;
        double startMs = 0;
        uint64_t serial = 0;           // 移動ごとの番号（資格情報の入力の間に、別の移動が始まったかを見分ける）
        bool noPrompt = false;         // 資格情報の入力画面を出さない（接続が戻ったときの自動の読み込み直し）
        bool credentialTried = false;  // この移動で、資格情報の入力画面を出した（1 回の移動につき 1 回だけ）
    };
    struct Runtime {
        Pending pending;
        bool loaded = false;      // 表示部品がこのタブの場所を表示している
        std::wstring notice;      // 表示できなかったときのお知らせ
        double lastStartMs = 0;   // 性能計測用
        bool redirectPosted = false;  // ロック中のタブでの移動を、複製したタブへ回す要求を出した
        double viewNavStartMs = 0;  // ファイル一覧の中での移動（ダブルクリックなど）の開始時刻（性能計測用）
        le::ConnectionState conn;   // 接続の状態（×印。TAB-12）
    };

    Runtime& Rt(uint32_t id) { return runtime_[id]; }
    void Navigate(const le::Location& target, le::NavKind kind, PidlPtr preParsed = PidlPtr(), bool fromAddress = false);
    // autoRetry：接続が戻ったときの自動の読み込み直し（資格情報の入力画面は出さない）
    void BeginNav(uint32_t tabId, const le::Location& target, le::NavKind kind, PidlPtr preParsed = PidlPtr(),
                  bool fromAddress = false, bool autoRetry = false);
    void ContinueNav(uint32_t tabId, PidlPtr pidl, HRESULT hr);
    void FailNav(uint32_t tabId, HRESULT hr);
    // ネットワークの資格情報の入力（NAV-11。設計書 4.18）。入力画面を出したら true（その後の移動の続き・失敗の表示もここで行う）
    bool PromptCredentials(uint32_t tabId, HRESULT hr);
    // 移動の完了を反映し、移動先をアドレスバーの履歴に記録する（NAV-09）
    void CommitNav(uint32_t tabId, le::NavKind kind, const le::Location& loc);
    void DisplayHost(ShellViewHost* host);
    void DisplayNone();
    // 表示中の一覧に更新が必要な印があれば、更新する（LST-05）
    void RefreshIfStale();
    void ShowConnecting(const std::wstring& parsingName);  // 「接続しています…」
    void Warn(const std::wstring& text) const;             // 警告のメッセージ ボックス
    // 設定（すぐ切り替えられるタブの数、サイドパネル）を表示部品の置き場に反映する
    void ConfigurePool();
    // 閉じたタブの表示部品を空きにし、タブごとの状態を捨てる
    void ReleaseClosedTab(uint32_t id);
    // 末尾に新しいタブを開いて選択する
    void AddAndSelect(const le::Location& loc);
    // ロック中のタブでの移動を、複製したタブで行うように頼む（メッセージ ループに戻してから OnLockedNavigation で行う）
    bool PostLockedNavigation(uint32_t tabId, PCIDLIST_ABSOLUTE pidl) const;
    uint32_t DisplayedTabId() const;
    le::Location NewTabLocation() const;
    void AfterSelectionChanged();

    HWND owner_;
    IControllerUi* ui_;
    const le::Settings* settings_;
    le::TabModel model_;
    ViewPool pool_;
    LocationResolver resolver_;
    ConnectionChecker checker_;
    std::set<std::wstring> checking_;  // 確認中のサーバー（前回の確認が終わるまで、次の確認をしない）
    std::map<uint32_t, Runtime> runtime_;
    le::AddressHistory* history_ = nullptr;
    uint64_t nextNavSerial_ = 1;
    ShellViewHost* displayed_ = nullptr;
    bool startupMeasured_ = false;
    bool shuttingDown_ = false;
    double switchStart_ = 0;
    uint32_t switchTab_ = 0;
};
