// UI テスト：移動（UI-14〜19）、アドレスバー（UI-20・21・42）、検索（UI-22・43）、ネットワーク（UI-32・38）
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {
void OpenByDoubleClick(App& app, const std::wstring& name, const std::wstring& expected) {
    app.ClickElement(app.WaitListItem(name).Get(), 0, true);
    app.WaitLocation(expected);
}

void SubmitAddress(App& app, const std::wstring& text) {
    app.Keys({VK_CONTROL, 'L'});
    WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
    app.Type(text);
    app.Keys({VK_RETURN});
}

// アドレスバーの履歴の一覧（表示中のときだけ。設計書 11.2：クラス名 LightExplorer.AddressHistory、持ち主はメイン ウィンドウ）
HWND HistoryPopup(const App& app) {
    for (HWND w = FindWindowExW(nullptr, nullptr, L"LightExplorer.AddressHistory", nullptr); w;
         w = FindWindowExW(nullptr, w, L"LightExplorer.AddressHistory", nullptr)) {
        if (GetWindow(w, GW_OWNER) == app.Main() && IsWindowVisible(w)) return w;
    }
    return nullptr;
}

// 一覧の各行（UI Automation のリストの項目。名前は表示している文字）
std::vector<Com<IUIAutomationElement>> HistoryRows(const App& app) {
    HWND popup = HistoryPopup(app);
    if (!popup) return {};
    return FindAllOfType(ElementOf(GetDlgItem(popup, kIdAddressHistory)).Get(), UIA_ListItemControlTypeId, TreeScope_Children);
}

// 一覧の行が expected の順に並んでいるか（大文字・小文字は区別しない）
bool HistoryIs(const App& app, const std::vector<std::wstring>& expected) {
    std::vector<Com<IUIAutomationElement>> rows = HistoryRows(app);
    if (rows.size() != expected.size()) return false;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (!le::IEquals(NameOf(rows[i].Get()), expected[i])) return false;
    }
    return true;
}

std::wstring HistoryText(const App& app) {
    std::wstring r;
    for (auto& e : HistoryRows(app)) r += (r.empty() ? L"" : L" | ") + NameOf(e.Get());
    return r;
}

// タブの左半分（上下の端を除く）に、×印の赤い画素があるか（画面から読み取る。上端の線の色に左右されないように上下を除く）
bool HasBadge(App& app, int index) {
    app.Activate();
    Sleep(300);  // 描き直しを待つ
    RECT r = RectOf(app.TabElement(le::Fmt(L"Tab_%d", index)).Get());
    int w = (r.right - r.left) / 2, h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return false;
    HDC screen = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(screen);
    HBITMAP bmp = CreateCompatibleBitmap(screen, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    BitBlt(mem, 0, 0, w, h, screen, r.left, r.top, SRCCOPY);
    int red = 0;
    for (int y = h / 4; y < h - h / 4; ++y) {
        for (int x = 0; x < w; ++x) {
            COLORREF c = GetPixel(mem, x, y);
            if (GetRValue(c) >= 160 && GetGValue(c) <= 90 && GetBValue(c) <= 90) ++red;
        }
    }
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
    return red >= 4;
}
}  // namespace

