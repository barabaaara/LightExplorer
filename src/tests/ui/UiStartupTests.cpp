// UI テスト：起動・復元（UI-01〜03）、多重起動（UI-27）、壊れたタブ情報（UI-31）
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

TEST_CLASS(UiStartupTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-01：保存したタブ情報（3 タブ、うち 1 つはロック）で起動
    TEST_METHOD(UI01_RestoreTabs) {
        WriteSession({Nav(L"a"), Nav(L"a\\b"), Nav(L"a\\b\\c")}, 1, {1});
        App app;
        app.WaitTabCount(3);
        LE_ASSERT_STR(L"a,b,c", app.TabNames());
        std::vector<TabInfo> t = app.Tabs();
        LE_ASSERT_TRUE(t[1].selected);
        LE_ASSERT_FALSE(t[0].locked);
        LE_ASSERT_TRUE(t[1].locked);
        LE_ASSERT_FALSE(t[2].locked);
        app.WaitLocation(Nav(L"a\\b"));
    }

    // UI-02：存在しないフォルダのタブを開く → M01 と［再試行］
    TEST_METHOD(UI02_MissingFolderNotice) {
        WriteSession({Nav(L"a"), Nav(L"no_such_folder")}, 0);
        App app;
        app.ClickElement(app.TabElement(L"Tab_1").Get());
        app.WaitActive(1);
        HWND notice = app.Control(kIdNotice);
        WaitOrFail(
            [&] {
                return IsWindowVisible(notice) &&
                       app.ControlText(kIdNotice).find(L"フォルダーが見つかりません") != std::wstring::npos;
            },
            10000, L"お知らせ表示に M01 が出る");
        LE_ASSERT_TRUE(IsWindowVisible(GetDlgItem(notice, kIdNoticeRetry)) != FALSE);
        LE_ASSERT_TRUE(app.Responsive());
        // 元のタブに戻ると、お知らせ表示は消える
        app.ClickElement(app.TabElement(L"Tab_0").Get());
        WaitOrFail([&] { return !IsWindowVisible(notice); }, 5000, L"お知らせ表示が消える");
    }

    // UI-03：タブ情報に「PC」を含めて起動 → 「PC」のタブが復元される
    // （「PC」を表示するとネットワーク ドライブも一覧に出るため、表示はせず、タブの復元だけを確かめる）
    TEST_METHOD(UI03_RestoreVirtualFolder) {
        WriteSession({L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", Nav(L"a")}, 1);
        App app;
        app.WaitTabCount(2);
        LE_ASSERT_STR(L"PC,a", app.TabNames());
        app.WaitActive(1);
        app.Close();
        le::SessionData s = ReadSession();
        LE_ASSERT_INT(2, s.tabs.size());
        LE_ASSERT_STR(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", s.tabs[0].location.parsingName);
    }

    // UI-27：起動中に、同じ設定フォルダで 2 回目の起動
    TEST_METHOD(UI27_SecondInstanceForwards) {
        WriteSession({Nav(L"")}, 0);
        App app;
        int code = RunSecondInstance(L"\"" + Nav(L"a") + L"\"");
        LE_ASSERT_INT(0, code);  // 2 回目はすぐに終わる
        app.WaitTabCount(2);
        app.WaitActive(1);
        LE_ASSERT_STR(L"nav,a", app.TabNames());
        app.WaitLocation(Nav(L"a"));
        // 新しいウィンドウは開かない（同じ設定フォルダのウィンドウは 1 つだけ）
        HANDLE key = GetPropW(app.Main(), L"LightExplorer.InstanceKey");
        int windows = 0;
        HWND h = nullptr;
        while ((h = FindWindowExW(nullptr, h, L"LightExplorer.Main", nullptr)) != nullptr) {
            if (GetPropW(h, L"LightExplorer.InstanceKey") == key) ++windows;
        }
        LE_ASSERT_INT(1, windows);
    }

    // UI-31：タブ情報のファイルを壊して起動 → 起動でき、M10 が表示される
    TEST_METHOD(UI31_CorruptSession) {
        letest::WriteBytes(P().profile + L"\\session.ini", std::string("[Session]\r\nVersion=1\r\n\xFF\xFE\x80\r\n"));
        App app(L"\"" + Nav(L"a") + L"\"");  // 初期状態のタブは testdata の中のフォルダにする
        HWND box = app.WaitMessageBox(10000);
        LE_ASSERT_TRUE(box != nullptr);
        LE_ASSERT_TRUE(App::MessageText(box).find(L"読み込めなかった") != std::wstring::npos);
        App::CloseDialog(box);
        LE_ASSERT_TRUE(app.Responsive());
        app.WaitLocation(Nav(L"a"));
        // 壊れたファイルは別名で残っている
        bool moved = false;
        for (const auto& f : letest::ListFiles(P().profile)) {
            if (f.find(L"session.ini.broken-") == 0) moved = true;
        }
        LE_ASSERT_TRUE(moved);
    }
};

}  // namespace LightExplorerUITests
