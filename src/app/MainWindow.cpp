// LightExplorer: メイン ウィンドウ（配置、操作バー、ショートカットキー、保存のタイミング）
#include "MainWindow.h"
#include "Diagnostics.h"
#include "Installer.h"
#include "ProgressDialogFront.h"
#include "SearchBox.h"
#include "SettingsDialog.h"
#include "ShellLocation.h"
#include "SingleInstance.h"

namespace {
const wchar_t kMainClass[] = L"LightExplorer.Main";
const wchar_t kAppTitle[] = L"LightExplorer";

// コントロール ID（UI Automation の識別名にもなる）
enum : int {
    IDC_TABBAR = 100,
    IDC_BACK = 101,
    IDC_FORWARD = 102,
    IDC_UP = 103,
    IDC_REFRESH = 104,
    IDC_ADDRESS = 105,
    IDC_ADDRESS_EDIT = 106,
    IDC_SEARCH = 107,
    IDC_MENU = 108,
    IDC_NOTICE = 109,
    IDC_NOTICE_RETRY = 110,
    IDC_INFOBAR = 111,
    IDC_INFOBAR_RESTART = 112,
    IDC_INFOBAR_CLOSE = 113,
    IDC_ADDRESS_HISTORY = 114,  // アドレスバーの履歴の一覧（リスト ボックス）
};

enum : int { ID_MENU_SETTINGS = 200, ID_MENU_INSTALL = 201, ID_MENU_ABOUT = 202 };

const UINT kResourceLogIntervalMs = 60 * 60 * 1000;  // 1 時間
const UINT kFirstConnectionCheckMs = 3000;  // 起動から最初の接続の確認まで（起動の処理と重ならないように少し待つ）
const UINT kSessionSaveDelayMs = 1000;      // タブ情報の保存：最後の変化の 1 秒後（RST-01。設計書 4.9）
const UINT kHistorySaveDelayMs = 3000;      // 戻る/進む履歴の保存：変化の 3 秒後にまとめて書く（RST-07。設計書 4.9）
const UINT kExplorerSettingsDelayMs = 200;  // Windows のエクスプローラーの設定の確認：通知が続けて届くため、まとめて 1 回だけ行う（LST-05）
const DWORD kHistoryFlushMs = 5000;         // 終了時に、戻る/進む履歴を書き終わるまで待つ時間の上限

// 3 桁ごとに区切った数（お知らせの文言用）
std::wstring Grouped(unsigned long long n) {
    std::wstring s = std::to_wstring(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<size_t>(i), L",");
    return s;
}

// 操作バーのボタン（戻る・進む・上へ・更新・メニュー）：自前で描くボタンには「マウスが乗っている」状態の通知がないため、
// マウスの出入りを見て覚え、描き直す（設計書 3.4）
const UINT_PTR kToolButtonSubclass = 2;
const wchar_t kHotProp[] = L"LightExplorer.Hot";

bool IsHot(HWND button) { return GetPropW(button, kHotProp) != nullptr; }

void ClearHot(HWND button) {
    if (RemovePropW(button, kHotProp)) InvalidateRect(button, nullptr, FALSE);
}

LRESULT CALLBACK ToolButtonProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    switch (msg) {
    case WM_MOUSEMOVE:
        if (!IsHot(hwnd)) {
            SetPropW(hwnd, kHotProp, reinterpret_cast<HANDLE>(static_cast<INT_PTR>(1)));
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        break;
    case WM_MOUSELEAVE:
        ClearHot(hwnd);
        break;
    case WM_ENABLE:
        if (!wp) ClearHot(hwnd);  // 淡色になったら、マウスが乗った状態を解く（離れたことの通知が来ないことがあるため）
        break;
    case WM_NCDESTROY:
        RemovePropW(hwnd, kHotProp);
        RemoveWindowSubclass(hwnd, ToolButtonProc, id);
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}

// 操作バーのボタンの記号
wchar_t ButtonGlyph(UINT controlId) {
    switch (controlId) {
    case IDC_BACK: return Glyph::Back;
    case IDC_FORWARD: return Glyph::Forward;
    case IDC_UP: return Glyph::Up;
    case IDC_REFRESH: return Glyph::Refresh;
    case IDC_MENU: return Glyph::More;
    default: return 0;
    }
}

// ワーカースレッドでの書き込みに失敗したときの記録
le::AsyncFileWriter::ErrorHandler LogWriteError(const wchar_t* what) {
    return [what](const std::wstring& path, DWORD error) {
        LE_LOG_ERROR(L"Session", L"%lsを保存できません: %ls (エラー %lu)", what, path.c_str(), error);
    };
}
}  // namespace

MainWindow::MainWindow(StartupInfo info) : info_(std::move(info)), settings_(info_.settings) {}

MainWindow::~MainWindow() = default;

bool MainWindow::Create(int nCmdShow) {
    ShellViewHost::RegisterWindowClass();
    TabBar::RegisterWindowClass();
    AddressBar::RegisterWindowClass();
    NoticePanel::RegisterWindowClass();
    InfoBar::RegisterWindowClass();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = Proc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = kMainClass;
    wc.hIcon = LoadIconW(g_hInst, MAKEINTRESOURCEW(1));
    wc.hIconSm = static_cast<HICON>(LoadImageW(g_hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON), 0));
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kMainClass, kAppTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                            CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, g_hInst, this);
    if (!hwnd_) {
        LE_LOG_ERROR(L"App", L"ウィンドウを作成できません (エラー %lu)", GetLastError());
        return false;
    }
    SingleInstance::MarkWindow(hwnd_, info_.instanceKey);

    // ウィンドウの位置・サイズの復元（RST-06）。画面外になる場合は既定の位置にする
    const le::WindowRect& w = info_.session.window;
    RECT saved{w.left, w.top, w.right, w.bottom};
    if (w.valid && MonitorFromRect(&saved, MONITOR_DEFAULTTONULL)) {
        WINDOWPLACEMENT wp{};
        wp.length = sizeof(wp);
        GetWindowPlacement(hwnd_, &wp);
        wp.rcNormalPosition = saved;
        wp.showCmd = w.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        SetWindowPlacement(hwnd_, &wp);
    } else {
        RECT wr;
        GetWindowRect(hwnd_, &wr);
        SetWindowPos(hwnd_, nullptr, wr.left, wr.top, S(1200), S(800), SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(hwnd_, nCmdShow == SW_SHOWMAXIMIZED ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL);
    }
    UpdateWindow(hwnd_);
    controller_->ShowActive();
    SetTimer(hwnd_, kTimerResource, kResourceLogIntervalMs, nullptr);
    restartAdvisor_.Configure(static_cast<uint32_t>(settings_.restartNoticeGdi), static_cast<uint32_t>(settings_.restartNoticeMemoryMB));
    SetTimer(hwnd_, kTimerResourceCheck, static_cast<UINT>(settings_.resourceCheckSeconds) * 1000u, nullptr);
    if (settings_.connectionCheckSeconds > 0) SetTimer(hwnd_, kTimerConnection, kFirstConnectionCheckMs, nullptr);
    LogResourceUsage(controller_->Model().Count(), controller_->ViewCount());
    if (!info_.startupMessages.empty()) PostMessageW(hwnd_, WM_APP_STARTUP_NOTICE, 0, 0);
    return true;
}

