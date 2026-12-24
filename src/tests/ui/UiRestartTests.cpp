// UI テスト：再起動のおすすめ（UI-35・36。REL-05）
// しきい値を小さく（GDI 1 個）、確認の間隔を 5 秒にした設定で起動し、すぐにお知らせ欄が出るようにして確かめる
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {

const int kCheckSeconds = 5;

void WriteRestartSettings() {
    le::Settings s = TestSettings();
    s.restartNoticeGdi = 1;
    s.restartNoticeMemoryMB = 0;
    s.resourceCheckSeconds = kCheckSeconds;
    WriteSettings(s);
}

// お知らせ欄が出るのを待つ
HWND WaitInfoBar(App& app) {
    HWND bar = app.Control(kIdInfoBar);
    if (!bar) Assert::Fail(L"お知らせ欄（111）が見つかりません");
    WaitOrFail([&] { return IsWindowVisible(bar) != FALSE; }, (kCheckSeconds + 10) * 1000, L"お知らせ欄が表示される");
    return bar;
}

void ClickInfoBarButton(App& app, HWND bar, int id) {
    HWND button = GetDlgItem(bar, id);
    if (!button || !IsWindowVisible(button)) Assert::Fail(le::Fmt(L"お知らせ欄のボタン %d が表示されていません", id).c_str());
    RECT r;
    GetWindowRect(button, &r);
    app.ClickRect(r);
}

}  // namespace

TEST_CLASS(UiRestartTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-35：お知らせ欄が出て、ファイル一覧は隠れない。［閉じる］で閉じ、確認の間隔を 2 回過ぎても出ない
    TEST_METHOD(UI35_RestartNoticeDismiss) {
        WriteRestartSettings();
        WriteSession({Nav(L"a")}, 0);
        App app;
        HWND bar = WaitInfoBar(app);

        // 文言（M13）
        std::wstring text = WindowTextOf(bar);
        if (text.find(L"再起動すると元に戻ります") == std::wstring::npos || text.find(L"GDI ") == std::wstring::npos) {
            Assert::Fail((L"お知らせ欄の文言が違います：" + text).c_str());
        }
        // ファイル一覧は隠れず、お知らせ欄の下に下がる
        RECT barRect, host;
        WaitOrFail(
            [&] {
                GetWindowRect(bar, &barRect);
                GetWindowRect(app.ActiveViewHost(), &host);
                return host.top >= barRect.bottom - 1;
            },
            3000, L"ファイル一覧がお知らせ欄の下に表示される");
        LE_ASSERT_TRUE(IsWindowVisible(app.ActiveViewHost()) != FALSE);
        app.WaitListItem(L"b");

        // ［閉じる］
        ClickInfoBarButton(app, bar, kIdInfoBarClose);
        WaitOrFail([&] { return !IsWindowVisible(bar); }, 3000, L"お知らせ欄が閉じる");
        WaitOrFail(
            [&] {
                GetWindowRect(app.ActiveViewHost(), &host);
                return host.top <= barRect.top + 1;  // お知らせ欄のあった場所まで上がる
            },
            3000, L"ファイル一覧が元の位置に戻る");

        // 確認の間隔を 2 回過ぎても、もう一度は出ない（閉じた後、さらに大きく増えていないため）
        Sleep((kCheckSeconds * 2 + 2) * 1000);
        LE_ASSERT_FALSE(IsWindowVisible(bar) != FALSE);

        std::wstring logs = ReadLogs();
        LE_ASSERT_TRUE(logs.find(L"再起動をすすめるお知らせを出しました") != std::wstring::npos);
        LE_ASSERT_TRUE(logs.find(L"再起動をすすめるお知らせを閉じました") != std::wstring::npos);
    }

    // UI-36：［再起動］で、元の LightExplorer が終了し、同じ設定フォルダで起動し直して同じタブが開く
    TEST_METHOD(UI36_RestartFromNotice) {
        WriteRestartSettings();
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 1);
        auto app = std::make_unique<App>();
        app->WaitLocation(Nav(L"a\\b"));
        DWORD oldPid = app->Pid();
        HWND bar = WaitInfoBar(*app);

        ClickInfoBarButton(*app, bar, kIdInfoBarRestart);
        WaitOrFail([&] { return !app->Running(); }, 15000, L"元の LightExplorer が終了する");

        std::unique_ptr<App> restarted = App::Attach(oldPid);
        LE_ASSERT_TRUE(restarted->Pid() != oldPid);
        restarted->WaitTabCount(2);
        LE_ASSERT_STR(L"a,b", restarted->TabNames());
        restarted->WaitActive(1);
        restarted->WaitLocation(Nav(L"a\\b"));

        std::wstring logs = ReadLogs();
        LE_ASSERT_TRUE(logs.find(L"お知らせ欄の［再起動］で、起動し直します") != std::wstring::npos);
    }
};

}  // namespace LightExplorerUITests
