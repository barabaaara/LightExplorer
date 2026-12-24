// UT-43：エクスポートのファイル、UT-44：インポートの結果（設定の移行。ETC-08。設計書 4.19・5.9）
#include "TestCommon.h"
#include "../../core/SettingsTransfer.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

le::Location Loc(const std::wstring& path, const std::wstring& title = std::wstring()) {
    le::Location l;
    l.parsingName = path;
    l.title = title.empty() ? path : title;
    return l;
}

le::TabSnapshot Tab(const std::wstring& path, bool locked = false, std::vector<le::Location> back = {},
                    std::vector<le::Location> forward = {}) {
    le::TabSnapshot t;
    t.location = Loc(path);
    t.locked = locked;
    t.back = std::move(back);
    t.forward = std::move(forward);
    return t;
}

le::WindowRect Window(int left) {
    le::WindowRect w;
    w.valid = true;
    w.left = left;
    w.top = 50;
    w.right = left + 800;
    w.bottom = 650;
    return w;
}

// 既定値と違う内容をすべて入れたデータ
le::TransferData Sample() {
    le::TransferData d;
    d.settings.tabLayout = le::TabLayout::SingleRow;
    d.settings.viewCacheCount = 25;
    d.settings.tabLineColor = 0x12AB34;
    d.settings.addressHistoryDropdown = false;
    d.session.tabs.push_back(Tab(L"C:\\Work\\案件A", true, {Loc(L"C:\\Work", L"Work")}, {Loc(L"C:\\Work\\案件A\\資料=1", L"資料=1")}));
    d.session.tabs.push_back(Tab(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
    d.session.tabs[1].location.title = L"PC";
    d.session.activeIndex = 1;
    d.session.window = Window(100);
    d.addressHistory.Add(Loc(L"C:\\Work", L"Work"));
    d.addressHistory.Add(Loc(L"C:\\Work\\案件A", L"案件A"));
    d.exportedAt = L"2026-12-21 15:30:00";
    d.appVersion = L"1.0.0";
    return d;
}

std::wstring Names(const std::vector<le::Location>& list) {
    std::wstring r;
    for (const auto& l : list) r += (r.empty() ? L"" : L"|") + l.parsingName;
    return r;
}

std::wstring TabNames(const le::SessionData& s) {
    std::wstring r;
    for (const auto& t : s.tabs) r += (r.empty() ? L"" : L"|") + t.location.parsingName;
    return r;
}

std::string Utf8(const std::wstring& s) { return "\xEF\xBB\xBF" + le::ToUtf8(s); }

bool Has(const std::wstring& text, const std::wstring& part) { return text.find(part) != std::wstring::npos; }

}  // namespace

TEST_CLASS(TransferTests) {
public:
    // UT-43（書き出して読み直す）：すべての内容
    TEST_METHOD(UT43_RoundTrip) {
        le::TransferData src = Sample();
        std::wstring text = le::SerializeTransfer(src, le::kTransferAll);
        LE_ASSERT_TRUE(text.find(L";") == 0);  // 先頭は注釈
        LE_ASSERT_TRUE(Has(text, L"[Export]\nVersion=1\nApplication=LightExplorer\nAppVersion=1.0.0\nExportedAt=2026-12-21 15:30:00\n"));
        LE_ASSERT_TRUE(Has(text, L"Contents=Settings,Tabs,TabHistory,AddressHistory,Window\n"));
        le::TransferData r;
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_INT(le::kTransferAll, r.contents);
        LE_ASSERT_STR(L"2026-12-21 15:30:00", r.exportedAt);
        LE_ASSERT_STR(L"1.0.0", r.appVersion);
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_INT(25, r.settings.viewCacheCount);
        LE_ASSERT_INT(0x12AB34, r.settings.tabLineColor);
        LE_ASSERT_FALSE(r.settings.addressHistoryDropdown);
        LE_ASSERT_STR(TabNames(src.session), TabNames(r.session));
        LE_ASSERT_TRUE(r.session.tabs[0].locked);
        LE_ASSERT_FALSE(r.session.tabs[1].locked);
        LE_ASSERT_STR(L"PC", r.session.tabs[1].location.title);
        LE_ASSERT_INT(1, r.session.activeIndex);
        LE_ASSERT_STR(L"C:\\Work", Names(r.session.tabs[0].back));
        LE_ASSERT_STR(L"資料=1", r.session.tabs[0].forward.at(0).title);
        LE_ASSERT_TRUE(r.session.window.valid);
        LE_ASSERT_INT(100, r.session.window.left);
        LE_ASSERT_STR(L"C:\\Work\\案件A|C:\\Work", Names(r.addressHistory.Items()));
    }

    // UT-43（内容の一部だけ）：選んだ内容だけを書き、Contents にない内容は読まない
    TEST_METHOD(UT43_PartialContents) {
        le::TransferData src = Sample();
        le::TransferData r;
        le::LoadInfo info;

        // 設定だけ
        std::wstring text = le::SerializeTransfer(src, le::kTransferSettings);
        LE_ASSERT_TRUE(Has(text, L"Contents=Settings\n"));
        LE_ASSERT_FALSE(Has(text, L"[Session]"));
        LE_ASSERT_FALSE(Has(text, L"[AddressHistory]"));
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(le::kTransferSettings, r.contents);
        LE_ASSERT_INT(0, r.session.tabs.size());
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::SingleRow);

        // 既定の選択（ウィンドウなし）
        text = le::SerializeTransfer(src, le::kTransferDefaultExport);
        LE_ASSERT_FALSE(Has(text, L"[Window]"));
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(le::kTransferDefaultExport, r.contents);
        LE_ASSERT_FALSE(r.session.window.valid);

        // タブだけ（戻る/進む履歴なし）
        text = le::SerializeTransfer(src, le::kTransferTabs);
        LE_ASSERT_FALSE(Has(text, L"Back0="));
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(le::kTransferTabs, r.contents);
        LE_ASSERT_INT(2, r.session.tabs.size());
        LE_ASSERT_INT(0, r.session.tabs[0].back.size());

        // 戻る/進む履歴だけ（タブなし）は書かない
        text = le::SerializeTransfer(src, le::kTransferTabHistory);
        LE_ASSERT_TRUE(Has(text, L"Contents=\n"));
        LE_ASSERT_FALSE(Has(text, L"Back0="));
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(0, r.contents);

        // ウィンドウだけ。位置が分からないときは書かない
        text = le::SerializeTransfer(src, le::kTransferWindow);
        LE_ASSERT_TRUE(Has(text, L"[Window]"));
        LE_ASSERT_FALSE(Has(text, L"[Session]"));
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(le::kTransferWindow, r.contents);
        LE_ASSERT_INT(100, r.session.window.left);
        src.session.window.valid = false;
        LE_ASSERT_FALSE(Has(le::SerializeTransfer(src, le::kTransferAll), L"[Window]"));

        // Contents の大文字・小文字の違い、前後の空白、知らない名前。Contents にないセクションは読まない
        text = L"[Export]\nVersion=1\nContents= settings , foo ,ADDRESSHISTORY\n[General]\nVersion=1\nTabLayout=SingleRow\n"
               L"[Session]\nVersion=1\nTabCount=1\n[Tab0]\nLocation=C:\\x\n[AddressHistory]\nVersion=1\nCount=1\nItem0=C:\\a\n";
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_INT(le::kTransferSettings | le::kTransferAddressHistory, r.contents);
        LE_ASSERT_INT(0, r.session.tabs.size());
        LE_ASSERT_STR(L"C:\\a", Names(r.addressHistory.Items()));
    }

    // UT-43（正しくない値）：範囲外・読めない値は既定値にし、警告を残す
    TEST_METHOD(UT43_InvalidValues) {
        std::wstring text = L"[Export]\nVersion=1\nContents=Settings,Tabs\n[General]\nViewCacheCount=99\nTabLayout=Foo\n"
                            L"[Session]\nVersion=1\nTabCount=2\nActiveIndex=9\n[Tab0]\nLocation=\n[Tab1]\nLocation=C:\\y\n";
        le::TransferData r;
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTransfer(text, &r, &info));
        LE_ASSERT_TRUE(info.warnings.size() >= 3);  // ViewCacheCount、TabLayout、場所が空のタブ
        LE_ASSERT_INT(10, r.settings.viewCacheCount);
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::MultiRow);
        LE_ASSERT_STR(L"C:\\y", TabNames(r.session));
        LE_ASSERT_INT(0, r.session.activeIndex);
    }

    // UT-43（読み込めないファイル）：失敗になり、ファイルは退避しない
    TEST_METHOD(UT43_UnreadableFiles) {
        le::TransferData r;
        le::LoadInfo info;
        LE_ASSERT_FALSE(le::ParseTransfer(L"[General]\nVersion=1\nShowUpButton=1\n", &r, &info));  // settings.ini
        LE_ASSERT_FALSE(le::ParseTransfer(L"[Export]\nVersion=2\nContents=Settings\n", &r, &info));
        LE_ASSERT_FALSE(le::ParseTransfer(L"[Export]\nVersion=1\nContents=Tabs\n", &r, &info));  // [Session] がない
        LE_ASSERT_FALSE(le::ParseTransfer(L"[Export]\nVersion=1\nContents=Settings\n[General]\nVersion=7\n", &r, &info));

        std::wstring dir = letest::PrepareUnitDir(L"transfer");
        std::wstring path = dir + L"\\export.ini";
        info = le::LoadTransfer(path, &r);
        LE_ASSERT_INT(le::LoadResult::NotFound, info.result);

        LE_ASSERT_TRUE(le::SaveTransfer(path, Sample(), le::kTransferAll));
        info = le::LoadTransfer(path, &r);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(le::kTransferAll, r.contents);

        const std::string broken[] = {std::string("\xEF\xBB\xBF[Export]\r\nVersion=1\r\nContents=\xFF\xFE\r\n"),
                                      Utf8(L"[Export]\r\nVersion=2\r\n")};
        for (const std::string& bytes : broken) {
            letest::WriteBytes(path, bytes);
            info = le::LoadTransfer(path, &r);
            LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
            LE_ASSERT_INT(0, r.contents);
            LE_ASSERT_TRUE(info.brokenPath.empty());
            LE_ASSERT_TRUE(le::FileExists(path));  // 利用者のファイルなので、そのまま残す
        }
    }

    // UT-44：インポートの結果（設計書 4.19 の表）
    TEST_METHOD(UT44_ImportResult) {
        le::TransferData cur;
        cur.contents = le::kTransferAll;
        cur.session.tabs = {Tab(L"C:\\cur1", false, {Loc(L"C:\\cb")}), Tab(L"C:\\cur2", true)};
        cur.session.activeIndex = 1;
        cur.session.window = Window(10);
        cur.addressHistory.Add(Loc(L"C:\\shared"));
        cur.addressHistory.Add(Loc(L"C:\\ca"));  // 新しい順：ca, shared
        le::TransferData file;
        file.contents = le::kTransferAll;
        file.settings.tabLayout = le::TabLayout::SingleRow;
        file.session.tabs = {Tab(L"C:\\f1", false, {Loc(L"C:\\fb")}), Tab(L"C:\\f2")};
        file.session.activeIndex = 0;
        file.session.window = Window(20);
        file.addressHistory.Add(Loc(L"C:\\SHARED"));
        file.addressHistory.Add(Loc(L"C:\\fa"));  // 新しい順：fa, SHARED

        // すべて置き換える：選択中のタブもファイルのとおり
        le::TransferData r = le::BuildImportResult(cur, file, le::kTransferAll, false);
        LE_ASSERT_INT(le::kTransferAll, r.contents);
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_STR(L"C:\\f1|C:\\f2", TabNames(r.session));
        LE_ASSERT_INT(0, r.session.activeIndex);
        LE_ASSERT_STR(L"C:\\fb", Names(r.session.tabs[0].back));
        LE_ASSERT_INT(20, r.session.window.left);
        LE_ASSERT_STR(L"C:\\fa|C:\\SHARED", Names(r.addressHistory.Items()));

        // すべて今の後ろに追加する：選択中のタブは今のまま。アドレスバーの履歴は重なる場所を除いて後ろへ
        r = le::BuildImportResult(cur, file, le::kTransferAll, true);
        LE_ASSERT_STR(L"C:\\cur1|C:\\cur2|C:\\f1|C:\\f2", TabNames(r.session));
        LE_ASSERT_INT(1, r.session.activeIndex);
        LE_ASSERT_TRUE(r.session.tabs[1].locked);
        LE_ASSERT_STR(L"C:\\cb", Names(r.session.tabs[0].back));
        LE_ASSERT_STR(L"C:\\fb", Names(r.session.tabs[2].back));
        LE_ASSERT_STR(L"C:\\ca|C:\\shared|C:\\fa", Names(r.addressHistory.Items()));
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_INT(20, r.session.window.left);

        // タブだけ（戻る/進む履歴なし）：ファイルのタブは履歴なし。ほかは今のまま
        r = le::BuildImportResult(cur, file, le::kTransferTabs, false);
        LE_ASSERT_STR(L"C:\\f1|C:\\f2", TabNames(r.session));
        LE_ASSERT_INT(0, r.session.tabs[0].back.size());
        LE_ASSERT_TRUE(r.settings.tabLayout == le::TabLayout::MultiRow);
        LE_ASSERT_INT(10, r.session.window.left);
        LE_ASSERT_STR(L"C:\\ca|C:\\shared", Names(r.addressHistory.Items()));

        // 戻る/進む履歴だけ（タブなし）は読まない。ファイルにない内容を選んでも今のまま
        file.contents = le::kTransferSettings | le::kTransferTabs | le::kTransferTabHistory;
        r = le::BuildImportResult(cur, file, le::kTransferTabHistory | le::kTransferWindow | le::kTransferAddressHistory, false);
        LE_ASSERT_STR(L"C:\\cur1|C:\\cur2", TabNames(r.session));
        LE_ASSERT_INT(10, r.session.window.left);
        LE_ASSERT_STR(L"C:\\ca|C:\\shared", Names(r.addressHistory.Items()));

        // 何も選ばない：今のまま
        r = le::BuildImportResult(cur, file, 0, false);
        LE_ASSERT_STR(L"C:\\cur1|C:\\cur2", TabNames(r.session));
        LE_ASSERT_INT(1, r.session.activeIndex);

        // アドレスバーの履歴の追加は 25 件まで
        le::TransferData many = cur;
        many.addressHistory = le::AddressHistory();
        for (int i = 19; i >= 0; --i) many.addressHistory.Add(Loc(le::Fmt(L"C:\\c%02d", i)));  // c00〜c19（新しい順）
        le::TransferData f2;
        f2.contents = le::kTransferAddressHistory;
        for (int i = 9; i >= 0; --i) f2.addressHistory.Add(Loc(le::Fmt(L"C:\\f%02d", i)));  // f00〜f09
        r = le::BuildImportResult(many, f2, le::kTransferAddressHistory, true);
        LE_ASSERT_INT(25, r.addressHistory.Count());
        LE_ASSERT_STR(L"C:\\c00", r.addressHistory.Items().front().parsingName);
        LE_ASSERT_STR(L"C:\\c19", r.addressHistory.Items()[19].parsingName);
        LE_ASSERT_STR(L"C:\\f04", r.addressHistory.Items().back().parsingName);
    }
};

}  // namespace LightExplorerUnitTests