LRESULT CALLBACK MainWindow::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<MainWindow>(hwnd, msg, lp);
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->Handle(msg, wp, lp);
}

void MainWindow::OnCreate() {
    dpi_ = GetDpiForWindow(hwnd_);
    tabBar_.Create(hwnd_, IDC_TABBAR, this);
    ApplyTabBarStyle();
    auto button = [&](int id, const wchar_t* name) {
        HWND b = CreateWindowExW(0, L"BUTTON", name, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, hwnd_, ControlId(id),
                                 g_hInst, nullptr);
        if (b) SetWindowSubclass(b, ToolButtonProc, kToolButtonSubclass, 0);
        return b;
    };
    btnBack_ = button(IDC_BACK, L"戻る");
    btnForward_ = button(IDC_FORWARD, L"進む");
    btnUp_ = button(IDC_UP, L"上へ");
    btnRefresh_ = button(IDC_REFRESH, L"更新");
    btnMenu_ = button(IDC_MENU, L"メニュー");
    address_.Create(hwnd_, IDC_ADDRESS, IDC_ADDRESS_EDIT, IDC_ADDRESS_HISTORY, this);
    address_.SetHistory(&info_.addressHistory);  // NAV-09
    address_.SetHistoryEnabled(settings_.addressHistoryDropdown);
    search_ = SearchBox::Create(hwnd_, IDC_SEARCH);
    notice_.Create(hwnd_, IDC_NOTICE, IDC_NOTICE_RETRY);
    infoBar_.Create(hwnd_, IDC_INFOBAR, IDC_INFOBAR_RESTART, IDC_INFOBAR_CLOSE);
    CreateFonts();

    controller_ = std::make_unique<TabController>(hwnd_, this, &settings_);
    controller_->SetAddressHistory(&info_.addressHistory);  // 移動した場所を記録する（NAV-09）
    controller_->LoadSession(info_.session, info_.startupPath);
    // 保存はワーカースレッドで書く（ディスクやウイルス対策ソフトが遅いときも、操作が止まらないように。設計書 2.4）
    sessionWriter_ = std::make_unique<le::AsyncFileWriter>(info_.sessionPath, le::SessionBackupPath(info_.sessionPath),
                                                           LogWriteError(L"タブ情報"));
    addressWriter_ = std::make_unique<le::AsyncFileWriter>(info_.historyPath, std::wstring(), LogWriteError(L"アドレスバーの履歴"));
    // 戻る/進む履歴の書き込み（RST-07）：読み込んだ内容と同じなら、変化があるまで書かない
    historyWriter_ = std::make_unique<le::AsyncFileWriter>(info_.tabHistoryPath);
    historyHash_ = le::HashHex(le::SerializeTabHistory(controller_->Snapshot(true)));
    for (auto& t : info_.session.tabs) {
        // 読み込んだ履歴はタブに移したため、起動時の情報からは消す（メモリを空ける）
        std::vector<le::Location>().swap(t.back);
        std::vector<le::Location>().swap(t.forward);
    }
    OnTabsChanged();
    Layout();
}

void MainWindow::CreateFonts() {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi_);
    FontPtr ui(CreateFontIndirectW(&ncm.lfMessageFont));
    LOGFONTW lf{};
    lf.lfHeight = -S(16);
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = CLEARTYPE_QUALITY;
    wcscpy(lf.lfFaceName, L"Segoe MDL2 Assets");
    FontPtr glyph(CreateFontIndirectW(&lf));
    lf.lfHeight = -S(10);
    FontPtr smallGlyph(CreateFontIndirectW(&lf));
    lf.lfHeight = -S(14);
    FontPtr searchGlyph(CreateFontIndirectW(&lf));  // 検索ボックスの虫眼鏡（NAV-10）
    // 新しいフォントを部品に設定してから、古いフォントを解放する
    tabBar_.SetFonts(ui.get(), glyph.get(), smallGlyph.get(), dpi_);
    address_.SetFonts(ui.get(), smallGlyph.get(), dpi_);
    notice_.SetFont(ui.get(), dpi_);
    infoBar_.SetFont(ui.get(), dpi_);
    SearchBox::SetFonts(search_, ui.get(), searchGlyph.get(), smallGlyph.get());  // 「×」はタブの閉じるボタンと同じ大きさ
    uiFont_ = std::move(ui);
    glyphFont_ = std::move(glyph);
    smallGlyphFont_ = std::move(smallGlyph);
    searchGlyphFont_ = std::move(searchGlyph);
}

