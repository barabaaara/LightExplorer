// UI テスト：保存（UI-28〜30・44）、設定画面（UI-33・39・53）、ログ（UI-34）、設定の移行（UI-45・46）
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {
// アドレスバーに入力して移動する
void GoTo(App& app, const std::wstring& path) {
    app.Keys({VK_CONTROL, 'L'});
    WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
    app.Type(path);
    app.Keys({VK_RETURN});
    app.WaitLocation(path);
}

bool Enabled(const App& app, int id) { return IsWindowEnabled(app.Control(id)) != FALSE; }

bool Checked(HWND dlg, int id) { return SendMessageW(GetDlgItem(dlg, id), BM_GETCHECK, 0, 0) == BST_CHECKED; }

// 設定画面の「設定の移行」のページのボタンを押す（ボタンはページの中にあるため、押した知らせはページに送る）
HWND PressTransferButton(App& app, int id) {
    HWND dlg = app.OpenSettings();
    App::SelectSettingsPage(dlg, kSetPageTransfer);
    HWND button = App::SettingsItem(dlg, id);
    WaitOrFail([&] { return button && IsWindowVisible(button); }, 3000, L"「設定の移行」のページが表示される");
    PostMessageW(GetParent(button), WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), reinterpret_cast<LPARAM>(button));
    return dlg;
}

// Windows のファイルの画面（題名 caption）に、パスを入力して決める（開いたときにファイル名の欄にフォーカスがある）
void ChooseFile(App& app, const wchar_t* caption, const std::wstring& path) {
    std::wstring title = caption;
    HWND fd = app.WaitDialog([&](HWND h) { return WindowTextOf(h) == title; }, 10000);
    if (!fd) Assert::Fail((L"「" + title + L"」の画面が出ません").c_str());
    Sleep(800);
    app.Keys({VK_CONTROL, 'A'});
    app.Type(path);
    app.Keys({VK_RETURN});
}

// インポート：ファイルを選び、インポート画面の内容を確かめて［インポートして再起動］
void ImportFile(App& app, const std::wstring& path, bool append) {
    PressTransferButton(app, kIdSetImport);
    ChooseFile(app, L"インポートするファイル", path);
    HWND im = app.WaitDialog([](HWND h) { return WindowTextOf(h) == L"インポート" && GetDlgItem(h, kIdTrReplace) != nullptr; }, 10000);
    if (!im) Assert::Fail(L"インポート画面が出ません");
    // ファイルにある内容はオンで選べる。ウィンドウの位置はファイルにないため選べない
    for (int id : {kIdTrSettings, kIdTrTabs, kIdTrTabHistory, kIdTrAddrHistory}) {
        LE_ASSERT_TRUE(Checked(im, id));
        LE_ASSERT_TRUE(IsWindowEnabled(GetDlgItem(im, id)) != FALSE);
    }
    LE_ASSERT_FALSE(IsWindowEnabled(GetDlgItem(im, kIdTrWindow)) != FALSE);
    LE_ASSERT_TRUE(WindowTextOf(GetDlgItem(im, kIdTrWindow)).find(L"ファイルにありません") != std::wstring::npos);
    LE_ASSERT_TRUE(Checked(im, kIdTrReplace));  // 既定は置き換える
    if (append) {
        PostMessageW(GetDlgItem(im, kIdTrAppend), BM_CLICK, 0, 0);
        WaitOrFail([&] { return Checked(im, kIdTrAppend); }, 3000, L"「今の後ろに追加する」が選ばれる");
    }
    App::CloseDialog(im, IDOK);
}

// Windows の「エクスプローラーのオプション」の画面（LightExplorer とは別のプロセスで開く）
HWND ExplorerOptionsWindow() {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, L"#32770", L"エクスプローラーのオプション")) != nullptr) {
        if (IsWindowVisible(h)) return h;
    }
    return nullptr;
}

WINDOWPLACEMENT PlacementOf(HWND hwnd) {
    WINDOWPLACEMENT wp{};
    wp.length = sizeof(wp);
    GetWindowPlacement(hwnd, &wp);
    return wp;
}
}  // namespace

