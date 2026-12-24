// UI テスト：タブ（UI-04〜13、1 段の表示 UI-40、他のタブを閉じる UI-41）
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {
std::vector<std::wstring> TabFolders(int count) {
    std::vector<std::wstring> v;
    for (int i = 1; i <= count; ++i) v.push_back(Nav(le::Fmt(L"tabs\\t%02d", i)));
    return v;
}

// マウスホイールを回す（delta：奥に回すと正、手前に回すと負）
void Wheel(App& app, POINT screenPt, int delta) {
    app.MoveMouse(screenPt);
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = static_cast<DWORD>(delta);
    SendInput(1, &in, sizeof(INPUT));
    Sleep(300);
}

int RowCount(const std::vector<TabInfo>& tabs) {
    std::vector<LONG> tops;
    for (const auto& t : tabs) {
        if (std::find(tops.begin(), tops.end(), t.rect.top) == tops.end()) tops.push_back(t.rect.top);
    }
    return static_cast<int>(tops.size());
}
}  // namespace

TEST_CLASS(UiTabTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-04：「+」ボタン、Ctrl+T → 現在のフォルダの新しいタブが末尾に追加され、選択される
    TEST_METHOD(UI04_NewTab) {
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        app.ClickElement(app.TabElement(L"NewTabButton").Get());
        app.WaitTabCount(3);
        app.WaitActive(2);
        LE_ASSERT_STR(L"a,b,a", app.TabNames());
        app.WaitLocation(Nav(L"a"));
        app.ClickElement(app.TabElement(L"Tab_1").Get());
        app.WaitActive(1);
        app.Keys({VK_CONTROL, 'T'});
        app.WaitTabCount(4);
        app.WaitActive(3);
        LE_ASSERT_STR(L"a,b,a,b", app.TabNames());
    }

    // UI-05：設定で「新しいタブで開くフォルダ」を指定したフォルダにする
    // （「PC」を開く設定は、ネットワーク ドライブが一覧に出るため手動で確かめる）
    TEST_METHOD(UI05_NewTabCustomFolder) {
        le::Settings s = TestSettings();
        s.newTabFolder = le::NewTabFolder::Custom;
        s.newTabCustomPath = Nav(L"a\\b\\c");
        WriteSettings(s);
        WriteSession({Nav(L"a")}, 0);
        App app;
        app.Keys({VK_CONTROL, 'T'});
        app.WaitTabCount(2);
        app.WaitActive(1);
        app.WaitLocation(Nav(L"a\\b\\c"));
        LE_ASSERT_STR(L"a,c", app.TabNames());
    }

    // UI-06：閉じるボタン、中クリック、Ctrl+W
    TEST_METHOD(UI06_CloseTab) {
        WriteSession({Nav(L"a"), Nav(L"a\\b"), Nav(L"a\\b\\c"), Nav(L"")}, 0);
        App app;
        app.ClickElement(app.TabElement(L"TabClose_0").Get());
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"b,c,nav", app.TabNames());
        app.WaitActive(0);  // 右隣が選択される
        app.ClickElement(app.TabElement(L"Tab_1").Get(), 2);  // 中クリック
        app.WaitTabCount(2);
        LE_ASSERT_STR(L"b,nav", app.TabNames());
        app.Keys({VK_CONTROL, 'W'});
        app.WaitTabCount(1);
        LE_ASSERT_STR(L"nav", app.TabNames());
    }

    // UI-07：最後の 1 タブ、ロック中のタブは閉じない
    TEST_METHOD(UI07_CannotCloseLastOrLocked) {
        WriteSession({Nav(L"a")}, 0);
        {
            App app;
            app.Keys({VK_CONTROL, 'W'});
            Sleep(800);
            LE_ASSERT_INT(1, app.Tabs().size());
            app.ClickElement(app.TabElement(L"Tab_0").Get(), 2);
            Sleep(800);
            LE_ASSERT_INT(1, app.Tabs().size());
            app.Close();
        }
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0, {0});
        App app;
        LE_ASSERT_FALSE(static_cast<bool>(app.TabElement(L"TabClose_0")));  // ロック中のタブには閉じるボタンがない
        app.Keys({VK_CONTROL, 'W'});
        Sleep(800);
        app.ClickElement(app.TabElement(L"Tab_0").Get(), 2);
        Sleep(800);
        LE_ASSERT_STR(L"a,b", app.TabNames());
        LE_ASSERT_TRUE(app.Tabs()[0].locked);
    }

    // UI-08：タブをドラッグして別の位置（同じ段、別の段）へ
    TEST_METHOD(UI08_DragToReorder) {
        WriteSession({Nav(L"a"), Nav(L"a\\b"), Nav(L"a\\b\\c")}, 0);
        {
            App app;
            std::vector<TabInfo> t = app.Tabs();
            POINT to{t[2].rect.right - 6, (t[2].rect.top + t[2].rect.bottom) / 2};  // 右端のタブの右側
            app.Drag(Center(t[0].rect), to);
            WaitOrFail([&] { return app.TabNames() == L"b,c,a"; }, 3000, L"並びが b,c,a になる");
            app.Close();
        }
        // 別の段：20 タブで 2 段以上にし、1 段目の先頭のタブを 2 段目の 2 つ目のタブの左側へ
        WriteSession(TabFolders(20), 0);
        App app;
        std::vector<TabInfo> t = app.Tabs();
        LE_ASSERT_TRUE(RowCount(t) >= 2);
        size_t k = 0;
        while (k < t.size() && t[k].rect.top == t[0].rect.top) ++k;  // 2 段目の先頭
        LE_ASSERT_TRUE(k + 1 < t.size() && t[k + 1].rect.top == t[k].rect.top);
        POINT to{t[k + 1].rect.left + 6, (t[k + 1].rect.top + t[k + 1].rect.bottom) / 2};
        std::wstring moved = t[0].name;
        std::wstring before = t[k + 1].name;
        app.Drag(Center(t[0].rect), to);
        WaitOrFail(
            [&] {
                std::vector<TabInfo> n = app.Tabs();
                return n.size() == t.size() && n[k].name == moved && n[k + 1].name == before;
            },
            3000, L"1 段目の先頭のタブが 2 段目に移る");
    }

    // UI-09：右クリックメニューの「複製」「ロック」「閉じたタブを開き直す」、Ctrl+Shift+T
    TEST_METHOD(UI09_ContextMenu) {
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        app.ClickElement(app.TabElement(L"Tab_0").Get(), 1);
        app.ChooseMenuItem(L"複製");
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"a,a,b", app.TabNames());

        app.ClickElement(app.TabElement(L"Tab_0").Get(), 1);
        app.ChooseMenuItem(L"ロック");
        WaitOrFail([&] { return app.Tabs()[0].locked; }, 3000, L"ロックされる");
        app.ClickElement(app.TabElement(L"Tab_0").Get(), 1);
        app.ChooseMenuItem(L"ロックを解除");
        WaitOrFail([&] { return !app.Tabs()[0].locked; }, 3000, L"ロックが外れる");

        app.ClickElement(app.TabElement(L"Tab_2").Get());
        app.WaitActive(2);
        app.Keys({VK_CONTROL, 'W'});
        app.WaitTabCount(2);
        app.ClickElement(app.TabElement(L"Tab_0").Get(), 1);
        app.ChooseMenuItem(L"閉じたタブを開き直す");
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"a,a,b", app.TabNames());
        app.WaitActive(2);

        app.Keys({VK_CONTROL, 'W'});
        app.WaitTabCount(2);
        app.Keys({VK_CONTROL, VK_SHIFT, 'T'});
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"a,a,b", app.TabNames());
    }

    // UI-10：ロック中のタブで、ダブルクリック・アドレスバー・上へ・戻る → 新しいタブで開く
    TEST_METHOD(UI10_LockedTabOpensNewTab) {
        WriteSession({Nav(L"a")}, 0, {0});
        App app;
        // ファイル一覧のダブルクリック
        app.ClickElement(app.WaitListItem(L"b").Get(), 0, true);
        app.WaitTabCount(2);
        app.WaitActive(1);
        app.WaitLocation(Nav(L"a\\b"));
        LE_ASSERT_STR(L"a,b", app.TabNames());
        LE_ASSERT_TRUE(app.Tabs()[0].locked);
        // アドレスバー
        app.ClickElement(app.TabElement(L"Tab_0").Get());
        app.WaitLocation(Nav(L"a"));
        app.Keys({VK_CONTROL, 'L'});
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
        app.Type(Nav(L"a\\b\\c"));
        app.Keys({VK_RETURN});
        app.WaitTabCount(3);
        app.WaitActive(1);
        app.WaitLocation(Nav(L"a\\b\\c"));
        LE_ASSERT_STR(L"a,c,b", app.TabNames());
        // 上へ
        app.ClickElement(app.TabElement(L"Tab_0").Get());
        app.WaitLocation(Nav(L"a"));
        app.ClickControl(kIdUp);
        app.WaitTabCount(4);
        app.WaitActive(1);
        app.WaitLocation(Nav(L""));
        LE_ASSERT_STR(L"a,nav,c,b", app.TabNames());
        // 戻る：履歴のあるタブ（b。a から複製されたので「戻る」に a がある）をロックして戻る
        app.ClickElement(app.TabElement(L"Tab_3").Get());
        app.WaitLocation(Nav(L"a\\b"));
        WaitOrFail([&] { return IsWindowEnabled(app.Control(kIdBack)) != FALSE; }, 3000, L"戻るボタンが押せる");
        app.ClickElement(app.TabElement(L"Tab_3").Get(), 1);
        app.ChooseMenuItem(L"ロック");
        WaitOrFail([&] { return app.Tabs()[3].locked; }, 3000, L"ロックされる");
        app.ClickControl(kIdBack);
        app.WaitTabCount(5);
        app.WaitActive(4);
        app.WaitLocation(Nav(L"a"));
        LE_ASSERT_STR(L"a,nav,c,b,a", app.TabNames());
        // ロック中のタブは元の場所のまま
        app.ClickElement(app.TabElement(L"Tab_0").Get());
        app.WaitLocation(Nav(L"a"));
        app.ClickElement(app.TabElement(L"Tab_3").Get());
        app.WaitLocation(Nav(L"a\\b"));
    }

    // UI-11：タブを 30 個開く → 複数段に折り返し、すべてのタブを選択できる
    TEST_METHOD(UI11_ThirtyTabs) {
        WriteSession(TabFolders(30), 0);
        App app;
        app.WaitTabCount(30);
        std::vector<TabInfo> t = app.Tabs();
        LE_ASSERT_TRUE(RowCount(t) >= 2);
        for (size_t i = 0; i < t.size(); ++i) {
            // 位置はクリックの直前に取り直す
            Com<IUIAutomationElement> tab = app.TabElement(le::Fmt(L"Tab_%u", static_cast<unsigned>(i)));
            app.ClickElement(tab.Get());
            if (!WaitFor([&] { return app.ActiveIndex() == static_cast<int>(i); }, 3000)) {
                // 読み込み中のクリックが効かなかった場合の記録（もう一度クリックして続ける）
                Logger::WriteMessage(le::Fmt(L"UI-11：%u 番目のタブは 1 回目のクリックで選択されませんでした（再クリック）",
                                             static_cast<unsigned>(i)).c_str());
                app.ClickElement(app.TabElement(le::Fmt(L"Tab_%u", static_cast<unsigned>(i))).Get());
                app.WaitActive(static_cast<int>(i));
            }
        }
        app.WaitLocation(Nav(L"tabs\\t30"));
    }

    // UI-12：タブにマウスを乗せる → ツールチップにフルパスが出る
    TEST_METHOD(UI12_Tooltip) {
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        RECT r = app.Tabs()[1].rect;
        app.MoveMouse(POINT{r.left + 10, (r.top + r.bottom) / 2});
        Sleep(100);
        app.MoveMouse(Center(r));
        std::wstring expected = Nav(L"a\\b");
        WaitOrFail(
            [&] {
                HWND tip = nullptr;
                while ((tip = FindWindowExW(nullptr, tip, L"tooltips_class32", nullptr)) != nullptr) {
                    DWORD pid = 0;
                    GetWindowThreadProcessId(tip, &pid);
                    if (pid != app.Pid() || !IsWindowVisible(tip)) continue;
                    if (NameOf(ElementOf(tip).Get()) == expected) return true;
                }
                return false;
            },
            5000, L"ツールチップにフルパスが出る");
    }

    // UI-13：Ctrl+Tab、Ctrl+Shift+Tab、Ctrl+1〜9
    TEST_METHOD(UI13_TabShortcuts) {
        WriteSession({Nav(L"a"), Nav(L"a\\b"), Nav(L"a\\b\\c"), Nav(L"")}, 0);
        App app;
        app.Keys({VK_CONTROL, VK_TAB});
        app.WaitActive(1);
        app.Keys({VK_CONTROL, VK_SHIFT, VK_TAB});
        app.WaitActive(0);
        app.Keys({VK_CONTROL, VK_SHIFT, VK_TAB});
        app.WaitActive(3);  // 先頭から前へは末尾
        app.Keys({VK_CONTROL, '3'});
        app.WaitActive(2);
        app.Keys({VK_CONTROL, '9'});
        app.WaitActive(3);  // Ctrl+9 は最後のタブ
        app.Keys({VK_CONTROL, '1'});
        app.WaitActive(0);
    }

    // UI-40：タブの表示方法を 1 段（SingleRow）にして 30 タブで起動 → 1 段で表示され、左右のスクロールボタンとタブの一覧ボタンが出る。
    //        Ctrl+9 で最後のタブが見える位置まで動く。左のスクロールボタン・ホイール・タブの一覧で操作できる
    TEST_METHOD(UI40_SingleRowScroll) {
        le::Settings s = TestSettings();
        s.tabLayout = le::TabLayout::SingleRow;
        WriteSettings(s);
        WriteSession(TabFolders(30), 0);
        App app;
        app.WaitTabCount(30);
        auto rectOf = [&](int i) {
            std::vector<TabInfo> t = app.Tabs();
            return static_cast<size_t>(i) < t.size() ? t[static_cast<size_t>(i)].rect : RECT{};
        };
        auto visible = [&](int i) {
            RECT r = rectOf(i);
            return r.right > r.left;
        };
        // 1 段の高さ（タブ 1 つ分と余白）になる
        RECT bar;
        GetWindowRect(app.Control(kIdTabBar), &bar);
        RECT first = rectOf(0);
        LE_ASSERT_TRUE(bar.bottom - bar.top < (first.bottom - first.top) * 2);
        // 左右のスクロールボタンとタブの一覧ボタンが出る。最初は 1 つ目のタブが見え、最後のタブは表示範囲の外
        LE_ASSERT_TRUE(app.TabElement(L"TabScrollLeft").Get() != nullptr);
        LE_ASSERT_TRUE(app.TabElement(L"TabScrollRight").Get() != nullptr);
        LE_ASSERT_TRUE(app.TabElement(L"TabListButton").Get() != nullptr);
        LE_ASSERT_TRUE(visible(0));
        LE_ASSERT_FALSE(visible(29));

        // Ctrl+9：最後のタブが選択され、見える位置まで動く
        app.Keys({VK_CONTROL, '9'});
        app.WaitActive(29);
        WaitOrFail([&] { return visible(29) && !visible(0); }, 3000, L"最後のタブが見える位置まで動く");

        // 左のスクロールボタン：左へ動く（最後のタブが右へずれるか、表示範囲の外へ出る）
        RECT before = rectOf(29);
        app.ClickElement(app.TabElement(L"TabScrollLeft").Get());
        WaitOrFail([&] { return !visible(29) || rectOf(29).left > before.left; }, 3000, L"左のスクロールボタンで左へ動く");

        // ホイール（手前に回す）：右へ動く（最後のタブが左へずれるか、見えるようになる）
        RECT afterLeft = rectOf(29);
        bool wasVisible = afterLeft.right > afterLeft.left;
        Wheel(app, POINT{(bar.left + bar.right) / 2, (bar.top + bar.bottom) / 2}, -WHEEL_DELTA);
        WaitOrFail([&] { return visible(29) && (!wasVisible || rectOf(29).left < afterLeft.left); }, 3000,
                   L"ホイールで右へ動く");

        // タブの一覧：メニューに 30 個のタブが並び、選んだタブ（t05）が選択されて見える位置まで動く
        app.ClickElement(app.TabElement(L"TabListButton").Get());
        app.WaitMenu(5000);
        WaitOrFail([&] { return app.MenuItemCount() == 30; }, 3000, L"タブの一覧のメニューに 30 個のタブが並ぶ");
        app.ChooseMenuItem(L"t05");
        app.WaitActive(4);
        WaitOrFail([&] { return visible(4); }, 3000, L"選んだタブが見える位置まで動く");
    }

    // UI-41：右クリックメニューの「他のタブを閉じる」。5 タブ（2 つ目をロック）で 4 つ目を右クリック → 確認（M14）で［いいえ］なら閉じない。
    //        ［はい］ならロック中のタブ（t02）と右クリックしたタブ（t04）だけが残り、t04 が選択される。閉じたタブは開き直せる
    TEST_METHOD(UI41_CloseOtherTabs) {
        WriteSession(TabFolders(5), 0, {1});
        App app;
        app.WaitTabCount(5);
        auto closeOthers = [&] {
            app.ClickElement(app.TabElement(L"Tab_3").Get(), 1);
            app.ChooseMenuItem(L"他のタブを閉じる");
            HWND box = app.WaitMessageBox(5000);
            LE_ASSERT_TRUE(box != nullptr);
            return box;
        };
        HWND box = closeOthers();
        std::wstring text = App::MessageText(box);
        LE_ASSERT_TRUE(text.find(L"3 個のタブ") != std::wstring::npos);
        LE_ASSERT_TRUE(text.find(L"ロック中のタブ（1 個）は閉じません") != std::wstring::npos);
        App::CloseDialog(box, IDNO);
        Sleep(500);
        LE_ASSERT_INT(5, app.Tabs().size());  // ［いいえ］では閉じない

        box = closeOthers();
        App::CloseDialog(box, IDYES);
        app.WaitTabCount(2);
        LE_ASSERT_STR(L"t02,t04", app.TabNames());
        LE_ASSERT_TRUE(app.Tabs()[0].locked);
        app.WaitActive(1);
        app.WaitLocation(Nav(L"tabs\\t04"));
        // 閉じたタブを開き直せる
        app.Keys({VK_CONTROL, VK_SHIFT, 'T'});
        app.WaitTabCount(3);
    }
};

}  // namespace LightExplorerUITests