void MainWindow::Layout() {
    if (!hwnd_ || !tabBar_.Hwnd()) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = rc.right, h = rc.bottom;
    tabBarHeight_ = tabBar_.HeightForWidth(w);
    SetWindowPos(tabBar_.Hwnd(), nullptr, 0, 0, w, tabBarHeight_, SWP_NOZORDER | SWP_NOACTIVATE);
    int barH = S(38);
    int bh = S(30), bw = S(34);
    int by = tabBarHeight_ + (barH - bh) / 2;
    int x = S(4);
    auto place = [&](HWND btn, bool visible) {
        ShowWindow(btn, visible ? SW_SHOWNA : SW_HIDE);
        if (!visible) return;
        SetWindowPos(btn, nullptr, x, by, bw, bh, SWP_NOZORDER | SWP_NOACTIVATE);
        x += bw;
    };
    place(btnBack_, true);
    place(btnForward_, true);
    place(btnUp_, settings_.showUpButton);  // NAV-03
    place(btnRefresh_, true);
    x += S(6);
    int menuX = w - S(4) - bw;
    SetWindowPos(btnMenu_, nullptr, menuX, by, bw, bh, SWP_NOZORDER | SWP_NOACTIVATE);
    int searchW = std::min(S(220), std::max(S(100), (w - x) / 3));
    int searchX = menuX - S(6) - searchW;
    int ch = S(28), cy = tabBarHeight_ + (barH - ch) / 2;
    // SWP_FRAMECHANGED：文字の大きさ（拡大率）が変わったときにも、上下の余白を計算し直す
    SetWindowPos(search_, nullptr, searchX, cy, searchW, ch, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SetWindowPos(address_.Hwnd(), nullptr, x, cy, std::max(0, searchX - S(6) - x), ch, SWP_NOZORDER | SWP_NOACTIVATE);
    navBottom_ = tabBarHeight_ + barH;
    // お知らせ欄（再起動のおすすめ）は、出ているときだけ表示エリアの上に置く
    int viewTop = navBottom_ + 1;
    if (infoBar_.Visible()) {
        infoBar_.SetBounds(0, viewTop, w);
        viewTop += infoBar_.Height();
    }
    viewRect_ = RECT{0, viewTop, w, std::max(viewTop, h)};
    notice_.SetBounds(viewRect_);
    if (controller_) controller_->OnResize(sizing_);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void MainWindow::UpdateTitle() {
    const le::TabData* t = controller_->Model().Active();
    std::wstring title = t ? t->location.title + L" - " + kAppTitle : std::wstring(kAppTitle);
    if (title == title_) return;  // 移動のたびに 2 回呼ばれるため、変わったときだけ設定する（枠とタスク バーの描き直しを減らす）
    title_ = std::move(title);
    SetWindowTextW(hwnd_, title_.c_str());
}

void MainWindow::UpdateNav() {
    EnableWindow(btnBack_, controller_->CanBack());
    EnableWindow(btnForward_, controller_->CanForward());
    EnableWindow(btnUp_, controller_->CanUp());
    const le::TabData* t = controller_->Model().Active();
    if (!t) return;
    const le::Location& loc = t->location;
    // このタブを表す名前（検索結果のタブは、検索したフォルダの名前）
    const std::wstring folderName = loc.IsSearch() ? le::LastSegment(loc.parsingName) : loc.title;
    std::vector<CrumbInfo> crumbs;
    std::wstring editText = IsFileSystemPath(loc.parsingName) ? loc.parsingName : loc.title;
    std::wstring suffix;
    if (loc.IsSearch()) {
        PidlPtr base = IsNetworkLocation(loc.parsingName) ? PidlPtr() : ParseLocation(loc.parsingName);
        if (base) crumbs = BuildCrumbs(base.get());
        suffix = loc.title;
    } else if (PidlPtr pidl = controller_->ActiveFolderPidl()) {
        crumbs = BuildCrumbs(pidl.get());
    }
    if (crumbs.empty()) {
        CrumbInfo c;
        c.location = loc;
        c.location.searchKeyword.clear();
        c.name = folderName;
        crumbs.push_back(std::move(c));
    }
    address_.SetContent(std::move(crumbs), editText, suffix);
    std::wstring cue = folderName + L" の検索";
    SendMessageW(search_, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(cue.c_str()));
    UpdateTitle();
}

// ---- IControllerUi ----
void MainWindow::OnTabsChanged() {
    const le::TabModel& m = controller_->Model();
    std::vector<TabBarItem> items;
    items.reserve(m.Count());
    for (size_t i = 0; i < m.Count(); ++i) {
        const le::TabData& t = m.At(i);
        TabBarItem it;
        it.id = t.id;
        it.title = t.location.title.empty() ? t.location.parsingName : t.location.title;
        it.tooltip = IsFileSystemPath(t.location.parsingName) ? t.location.parsingName : t.location.title;
        if (t.location.IsSearch()) it.tooltip = t.location.title + L"\n" + t.location.parsingName;
        it.locked = t.locked;
        // 接続できないタブの×印（TAB-12）
        it.offline = controller_->IsOffline(t.id);
        if (it.offline) {
            it.status = IsNetworkLocation(t.location.parsingName) ? L"接続できません" : L"表示できません";
            it.tooltip += L"\n" + it.status;
        }
        items.push_back(std::move(it));
    }
    tabBar_.SetItems(std::move(items), m.ActiveId());
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (tabBar_.HeightForWidth(rc.right) != tabBarHeight_) Layout();
    UpdateTitle();
}

void MainWindow::OnActiveViewChanged() { UpdateNav(); }

void MainWindow::OnSessionDirty() {
    SetTimer(hwnd_, kTimerSaveSession, kSessionSaveDelayMs, nullptr);
    // 戻る/進む履歴（RST-07。設計書 4.9）：変化の 3 秒後にまとめて保存する（続けて変化しても、3 秒に 1 回より多くは書かない）
    if (!historyTimerPending_) {
        historyTimerPending_ = true;
        SetTimer(hwnd_, kTimerSaveHistory, kHistorySaveDelayMs, nullptr);
    }
}

void MainWindow::ShowNotice(const std::wstring& text, bool retry) { notice_.Show(text, retry, viewRect_); }

void MainWindow::HideNotice() { notice_.Hide(); }

// ---- ITabBarEvents ----
void MainWindow::OnTabBarSelect(uint32_t id) { controller_->Activate(id); }
void MainWindow::OnTabBarClose(uint32_t id) { controller_->CloseTab(id); }
void MainWindow::OnTabBarMove(uint32_t id, size_t insertBefore) { controller_->MoveTab(id, insertBefore); }
void MainWindow::OnTabBarNewTab() { controller_->NewTab(); }
bool MainWindow::OnTabBarCanReopen() { return controller_->Model().CanReopen(); }

void MainWindow::OnTabBarCommand(uint32_t id, TabCommand command) {
    switch (command) {
    case TabCommand::Close: controller_->CloseTab(id); break;
    case TabCommand::CloseOthers: CloseOtherTabs(id); break;
    case TabCommand::Duplicate: controller_->Duplicate(id); break;
    case TabCommand::ToggleLock: controller_->ToggleLock(id); break;
    case TabCommand::Reopen: controller_->ReopenClosed(); break;
    }
}

// ---- IAddressBarEvents ----
void MainWindow::OnAddressCrumb(const le::Location& location) {
    controller_->NavigateTo(location);
    FocusActiveView();
}

bool MainWindow::OnAddressSubmit(const std::wstring& text) { return controller_->SubmitAddress(text); }

void MainWindow::OnAddressEditEnd() { FocusActiveView(); }

void MainWindow::OnAddressHistory(const le::Location& location) {
    controller_->NavigateTo(location);  // 履歴の一覧で選んだ場所へ移動する（NAV-09）
    FocusActiveView();
}

// ---- 操作 ----
void MainWindow::FocusActiveView() {
    if (ShellViewHost* h = controller_->ActiveHost()) {
        h->FocusView();
    } else {
        SetFocus(hwnd_);
    }
}

void MainWindow::FocusSearch() {
    SetFocus(search_);
    SendMessageW(search_, EM_SETSEL, 0, -1);
}

bool MainWindow::HandleShortcut(const MSG& msg) {
    if (msg.message != WM_KEYDOWN && msg.message != WM_SYSKEYDOWN) return false;
    bool ctrl = IsKeyDown(VK_CONTROL);
    bool shift = IsKeyDown(VK_SHIFT);
    bool alt = IsKeyDown(VK_MENU);
    WPARAM vk = msg.wParam;
    if (ctrl && !alt) {
        if (vk == 'T' && shift) { controller_->ReopenClosed(); return true; }
        if (vk == 'T') { controller_->NewTab(); return true; }
        if (vk == 'W' || vk == VK_F4) { controller_->CloseActive(); return true; }
        if (vk == VK_TAB) { controller_->ActivateRelative(shift ? -1 : 1); return true; }
        if (vk >= '1' && vk <= '8') { controller_->ActivateIndex(static_cast<int>(vk - '1')); return true; }
        if (vk == '9') { controller_->ActivateIndex(static_cast<int>(controller_->Model().Count()) - 1); return true; }
        if (vk == 'L') { address_.BeginEdit(); return true; }
        if (vk == 'F' || vk == 'E') { FocusSearch(); return true; }
    }
    if (alt && !ctrl) {
        if (vk == VK_LEFT) { controller_->Back(); return true; }
        if (vk == VK_RIGHT) { controller_->Forward(); return true; }
        if (vk == VK_UP) { controller_->Up(); return true; }
        if (vk == 'D') { address_.BeginEdit(); return true; }
    }
    if (!ctrl && !alt) {
        if (vk == VK_F5) { controller_->Refresh(); return true; }
        if (vk == VK_F3) { FocusSearch(); return true; }
        if (vk == VK_BACK && !shift) {
            // ファイル一覧にフォーカスがあるときだけ「戻る」（名前の変更中などの文字入力は除く）
            ShellViewHost* h = controller_->ActiveHost();
            HWND focus = GetFocus();
            if (h && h->FocusInView() && focus && ClassNameOf(focus) != L"Edit") {
                controller_->Back();
                return true;
            }
        }
    }
    return false;
}

bool MainWindow::PreTranslate(MSG* msg) {
    if (!hwnd_ || !msg->hwnd || GetAncestor(msg->hwnd, GA_ROOT) != hwnd_) return false;
    if (address_.HistoryVisible()) {
        // アドレスバーの履歴の一覧：マウスホイールは、マウスが一覧の上にあれば一覧で受け取る（Windows の設定
        // 「非アクティブ ウィンドウをホバーしたときにスクロールする」がオフで、アドレスバーに送られた場合）
        if (msg->message == WM_MOUSEWHEEL) {
            POINT pt = PointFromLParam(msg->lParam);
            HWND under = WindowFromPoint(pt);
            if (under && (under == address_.HistoryListHwnd() || under == address_.HistoryPopupHwnd())) {
                SendMessageW(address_.HistoryListHwnd(), msg->message, msg->wParam, msg->lParam);
                return true;
            }
        }
        // アドレスバーの入力欄以外をクリックしたら、一覧を閉じる（フォーカスを取らない部品のクリックでも）
        if ((msg->message == WM_LBUTTONDOWN || msg->message == WM_RBUTTONDOWN || msg->message == WM_MBUTTONDOWN ||
             msg->message == WM_NCLBUTTONDOWN) &&
            msg->hwnd != address_.EditHwnd()) {
            address_.HideHistory();
        }
    }
    // マウスホイール：マウスがタブバーの上にあれば、タブバーで受け取る（1 段の表示のスクロール。Windows の設定
    // 「非アクティブ ウィンドウをホバーしたときにスクロールする」がオフで、ファイル一覧などに送られた場合も）
    if ((msg->message == WM_MOUSEWHEEL || msg->message == WM_MOUSEHWHEEL) && msg->hwnd != tabBar_.Hwnd()) {
        POINT pt = PointFromLParam(msg->lParam);
        if (WindowFromPoint(pt) == tabBar_.Hwnd()) {
            SendMessageW(tabBar_.Hwnd(), msg->message, msg->wParam, msg->lParam);
            return true;
        }
    }
    if (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) {
        if (address_.HandleEditKey(*msg)) return true;
        if (msg->hwnd == search_ && msg->message == WM_KEYDOWN) {
            if (msg->wParam == VK_RETURN) {
                std::wstring text = WindowText(search_);
                controller_->Search(text);
                FocusActiveView();
                return true;
            }
            if (msg->wParam == VK_ESCAPE) {
                SetWindowTextW(search_, L"");
                FocusActiveView();
                return true;
            }
        }
        if (HandleShortcut(*msg)) return true;
    }
    if (ShellViewHost* h = controller_->ActiveHost()) {
        if (h->TranslateAccel(msg)) return true;
        // 新しいフォルダ（Ctrl+Shift+N）：エクスプローラーの枠が処理するキーで、表示部品だけでは処理されないため、
        // 表示部品が処理しなかったときはここで行う【LST-03】（名前の入力中は除く）
        if (msg->message == WM_KEYDOWN && msg->wParam == 'N' && IsKeyDown(VK_CONTROL) && IsKeyDown(VK_SHIFT) &&
            !IsKeyDown(VK_MENU) && h->FocusInView() && ClassNameOf(GetFocus()) != L"Edit") {
            h->NewFolder();
            return true;
        }
    }
    return false;
}

void MainWindow::ShowAppMenu() {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, ID_MENU_SETTINGS, L"設定(&S)...");
    if (!Installer::IsRunningFromInstallDir()) AppendMenuW(menu, MF_STRING, ID_MENU_INSTALL, L"このPCにインストール(&I)...");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, ID_MENU_ABOUT, L"バージョン情報(&A)");
    RECT br;
    GetWindowRect(btnMenu_, &br);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, br.right, br.bottom, 0,
                             hwnd_, nullptr);
    DestroyMenu(menu);
    switch (cmd) {
    case ID_MENU_SETTINGS:
        OpenSettings();
        break;
    case ID_MENU_INSTALL: {
        std::wstring exe = Installer::RunInstall(hwnd_);
        if (!exe.empty()) {
            launchAfterExit_ = exe;
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
        break;
    }
    case ID_MENU_ABOUT:
        MessageBoxW(hwnd_, L"LightExplorer\n版数 " LE_VERSION_TEXT, kAppTitle, MB_ICONINFORMATION);
        break;
    default:
        break;
    }
}