TEST_CLASS(UiPersistenceTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-28：タブを並べ替え・ロックしてから閉じ、起動し直す → 閉じる前の状態に戻る
    TEST_METHOD(UI28_SaveOnClose) {
        WriteSession({Nav(L"a"), Nav(L"a\\b"), Nav(L"a\\b\\c")}, 0);
        {
            App app;
            std::vector<TabInfo> t = app.Tabs();
            app.Drag(Center(t[0].rect), POINT{t[2].rect.right - 6, (t[2].rect.top + t[2].rect.bottom) / 2});
            WaitOrFail([&] { return app.TabNames() == L"b,c,a"; }, 3000, L"並びが b,c,a になる");
            app.ClickElement(app.TabElement(L"Tab_1").Get(), 1);
            app.ChooseMenuItem(L"ロック");
            WaitOrFail([&] { return app.Tabs()[1].locked; }, 3000, L"ロックされる");
            app.ClickElement(app.TabElement(L"Tab_0").Get());
            app.WaitActive(0);
            app.Close();
        }
        App app;
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"b,c,a", app.TabNames());
        app.WaitActive(0);
        std::vector<TabInfo> t = app.Tabs();
        LE_ASSERT_FALSE(t[0].locked);
        LE_ASSERT_TRUE(t[1].locked);
        LE_ASSERT_FALSE(t[2].locked);
        app.WaitLocation(Nav(L"a\\b"));
    }

    // UI-29：タブを操作して 2 秒待ってから強制終了し、起動し直す → 強制終了の直前の状態に戻る
    TEST_METHOD(UI29_SaveBeforeKill) {
        WriteSession({Nav(L"a")}, 0);
        {
            App app;
            app.Keys({VK_CONTROL, 'T'});
            app.WaitTabCount(2);
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
            app.Type(Nav(L"a\\b"));
            app.Keys({VK_RETURN});
            app.WaitLocation(Nav(L"a\\b"));
            Sleep(2000);
            app.Kill();
        }
        le::SessionData s = ReadSession();
        LE_ASSERT_INT(2, s.tabs.size());
        App app;
        app.WaitTabCount(2);
        LE_ASSERT_STR(L"a,b", app.TabNames());
        app.WaitActive(1);
        app.WaitLocation(Nav(L"a\\b"));
    }

    // UI-30：ウィンドウを移動・サイズ変更・最大化してから閉じ、起動し直す → 位置・サイズ・最大化の状態が戻る
    TEST_METHOD(UI30_WindowPlacement) {
        WriteSession({Nav(L"a")}, 0);
        RECT normal{};
        {
            App app;
            SetWindowPos(app.Main(), nullptr, 140, 110, 1000, 700, SWP_NOZORDER | SWP_NOACTIVATE);
            WaitOrFail([&] {
                RECT r;
                GetWindowRect(app.Main(), &r);
                return r.right - r.left == 1000 && r.bottom - r.top == 700;
            },
                       3000, L"ウィンドウの大きさが変わる");
            Sleep(1500);
            normal = PlacementOf(app.Main()).rcNormalPosition;
            app.Close();
        }
        {
            App app;
            WINDOWPLACEMENT wp = PlacementOf(app.Main());
            LE_ASSERT_INT(normal.left, wp.rcNormalPosition.left);
            LE_ASSERT_INT(normal.top, wp.rcNormalPosition.top);
            LE_ASSERT_INT(normal.right, wp.rcNormalPosition.right);
            LE_ASSERT_INT(normal.bottom, wp.rcNormalPosition.bottom);
            LE_ASSERT_FALSE(IsZoomed(app.Main()) != FALSE);
            ShowWindowAsync(app.Main(), SW_MAXIMIZE);
            WaitOrFail([&] { return IsZoomed(app.Main()) != FALSE; }, 3000, L"最大化される");
            Sleep(1500);
            app.Close();
        }
        App app;
        WaitOrFail([&] { return IsZoomed(app.Main()) != FALSE; }, 3000, L"最大化の状態で起動する");
        WINDOWPLACEMENT wp = PlacementOf(app.Main());
        LE_ASSERT_INT(normal.left, wp.rcNormalPosition.left);  // 元に戻したときの位置も残っている
        LE_ASSERT_INT(normal.right, wp.rcNormalPosition.right);
    }

    // UI-33：設定画面で「表示」のページを表示した状態で、「タブ」のページの保持数に 0、51、文字を入力して OK
    //        → 「タブ」のページに切り替わり、入力チェックのメッセージが出て、保存されない
    TEST_METHOD(UI33_SettingsValidation) {
        WriteSession({Nav(L"a")}, 0);
        App app;
        std::string before = letest::ReadBytes(P().profile + L"\\settings.ini");
        const wchar_t* values[] = {L"0", L"51", L"abc"};
        for (const wchar_t* v : values) {
            HWND dlg = app.OpenSettings();
            HWND edit = App::SettingsItem(dlg, kIdSetCache);
            LE_ASSERT_TRUE(edit != nullptr);
            App::SelectSettingsPage(dlg, kSetPageView);  // 「表示」
            WaitOrFail([&] { return !IsWindowVisible(edit); }, 3000, L"「表示」のページでは保持数の項目が隠れる");
            DWORD_PTR r = 0;
            SendMessageTimeoutW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(v), SMTO_ABORTIFHUNG, 2000, &r);
            PostMessageW(dlg, WM_COMMAND, MAKEWPARAM(IDOK, BN_CLICKED), reinterpret_cast<LPARAM>(GetDlgItem(dlg, IDOK)));
            HWND box = app.WaitMessageBox(5000);
            LE_ASSERT_TRUE(box != nullptr);
            LE_ASSERT_TRUE(App::MessageText(box).find(L"1〜50") != std::wstring::npos);
            LE_ASSERT_TRUE(IsWindowVisible(edit) != FALSE);  // 誤りのある「タブ」のページに切り替わっている
            App::CloseDialog(box);
            LE_ASSERT_TRUE(IsWindowVisible(dlg) != FALSE);  // 設定画面は閉じない
            App::CloseDialog(dlg, IDCANCEL);
            WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
        }
        LE_ASSERT_TRUE(before == letest::ReadBytes(P().profile + L"\\settings.ini"));  // 保存されていない
        LE_ASSERT_INT(10, ReadSettings().viewCacheCount);
    }

    // UI-34：存在しないパスへの移動などの失敗 → ログファイルに記録される
    TEST_METHOD(UI34_ErrorLogged) {
        WriteSession({Nav(L"a")}, 0);
        App app;
        app.Keys({VK_CONTROL, 'L'});
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
        app.Type(Nav(L"no_such_folder_for_log"));
        app.Keys({VK_RETURN});
        HWND box = app.WaitMessageBox(10000);
        LE_ASSERT_TRUE(box != nullptr);
        App::CloseDialog(box);
        app.Keys({VK_ESCAPE});
        WaitOrFail([] { return ReadLogs().find(L"no_such_folder_for_log") != std::wstring::npos; }, 5000,
                   L"ログに記録される");
        std::wstring logs = ReadLogs();
        LE_ASSERT_TRUE(logs.find(L"[WARN ] [Address]") != std::wstring::npos);
        // 起動の記録も残っている
        LE_ASSERT_TRUE(logs.find(L"[INFO ]") != std::wstring::npos);
    }

    // UI-37：選択中のタブの上の線の色。設定ファイルで指定した色で描かれ、設定画面の「既定に戻す」で Windows の強調色に戻る
    TEST_METHOD(UI37_TabLineColor) {
        le::Settings s = TestSettings();
        s.tabLineColor = 0xFF0000;
        WriteSettings(s);
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        // 選択中のタブ（1 つ目）の上端の画素の色
        auto lineColor = [&] {
            app.Activate();
            RECT r = RectOf(app.TabElement(L"Tab_0").Get());
            HDC dc = GetDC(nullptr);
            COLORREF c = GetPixel(dc, (r.left + r.right) / 2, r.top);
            ReleaseDC(nullptr, dc);
            return c;
        };
        WaitOrFail([&] { return lineColor() == RGB(255, 0, 0); }, 5000, L"選択中のタブの上の線が、設定の色（赤）で描かれる");

        HWND dlg = app.OpenSettings();
        HWND note = App::SettingsItem(dlg, kIdSetLineNote);
        LE_ASSERT_TRUE(WindowTextOf(note).find(L"#FF0000") != std::wstring::npos);
        // ［既定に戻す］はページの中にあるため、押した知らせはページ（ボタンの親）に送る
        HWND defaultButton = App::SettingsItem(dlg, kIdSetLineDefault);
        PostMessageW(GetParent(defaultButton), WM_COMMAND, MAKEWPARAM(kIdSetLineDefault, BN_CLICKED),
                     reinterpret_cast<LPARAM>(defaultButton));
        WaitOrFail([&] { return WindowTextOf(note).find(L"既定") != std::wstring::npos; }, 3000,
                   L"設定画面に「既定（Windows の強調色）」と表示される");
        App::CloseDialog(dlg, IDOK);
        WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
        LE_ASSERT_INT(-1, ReadSettings().tabLineColor);
        WaitOrFail([&] { return lineColor() == GetSysColor(COLOR_HIGHLIGHT); }, 5000, L"線が Windows の強調色に戻る");
    }

    // UI-39：設定画面の分類の切り替え。選んだページだけが表示され、ページ名も変わる。表示していないページの値も
    //        保存される。開き直すと最後に開いていたページが表示される
    TEST_METHOD(UI39_SettingsPages) {
        WriteSession({Nav(L"a")}, 0);
        App app;
        HWND dlg = app.OpenSettings();
        HWND title = GetDlgItem(dlg, kIdSetPageTitle);
        HWND cache = App::SettingsItem(dlg, kIdSetCache);
        HWND showUp = App::SettingsItem(dlg, kIdSetShowUp);
        LE_ASSERT_TRUE(title != nullptr && cache != nullptr && showUp != nullptr);
        auto onTab = [&] { return IsWindowVisible(cache) && !IsWindowVisible(showUp); };
        auto onView = [&] { return IsWindowVisible(showUp) && !IsWindowVisible(cache); };

        // 開いたときは「タブ」のページ
        LE_ASSERT_TRUE(onTab());
        LE_ASSERT_TRUE(WindowTextOf(title) == L"タブ");
        // 「表示」を選ぶ → 「タブ」に戻す
        App::SelectSettingsPage(dlg, kSetPageView);
        WaitOrFail(onView, 3000, L"「表示」のページに切り替わる");
        LE_ASSERT_TRUE(WindowTextOf(title) == L"表示");
        App::SelectSettingsPage(dlg, kSetPageTab);
        WaitOrFail(onTab, 3000, L"「タブ」のページに切り替わる");
        LE_ASSERT_TRUE(WindowTextOf(title) == L"タブ");

        // 「表示」を選んだ状態で、表示していない「タブ」のページの保持数を 20 にして OK
        App::SelectSettingsPage(dlg, kSetPageView);
        WaitOrFail(onView, 3000, L"「表示」のページに切り替わる");
        DWORD_PTR r = 0;
        SendMessageTimeoutW(cache, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(L"20"), SMTO_ABORTIFHUNG, 2000, &r);
        App::CloseDialog(dlg, IDOK);
        WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
        WaitOrFail([] { return ReadSettings().viewCacheCount == 20; }, 3000, L"表示していないページの値も保存される");

        // 開き直すと、最後に開いていた「表示」のページが表示される
        dlg = app.OpenSettings();
        LE_ASSERT_TRUE(WindowTextOf(GetDlgItem(dlg, kIdSetPageTitle)) == L"表示");
        LE_ASSERT_TRUE(IsWindowVisible(App::SettingsItem(dlg, kIdSetShowUp)) != FALSE);
        App::CloseDialog(dlg, IDCANCEL);
        WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
    }

    // UI-53：設定画面の「表示」のページのボタンで、Windows の「エクスプローラーのオプション」が開く（ETC-09）。
    //        開いた画面では何も変えずに閉じる（Windows の設定は変えない）
    TEST_METHOD(UI53_OpenExplorerOptions) {
        if (ExplorerOptionsWindow()) Assert::Fail(L"「エクスプローラーのオプション」を閉じてから実行してください");
        WriteSession({Nav(L"a")}, 0);
        App app;
        HWND dlg = app.OpenSettings();
        App::SelectSettingsPage(dlg, kSetPageView);
        HWND button = App::SettingsItem(dlg, kIdSetExplorerOptions);
        WaitOrFail([&] { return button && IsWindowVisible(button); }, 3000, L"「表示」のページにボタンが表示される");
        std::wstring note = WindowTextOf(App::SettingsItem(dlg, kIdSetExplorerNote));
        LE_ASSERT_TRUE(note.find(L"標準のエクスプローラーにも反映") != std::wstring::npos);
        LE_ASSERT_TRUE(note.find(L"LightExplorer には効かない項目") != std::wstring::npos);
        // ボタンはページの中にあるため、押した知らせはページ（ボタンの親）に送る
        PostMessageW(GetParent(button), WM_COMMAND, MAKEWPARAM(kIdSetExplorerOptions, BN_CLICKED),
                     reinterpret_cast<LPARAM>(button));
        WaitOrFail([] { return ExplorerOptionsWindow() != nullptr; }, 15000, L"「エクスプローラーのオプション」が開く");
        HWND options = ExplorerOptionsWindow();
        PostMessageW(options, WM_CLOSE, 0, 0);
        WaitOrFail([&] { return !IsWindow(options) || !IsWindowVisible(options); }, 5000, L"「エクスプローラーのオプション」が閉じる");
        LE_ASSERT_TRUE(IsWindowVisible(dlg) != FALSE);  // LightExplorer の設定画面は開いたまま
        App::CloseDialog(dlg, IDCANCEL);
        WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
    }

    // UI-44：戻る/進む履歴の復元（RST-07）：閉じて起動し直しても、戻る・進むで以前の場所へ移動できる。
    //        強制終了の 5 秒前までの移動も残る
    TEST_METHOD(UI44_BackForwardRestored) {
        WriteSession({Nav(L"")}, 0);
        {
            App app;
            GoTo(app, Nav(L"a"));
            GoTo(app, Nav(L"a\\b"));
            app.ClickControl(kIdBack);
            app.WaitLocation(Nav(L"a"));
            app.Close();
        }
        LE_ASSERT_TRUE(le::FileExists(TabHistoryPath()));
        {
            App app;
            app.WaitLocation(Nav(L"a"));
            WaitOrFail([&] { return Enabled(app, kIdBack) && Enabled(app, kIdForward); }, 5000,
                       L"起動し直しても、戻る・進むボタンが押せる");
            app.ClickControl(kIdBack);
            app.WaitLocation(Nav(L""));
            app.ClickControl(kIdForward);
            app.WaitLocation(Nav(L"a"));
            app.ClickControl(kIdForward);
            app.WaitLocation(Nav(L"a\\b"));
            WaitOrFail([&] { return !Enabled(app, kIdForward); }, 3000, L"最後まで進むと、進むボタンが押せなくなる");
            GoTo(app, Nav(L"a\\b\\c"));
            Sleep(5000);  // 戻る/進む履歴は、変化の 3 秒後に保存される
            app.Kill();
        }
        App app;
        app.WaitLocation(Nav(L"a\\b\\c"));
        WaitOrFail([&] { return Enabled(app, kIdBack); }, 5000, L"強制終了した後も、戻るボタンが押せる");
        app.ClickControl(kIdBack);
        app.WaitLocation(Nav(L"a\\b"));
    }

    // UI-45：エクスポート（ETC-08）：既定の選択（ウィンドウ以外）で書き出し、M16 が出る。ファイルに選んだ内容が入る
    TEST_METHOD(UI45_Export) {
        le::Settings s = TestSettings();
        s.tabLayout = le::TabLayout::SingleRow;
        WriteSettings(s);
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 1, {0});
        ResetWork();
        std::wstring path = P().work + L"\\export.ini";
        letest::GuardPath(path);
        App app;
        HWND dlg = PressTransferButton(app, kIdSetExport);
        HWND ex = app.WaitDialog([](HWND h) { return WindowTextOf(h) == L"エクスポート" && GetDlgItem(h, kIdTrSettings) != nullptr; }, 5000);
        LE_ASSERT_TRUE(ex != nullptr);
        for (int id : {kIdTrSettings, kIdTrTabs, kIdTrTabHistory, kIdTrAddrHistory}) LE_ASSERT_TRUE(Checked(ex, id));
        LE_ASSERT_FALSE(Checked(ex, kIdTrWindow));
        App::CloseDialog(ex, IDOK);
        ChooseFile(app, L"エクスポート先のファイル", path);
        HWND box = app.WaitDialog([](HWND h) { return App::MessageText(h).find(L"エクスポートしました") != std::wstring::npos; }, 10000);
        LE_ASSERT_TRUE(box != nullptr);
        App::CloseDialog(box);
        App::CloseDialog(dlg, IDCANCEL);

        le::TransferData d;
        le::LoadInfo info = le::LoadTransfer(path, &d);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(le::kTransferDefaultExport, d.contents);
        LE_ASSERT_TRUE(d.settings.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_INT(2, d.session.tabs.size());
        LE_ASSERT_TRUE(d.session.tabs[0].locked);
        LE_ASSERT_INT(1, d.session.activeIndex);
        LE_ASSERT_FALSE(d.session.window.valid);
    }

    // UI-46：インポート（ETC-08）：置き換えると起動し直してファイルのタブ・履歴・設定になる。追加すると今のタブの後ろに並ぶ
    TEST_METHOD(UI46_Import) {
        ResetWork();
        std::wstring path = P().work + L"\\import.ini";
        letest::GuardPath(path);
        le::TransferData d;
        d.settings = TestSettings();
        d.settings.tabLayout = le::TabLayout::SingleRow;
        le::TabSnapshot t1;
        t1.location = le::Location{Nav(L"a\\b\\c"), L"c", L""};
        t1.back.push_back(le::Location{Nav(L"a\\b"), L"b", L""});
        le::TabSnapshot t2;
        t2.location = le::Location{Nav(L"a"), L"a", L""};
        d.session.tabs = {t1, t2};
        d.session.activeIndex = 0;
        d.addressHistory.Add(le::Location{Nav(L"a\\b\\c"), L"c", L""});
        d.exportedAt = L"2026-12-21 15:30:00";
        d.appVersion = L"1.0.0";
        LE_ASSERT_TRUE(le::SaveTransfer(path, d, le::kTransferDefaultExport));
        WriteSession({Nav(L"")}, 0);

        DWORD pid = 0;
        {
            App app;
            pid = app.Pid();
            ImportFile(app, path, false);
            LE_ASSERT_TRUE(WaitForSingleObject(app.Process(), 15000) == WAIT_OBJECT_0);  // 起動し直すため、元の LightExplorer は終わる
        }
        std::unique_ptr<App> app2 = App::Attach(pid);
        app2->WaitTabCount(2);
        LE_ASSERT_STR(L"c,a", app2->TabNames());
        app2->WaitActive(0);
        app2->WaitLocation(Nav(L"a\\b\\c"));
        WaitOrFail([&] { return Enabled(*app2, kIdBack); }, 5000, L"戻る/進む履歴が読み込まれ、戻るボタンが押せる");
        LE_ASSERT_TRUE(ReadSettings().tabLayout == le::TabLayout::SingleRow);

        // もう一度、今の後ろに追加する
        DWORD pid2 = app2->Pid();
        ImportFile(*app2, path, true);
        LE_ASSERT_TRUE(WaitForSingleObject(app2->Process(), 15000) == WAIT_OBJECT_0);
        app2.reset();
        std::unique_ptr<App> app3 = App::Attach(pid2);
        app3->WaitTabCount(4);
        LE_ASSERT_STR(L"c,a,c,a", app3->TabNames());
        app3->WaitActive(0);
    }
};

}  // namespace LightExplorerUITests