TEST_CLASS(UiNavigationTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-14：ファイル一覧でフォルダをダブルクリック → 同じタブで移動し、戻るボタンが押せる
    TEST_METHOD(UI14_DoubleClickFolder) {
        WriteSession({Nav(L"")}, 0);
        App app;
        LE_ASSERT_FALSE(IsWindowEnabled(app.Control(kIdBack)) != FALSE);
        OpenByDoubleClick(app, L"a", Nav(L"a"));
        LE_ASSERT_INT(1, app.Tabs().size());
        WaitOrFail([&] { return IsWindowEnabled(app.Control(kIdBack)) != FALSE; }, 3000, L"戻るボタンが押せる");
    }

    // UI-15：戻る・進む（ボタン、Alt+←／→、Backspace）
    TEST_METHOD(UI15_BackForward) {
        WriteSession({Nav(L"")}, 0);
        App app;
        OpenByDoubleClick(app, L"a", Nav(L"a"));
        OpenByDoubleClick(app, L"b", Nav(L"a\\b"));
        app.ClickControl(kIdBack);
        app.WaitLocation(Nav(L"a"));
        app.Keys({VK_MENU, VK_LEFT});
        app.WaitLocation(Nav(L""));
        LE_ASSERT_FALSE(IsWindowEnabled(app.Control(kIdBack)) != FALSE);
        app.Keys({VK_MENU, VK_RIGHT});
        app.WaitLocation(Nav(L"a"));
        app.ClickControl(kIdForward);
        app.WaitLocation(Nav(L"a\\b"));
        LE_ASSERT_FALSE(IsWindowEnabled(app.Control(kIdForward)) != FALSE);
        // Backspace（ファイル一覧にフォーカスがあるとき）
        app.ClickElement(app.WaitListItem(L"c").Get());
        app.Keys({VK_BACK});
        app.WaitLocation(Nav(L"a"));
    }

    // UI-16：上へ（ボタン、Alt+↑）
    TEST_METHOD(UI16_Up) {
        WriteSession({Nav(L"a\\b")}, 0);
        App app;
        app.ClickControl(kIdUp);
        app.WaitLocation(Nav(L"a"));
        app.Keys({VK_MENU, VK_UP});
        app.WaitLocation(Nav(L""));
        // 上へも履歴に積まれる
        app.ClickControl(kIdBack);
        app.WaitLocation(Nav(L"a"));
    }

    // UI-17：設定で「上へ」ボタンを非表示にする → ボタンが消え、右の部品が左に詰まる
    TEST_METHOD(UI17_HideUpButton) {
        WriteSession({Nav(L"a")}, 0);
        POINT upPos{};
        {
            App app;
            LE_ASSERT_TRUE(IsWindowVisible(app.Control(kIdUp)) != FALSE);
            RECT r;
            GetWindowRect(app.Control(kIdUp), &r);
            upPos = POINT{r.left, r.top};
            ScreenToClient(app.Main(), &upPos);
            // 設定画面で「上へ」ボタンを表示しないにする
            HWND dlg = app.OpenSettings();
            SendMessageW(App::SettingsItem(dlg, kIdSetShowUp), BM_SETCHECK, BST_UNCHECKED, 0);
            App::CloseDialog(dlg, IDOK);
            WaitOrFail([&] { return !IsWindowVisible(app.Control(kIdUp)); }, 3000, L"上へボタンが消える");
            RECT rr;
            GetWindowRect(app.Control(kIdRefresh), &rr);
            POINT refreshPos{rr.left, rr.top};
            ScreenToClient(app.Main(), &refreshPos);
            LE_ASSERT_INT(upPos.x, refreshPos.x);  // 更新ボタンが、上へボタンのあった位置に詰まる
            LE_ASSERT_FALSE(ReadSettings().showUpButton);
            app.Close();
        }
        // 起動し直しても非表示のまま
        App app;
        LE_ASSERT_FALSE(IsWindowVisible(app.Control(kIdUp)) != FALSE);
    }

    // UI-18：更新（ボタン、F5）。追加したファイルが表示される
    TEST_METHOD(UI18_Refresh) {
        ResetWork();
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        letest::WriteBytes(P().work + L"\\added_by_f5.txt", "x");
        app.Keys({VK_F5});
        app.WaitListItem(L"added_by_f5", 10000, true);
        letest::WriteBytes(P().work + L"\\added_by_button.txt", "x");
        app.ClickControl(kIdRefresh);
        app.WaitListItem(L"added_by_button", 10000, true);
        app.WaitLocation(P().work);
    }

    // UI-19：パンくずの階層をクリック → その階層へ移動する
    TEST_METHOD(UI19_Breadcrumb) {
        WriteSession({Nav(L"a\\b\\c")}, 0);
        App app;
        Com<IUIAutomationElement> crumb;
        WaitOrFail(
            [&] {
                crumb = FindByName(ElementOf(app.Control(kIdAddress)).Get(), UIA_ButtonControlTypeId, L"a", false,
                                   TreeScope_Children);
                return static_cast<bool>(crumb);
            },
            5000, L"パンくずに「a」が表示される");
        app.ClickElement(crumb.Get());
        app.WaitLocation(Nav(L"a"));
        // 戻ると元の場所
        app.ClickControl(kIdBack);
        app.WaitLocation(Nav(L"a\\b\\c"));
    }

    // UI-20：編集モード（空白部分のクリック、Ctrl+L、Alt+D）→ パス、引用符付きのパス、環境変数
    TEST_METHOD(UI20_AddressInput) {
        WriteSession({Nav(L"")}, 0);
        App app;
        RECT r;
        GetWindowRect(app.Control(kIdAddress), &r);
        app.ClickAt(POINT{r.right - 8, (r.top + r.bottom) / 2});  // 空白部分（右端）
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"空白部分のクリックで編集モードになる");
        app.Keys({VK_ESCAPE});
        WaitOrFail([&] { return !app.IsEditingAddress(); }, 3000, L"Esc で編集モードが終わる");

        SubmitAddress(app, Nav(L"a"));
        app.WaitLocation(Nav(L"a"));

        app.Keys({VK_MENU, 'D'});
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"Alt+D で編集モードになる");
        app.Type(L"  \"" + Nav(L"a\\b") + L"\"  ");
        app.Keys({VK_RETURN});
        app.WaitLocation(Nav(L"a\\b"));

        SubmitAddress(app, L"%LE_UITEST_NAV%\\a\\b\\c");
        app.WaitLocation(Nav(L"a\\b\\c"));
        LE_ASSERT_FALSE(app.IsEditingAddress());
    }

    // UI-21：存在しないパスを入力 → M03 が出て編集モードのまま／Esc で取り消し
    TEST_METHOD(UI21_AddressNotFound) {
        WriteSession({Nav(L"")}, 0);
        App app;
        std::wstring bad = Nav(L"no_such_folder");
        SubmitAddress(app, bad);
        HWND box = app.WaitMessageBox(10000);
        LE_ASSERT_TRUE(box != nullptr);
        LE_ASSERT_TRUE(App::MessageText(box).find(L"が見つかりません") != std::wstring::npos);
        App::CloseDialog(box);
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"編集モードのまま");
        LE_ASSERT_STR(bad, WindowTextOf(app.AddressEdit()));  // 入力した文字は残る
        app.Keys({VK_ESCAPE});
        WaitOrFail([&] { return !app.IsEditingAddress(); }, 3000, L"Esc でパンくず表示に戻る");
        app.WaitLocation(Nav(L""));
    }

    // UI-22：ファイル名の一部で検索 → 下の階層を含めて該当するファイルが出る。戻るで元のフォルダ
    TEST_METHOD(UI22_Search) {
        WriteSession({Nav(L"")}, 0);
        App app;
        app.ClickControl(kIdSearch);
        app.Type(L"report");
        app.Keys({VK_RETURN});
        // 検索は Windows の索引を使うため、結果が出るまで時間がかかることがある
        app.WaitListItem(L"report_2026", 60000, true);
        app.WaitListItem(L"report_old", 60000, true);
        LE_ASSERT_FALSE(static_cast<bool>(FindByName(ElementOf(app.ActiveViewHost()).Get(), UIA_ListItemControlTypeId, L"memo", true)));
        app.ClickControl(kIdBack);
        app.WaitListItem(L"a", 10000);
        app.WaitLocation(Nav(L""));
    }

    // UI-32：接続できないネットワーク上の場所（この PC の存在しない共有名）→ 応答なしにならず、メッセージが出る
    TEST_METHOD(UI32_UnreachableNetwork) {
        WriteSession({Nav(L"")}, 0);
        App app;
        SubmitAddress(app, L"\\\\localhost\\LightExplorerTestNoShare$");
        bool shown = false;
        ULONGLONG end = GetTickCount64() + 90000;
        while (GetTickCount64() < end) {
            LE_ASSERT_TRUE(app.Responsive(2000));  // 画面が応答し続ける
            HWND notice = app.Control(kIdNotice);
            std::wstring text = app.ControlText(kIdNotice);
            if (IsWindowVisible(notice) && (text.find(L"接続できません") != std::wstring::npos ||
                                            text.find(L"見つかりません") != std::wstring::npos)) {
                shown = true;  // M02（「接続しています…」の表示の後に出る）
                break;
            }
            if (HWND box = app.WaitMessageBox(10)) {
                shown = true;
                App::CloseDialog(box);
                break;
            }
            Sleep(500);
        }
        LE_ASSERT_TRUE(shown);
        LE_ASSERT_TRUE(app.Responsive());
    }

    // UI-38：接続できないタブの×印（TAB-12）。選択していないネットワーク上のタブ（この PC の存在しない共有名）に、
    // 起動後の接続の確認で赤い×印が付く（ローカルのタブには付かない）。選ぶとお知らせ（M02）が出て、×印はそのまま。
    // そのタブでローカルのフォルダへ移動すると、×印が消える
    TEST_METHOD(UI38_OfflineTabMark) {
        const std::wstring unreachable = L"\\\\localhost\\LightExplorerTestNoShare$";
        WriteSession({Nav(L"a"), unreachable}, 0);
        App app;
        auto status = [&](size_t i) {
            std::vector<TabInfo> tabs = app.Tabs();
            return i < tabs.size() ? tabs[i].status : std::wstring();
        };
        WaitOrFail([&] { return status(1).find(L"接続できません") != std::wstring::npos; }, 60000,
                   L"選択していないネットワーク上のタブに×印が付く");
        LE_ASSERT_STR(L"", status(0));
        LE_ASSERT_TRUE(app.Responsive());
        LE_ASSERT_TRUE(HasBadge(app, 1));
        LE_ASSERT_FALSE(HasBadge(app, 0));

        // 選ぶと、お知らせ（M02）が出る。×印はそのまま
        app.ClickElement(app.TabElement(L"Tab_1").Get());
        app.WaitActive(1);
        WaitOrFail([&] {
            return IsWindowVisible(app.Control(kIdNotice)) &&
                   app.ControlText(kIdNotice).find(L"接続できません") != std::wstring::npos;
        }, 60000, L"お知らせ（M02）が出る");
        LE_ASSERT_TRUE(status(1).find(L"接続できません") != std::wstring::npos);
        LE_ASSERT_TRUE(HasBadge(app, 1));

        // そのタブでローカルのフォルダへ移動すると、×印が消える
        SubmitAddress(app, Nav(L"a\\b"));
        app.WaitLocation(Nav(L"a\\b"));
        WaitOrFail([&] { return status(1).empty(); }, 5000, L"×印が消える");
        LE_ASSERT_FALSE(HasBadge(app, 1));
    }

    // UI-42：アドレスバーの履歴の一覧（NAV-09）：記録（新しい順）、絞り込み、クリックで移動、起動し直しても残る、
    // Esc は一覧を先に閉じる、設定でオフにすると出ない
    TEST_METHOD(UI42_AddressHistory) {
        std::wstring t01 = Nav(L"tabs\\t01"), t02 = Nav(L"tabs\\t02");
        WriteSession({Nav(L"")}, 0);
        {
            App app;
            SubmitAddress(app, t01);
            app.WaitLocation(t01);
            SubmitAddress(app, t02);
            app.WaitLocation(t02);
            // 編集モードにすると一覧が出る。移動した場所が新しい順に並ぶ（起動時に表示した場所は記録されない）
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress() && HistoryPopup(app) != nullptr; }, 3000, L"Ctrl+L で履歴の一覧が出る");
            WaitOrFail([&] { return HistoryIs(app, {t02, t01}); }, 3000, L"一覧に t02・t01 の順に並ぶ");
            // 入力した文字で絞り込む
            app.Type(t01);
            if (!WaitFor([&] { return HistoryIs(app, {t01}); }, 3000)) {
                Assert::Fail((L"t01 だけに絞り込まれません（今：" + HistoryText(app) + L"）").c_str());
            }
            // 行をクリックすると、その場所へ移動し、一覧が閉じて編集モードが終わる
            std::vector<Com<IUIAutomationElement>> rows = HistoryRows(app);
            LE_ASSERT_INT(1, rows.size());
            app.ClickElement(rows[0].Get());
            app.WaitLocation(t01);
            WaitOrFail([&] { return !app.IsEditingAddress() && HistoryPopup(app) == nullptr; }, 3000, L"一覧が閉じ、編集モードが終わる");
            app.Close();
        }
        {
            // 起動し直しても履歴が残る（t01 へもう一度移動したため、t01 が先頭）
            App app;
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return HistoryPopup(app) != nullptr; }, 3000, L"起動し直しても一覧が出る");
            if (!WaitFor([&] { return HistoryIs(app, {t01, t02}); }, 3000)) {
                Assert::Fail((L"一覧が t01・t02 の順になりません（今：" + HistoryText(app) + L"）").c_str());
            }
            // 1 回目の Esc は一覧だけを閉じる。2 回目で編集モードが終わる
            app.Keys({VK_ESCAPE});
            WaitOrFail([&] { return HistoryPopup(app) == nullptr; }, 3000, L"1 回目の Esc で一覧が閉じる");
            LE_ASSERT_TRUE(app.IsEditingAddress());
            app.Keys({VK_ESCAPE});
            WaitOrFail([&] { return !app.IsEditingAddress(); }, 3000, L"2 回目の Esc で編集モードが終わる");
            app.Close();
        }
        {
            // 設定でオフにすると、編集モードにしても一覧は出ない
            le::Settings s = TestSettings();
            s.addressHistoryDropdown = false;
            WriteSettings(s);
            App app;
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"Ctrl+L で編集モードになる");
            Sleep(1000);
            LE_ASSERT_TRUE(HistoryPopup(app) == nullptr);
            app.Keys({VK_ESCAPE});
        }
    }

    // UI-43：検索ボックスの「×」（NAV-10）：文字を入力して「×」を押す → 文字が消え、フォーカスは検索ボックスのまま
    TEST_METHOD(UI43_SearchClearButton) {
        WriteSession({Nav(L"")}, 0);
        App app;
        HWND box = app.Control(kIdSearch);
        app.ClickControl(kIdSearch);
        app.Type(L"report");
        WaitOrFail([&] { return WindowTextOf(box) == L"report"; }, 3000, L"検索ボックスに文字が入る");
        // 「×」の中心：検索ボックスの右端から「1 px＋(2＋24＋12) px×拡大率」（拡大率は検索ボックスの高さ 28 px から求める。設計書 11.2）
        RECT r;
        GetWindowRect(box, &r);
        double scale = (r.bottom - r.top) / 28.0;
        POINT pt{r.right - 1 - static_cast<LONG>((2 + 24 + 12) * scale + 0.5), (r.top + r.bottom) / 2};
        app.ClickAt(pt);
        WaitOrFail([&] { return WindowTextOf(box).empty(); }, 3000, L"「×」で文字が消える");
        LE_ASSERT_STR(L"Edit", app.FocusedClass());  // 検索ボックス（アドレスバーの入力欄は隠れている）
        LE_ASSERT_FALSE(app.IsEditingAddress());
        app.WaitLocation(Nav(L""));  // 表示中のフォルダは変わらない
    }
};

}  // namespace LightExplorerUITests