void MainWindow::ApplyTabBarStyle() {
    TabBarStyle style;
    style.singleRow = settings_.tabLayout == le::TabLayout::SingleRow;  // TAB-08
    style.closeAlways = settings_.tabCloseAlways;                        // TAB-02
    style.lockColor = ToColorRef(settings_.lockIconColor);               // VIEW-07
    tabBar_.SetStyle(style);
    tabBar_.SetLineColor(ToColorRef(settings_.tabLineColor));  // VIEW-06
}

void MainWindow::CloseOtherTabs(uint32_t keepId) {
    const le::TabModel& m = controller_->Model();
    int closable = 0;
    int locked = 0;
    for (size_t i = 0; i < m.Count(); ++i) {
        const le::TabData& t = m.At(i);
        if (t.id == keepId) continue;
        if (t.locked) {
            ++locked;
        } else {
            ++closable;
        }
    }
    if (closable == 0) {
        MessageBeep(MB_OK);
        return;
    }
    // M14（誤って閉じないよう［いいえ］を既定にする）
    std::wstring text = le::Fmt(L"右クリックしたタブ以外の %d 個のタブを閉じます。よろしいですか？", closable);
    if (locked > 0) text += le::Fmt(L"\nロック中のタブ（%d 個）は閉じません。", locked);
    if (closable > static_cast<int>(le::TabModel::kMaxClosed)) {
        text += le::Fmt(L"\n閉じたタブを開き直せるのは、最後に閉じた %d 個までです。", static_cast<int>(le::TabModel::kMaxClosed));
    }
    if (MessageBoxW(hwnd_, text.c_str(), kAppTitle, MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) return;
    controller_->CloseOthers(keepId);
}

void MainWindow::OpenSettings() {
    le::Settings work = settings_;
    ImportRequest import;
    SettingsResult result = ShowSettingsDialog(hwnd_, &work, [this] { return CurrentState(); }, &import);
    if (result == SettingsResult::Import) {
        ApplyImport(import);  // 設定の移行（ETC-08）：読み込んで起動し直す
        return;
    }
    if (result != SettingsResult::Ok) return;
    bool paneChanged = work.sidePanelVisible != settings_.sidePanelVisible;
    settings_ = work;
    ApplyTabBarStyle();
    address_.SetHistoryEnabled(settings_.addressHistoryDropdown);  // NAV-09
    DWORD err = 0;
    if (!le::SaveSettings(info_.settingsPath, settings_, &err)) {
        LE_LOG_ERROR(L"Settings", L"設定を保存できません: %ls (エラー %lu)", info_.settingsPath.c_str(), err);
    }
    Layout();
    controller_->ApplySettings();
    if (paneChanged) controller_->RecreateViews();
    UpdateNav();
}

le::WindowRect MainWindow::PlacementRect() const {
    le::WindowRect w;
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd_, &wp)) {
        w.valid = true;
        w.left = wp.rcNormalPosition.left;
        w.top = wp.rcNormalPosition.top;
        w.right = wp.rcNormalPosition.right;
        w.bottom = wp.rcNormalPosition.bottom;
        w.maximized = IsZoomed(hwnd_) || (IsIconic(hwnd_) && (wp.flags & WPF_RESTORETOMAXIMIZED));
    }
    return w;
}

