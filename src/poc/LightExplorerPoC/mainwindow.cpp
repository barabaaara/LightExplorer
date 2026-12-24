// LightExplorer 試作: メインウィンドウ
#include "mainwindow.h"
#include "tabview.h"
#include "sidepanel.h"
#include "bench.h"
#include "install.h"

namespace {
const wchar_t kMainClass[] = L"LightExplorerPoC.Main";

enum : int {
    IDC_TAB = 100,
    IDC_BACK,
    IDC_FWD,
    IDC_UP,
    IDC_ADDRESS,
    ID_BENCH_ALL = 200,
    ID_MEM,
    ID_SIDE_TREE = 210,
    ID_SIDE_FRAMES,
    ID_CACHE_1 = 221,
    ID_CACHE_3 = 223,
    ID_CACHE_5 = 225,
    ID_INSTALL = 230,
    ID_UNINSTALL,
};

enum : UINT_PTR { TIMER_TIMEOUT = 1, TIMER_GRACE = 2, TIMER_BENCH = 3 };
const UINT WM_APP_EVICT = WM_APP + 1;
const UINT kTimeoutMs = 15000;  // 1 操作の待ち時間の上限
const UINT kGraceMs = 3000;     // ナビゲーション完了後、列挙完了を待つ上限
}  // namespace

MainWindow::MainWindow(const Config& cfg) : cfg_(cfg) {}

MainWindow::~MainWindow() {
    if (font_) DeleteObject(font_);
}

bool MainWindow::Create(int nCmdShow) {
    TabView::RegisterHostClass();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kMainClass;
    wc.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(0, kMainClass, L"LightExplorer 試作", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, nullptr, nullptr, g_hInst,
                            this);
    if (!hwnd_) return false;
    // 既定サイズ（拡大率に合わせる）
    RECT wr;
    GetWindowRect(hwnd_, &wr);
    SetWindowPos(hwnd_, nullptr, wr.left, wr.top, Scale(1200), Scale(780), SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(hwnd_, nCmdShow);
    UpdateWindow(hwnd_);

    if (!cfg_.bench) {
        AppendText(ManualLog(), Fmt(L"\n===== 手動確認 起動 =====\n%ls設定: %ls\nタブ一覧: %ls（%d 件）\n",
                                    EnvInfoText().c_str(), ConfigLabel(cfg_).c_str(), tabSource_.c_str(),
                                    TabCount()));
    }
    // 最初のタブを開く（起動時間の計測を兼ねる）
    if (!tabs_.empty()) {
        startupPending_ = true;
        ActivateTab(0);
    } else if (cfg_.bench) {
        AppendText(ResultsDir() + L"\\summary.txt",
                   L"\n[エラー] 開けるフォルダが 1 件もないため計測できませんでした。\n");
        Close();
    }
    return true;
}

LRESULT CALLBACK MainWindow::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        self = static_cast<MainWindow*>(cs->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->Handle(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

void MainWindow::UpdateFont() {
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi_);
    HFONT nf = CreateFontIndirectW(&ncm.lfMessageFont);
    for (HWND h : {tabCtrl_, btnBack_, btnFwd_, btnUp_, address_}) {
        if (h) SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(nf), TRUE);
    }
    if (font_) DeleteObject(font_);
    font_ = nf;
}

void MainWindow::BuildMenu() {
    HMENU bar = CreateMenu();
    HMENU mMeasure = CreatePopupMenu();
    AppendMenuW(mMeasure, MF_STRING, ID_BENCH_ALL, L"全パターン計測を実行(&A)...");
    AppendMenuW(mMeasure, MF_STRING, ID_MEM, L"メモリ使用量を記録(&R)\tF12");
    HMENU mView = CreatePopupMenu();
    AppendMenuW(mView, MF_STRING | (cfg_.frames ? 0 : MF_CHECKED), ID_SIDE_TREE,
                L"サイドパネル: 共有ツリー方式で再起動(&1)");
    AppendMenuW(mView, MF_STRING | (cfg_.frames ? MF_CHECKED : 0), ID_SIDE_FRAMES,
                L"サイドパネル: 標準内蔵方式で再起動(&2)");
    AppendMenuW(mView, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(mView, MF_STRING | (cfg_.cacheN == 1 ? MF_CHECKED : 0), ID_CACHE_1, L"保持数 N=1 で再起動");
    AppendMenuW(mView, MF_STRING | (cfg_.cacheN == 3 ? MF_CHECKED : 0), ID_CACHE_3, L"保持数 N=3 で再起動");
    AppendMenuW(mView, MF_STRING | (cfg_.cacheN == 5 ? MF_CHECKED : 0), ID_CACHE_5, L"保持数 N=5 で再起動");
    HMENU mInstall = CreatePopupMenu();
    AppendMenuW(mInstall, MF_STRING, ID_INSTALL, L"このPCにインストール(&I)...");
    AppendMenuW(mInstall, MF_STRING, ID_UNINSTALL, L"アンインストール(&U)...");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(mMeasure), L"計測(&M)");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(mView), L"表示(&V)");
    AppendMenuW(bar, MF_POPUP, reinterpret_cast<UINT_PTR>(mInstall), L"インストール(&I)");
    SetMenu(hwnd_, bar);
}

