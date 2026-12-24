// UT-13・14・45：アドレスバーの入力の正規化、UNC パスの判定、文字列の比較
// （文字列の処理だけで、ファイルやネットワークには触れない）
#include "TestCommon.h"
#include "../../core/Settings.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

TEST_CLASS(PathInputTests) {
public:
    // UT-13：前後の空白、「"」で囲んだパス、環境変数、「C:」
    TEST_METHOD(UT13_NormalizeAddressInput) {
        LE_ASSERT_STR(L"C:\\t\\フォルダ", le::NormalizeAddressInput(L"  C:\\t\\フォルダ \t"));
        LE_ASSERT_STR(L"C:\\Program Files\\t", le::NormalizeAddressInput(L"\"C:\\Program Files\\t\""));
        LE_ASSERT_STR(L"C:\\t", le::NormalizeAddressInput(L"  \" C:\\t \"  "));
        LE_ASSERT_STR(L"C:\\", le::NormalizeAddressInput(L"C:"));
        LE_ASSERT_STR(L"d:\\", le::NormalizeAddressInput(L" d: "));
        LE_ASSERT_STR(L"C:\\", le::NormalizeAddressInput(L"\"C:\""));
        LE_ASSERT_STR(L"", le::NormalizeAddressInput(L""));
        LE_ASSERT_STR(L"", le::NormalizeAddressInput(L"   "));
        LE_ASSERT_STR(L"\"", le::NormalizeAddressInput(L"\""));  // 引用符 1 つだけはそのまま
        LE_ASSERT_STR(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",
                      le::NormalizeAddressInput(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));

        // 環境変数を展開する（テスト用の変数を使う）
        LE_ASSERT_TRUE(SetEnvironmentVariableW(L"LE_UNIT_TEST_DIR", L"C:\\テスト\\場所") != FALSE);
        LE_ASSERT_STR(L"C:\\テスト\\場所\\sub", le::NormalizeAddressInput(L"%LE_UNIT_TEST_DIR%\\sub"));
        LE_ASSERT_STR(L"C:\\テスト\\場所", le::NormalizeAddressInput(L"\"%le_unit_test_dir%\""));
        SetEnvironmentVariableW(L"LE_UNIT_TEST_DIR", nullptr);
        // 定義されていない環境変数は、そのまま残す
        LE_ASSERT_STR(L"%LE_UNIT_TEST_UNDEFINED%\\a", le::NormalizeAddressInput(L"%LE_UNIT_TEST_UNDEFINED%\\a"));

        // 普段使う環境変数（%USERPROFILE%）も展開できる
        wchar_t profile[MAX_PATH] = {};
        DWORD n = GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            LE_ASSERT_STR(std::wstring(profile) + L"\\source", le::NormalizeAddressInput(L"%USERPROFILE%\\source"));
        }
    }

    // UT-14：UNC パスの判定
    TEST_METHOD(UT14_IsUncPath) {
        LE_ASSERT_TRUE(le::IsUncPath(L"\\\\localhost\\share"));
        LE_ASSERT_TRUE(le::IsUncPath(L"\\\\localhost\\share\\sub\\フォルダ"));
        LE_ASSERT_TRUE(le::IsUncPath(L"\\\\127.0.0.1\\share"));
        LE_ASSERT_TRUE(le::IsUncPath(L"\\\\localhost"));
        // \\?\ 形式・\\.\ 形式（デバイス）は UNC として扱わない
        LE_ASSERT_FALSE(le::IsUncPath(L"\\\\?\\C:\\t"));
        LE_ASSERT_FALSE(le::IsUncPath(L"\\\\.\\pipe\\t"));
        LE_ASSERT_FALSE(le::IsUncPath(L"C:\\t"));
        LE_ASSERT_FALSE(le::IsUncPath(L"\\t"));
        LE_ASSERT_FALSE(le::IsUncPath(L"\\\\"));
        LE_ASSERT_FALSE(le::IsUncPath(L""));
        LE_ASSERT_FALSE(le::IsUncPath(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
    }

    // UT-45：大文字・小文字を区別しない比較（Windows の CompareStringOrdinal と同じ結果になること）、最後のフォルダ名
    TEST_METHOD(UT45_CompareIgnoreCase) {
        LE_ASSERT_TRUE(le::IEquals(L"", L""));
        LE_ASSERT_TRUE(le::IEquals(L"C:\\Work\\ABC", L"c:\\wORK\\abc"));
        LE_ASSERT_TRUE(le::IEquals(L"\\\\Srv\\資料Ａ", L"\\\\sRV\\資料ａ"));  // 全角の英字も区別しない
        LE_ASSERT_FALSE(le::IEquals(L"abc", L"abcd"));
        LE_ASSERT_FALSE(le::IEquals(L"資料1", L"資料2"));
        LE_ASSERT_FALSE(le::IEquals(L"a[", L"a{"));  // 英字以外の記号は区別する
        LE_ASSERT_TRUE(le::IStartsWith(L"BackTitle12", L"backtitle"));
        LE_ASSERT_TRUE(le::IStartsWith(L"abc", L""));
        LE_ASSERT_FALSE(le::IStartsWith(L"Bac", L"Back"));

        // 1 文字ずつの組み合わせで、Windows の比較と同じになるか
        const wchar_t others[] = {L'a', L'K', L'i', L'ß', L'ı', L'µ', L'é', L'Σ', L'ａ', L'あ'};
        int mismatch = 0;
        for (wchar_t o : others) {
            for (int c = 1; c < 0xFFFF; ++c) {
                const std::wstring a(1, static_cast<wchar_t>(c)), b(1, o);
                bool expected = CompareStringOrdinal(a.c_str(), 1, b.c_str(), 1, TRUE) == CSTR_EQUAL;
                if (le::IEquals(a, b) != expected) ++mismatch;
            }
        }
        LE_ASSERT_INT(0, mismatch);

        LE_ASSERT_STR(L"src", le::LastSegment(L"C:\\Work\\src"));
        LE_ASSERT_STR(L"C:\\", le::LastSegment(L"C:\\"));
        LE_ASSERT_STR(L"PC", le::LastSegment(L"PC"));
        LE_ASSERT_STR(L"share", le::LastSegment(L"\\\\srv\\share"));
        LE_ASSERT_STR(L"", le::LastSegment(L""));
    }
};

}  // namespace LightExplorerUnitTests