void MainWindow::SaveSession(bool wait) {
    KillTimer(hwnd_, kTimerSaveSession);
    if (!controller_ || importApplied_) return;
    // UI スレッドでは文字列にするだけ。ファイルへの書き込みはワーカースレッドで行う（失敗はワーカースレッドで記録する）
    le::SessionData s = controller_->Snapshot();
    s.window = PlacementRect();
    sessionWriter_->Write(le::SerializeSession(s));
    // アドレスバーの履歴（NAV-09。設計書 4.17）：変わったときだけ、タブ情報と同じタイミングで保存する。
    // 前回の書き込みに失敗していたら、変わっていなくても書き直す
    if (wait) addressWriter_->Flush(INFINITE);
    if (info_.addressHistory.Dirty() || addressWriter_->LastError() != 0) {
        addressWriter_->Write(le::SerializeAddressHistory(info_.addressHistory));
        info_.addressHistory.ClearDirty();
    }
    if (wait) FlushSessionWriters();
}

void MainWindow::FlushSessionWriters() {
    if (sessionWriter_) sessionWriter_->Flush(INFINITE);
    if (addressWriter_) addressWriter_->Flush(INFINITE);
}

void MainWindow::SaveAllAndWait() {
    SaveSession(true);     // RST-03
    SaveTabHistory(true);  // RST-07（最大 5 秒待つ）
}

