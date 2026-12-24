// UT-27〜29：ログ（Logger）
// 時刻は差し替えた時計を使い、ログは testdata\unit\ の中に書く
#include "TestCommon.h"
#include "../../core/Logger.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

SYSTEMTIME g_now = {};  // テスト用の時計が返す時刻

SYSTEMTIME TestClock() { return g_now; }

void SetNow(int y, int mo, int d, int h, int mi, int s) {
    g_now = SYSTEMTIME{};
    g_now.wYear = static_cast<WORD>(y);
    g_now.wMonth = static_cast<WORD>(mo);
    g_now.wDay = static_cast<WORD>(d);
    g_now.wHour = static_cast<WORD>(h);
    g_now.wMinute = static_cast<WORD>(mi);
    g_now.wSecond = static_cast<WORD>(s);
}

std::wstring ReadLog(const std::wstring& path) {
    std::wstring text;
    if (le::ReadTextFile(path, &text) != le::ReadResult::Ok) return std::wstring();
    return text;
}

void Info(const std::wstring& message) {
    le::Logger::Instance().Write(le::LogLevel::Info, L"UnitTest", message);
}

}  // namespace

TEST_CLASS(LoggerTests) {
public:
    TEST_METHOD_CLEANUP(DetachLogger) {
        // 以降のテストでログを書かないようにする
        le::Logger::Instance().Init(L"");
    }

    // UT-27：日付をまたいで書き込む（時刻を差し替える）
    TEST_METHOD(UT27_RollOverAtMidnight) {
        std::wstring dir = letest::PrepareUnitDir(L"logger_roll");
        SetNow(2026, 11, 30, 23, 59, 58);
        le::Logger::Instance().Init(dir, TestClock);
        Info(L"日付が変わる前");
        LE_ASSERT_STR(dir + L"\\LightExplorer_20261130.log", le::Logger::Instance().CurrentFilePath());

        SetNow(2026, 12, 1, 0, 0, 1);
        Info(L"日付が変わった後");
        LE_ASSERT_STR(dir + L"\\LightExplorer_20261201.log", le::Logger::Instance().CurrentFilePath());

        std::wstring before = ReadLog(dir + L"\\LightExplorer_20261130.log");
        std::wstring after = ReadLog(dir + L"\\LightExplorer_20261201.log");
        LE_ASSERT_INT(1, letest::CountOf(before, L"日付が変わる前"));
        LE_ASSERT_INT(0, letest::CountOf(before, L"日付が変わった後"));
        LE_ASSERT_INT(1, letest::CountOf(after, L"日付が変わった後"));
        LE_ASSERT_INT(0, letest::CountOf(after, L"日付が変わる前"));
        // 1 行の形式：日時、レベル、部品名、内容
        LE_ASSERT_TRUE(le::IStartsWith(after, L"2026-12-01 00:00:01.000 [INFO ] [UnitTest] 日付が変わった後\r\n"));
        // 各ファイルは UTF-8（BOM 付き）で始まる
        LE_ASSERT_TRUE(letest::ReadBytes(dir + L"\\LightExplorer_20261201.log").compare(0, 3, "\xEF\xBB\xBF") == 0);

        // 同じ日に書き足す（起動し直した場合も、同じファイルに追記する）
        le::Logger::Instance().Init(dir, TestClock);
        le::Logger::Instance().Write(le::LogLevel::Warn, L"UnitTest", L"警告");
        le::Logger::Instance().Write(le::LogLevel::Error, L"UnitTest", L"エラー");
        after = ReadLog(dir + L"\\LightExplorer_20261201.log");
        LE_ASSERT_INT(1, letest::CountOf(after, L"[WARN ] [UnitTest] 警告"));
        LE_ASSERT_INT(1, letest::CountOf(after, L"[ERROR] [UnitTest] エラー"));
        LE_ASSERT_INT(3, letest::CountOf(after, L"\r\n"));
        LE_ASSERT_INT(2, letest::ListFiles(dir).size());
    }

    // UT-28：8 日以上前のログと異常終了の記録がある
    TEST_METHOD(UT28_DeleteOldFiles) {
        std::wstring dir = letest::PrepareUnitDir(L"logger_cleanup");
        const wchar_t* files[] = {
            L"LightExplorer_20261123.log",     // 12/01 の時点で 8 日前 → 削除
            L"LightExplorer_20261124.log",     // 12/01 の時点で 7 日前 → 残す。12/02 になったら削除
            L"LightExplorer_20261125.log",     // 12/02 の時点で 7 日前 → 残す
            L"crash_20261123_101010.dmp",      // 12/01 の時点で 8 日前 → 削除
            L"crash_20261124_235959.dmp",      // 12/02 になったら削除
            L"crash_20261125_000000.dmp",      // 残す
            // 本アプリのもの以外は、古い日付でも消さない
            L"Other_20200101.log",
            L"LightExplorer_20200101.txt",
            L"LightExplorer_old.log",
            L"crash_2020.dmp",
            L"memo.txt",
        };
        for (const wchar_t* f : files) letest::WriteBytes(dir + L"\\" + f, "x");
        // 本アプリのログと同じ名前のフォルダも消さない
        letest::MakeDir(dir + L"\\LightExplorer_20200101.log");

        SetNow(2026, 12, 1, 9, 0, 0);
        le::Logger::Instance().Init(dir, TestClock);
        Info(L"12/01");  // 最初の書き込みで古いものを削除する
        LE_ASSERT_FALSE(le::FileExists(dir + L"\\LightExplorer_20261123.log"));
        LE_ASSERT_FALSE(le::FileExists(dir + L"\\crash_20261123_101010.dmp"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\LightExplorer_20261124.log"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\crash_20261124_235959.dmp"));

        // 同じ日のうちは、削除の処理をしない（2 回目の書き込みでは何も消えない）
        SetNow(2026, 12, 1, 23, 59, 59);
        Info(L"12/01 夜");
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\LightExplorer_20261124.log"));

        // 日付が変わったときに削除される
        SetNow(2026, 12, 2, 0, 0, 0);
        Info(L"12/02");
        LE_ASSERT_FALSE(le::FileExists(dir + L"\\LightExplorer_20261124.log"));
        LE_ASSERT_FALSE(le::FileExists(dir + L"\\crash_20261124_235959.dmp"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\LightExplorer_20261125.log"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\crash_20261125_000000.dmp"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\LightExplorer_20261201.log"));
        LE_ASSERT_TRUE(le::FileExists(dir + L"\\LightExplorer_20261202.log"));
        for (size_t i = 6; i < sizeof(files) / sizeof(files[0]); ++i) {
            LE_ASSERT_TRUE(le::FileExists(dir + L"\\" + files[i]));
        }
        LE_ASSERT_TRUE(le::DirectoryExists(dir + L"\\LightExplorer_20200101.log"));

        // 年をまたぐ場合（2027/01/03 の時点で、2026/12/26 は 8 日前、12/27 は 7 日前）
        std::wstring dir2 = letest::PrepareUnitDir(L"logger_cleanup_year");
        letest::WriteBytes(dir2 + L"\\LightExplorer_20261226.log", "x");
        letest::WriteBytes(dir2 + L"\\LightExplorer_20261227.log", "x");
        SetNow(2027, 1, 3, 12, 0, 0);
        le::Logger::Instance().Init(dir2, TestClock);
        Info(L"2027/01/03");
        LE_ASSERT_FALSE(le::FileExists(dir2 + L"\\LightExplorer_20261226.log"));
        LE_ASSERT_TRUE(le::FileExists(dir2 + L"\\LightExplorer_20261227.log"));
    }

    // UT-29：1 日の上限（10 MB）を超える（テストでは上限を小さくして確かめる）
    TEST_METHOD(UT29_DailyLimit) {
        std::wstring dir = letest::PrepareUnitDir(L"logger_limit");
        const uint64_t limit = 4096;
        SetNow(2026, 12, 1, 10, 0, 0);
        le::Logger::Instance().Init(dir, TestClock, limit);
        std::wstring path = dir + L"\\LightExplorer_20261201.log";
        for (int i = 0; i < 200; ++i) Info(le::Fmt(L"行 %03d：上限までの確認のための、少し長めのメッセージです。", i));

        std::wstring text = ReadLog(path);
        // 上限の通知は 1 行だけで、最後の行
        LE_ASSERT_INT(1, letest::CountOf(text, L"1 日のログの上限に達したため"));
        size_t lastLine = text.rfind(L"\r\n", text.size() - 3);
        LE_ASSERT_TRUE(text.find(L"上限に達した", lastLine) != std::wstring::npos);
        // 上限を大きく超えては書かない（通常の行 1 行と通知 1 行の分まで）
        std::string bytes = letest::ReadBytes(path);
        LE_ASSERT_TRUE(bytes.size() >= limit);
        LE_ASSERT_TRUE(bytes.size() < limit + 1024);
        LE_ASSERT_TRUE(letest::CountOf(text, L"行 ") < 200);

        // 通知の後は、何を書いても増えない
        size_t sizeAfterLimit = bytes.size();
        le::Logger::Instance().Write(le::LogLevel::Error, L"UnitTest", L"上限の後のエラー");
        LE_ASSERT_INT(sizeAfterLimit, letest::ReadBytes(path).size());

        // 起動し直しても（同じ日なら）上限のまま
        le::Logger::Instance().Init(dir, TestClock, limit);
        Info(L"起動し直した後");
        LE_ASSERT_INT(0, letest::CountOf(ReadLog(path), L"起動し直した後"));

        // 次の日になれば、また書ける
        SetNow(2026, 12, 2, 0, 0, 0);
        Info(L"次の日");
        LE_ASSERT_INT(1, letest::CountOf(ReadLog(dir + L"\\LightExplorer_20261202.log"), L"次の日"));
    }
};

}  // namespace LightExplorerUnitTests