void MainWindow::LoadTabs() {
    std::vector<std::wstring> list = LoadTabList(&tabSource_);
    for (const auto& path : list) {
        PIDLIST_ABSOLUTE pidl = ParseToPidl(path);
        if (!pidl) {
            skipped_.push_back(path);
            continue;
        }
        auto t = std::make_unique<Tab>();
        t->pidl = pidl;
        t->title = PidlDisplayName(pidl);
        TCITEMW ti{};
        ti.mask = TCIF_TEXT;
        ti.pszText = const_cast<wchar_t*>(t->title.c_str());
        SendMessageW(tabCtrl_, TCM_INSERTITEMW, tabs_.size(), reinterpret_cast<LPARAM>(&ti));
        tabs_.push_back(std::move(t));
    }
}

void MainWindow::OnCreate() {
    dpi_ = GetDpiForWindow(hwnd_);
    BuildMenu();
    tabCtrl_ = CreateWindowExW(0, WC_TABCONTROLW, L"",
                               WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS | TCS_MULTILINE | TCS_FOCUSNEVER, 0, 0, 0, 0,
                               hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_TAB)), g_hInst, nullptr);
    auto mkBtn = [&](int id, const wchar_t* text) {
        return CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), g_hInst, nullptr);
    };
    btnBack_ = mkBtn(IDC_BACK, L"←");
    btnFwd_ = mkBtn(IDC_FWD, L"→");
    btnUp_ = mkBtn(IDC_UP, L"↑");
    address_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0,
                               hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_ADDRESS)), g_hInst, nullptr);
    UpdateFont();

    if (!cfg_.frames) {
        side_ = new SidePanel(this);
        RECT rc = {0, 0, Scale(240), Scale(400)};
        if (FAILED(side_->Create(hwnd_, rc))) {
            side_->Destroy();
            side_->Release();
            side_ = nullptr;
        }
    }
    LoadTabs();
    Layout();
}

RECT MainWindow::ViewRect() {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int top = tabHeight_ + Scale(32);
    int left = (side_ != nullptr) ? Scale(240) + Scale(4) : 0;
    RECT r = {left, top, rc.right, rc.bottom};
    if (r.bottom < r.top) r.bottom = r.top;
    if (r.right < r.left) r.right = r.left;
    return r;
}

