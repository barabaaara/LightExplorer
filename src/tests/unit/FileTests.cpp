// UT-03・04：ファイルの書き込み・読み込み（StringUtil）
#include "TestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

TEST_CLASS(FileTests) {
public:
    // UT-03：一時ファイル経由での保存と、1 世代前の退避
    TEST_METHOD(UT03_WriteAtomicWithBackup) {
        std::wstring dir = letest::PrepareUnitDir(L"file_write");
        // まだないフォルダの中にも保存できる
        std::wstring path = dir + L"\\sub\\session.ini";
        std::wstring bak = path + L".bak";
        std::wstring tmp = path + L".tmp";
        letest::GuardPath(path);

        // 1 回目：退避するものがないので .bak はできない
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(path, L"1 回目\n", bak));
        LE_ASSERT_TRUE(le::FileExists(path));
        LE_ASSERT_FALSE(le::FileExists(bak));
        LE_ASSERT_FALSE(le::FileExists(tmp));
        // UTF-8（BOM 付き）・CRLF で書かれる
        LE_ASSERT_TRUE(letest::ReadBytes(path) == "\xEF\xBB\xBF" + le::ToUtf8(L"1 回目\r\n"));

        // 2 回目：前の内容が .bak に残る
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(path, L"2 回目\r\n", bak));
        std::wstring text;
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(path, &text));
        LE_ASSERT_STR(L"2 回目\r\n", text);
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(bak, &text));
        LE_ASSERT_STR(L"1 回目\r\n", text);
        LE_ASSERT_FALSE(le::FileExists(tmp));

        // 3 回目：.bak は直前の内容に置き換わる
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(path, L"3 回目", bak));
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(path, &text));
        LE_ASSERT_STR(L"3 回目", text);
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(bak, &text));
        LE_ASSERT_STR(L"2 回目\r\n", text);
        LE_ASSERT_FALSE(le::FileExists(tmp));

        // 退避先を指定しないときは .bak を作らない
        std::wstring other = dir + L"\\settings.ini";
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(other, L"a", L""));
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(other, L"b", L""));
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(other, &text));
        LE_ASSERT_STR(L"b", text);
        LE_ASSERT_FALSE(le::FileExists(other + L".bak"));
        LE_ASSERT_FALSE(le::FileExists(other + L".tmp"));
    }

    // UT-04：不正な UTF-8、NUL 文字を含むファイル
    TEST_METHOD(UT04_ReadInvalidEncoding) {
        std::wstring dir = letest::PrepareUnitDir(L"file_read");
        std::wstring text;

        // 正常なもの（BOM あり・なし・空）は読める。BOM は取り除く
        letest::WriteBytes(dir + L"\\bom.txt", "\xEF\xBB\xBF" + le::ToUtf8(L"あいう"));
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(dir + L"\\bom.txt", &text));
        LE_ASSERT_STR(L"あいう", text);
        letest::WriteBytes(dir + L"\\nobom.txt", le::ToUtf8(L"かきく"));
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(dir + L"\\nobom.txt", &text));
        LE_ASSERT_STR(L"かきく", text);
        letest::WriteBytes(dir + L"\\empty.txt", "");
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(dir + L"\\empty.txt", &text));
        LE_ASSERT_STR(L"", text);

        // 壊れているもの
        const struct {
            const wchar_t* name;
            std::string bytes;
        } broken[] = {
            {L"invalid_utf8.txt", std::string("[Session]\r\nTitle=\xFF\xFE\x80\r\n")},
            {L"truncated.txt", std::string("Title=\xE3\x81")},  // 「あ」の途中で終わっている
            {L"nul.txt", std::string("[Session]\r\nTi\0tle=a\r\n", 21)},
            {L"utf16.txt", std::string("\xFF\xFE[\0S\0]\0", 8)},  // UTF-16 で保存されたもの
        };
        for (const auto& b : broken) {
            std::wstring path = dir + L"\\" + b.name;
            letest::WriteBytes(path, b.bytes);
            LE_ASSERT_INT(le::ReadResult::InvalidEncoding, le::ReadTextFile(path, &text));
        }

        // ないファイル
        DWORD err = 0;
        LE_ASSERT_INT(le::ReadResult::NotFound, le::ReadTextFile(dir + L"\\none.txt", &text, &err));
        LE_ASSERT_INT(le::ReadResult::NotFound, le::ReadTextFile(dir + L"\\none\\none.txt", &text, &err));

        // 壊れたファイルの退避（別名に変わり、元の名前のファイルはなくなる）
        std::wstring src = dir + L"\\invalid_utf8.txt";
        std::wstring moved = le::MoveAsBroken(src);
        LE_ASSERT_TRUE(le::IStartsWith(moved, src + L".broken-"));
        LE_ASSERT_INT(src.size() + 8 + 14, moved.size());  // 「.broken-」と YYYYMMDDHHMMSS
        LE_ASSERT_TRUE(le::FileExists(moved));
        LE_ASSERT_FALSE(le::FileExists(src));
    }
};

}  // namespace LightExplorerUnitTests
