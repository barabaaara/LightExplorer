// UT-01・02：INI 形式の読み書き（IniDocument）
#include "TestCommon.h"
#include "../../core/IniFile.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

TEST_CLASS(IniFileTests) {
public:
    // UT-01：読み込み（セクション、キー、注釈、空白、大文字小文字の違い）
    TEST_METHOD(UT01_Parse) {
        const std::wstring text =
            L"; 注釈の行\r\n"
            L"# こちらも注釈\r\n"
            L"Orphan=セクションより前の行は読み飛ばす\r\n"
            L"[General]\r\n"
            L"  Key1 =  値 1  \r\n"
            L"Equation=a=b\r\n"
            L"NoEqualLine\r\n"
            L"=キーのない行\r\n"
            L"Number=-12\r\n"
            L"Flag=1\r\n"
            L"\r\n"
            L"[ Other ]\r\n"
            L"Path=C:\\テスト\\フォルダ\r\n"
            L"Empty=\r\n"
            L"[general]\r\n"
            L"KEY1=上書き\n"  // LF だけの改行も読める
            L"Last=最後の行（改行なし）";
        le::IniDocument doc;
        doc.Parse(text);

        // 大文字小文字の違うセクション・キーは同じものとして扱い、後の値で上書きする
        LE_ASSERT_STR(L"上書き", doc.Get(L"GENERAL", L"key1"));
        LE_ASSERT_STR(L"a=b", doc.Get(L"General", L"Equation"));
        LE_ASSERT_INT(-12, doc.GetInt(L"General", L"Number", 0));
        LE_ASSERT_TRUE(doc.GetBool(L"General", L"Flag", false));
        LE_ASSERT_STR(L"最後の行（改行なし）", doc.Get(L"General", L"Last"));
        // セクション名の前後の空白は取り除く
        LE_ASSERT_TRUE(doc.HasSection(L"Other"));
        LE_ASSERT_STR(L"C:\\テスト\\フォルダ", doc.Get(L"other", L"PATH"));
        LE_ASSERT_TRUE(doc.Has(L"Other", L"Empty"));
        LE_ASSERT_STR(L"", doc.Get(L"Other", L"Empty", L"既定値"));
        // 注釈・キーのない行・「=」のない行・セクションより前の行は読まない
        LE_ASSERT_FALSE(doc.Has(L"General", L"NoEqualLine"));
        LE_ASSERT_FALSE(doc.Has(L"General", L""));
        LE_ASSERT_FALSE(doc.Has(L"General", L"Orphan"));
        LE_ASSERT_FALSE(doc.Has(L"General", L"; 注釈の行"));
        // ないもの・変換できないものは既定値
        LE_ASSERT_FALSE(doc.HasSection(L"Nothing"));
        LE_ASSERT_STR(L"既定値", doc.Get(L"Nothing", L"Key", L"既定値"));
        LE_ASSERT_STR(L"既定値", doc.Get(L"General", L"Nothing", L"既定値"));
        LE_ASSERT_INT(7, doc.GetInt(L"General", L"Equation", 7));
        LE_ASSERT_TRUE(doc.GetBool(L"General", L"Equation", true));
        LE_ASSERT_FALSE(doc.GetBool(L"General", L"Equation", false));
    }

    // UT-02：書き出しと読み直し（改行を含む値）
    TEST_METHOD(UT02_SerializeRoundTrip) {
        le::IniDocument doc;
        doc.Set(L"Tab0", L"Location", L"C:\\テスト\\フォルダ");
        doc.Set(L"Tab0", L"Title", L"1 行目\r\n2 行目\n3 行目");
        doc.SetInt(L"Session", L"ActiveIndex", -3);
        doc.SetBool(L"Session", L"Locked", true);
        doc.SetBool(L"Session", L"Other", false);
        doc.Set(L"tab0", L"LOCATION", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}");  // 同じキーは上書き

        // 改行は取り除かれる（形式が壊れないように）
        LE_ASSERT_STR(L"1 行目2 行目3 行目", doc.Get(L"Tab0", L"Title"));

        le::IniDocument back;
        back.Parse(doc.Serialize());
        LE_ASSERT_STR(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", back.Get(L"Tab0", L"Location"));
        LE_ASSERT_STR(L"1 行目2 行目3 行目", back.Get(L"Tab0", L"Title"));
        LE_ASSERT_INT(-3, back.GetInt(L"Session", L"ActiveIndex", 0));
        LE_ASSERT_TRUE(back.GetBool(L"Session", L"Locked", false));
        LE_ASSERT_FALSE(back.GetBool(L"Session", L"Other", true));
        // 書き出した結果をもう一度書き出しても同じ（並び順が保たれる）
        LE_ASSERT_STR(doc.Serialize(), back.Serialize());
        // セクションは追加した順に並ぶ
        std::wstring s = back.Serialize();
        LE_ASSERT_TRUE(s.find(L"[Tab0]") < s.find(L"[Session]"));
        LE_ASSERT_INT(1, letest::CountOf(s, L"Location="));
    }
};

}  // namespace LightExplorerUnitTests