void MainWindow::Layout() {
    if (!tabCtrl_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = rc.right;
    // 複数段のタブの高さを求める
    SetWindowPos(tabCtrl_, nullptr, 0, 0, w, Scale(600), SWP_NOZORDER | SWP_NOACTIVATE);
    RECT tr = {0, 0, w, Scale(600)};
    TabCtrl_AdjustRect(tabCtrl_, FALSE, &tr);
    tabHeight_ = tr.top;
    SetWindowPos(tabCtrl_, nullptr, 0, 0, w, tabHeight_, SWP_NOZORDER | SWP_NOACTIVATE);

    int y = tabHeight_ + Scale(3);
    int h = Scale(26);
    int bw = Scale(32);
    SetWindowPos(btnBack_, nullptr, Scale(4), y, bw, h, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(btnFwd_, nullptr, Scale(4) + bw, y, bw, h, SWP_NOZORDER | SWP_NOACTIVATE);
    SetWindowPos(btnUp_, nullptr, Scale(4) + bw * 2, y, bw, h, SWP_NOZORDER | SWP_NOACTIVATE);
    int ax = Scale(8) + bw * 3;
    SetWindowPos(address_, nullptr, ax, y, std::max(0, w - ax - Scale(4)), h, SWP_NOZORDER | SWP_NOACTIVATE);

    RECT vr = ViewRect();
    if (side_) {
        RECT sr = {0, vr.top, Scale(240), rc.bottom};
        side_->SetRect(sr);
    }
    for (auto& t : tabs_) {
        if (t->view) t->view->SetRect(vr);
    }
}

void MainWindow::UpdateAddressAndTitle() {
    Tab* t = ActiveTab();
    if (!t) return;
    SetWindowTextW(address_, PidlParsingName(t->pidl).c_str());
    std::wstring title = Fmt(L"%ls - LightExplorer 試作 [%ls]", t->title.c_str(), ConfigLabel(cfg_).c_str());
    if (!lastOpText_.empty()) title += L"  " + lastOpText_;
    SetWindowTextW(hwnd_, title.c_str());
}

void MainWindow::ActivateTab(int index) {
    if (index < 0 || index >= TabCount()) return;
    Tab* t = tabs_[index].get();
    double t0 = NowMs();
    t->lastUsed = ++useCounter_;
    if (active_ >= 0 && active_ != index && tabs_[active_]->view) tabs_[active_]->view->Show(false);
    active_ = index;
    if (SendMessageW(tabCtrl_, TCM_GETCURSEL, 0, 0) != index) {
        SendMessageW(tabCtrl_, TCM_SETCURSEL, index, 0);
        Layout();  // 複数段のタブは選択で段が入れ替わるため
    }
    opLabel_ = L"タブ切替: " + t->title;
    RECT vr = ViewRect();
    if (t->view) {
        // 表示部品を保持しているタブ: 表示して再描画するだけ
        t->view->SetRect(vr);
        t->view->Show(true);
        RedrawWindow(t->view->Container(), nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);
        BeginMeasure(t->view, t0, true);
        FinishMeasure(true, true);
    } else {
        // 保持していないタブ: 表示部品を作ってフォルダを読み込む
        t->view = new TabView(this, t, cfg_.frames);
        HRESULT hr = t->view->Create(hwnd_, vr);
        if (FAILED(hr)) {
            t->view->Destroy();
            t->view->Release();
            t->view = nullptr;
            BeginMeasure(nullptr, t0, false);
            FinishMeasure(false, false);
            return;
        }
        t->view->Show(true);
        BeginMeasure(t->view, t0, false);
        hr = t->view->BrowseTo(t->pidl);
        if (FAILED(hr) && pending_.active && pending_.view == t->view) FinishMeasure(false, false);
    }
    UpdateAddressAndTitle();
    PostMessageW(hwnd_, WM_APP_EVICT, 0, 0);
}

void MainWindow::NavigatePidl(PCIDLIST_ABSOLUTE pidl) {
    Tab* t = ActiveTab();
    if (!t || !t->view || !pidl) {
        BeginMeasure(nullptr, NowMs(), false);
        FinishMeasure(false, false);
        return;
    }
    BeginMeasure(t->view, NowMs(), false);
    HRESULT hr = t->view->BrowseTo(pidl);
    if (FAILED(hr) && pending_.active) FinishMeasure(false, false);
}

void MainWindow::NavigatePath(const std::wstring& path) {
    opLabel_ = L"移動: " + path;
    PIDLIST_ABSOLUTE pidl = ParseToPidl(path);
    if (!pidl) {
        BeginMeasure(nullptr, NowMs(), false);
        FinishMeasure(false, false);
        return;
    }
    NavigatePidl(pidl);
    ILFree(pidl);
}

void MainWindow::NavigateCommand(UINT sbspFlags) {
    Tab* t = ActiveTab();
    opLabel_ = (sbspFlags & SBSP_NAVIGATEBACK) ? L"戻る" : (sbspFlags & SBSP_NAVIGATEFORWARD) ? L"進む" : L"上へ";
    if (!t || !t->view) {
        BeginMeasure(nullptr, NowMs(), false);
        FinishMeasure(false, false);
        return;
    }
    BeginMeasure(t->view, NowMs(), false);
    HRESULT hr = t->view->BrowseCommand(sbspFlags);
    if (FAILED(hr) && pending_.active) FinishMeasure(false, false);
}

void MainWindow::BeginMeasure(TabView* v, double t0, bool cached) {
    bool startup = startupPending_;
    startupPending_ = false;
    pending_ = Pending{};
    pending_.active = true;
    pending_.startup = startup;
    pending_.view = v;
    pending_.t0 = t0;
    pending_.cached = cached;
    KillTimer(hwnd_, TIMER_GRACE);
    SetTimer(hwnd_, TIMER_TIMEOUT, kTimeoutMs, nullptr);
}

void MainWindow::FinishMeasure(bool ok, bool enumEvent) {
    if (!pending_.active) return;
    KillTimer(hwnd_, TIMER_TIMEOUT);
    KillTimer(hwnd_, TIMER_GRACE);
    MeasureResult r;
    r.ok = ok;
    r.cached = pending_.cached;
    r.enumEvent = enumEvent;
    double elapsed = NowMs() - pending_.t0;
    r.navMs = pending_.navMs >= 0 ? pending_.navMs : (enumEvent ? elapsed : -1);
    r.doneMs = enumEvent ? elapsed : r.navMs;
    if (r.cached) r.navMs = r.doneMs = elapsed;
    r.items = pending_.view ? pending_.view->ItemCount() : -1;
    bool startup = pending_.startup;
    pending_ = Pending{};

    if (startup && !startupDone_) {
        startupDone_ = true;
        double startupMs = ElapsedSinceProcessStartMs();
        lastOpText_ = Fmt(L"(起動 %.0f ms)", startupMs);
        UpdateAddressAndTitle();
        if (cfg_.bench) {
            bench_ = std::make_unique<Bench>(this, cfg_);
            bench_->Start(startupMs, r);
        } else {
            AppendText(ManualLog(), Fmt(L"起動時間: %.0f ms\n", startupMs));
        }
        return;
    }

    lastOpText_ = ok ? Fmt(L"(%ls %.0f ms%ls)", opLabel_.c_str(), r.doneMs, r.cached ? L" 保持中" : L"")
                     : Fmt(L"(%ls 失敗)", opLabel_.c_str());
    UpdateAddressAndTitle();
    if (bench_) {
        bench_->OnMeasured(r);
    } else if (!cfg_.bench) {
        AppendText(ManualLog(), Fmt(L"%ls\t%ls\t%.0f ms\t項目数 %d\n", NowText().c_str(), opLabel_.c_str(),
                                    r.doneMs, r.items));
    }
}

void MainWindow::OnNavComplete(TabView* v, PCIDLIST_ABSOLUTE pidl) {
    Tab* t = v->GetTab();
    if (t && pidl) {
        PIDLIST_ABSOLUTE np = ILCloneFull(pidl);
        if (np) {
            if (t->pidl) ILFree(t->pidl);
            t->pidl = np;
            std::wstring title = PidlDisplayName(np);
            if (title != t->title) {
                t->title = title;
                for (int i = 0; i < TabCount(); ++i) {
                    if (tabs_[i].get() == t) {
                        TCITEMW ti{};
                        ti.mask = TCIF_TEXT;
                        ti.pszText = const_cast<wchar_t*>(t->title.c_str());
                        SendMessageW(tabCtrl_, TCM_SETITEMW, i, reinterpret_cast<LPARAM>(&ti));
                        break;
                    }
                }
            }
        }
    }
    if (active_ >= 0 && tabs_[active_]->view == v) UpdateAddressAndTitle();
    if (pending_.active && pending_.view == v && pending_.navMs < 0) {
        pending_.navMs = NowMs() - pending_.t0;
        SetTimer(hwnd_, TIMER_GRACE, kGraceMs, nullptr);
    }
}

void MainWindow::OnNavFailed(TabView* v, PCIDLIST_ABSOLUTE) {
    if (pending_.active && pending_.view == v) FinishMeasure(false, false);
}

void MainWindow::OnEnumDone(TabView* v) {
    if (pending_.active && pending_.view == v) FinishMeasure(true, true);
}

void MainWindow::OnTreeSelect(IShellItem* item) {
    if (cfg_.bench) return;  // 自動計測中はサイドパネルからの移動を受け付けない
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (SUCCEEDED(SHGetIDListFromObject(item, &pidl)) && pidl) {
        opLabel_ = L"サイドパネルから移動";
        NavigatePidl(pidl);
        CoTaskMemFree(pidl);
    }
}

void MainWindow::EvictViews() {
    std::vector<Tab*> holders;
    for (auto& t : tabs_) {
        if (t->view) holders.push_back(t.get());
    }
    if (static_cast<int>(holders.size()) <= cfg_.cacheN) return;
    std::sort(holders.begin(), holders.end(), [](Tab* a, Tab* b) { return a->lastUsed > b->lastUsed; });
    Tab* activeTab = ActiveTab();
    int kept = 0;
    for (Tab* t : holders) {
        if (t == activeTab || kept < cfg_.cacheN - 1) {
            if (t != activeTab) ++kept;
            continue;
        }
        if (pending_.active && pending_.view == t->view) continue;
        t->view->Destroy();
        t->view->Release();
        t->view = nullptr;
    }
}

void MainWindow::SetBenchTimer(UINT ms) { SetTimer(hwnd_, TIMER_BENCH, ms, nullptr); }

void MainWindow::Close() { PostMessageW(hwnd_, WM_CLOSE, 0, 0); }

std::wstring MainWindow::ManualLog() const { return ResultsDir() + L"\\manual.txt"; }

void MainWindow::RecordMemory(const std::wstring& label) {
    MemInfo m = GetMemInfo();
    std::wstring line = Fmt(L"%ls\tメモリ（%ls）: %ls\n", NowText().c_str(), label.c_str(), MemText(m).c_str());
    AppendText(ManualLog(), line);
    lastOpText_ = Fmt(L"(メモリ %.1f MB を記録)", m.privateWsMB);
    UpdateAddressAndTitle();
}

void MainWindow::Relaunch(const std::wstring& args) {
    std::wstring cmd = L"\"" + ExePath() + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        Close();
    }
}

void MainWindow::OnCommand(int id) {
    std::wstring sideArg = cfg_.frames ? L"/side:frames" : L"/side:tree";
    std::wstring cacheArg = Fmt(L"/cache:%d", cfg_.cacheN);
    switch (id) {
    case IDC_BACK: NavigateCommand(SBSP_NAVIGATEBACK); break;
    case IDC_FWD: NavigateCommand(SBSP_NAVIGATEFORWARD); break;
    case IDC_UP: NavigateCommand(SBSP_PARENT); break;
    case ID_MEM: RecordMemory(L"手動記録"); break;
    case ID_BENCH_ALL:
        if (MessageBoxW(hwnd_,
                        L"全パターン計測を開始します。\n\n"
                        L"・このウィンドウは閉じ、計測用のウィンドウが自動で何度も開閉します。\n"
                        L"・終わるまで 5〜10 分ほどかかります。計測中は PC を操作しないでください。\n"
                        L"・終わるとメッセージが表示されます。",
                        L"LightExplorer 試作", MB_OKCANCEL | MB_ICONINFORMATION) == IDOK) {
            Relaunch(L"/benchall");
        }
        break;
    case ID_SIDE_TREE: Relaunch(L"/side:tree " + cacheArg); break;
    case ID_SIDE_FRAMES: Relaunch(L"/side:frames " + cacheArg); break;
    case ID_CACHE_1: Relaunch(sideArg + L" /cache:1"); break;
    case ID_CACHE_3: Relaunch(sideArg + L" /cache:3"); break;
    case ID_CACHE_5: Relaunch(sideArg + L" /cache:5"); break;
    case ID_INSTALL: RunInstall(hwnd_); break;
    case ID_UNINSTALL: RunUninstall(hwnd_); break;
    }
}

bool MainWindow::PreTranslate(MSG* msg) {
    if (!hwnd_ || !msg->hwnd || GetAncestor(msg->hwnd, GA_ROOT) != hwnd_) return false;
    if (msg->message == WM_KEYDOWN || msg->message == WM_SYSKEYDOWN) {
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;
        WPARAM vk = msg->wParam;
        if (msg->hwnd == address_ && vk == VK_RETURN) {
            int len = GetWindowTextLengthW(address_);
            std::wstring text(len + 1, L'\0');
            GetWindowTextW(address_, &text[0], len + 1);
            text.resize(len);
            NavigatePath(text);
            return true;
        }
        if (ctrl && vk == VK_TAB && TabCount() > 0) {
            int n = TabCount();
            ActivateTab((active_ + (shift ? n - 1 : 1)) % n);
            return true;
        }
        if (alt && vk == VK_LEFT) { NavigateCommand(SBSP_NAVIGATEBACK); return true; }
        if (alt && vk == VK_RIGHT) { NavigateCommand(SBSP_NAVIGATEFORWARD); return true; }
        if (alt && vk == VK_UP) { NavigateCommand(SBSP_PARENT); return true; }
        if (vk == VK_F12) { RecordMemory(L"手動記録"); return true; }
        if (vk == VK_F5 && ActiveTab() && ActiveTab()->view) { ActiveTab()->view->Refresh(); return true; }
    }
    Tab* t = ActiveTab();
    if (t && t->view && t->view->TranslateAccel(msg)) return true;
    return false;
}

LRESULT MainWindow::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE:
        OnCreate();
        return 0;
    case WM_SIZE:
        Layout();
        return 0;
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wp);
        UpdateFont();
        auto* r = reinterpret_cast<RECT*>(lp);
        SetWindowPos(hwnd_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        return 0;
    }
    case WM_NOTIFY: {
        auto* nm = reinterpret_cast<NMHDR*>(lp);
        if (nm->hwndFrom == tabCtrl_ && nm->code == TCN_SELCHANGE) {
            ActivateTab(static_cast<int>(SendMessageW(tabCtrl_, TCM_GETCURSEL, 0, 0)));
        }
        return 0;
    }
    case WM_COMMAND:
        OnCommand(LOWORD(wp));
        return 0;
    case WM_APPCOMMAND: {
        int cmd = GET_APPCOMMAND_LPARAM(lp);
        if (cmd == APPCOMMAND_BROWSER_BACKWARD) { NavigateCommand(SBSP_NAVIGATEBACK); return TRUE; }
        if (cmd == APPCOMMAND_BROWSER_FORWARD) { NavigateCommand(SBSP_NAVIGATEFORWARD); return TRUE; }
        break;
    }
    case WM_TIMER:
        if (wp == TIMER_TIMEOUT) {
            FinishMeasure(false, false);
        } else if (wp == TIMER_GRACE) {
            FinishMeasure(true, false);  // 列挙完了の通知が来ないため、ナビゲーション完了の時間で代用
        } else if (wp == TIMER_BENCH) {
            KillTimer(hwnd_, TIMER_BENCH);
            if (bench_) bench_->OnTimer();
        }
        return 0;
    case WM_APP_EVICT:
        EvictViews();
        return 0;
    case WM_CLOSE:
        closing_ = true;
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd_, TIMER_TIMEOUT);
        KillTimer(hwnd_, TIMER_GRACE);
        KillTimer(hwnd_, TIMER_BENCH);
        pending_ = Pending{};
        for (auto& t : tabs_) {
            if (t->view) {
                t->view->Destroy();
                t->view->Release();
                t->view = nullptr;
            }
        }
        if (side_) {
            side_->Destroy();
            side_->Release();
            side_ = nullptr;
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
