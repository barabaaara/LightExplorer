// LightExplorer 試作: メインウィンドウ
#pragma once
#include "common.h"

class TabView;
class SidePanel;
class Bench;

struct Tab {
    std::wstring title;
    PIDLIST_ABSOLUTE pidl = nullptr;  // 現在のフォルダ（所有）
    TabView* view = nullptr;          // 表示部品（保持していなければ nullptr）
    unsigned long long lastUsed = 0;
    ~Tab() { if (pidl) ILFree(pidl); }
};

// 1 回の操作の計測結果
struct MeasureResult {
    bool ok = true;
    bool cached = false;      // タブ切り替えで、表示部品を保持していたか
    double navMs = -1;        // ナビゲーション完了通知まで
    double doneMs = -1;       // 表示完了（ファイル一覧の列挙完了）まで
    int items = -1;           // 表示した項目数
    bool enumEvent = false;   // 列挙完了の通知を受け取れたか（false のときは doneMs = navMs）
};

class MainWindow {
public:
    explicit MainWindow(const Config& cfg);
    ~MainWindow();

    bool Create(int nCmdShow);
    bool PreTranslate(MSG* msg);

    // TabView / SidePanel からの通知
    void OnNavComplete(TabView* v, PCIDLIST_ABSOLUTE pidl);
    void OnNavFailed(TabView* v, PCIDLIST_ABSOLUTE pidl);
    void OnEnumDone(TabView* v);
    void OnTreeSelect(IShellItem* item);

    // 自動計測（Bench）から使う操作
    int TabCount() const { return static_cast<int>(tabs_.size()); }
    std::wstring TabTitle(int i) const { return tabs_[i]->title; }
    void ActivateTab(int index);
    void NavigatePath(const std::wstring& path);
    void NavigateCommand(UINT sbspFlags);
    void SetBenchTimer(UINT ms);
    void Close();
    const std::vector<std::wstring>& SkippedTabs() const { return skipped_; }
    const std::wstring& TabSource() const { return tabSource_; }

private:
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT Handle(UINT msg, WPARAM wp, LPARAM lp);
    void OnCreate();
    void OnCommand(int id);
    void Layout();
    RECT ViewRect();
    int Scale(int px) const { return MulDiv(px, static_cast<int>(dpi_), 96); }
    void UpdateFont();
    void BuildMenu();
    void LoadTabs();
    Tab* ActiveTab() { return active_ >= 0 ? tabs_[active_].get() : nullptr; }
    void UpdateAddressAndTitle();
    void BeginMeasure(TabView* v, double t0, bool cached);
    void FinishMeasure(bool ok, bool enumEvent);
    void EvictViews();
    void NavigatePidl(PCIDLIST_ABSOLUTE pidl);
    void RecordMemory(const std::wstring& label);
    void Relaunch(const std::wstring& args);
    std::wstring ManualLog() const;

    Config cfg_;
    HWND hwnd_ = nullptr;
    HWND tabCtrl_ = nullptr;
    HWND btnBack_ = nullptr, btnFwd_ = nullptr, btnUp_ = nullptr;
    HWND address_ = nullptr;
    HFONT font_ = nullptr;
    UINT dpi_ = 96;
    int tabHeight_ = 0;
    SidePanel* side_ = nullptr;
    std::vector<std::unique_ptr<Tab>> tabs_;
    std::vector<std::wstring> skipped_;
    std::wstring tabSource_;
    int active_ = -1;
    unsigned long long useCounter_ = 0;
    bool closing_ = false;

    struct Pending {
        bool active = false;
        bool startup = false;
        bool cached = false;
        TabView* view = nullptr;
        double t0 = 0;
        double navMs = -1;
    } pending_;
    bool startupPending_ = false;
    bool startupDone_ = false;
    std::wstring lastOpText_;
    std::wstring opLabel_;

    std::unique_ptr<Bench> bench_;
};