void MainWindow::SaveTabHistory(bool wait) {
    KillTimer(hwnd_, kTimerSaveHistory);
    historyTimerPending_ = false;
    if (!controller_ || !historyWriter_ || importApplied_) return;
    // UI スレッドでは、文字列にして前回とハッシュ値を比べるだけ。ファイルへの書き込みはワーカースレッドで行う
    double start = NowMs();
    le::SessionData s = controller_->Snapshot(true);
    std::wstring text = le::SerializeTabHistory(s);
    std::wstring hash = le::HashHex(text);
    if (hash != historyHash_) {
        historyWriter_->Write(std::move(text));
        historyHash_ = hash;
    }
    if (PerfLog::Instance().Enabled()) {
        size_t entries = 0;
        for (const auto& t : s.tabs) entries += t.back.size() + t.forward.size();
        PerfLog::Instance().Write(L"history-save", le::Fmt(L"%u tabs", static_cast<unsigned>(s.tabs.size())), NowMs() - start,
                                  static_cast<int>(entries));
    }
    if (wait && !historyWriter_->Flush(kHistoryFlushMs)) {
        LE_LOG_WARN(L"Session", L"戻る/進む履歴の書き込みが %lu 秒で終わらないため、待たずに続けます",
                    static_cast<unsigned long>(kHistoryFlushMs / 1000));
        // 書き込み中のワーカーが使っているため、破棄しない（一時ファイルに書いてから置き換えるため、元のファイルは壊れない）
        le::AsyncFileWriter* busy = historyWriter_.release();
        (void)busy;
        return;
    }
    // 書き込みのエラー（前回までの書き込みの結果）は、変わったときだけ記録する。失敗していたら、次の保存で書き直す
    DWORD err = historyWriter_->LastError();
    if (err != historyErrorLogged_) {
        if (err != 0) {
            LE_LOG_ERROR(L"Session", L"戻る/進む履歴を保存できません: %ls (エラー %lu)", info_.tabHistoryPath.c_str(), err);
        } else {
            LE_LOG_INFO(L"Session", L"戻る/進む履歴を保存できるようになりました");
        }
        historyErrorLogged_ = err;
    }
    if (err != 0) historyHash_.clear();
}

// ---- 設定の移行（ETC-08。設計書 4.19）----
le::TransferData MainWindow::CurrentState() const {
    le::TransferData d;
    d.contents = le::kTransferAll;
    d.settings = settings_;
    if (controller_) d.session = controller_->Snapshot(true);  // 検索結果のタブは検索したフォルダ（タブ情報の保存と同じ）
    d.session.window = PlacementRect();
    d.addressHistory = info_.addressHistory;
    return d;
}

