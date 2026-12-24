// UT-37：アドレスバーの履歴（NAV-09。設計書 4.17）
#include "TestCommon.h"
#include "../../core/AddressHistory.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

const wchar_t kPc[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";

le::Location Loc(const std::wstring& path, const std::wstring& title = std::wstring()) {
    le::Location l;
    l.parsingName = path;
    l.title = title.empty() ? path : title;
    return l;
}

std::string Utf8(const std::wstring& s) { return "\xEF\xBB\xBF" + le::ToUtf8(s); }

// 並び（解析名を「|」でつなぐ）
std::wstring Names(const le::AddressHistory& h) {
    std::wstring r;
    for (const auto& l : h.Items()) r += (r.empty() ? L"" : L"|") + l.parsingName;
    return r;
}

// 絞り込みの結果（解析名を「|」でつなぐ）
std::wstring Picked(const le::AddressHistory& h, const std::vector<size_t>& indexes) {
    std::wstring r;
    for (size_t i : indexes) r += (r.empty() ? L"" : L"|") + h.Items()[i].parsingName;
    return r;
}

}  // namespace

TEST_CLASS(AddressHistoryTests) {
public:
    // UT-37（記録）：新しい順。同じ場所は先頭へ移す（大文字・小文字の違いも同じ場所）。最大 25 件。
    // 空の場所・検索結果は記録しない。記録する移動の種類
    TEST_METHOD(UT37_AddAndOrder) {
        le::AddressHistory h;
        LE_ASSERT_TRUE(h.Empty());
        LE_ASSERT_FALSE(h.Dirty());
        LE_ASSERT_TRUE(h.Add(Loc(L"C:\\a", L"a")));
        LE_ASSERT_TRUE(h.Add(Loc(L"C:\\b", L"b")));
        LE_ASSERT_TRUE(h.Add(Loc(kPc, L"PC")));
        LE_ASSERT_STR(std::wstring(kPc) + L"|C:\\b|C:\\a", Names(h));
        LE_ASSERT_TRUE(h.Dirty());
        h.ClearDirty();

        // 同じ場所（大文字・小文字の違い）は先頭へ移し、表示名を新しくする
        LE_ASSERT_TRUE(h.Add(Loc(L"c:\\A", L"A2")));
        LE_ASSERT_STR(L"c:\\A|" + std::wstring(kPc) + L"|C:\\b", Names(h));
        LE_ASSERT_STR(L"A2", h.Items()[0].title);
        LE_ASSERT_TRUE(h.Dirty());
        h.ClearDirty();
        // 先頭と同じ場所・同じ表示名なら、変わらない
        LE_ASSERT_FALSE(h.Add(Loc(L"c:\\A", L"A2")));
        LE_ASSERT_FALSE(h.Dirty());

        // 空の場所・検索結果は記録しない
        LE_ASSERT_FALSE(h.Add(le::Location()));
        le::Location search = Loc(L"C:\\b", L"「x」の検索結果");
        search.searchKeyword = L"x";
        LE_ASSERT_FALSE(h.Add(search));
        LE_ASSERT_INT(3, h.Count());
        // 表示名が空なら、解析名を表示名にする
        le::Location noTitle;
        noTitle.parsingName = L"D:\\t";
        LE_ASSERT_TRUE(h.Add(noTitle));
        LE_ASSERT_STR(L"D:\\t", h.Items()[0].title);

        // 最大 25 件。26 件目で最も古いものを捨てる
        le::AddressHistory m;
        for (int i = 0; i < 26; ++i) m.Add(Loc(le::Fmt(L"C:\\f%02d", i)));
        LE_ASSERT_INT(25, m.Count());
        LE_ASSERT_STR(L"C:\\f25", m.Items().front().parsingName);
        LE_ASSERT_STR(L"C:\\f01", m.Items().back().parsingName);
        // 先頭へ移すときは、件数は変わらない
        m.Add(Loc(L"C:\\f10"));
        LE_ASSERT_INT(25, m.Count());
        LE_ASSERT_STR(L"C:\\f10", m.Items().front().parsingName);
        LE_ASSERT_STR(L"C:\\f01", m.Items().back().parsingName);

        // 記録する移動の種類：通常の移動・上へ・戻る・進む（検索・読み込み・更新は記録しない）
        LE_ASSERT_TRUE(le::AddressHistory::Records(le::NavKind::Normal));
        LE_ASSERT_TRUE(le::AddressHistory::Records(le::NavKind::Up));
        LE_ASSERT_TRUE(le::AddressHistory::Records(le::NavKind::Back));
        LE_ASSERT_TRUE(le::AddressHistory::Records(le::NavKind::Forward));
        LE_ASSERT_FALSE(le::AddressHistory::Records(le::NavKind::Search));
        LE_ASSERT_FALSE(le::AddressHistory::Records(le::NavKind::Load));
        LE_ASSERT_FALSE(le::AddressHistory::Records(le::NavKind::Refresh));

        h.Clear();
        LE_ASSERT_TRUE(h.Empty());
        LE_ASSERT_TRUE(h.Dirty());
    }

    // UT-37（絞り込み）：パス・表示名のどちらかに含む項目を、並び順のまま返す（大文字・小文字は区別しない。前後の空白は除く。空ならすべて）
    TEST_METHOD(UT37_Filter) {
        le::AddressHistory h;
        h.Add(Loc(L"C:\\Work\\案件A", L"案件A"));
        h.Add(Loc(L"\\\\server\\share\\資料", L"資料"));
        h.Add(Loc(kPc, L"PC"));
        h.Add(Loc(L"C:\\Users\\me\\Documents", L"ドキュメント"));
        std::wstring all = L"C:\\Users\\me\\Documents|" + std::wstring(kPc) + L"|\\\\server\\share\\資料|C:\\Work\\案件A";
        LE_ASSERT_STR(all, Picked(h, h.Filter(L"")));
        LE_ASSERT_STR(all, Picked(h, h.Filter(L"   ")));
        LE_ASSERT_STR(L"C:\\Work\\案件A", Picked(h, h.Filter(L"work")));        // 大文字・小文字の違い
        LE_ASSERT_STR(L"C:\\Work\\案件A", Picked(h, h.Filter(L"  案件  ")));     // 前後の空白
        LE_ASSERT_STR(L"C:\\Users\\me\\Documents", Picked(h, h.Filter(L"ドキュメント")));  // 表示名
        LE_ASSERT_STR(kPc, Picked(h, h.Filter(L"pc")));                              // 仮想フォルダの表示名
        LE_ASSERT_STR(L"C:\\Users\\me\\Documents|C:\\Work\\案件A", Picked(h, h.Filter(L"c:\\")));  // 並び順のまま
        LE_ASSERT_STR(L"", Picked(h, h.Filter(L"zzz")));
    }

    // UT-37（保存・読み込み）：保存して読み直す。空の項目・重なった項目・範囲外の件数。壊れたファイル
    TEST_METHOD(UT37_SaveAndLoad) {
        std::wstring dir = letest::PrepareUnitDir(L"address_history");
        std::wstring path = dir + L"\\history.ini";
        le::AddressHistory h;
        le::LoadInfo info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(le::LoadResult::NotFound, info.result);
        LE_ASSERT_TRUE(h.Empty());

        // 保存して読み直すと、同じ並びに戻る（「=」を含む名前も）
        le::AddressHistory src;
        src.Add(Loc(L"C:\\Work\\案件A", L"案件A"));
        src.Add(Loc(L"\\\\server\\share\\資料=1", L"資料=1"));
        src.Add(Loc(kPc, L"PC"));
        LE_ASSERT_TRUE(le::SaveAddressHistory(path, src));
        info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_STR(Names(src), Names(h));
        LE_ASSERT_STR(L"資料=1", h.Items()[1].title);
        LE_ASSERT_STR(L"PC", h.Items()[0].title);
        LE_ASSERT_FALSE(h.Dirty());

        // 空の項目・重なった項目は読み飛ばす（重なったら新しいほうを残す）。表示名が空なら解析名
        letest::WriteBytes(path, Utf8(L"[AddressHistory]\r\nVersion=1\r\nCount=4\r\nItem0=C:\\a\r\nTitle0=new\r\n"
                                      L"Item1=\r\nItem2=c:\\A\r\nTitle2=old\r\nItem3=C:\\b\r\n"));
        info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_STR(L"C:\\a|C:\\b", Names(h));
        LE_ASSERT_STR(L"new", h.Items()[0].title);
        LE_ASSERT_STR(L"C:\\b", h.Items()[1].title);

        // 範囲外の件数は 0〜25 に収める（警告を記録する）
        letest::WriteBytes(path, Utf8(L"[AddressHistory]\r\nVersion=1\r\nCount=-3\r\nItem0=C:\\a\r\n"));
        info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(1, info.warnings.size());
        LE_ASSERT_TRUE(h.Empty());
        std::wstring many = L"[AddressHistory]\r\nVersion=1\r\nCount=99\r\n";
        for (int i = 0; i < 30; ++i) many += le::Fmt(L"Item%d=C:\\f%02d\r\n", i, i);
        letest::WriteBytes(path, Utf8(many));
        info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(1, info.warnings.size());
        LE_ASSERT_INT(25, h.Count());
        LE_ASSERT_STR(L"C:\\f00", h.Items().front().parsingName);
        LE_ASSERT_STR(L"C:\\f24", h.Items().back().parsingName);

        // 壊れたファイル（不正な UTF-8）：別名で退避し、空の履歴にする
        letest::WriteBytes(path, std::string("\xEF\xBB\xBF[AddressHistory]\r\nVersion=1\r\nCount=1\r\nItem0=\xFF\xFE\r\n"));
        info = le::LoadAddressHistory(path, &h);
        LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
        LE_ASSERT_TRUE(h.Empty());
        LE_ASSERT_FALSE(info.brokenPath.empty());
        LE_ASSERT_TRUE(le::FileExists(info.brokenPath));
        LE_ASSERT_FALSE(le::FileExists(path));

        // 版数が違う・セクションがない：壊れているとして扱う
        const wchar_t* badTexts[] = {L"[AddressHistory]\r\nVersion=2\r\nCount=1\r\nItem0=C:\\a\r\n",
                                     L"[Other]\r\nVersion=1\r\n"};
        for (const wchar_t* text : badTexts) {
            letest::WriteBytes(path, Utf8(text));
            info = le::LoadAddressHistory(path, &h);
            LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
            LE_ASSERT_TRUE(h.Empty());
            LE_ASSERT_FALSE(info.brokenPath.empty());
            LE_ASSERT_FALSE(le::FileExists(path));
        }
    }
};

}  // namespace LightExplorerUnitTests
