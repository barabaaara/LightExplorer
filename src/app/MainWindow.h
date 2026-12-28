// LightExplorer: メイン ウィンドウ（配置、操作バー、ショートカットキー、保存のタイミング）
#pragma once
#include "AddressBar.h"
#include "AppCommon.h"
#include "TabBar.h"
#include "TabController.h"
#include "TransferDialog.h"
#include "ViewArea.h"

class MainWindow final : public IControllerUi, public ITabBarEvents, public IAddressBarEvents {
public:
    struct StartupInfo {
        le::Settings settings;
        std::wstring settingsPath;
        le::SessionData session;
        std::wstring sessionPath;
        le::AddressHistory addressHistory;  // アドレスバーの履歴（NAV-09）
        std::wstring historyPath;
        std::wstring tabHistoryPath;  // タブの戻る/進む履歴（RST-07。履歴は session の各タブに読み込んである）
        std::wstring startupPath;
        std::wstring instanceKey;
        std::vector<std::wstring> startupMessages;
    };

    explicit MainWindow(StartupInfo info);
    ~MainWindow();
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create(int nCmdShow);
    HWND Hwnd() const { return hwnd_; }
    // メッセージ ループから呼ぶ（ショートカットキーなど）。処理したら true
    bool PreTranslate(MSG* msg);
    // インストールした exe を、終了後に起動する場合のパス
    const std::wstring& LaunchAfterExit() const { return launchAfterExit_; }
    // お知らせ欄の［再起動］で終了した（終了後に自分を起動し直す。設計書 4.15）
    bool RestartRequested() const { return restartRequested_; }

    // IControllerUi
    void OnTabsChanged() override;
    void OnActiveViewChanged() override;
    void OnSessionDirty() override;
    RECT ViewRect() override { return viewRect_; }
    void ShowNotice(const std::wstring& text, bool retry) override;
    void HideNotice() override;

    // ITabBarEvents
    void OnTabBarSelect(uint32_t id) override;
    void OnTabBarClose(uint32_t id) override;
    void OnTabBarMove(uint32_t id, size_t insertBefore) override;
    void OnTabBarNewTab() override;
    void OnTabBarCommand(uint32_t id, TabCommand command) override;
    bool OnTabBarCanReopen() override;

    // IAddressBarEvents
    void OnAddressCrumb(const le::Location& location) override;
    bool OnAddressSubmit(const std::wstring& text) override;
    void OnAddressEditEnd() override;
    void OnAddressHistory(const le::Location& location) override;

private:
    static LRESULT CALLBACK Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void OnCreate();
    void CreateFonts();
    void Layout();
    void UpdateTitle();
    void UpdateNav();
    void DrawButton(const DRAWITEMSTRUCT* di);
    void OnTimer(UINT_PTR id);
    bool HandleShortcut(const MSG& msg);
    void FocusActiveView();
    void FocusSearch();
    void ShowAppMenu();
    void OpenSettings();
    // タブバーの見た目（表示方法・閉じるボタン・鍵アイコンの色・線の色）を設定から反映する
    void ApplyTabBarStyle();
    // タブの右クリックメニューの「他のタブを閉じる」（確認してから閉じる。TAB-10）
    void CloseOtherTabs(uint32_t keepId);
    // タブ情報とアドレスバーの履歴の保存（RST-01・03、NAV-09。設計書 4.9・4.17）。wait：書き終わるまで待つ（終了時・シャットダウン時）
    void SaveSession(bool wait);
    void FlushSessionWriters();
    // 終了時・シャットダウン時：タブ情報と履歴をすべて保存し、書き終わるまで待つ
    void SaveAllAndWait();
    // ウィンドウの位置・大きさ（タブ情報の保存用）
    le::WindowRect PlacementRect() const;
    // 設定の移行（ETC-08。設計書 4.19）：今の状態（エクスポート・インポートの結果の元）と、インポートの結果を書いて起動し直す処理
    le::TransferData CurrentState() const;
    void ApplyImport(const ImportRequest& request);
    // 戻る/進む履歴の保存（RST-07。設計書 4.9）。wait：書き終わるまで待つ（終了時・シャットダウン時）
    void SaveTabHistory(bool wait);
    // Windows のエクスプローラーの設定（拡張子の表示など）の変更の反映（LST-05。設計書 4.22）
    void CheckExplorerSettings();
    // 資源の確認と再起動のおすすめ（REL-05。設計書 4.15）
    void CheckResources();
    void DismissRestartNotice();
    void RequestRestart();
    int S(int px) const { return ScaleBy(px, dpi_); }

    StartupInfo info_;
    le::Settings& settings_;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    FontPtr uiFont_;
    FontPtr glyphFont_;
    FontPtr smallGlyphFont_;
    FontPtr searchGlyphFont_;
    TabBar tabBar_;
    AddressBar address_;
    NoticePanel notice_;
    InfoBar infoBar_;
    le::RestartAdvisor restartAdvisor_;
    le::ExplorerSettingsWatcher explorerSettings_{le::ReadExplorerSetting};  // LST-05
    bool restartRequested_ = false;
    HWND btnBack_ = nullptr;
    HWND btnForward_ = nullptr;
    HWND btnUp_ = nullptr;
    HWND btnRefresh_ = nullptr;
    HWND btnMenu_ = nullptr;
    HWND search_ = nullptr;
    std::unique_ptr<TabController> controller_;
    RECT viewRect_{};
    int tabBarHeight_ = 0;
    int navBottom_ = 0;
    bool sizing_ = false;    // 枠をドラッグして、ウィンドウの大きさ・位置を変えている途中
    std::wstring title_;     // 設定してあるウィンドウのタイトル
    HWND lastFocus_ = nullptr;
    std::wstring launchAfterExit_;
    // 保存（ワーカースレッドで書く。設計書 2.4）
    std::unique_ptr<le::AsyncFileWriter> sessionWriter_;  // タブ情報
    std::unique_ptr<le::AsyncFileWriter> addressWriter_;  // アドレスバーの履歴（NAV-09）
    // 戻る/進む履歴の保存（RST-07）
    std::unique_ptr<le::AsyncFileWriter> historyWriter_;
    std::wstring historyHash_;        // 前回書いた内容のハッシュ値（同じなら書かない）
    bool historyTimerPending_ = false;
    DWORD historyErrorLogged_ = 0;    // 記録したエラー（同じエラーは続けて記録しない）
    // インポートの結果を書いた（終了するまで、タブ情報・履歴を保存しない。書いた内容を上書きしないため）
    bool importApplied_ = false;
};