void MainWindow::ApplyImport(const ImportRequest& request) {
    // タブ情報・履歴の書き込み中なら、書き終わるまで待つ（後から古い内容で上書きされないように）
    FlushSessionWriters();
    if (historyWriter_ && !historyWriter_->Flush(kHistoryFlushMs)) {
        LE_LOG_WARN(L"Transfer", L"戻る/進む履歴の書き込みが終わらないまま、インポートの結果を書きます");
    }
    le::TransferData result = le::BuildImportResult(CurrentState(), request.data, request.items, request.append);
    // この後は、終了するまでタブ情報・履歴を保存しない（書いた内容を、終了時の保存で上書きしないため）
    importApplied_ = true;
    KillTimer(hwnd_, kTimerSaveSession);
    KillTimer(hwnd_, kTimerSaveHistory);
    historyTimerPending_ = false;
    std::wstring failed;
    DWORD firstError = 0;
    auto check = [&](bool ok, DWORD err, const std::wstring& path) {
        if (ok) return;
        LE_LOG_ERROR(L"Transfer", L"インポートの結果を書き込めません: %ls (エラー %lu)", path.c_str(), err);
        if (failed.empty()) firstError = err;
        failed += L"\n" + path;
    };
    DWORD err = 0;
    check(le::SaveSettings(info_.settingsPath, result.settings, &err), err, info_.settingsPath);
    err = 0;
    check(le::SaveSession(info_.sessionPath, result.session, &err), err, info_.sessionPath);
    err = 0;
    check(le::SaveTabHistory(info_.tabHistoryPath, result.session, &err), err, info_.tabHistoryPath);
    err = 0;
    check(le::SaveAddressHistory(info_.historyPath, result.addressHistory, &err), err, info_.historyPath);
    LE_LOG_INFO(L"Transfer", L"インポートしました: %ls（内容 0x%02X、%ls、タブ %u 個）。起動し直します", request.path.c_str(),
                request.items, request.append ? L"今の後ろに追加" : L"置き換え", static_cast<unsigned>(result.session.tabs.size()));
    if (!failed.empty()) {
        MessageBoxW(hwnd_,
                    (le::Fmt(L"ファイルに書き込めませんでした。（エラー：%lu）", firstError) + failed +
                     L"\n書き込めたファイルの内容で起動し直します。").c_str(),
                    kAppTitle, MB_ICONWARNING);  // M18
    }
    // 再起動のおすすめの［再起動］と同じ手順で起動し直す（4.15）
    restartRequested_ = true;
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);
}

// ---- Windows のエクスプローラーの設定の反映（LST-05。設計書 4.22）----
void MainWindow::CheckExplorerSettings() {
    KillTimer(hwnd_, kTimerExplorerSettings);
    if (!controller_ || !explorerSettings_.CheckChanged()) return;
    LE_LOG_INFO(L"View", L"Windows のエクスプローラーの表示の設定が変わったため、一覧を更新します");
    controller_->OnExplorerSettingsChanged();
}

// ---- 資源の確認と再起動のおすすめ（REL-05。設計書 4.15）----
void MainWindow::CheckResources() {
    le::ResourceSample s = CurrentResources();
    if (!restartAdvisor_.Check(s)) return;
    LE_LOG_WARN(L"Resource", L"資源が多くなったため、再起動をすすめるお知らせを出しました（GDI %u / プライベート %.1f MB）", s.gdi,
                s.memoryMB);
    // M13
    std::wstring text = L"長時間の使用で、Windows 側の資源（GDI " + Grouped(s.gdi) + L" 個、メモリ " +
                        Grouped(static_cast<unsigned long long>(s.memoryMB + 0.5)) +
                        L" MB）が増えています。再起動すると元に戻ります（タブはそのまま開きます）。";
    infoBar_.Show(text);
    Layout();
}

void MainWindow::DismissRestartNotice() {
    restartAdvisor_.Dismiss(CurrentResources());
    infoBar_.Hide();
    Layout();
    LE_LOG_INFO(L"Resource", L"再起動をすすめるお知らせを閉じました");
    FocusActiveView();
}

void MainWindow::RequestRestart() {
    LE_LOG_INFO(L"App", L"お知らせ欄の［再起動］で、起動し直します");
    restartRequested_ = true;
    PostMessageW(hwnd_, WM_CLOSE, 0, 0);  // 通常の終了と同じ手順（タブ情報の保存を含む）
}

void MainWindow::DrawButton(const DRAWITEMSTRUCT* di) {
    bool disabled = (di->itemState & ODS_DISABLED) != 0;
    // 背景：ふだんは白、マウスが乗っている間は薄いグレー、押している間はそれより濃いグレー（淡色のときは変えない）
    const COLORREF window = GetSysColor(COLOR_WINDOW);
    FillSolid(di->hDC, di->rcItem, window);
    if (!disabled && ((di->itemState & ODS_SELECTED) || IsHot(di->hwndItem))) {
        COLORREF bg = ShadeColor(window, (di->itemState & ODS_SELECTED) ? 30 : 14);
        // 角を少し丸める（となりのボタンと離すため、左右を 1 画素ずつ空ける）
        RECT r{di->rcItem.left + 1, di->rcItem.top, di->rcItem.right - 1, di->rcItem.bottom};
        FillRoundRect(di->hDC, r, S(4), bg, window);
    }
    SetBkMode(di->hDC, TRANSPARENT);
    DrawGlyph(di->hDC, glyphFont_.get(), ButtonGlyph(di->CtlID), di->rcItem,
              GetSysColor(disabled ? COLOR_GRAYTEXT : COLOR_WINDOWTEXT));
}

void MainWindow::OnTimer(UINT_PTR id) {
    switch (id) {
    case kTimerSaveSession: SaveSession(false); break;
    case kTimerSaveHistory: SaveTabHistory(false); break;
    case kTimerLoading: controller_->OnLoadingTimer(); break;
    case kTimerResource: LogResourceUsage(controller_->Model().Count(), controller_->ViewCount()); break;
    case kTimerResourceCheck: CheckResources(); break;
    case kTimerExplorerSettings: CheckExplorerSettings(); break;
    case kTimerConnection:
        controller_->CheckConnections();
        SetTimer(hwnd_, kTimerConnection, static_cast<UINT>(settings_.connectionCheckSeconds) * 1000u, nullptr);
        break;
    default: break;
    }
}

