// LightExplorer 単体テスト：共通処理
//
// ・テストで作るファイルは、すべて <ソリューション>\testdata\unit\ の中に置く（テスト設計書 2.2）
// ・ファイルを作る・消す処理は、必ず GuardPath（パスの確認）を通す。testdata の外ならテストを失敗させる
#pragma once

// LightExplorerCore の共通ヘッダーを先に読み込む（windows.h の設定をそろえるため）
#include "../../core/CoreCommon.h"
#include "../../core/StringUtil.h"

#include <CppUnitTest.h>

#include <string>
#include <vector>

namespace letest {

// ソリューションのフォルダ（LightExplorer.sln があるフォルダ）
const std::wstring& SolutionDir();
// <ソリューション>\testdata
std::wstring TestDataRoot();
// <ソリューション>\testdata\unit\<name> を空の状態で作り直し、そのパスを返す
std::wstring PrepareUnitDir(const wchar_t* name);

// パスの確認：testdata の中でなければ、何もせずにテストを失敗させる
void GuardPath(const std::wstring& path);

// ---- パスの確認を通すファイル操作 ----
void WriteBytes(const std::wstring& path, const std::string& bytes);
std::string ReadBytes(const std::wstring& path);
void MakeDir(const std::wstring& path);
// フォルダを中身ごと削除する（リンク先はたどらない）
void RemoveTree(const std::wstring& path);
// フォルダ直下のファイル名の一覧（フォルダは含まない。名前順）
std::vector<std::wstring> ListFiles(const std::wstring& dir);

// ---- 判定の補助 ----
// メッセージに行番号を付ける
std::wstring Msg(const wchar_t* expr, int line);
// text の中に part が何回出てくるか
int CountOf(const std::wstring& text, const std::wstring& part);

}  // namespace letest

// 判定用のマクロ（失敗したときに、式と行番号をメッセージに出す）
#define LE_WIDE2(x) L##x
#define LE_WIDE(x) LE_WIDE2(x)
#define LE_MSG(expr) ::letest::Msg(LE_WIDE(#expr), __LINE__).c_str()

#define LE_ASSERT_TRUE(cond) \
    ::Microsoft::VisualStudio::CppUnitTestFramework::Assert::IsTrue(static_cast<bool>(cond), LE_MSG(cond))
#define LE_ASSERT_FALSE(cond) \
    ::Microsoft::VisualStudio::CppUnitTestFramework::Assert::IsFalse(static_cast<bool>(cond), LE_MSG(cond))
#define LE_ASSERT_INT(expected, actual)                                                                    \
    ::Microsoft::VisualStudio::CppUnitTestFramework::Assert::AreEqual(static_cast<int>(expected),          \
                                                                      static_cast<int>(actual), LE_MSG(actual))
#define LE_ASSERT_STR(expected, actual)                                                             \
    ::Microsoft::VisualStudio::CppUnitTestFramework::Assert::AreEqual(                              \
        std::wstring(expected).c_str(), std::wstring(actual).c_str(), false, LE_MSG(actual))