LRESULT MainWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        OnCreate();
        return 0;
    case WM_SIZE:
        if (wp != SIZE_MINIMIZED) {
            Layout();
            OnSessionDirty();
        }
        return 0;
    case WM_ENTERSIZEMOVE:
        sizing_ = true;
        break;
    case WM_EXITSIZEMOVE:
        // 枠のドラッグが終わった：後回しにしていた、隠れているタブの表示部品の大きさを合わせる
        sizing_ = false;
        if (controller_) controller_->OnResize(false);
        OnSessionDirty();
        return 0;
    case WM_MOVE:
        address_.HideHistory();  // ウィンドウを動かしたら、アドレスバーの履歴の一覧を閉じる
        break;
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
        mmi->ptMinTrackSize.x = S(480);
        mmi->ptMinTrackSize.y = S(320);
        return 0;
    }
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        CreateFonts();
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        return 0;
    }
    case WM_SETTINGCHANGE:
        if (wp == SPI_SETNONCLIENTMETRICS) {
            CreateFonts();
            Layout();
        }
        SetTimer(hwnd_, kTimerExplorerSettings, kExplorerSettingsDelayMs, nullptr);
        break;
    case WM_ACTIVATEAPP:
        // ほかのアプリから戻ったとき：設定の変更の通知（WM_SETTINGCHANGE）が届かなかった場合に備えて確かめる
        if (wp) SetTimer(hwnd_, kTimerExplorerSettings, kExplorerSettingsDelayMs, nullptr);
        break;
    case WM_DISPLAYCHANGE:
        Layout();
        break;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        RECT line{0, navBottom_, rc.right, navBottom_ + 1};
        FillSolid(dc, line, ShadeColor(GetSysColor(COLOR_WINDOW), 50));
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_DRAWITEM:
        DrawButton(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDC_BACK: controller_->Back(); FocusActiveView(); return 0;
        case IDC_FORWARD: controller_->Forward(); FocusActiveView(); return 0;
        case IDC_UP: controller_->Up(); FocusActiveView(); return 0;
        case IDC_REFRESH: controller_->Refresh(); FocusActiveView(); return 0;
        case IDC_MENU: ShowAppMenu(); return 0;
        case IDC_NOTICE_RETRY: controller_->Retry(); return 0;
        case IDC_INFOBAR_RESTART: RequestRestart(); return 0;
        case IDC_INFOBAR_CLOSE: DismissRestartNotice(); return 0;
        case IDC_SEARCH:
            if (HIWORD(wp) == EN_CHANGE) SearchBox::SyncClearButton(search_);  // 文字があるときだけ「×」を出す（NAV-10）
            return 0;
        default: break;
        }
        break;
    case WM_APPCOMMAND: {
        int cmd = GET_APPCOMMAND_LPARAM(lp);
        if (cmd == APPCOMMAND_BROWSER_BACKWARD) { controller_->Back(); return TRUE; }
        if (cmd == APPCOMMAND_BROWSER_FORWARD) { controller_->Forward(); return TRUE; }
        break;
    }
    case WM_COPYDATA: {
        // 2 回目の起動から渡されたフォルダ（ETC-04・05）
        auto* cds = reinterpret_cast<COPYDATASTRUCT*>(lp);
        if (!cds || cds->dwData != SingleInstance::kCopyDataId) return FALSE;
        std::wstring path;
        if (cds->lpData && cds->cbData >= sizeof(wchar_t)) {
            path.assign(static_cast<const wchar_t*>(cds->lpData), cds->cbData / sizeof(wchar_t));
            path = path.c_str();  // 終端の NUL 以降を捨てる
        }
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        if (!path.empty()) controller_->OpenInNewTab(path);
        return TRUE;
    }
    case WM_TIMER:
        OnTimer(wp);
        return 0;
    case WM_APP_RESOLVED:
        controller_->OnResolved(std::unique_ptr<ResolveResult>(reinterpret_cast<ResolveResult*>(lp)));
        return 0;
    case WM_APP_CONNECTION:
        controller_->OnConnectionResult(std::unique_ptr<ConnectionCheckResult>(reinterpret_cast<ConnectionCheckResult*>(lp)));
        return 0;
    case WM_APP_LOCKED_NAV:
        controller_->OnLockedNavigation(static_cast<uint32_t>(wp), PidlPtr(reinterpret_cast<PIDLIST_ABSOLUTE>(lp)));
        return 0;
    case WM_APP_STARTUP_NOTICE: {
        std::wstring text;
        for (const auto& m : info_.startupMessages) text += (text.empty() ? L"" : L"\n\n") + m;
        info_.startupMessages.clear();
        if (!text.empty()) MessageBoxW(hwnd_, text.c_str(), kAppTitle, MB_ICONWARNING);  // M10
        return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            HWND f = GetFocus();
            lastFocus_ = (f && IsChild(hwnd_, f)) ? f : nullptr;
        } else if (lastFocus_ && IsWindow(lastFocus_) && IsChild(hwnd_, lastFocus_) && IsWindowVisible(lastFocus_)) {
            SetFocus(lastFocus_);
            return 0;
        }
        break;
    case WM_SETFOCUS:
        FocusActiveView();
        return 0;
    case WM_QUERYENDSESSION:
        SaveAllAndWait();
        return TRUE;
    case WM_ENDSESSION:
        if (wp) SaveAllAndWait();
        return 0;
    case WM_CLOSE:
        SaveAllAndWait();
        // 実行中のコピー等の進捗ダイアログが本体と一緒に消えないよう、先に持ち主を外す
        ProgressDialogFront::DetachAll();
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd_, kTimerSaveSession);
        KillTimer(hwnd_, kTimerSaveHistory);
        KillTimer(hwnd_, kTimerResource);
        KillTimer(hwnd_, kTimerResourceCheck);
        KillTimer(hwnd_, kTimerConnection);
        KillTimer(hwnd_, kTimerExplorerSettings);
        SingleInstance::UnmarkWindow(hwnd_);
        if (controller_) controller_->Shutdown();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
