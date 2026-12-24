// UT-05〜08・31・32・35・36・39：設定（settings.ini）
#include "TestCommon.h"
#include "../../core/Settings.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

// 既定値になっているか
void AssertDefaults(const le::Settings& s) {
    LE_ASSERT_TRUE(s.showUpButton);
    LE_ASSERT_INT(le::NewTabFolder::Current, s.newTabFolder);
    LE_ASSERT_STR(L"", s.newTabCustomPath);
    LE_ASSERT_INT(10, s.viewCacheCount);
    LE_ASSERT_TRUE(s.sidePanelVisible);
    LE_ASSERT_FALSE(s.previewPaneVisible);
    LE_ASSERT_FALSE(s.detailsPaneVisible);
    LE_ASSERT_TRUE(s.statusBarVisible);
    LE_ASSERT_INT(0, s.favorites.size());
    LE_ASSERT_INT(5000, s.restartNoticeGdi);
    LE_ASSERT_INT(500, s.restartNoticeMemoryMB);
    LE_ASSERT_INT(600, s.resourceCheckSeconds);
    LE_ASSERT_INT(-1, s.tabLineColor);
    LE_ASSERT_INT(60, s.connectionCheckSeconds);
}

// 既定値とすべて違う設定
le::Settings NonDefaultSettings() {
    le::Settings s;
    s.showUpButton = false;
    s.newTabFolder = le::NewTabFolder::Custom;
    s.newTabCustomPath = L"C:\\テスト用\\新しいタブ";
    s.viewCacheCount = 25;
    s.sidePanelVisible = false;
    s.previewPaneVisible = true;
    s.detailsPaneVisible = true;
    s.statusBarVisible = false;
    s.favorites = {L"C:\\お気に入り\\1", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}", L"D:\\fav=2"};
    s.restartNoticeGdi = 0;
    s.restartNoticeMemoryMB = 1234;
    s.resourceCheckSeconds = 5;
    s.tabLineColor = 0x12AB34;
    s.connectionCheckSeconds = 0;
    return s;
}

std::string Utf8(const std::wstring& s) { return "\xEF\xBB\xBF" + le::ToUtf8(s); }

}  // namespace

TEST_CLASS(SettingsTests) {
public:
    // UT-05：ファイルがない
    TEST_METHOD(UT05_DefaultsWhenMissing) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_missing");
        le::Settings s = NonDefaultSettings();  // 読み込み前の値は残らない
        le::LoadInfo info = le::LoadSettings(dir + L"\\settings.ini", &s);
        LE_ASSERT_INT(le::LoadResult::NotFound, info.result);
        LE_ASSERT_STR(L"", info.brokenPath);
        AssertDefaults(s);
        // 空のファイル、[General] だけのファイルも既定値になる
        letest::WriteBytes(dir + L"\\empty.ini", "");
        info = le::LoadSettings(dir + L"\\empty.ini", &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        AssertDefaults(s);
        letest::WriteBytes(dir + L"\\general.ini", Utf8(L"[General]\r\nVersion=1\r\n"));
        info = le::LoadSettings(dir + L"\\general.ini", &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(0, info.warnings.size());
        AssertDefaults(s);
    }

    // UT-06：範囲外の値（保持数 0・51）、不正な値、範囲の端（保持数 1・50）
    TEST_METHOD(UT06_InvalidValuesCorrected) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_invalid");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;

        // 保持数：範囲外・数値でない値は 10 になり、警告が残る
        const wchar_t* badCache[] = {L"0", L"51", L"-1", L"abc", L"10x", L"", L"99999999999"};
        for (const wchar_t* v : badCache) {
            letest::WriteBytes(path, Utf8(L"[General]\r\nViewCacheCount=" + std::wstring(v) + L"\r\n"));
            le::LoadInfo info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(le::LoadResult::Ok, info.result);
            LE_ASSERT_INT(10, s.viewCacheCount);
            LE_ASSERT_INT(1, info.warnings.size());
        }
        // 範囲の端（1・50）はそのまま使う
        const int goodCache[] = {1, 50};
        for (int v : goodCache) {
            letest::WriteBytes(path, Utf8(le::Fmt(L"[General]\r\nViewCacheCount=%d\r\n", v)));
            le::LoadInfo info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(v, s.viewCacheCount);
            LE_ASSERT_INT(0, info.warnings.size());
        }

        // 0／1 以外の表示設定、不正な「新しいタブで開くフォルダ」
        letest::WriteBytes(path, Utf8(L"[General]\r\n"
                                      L"ShowUpButton=yes\r\n"
                                      L"SidePanelVisible=2\r\n"
                                      L"PreviewPaneVisible=true\r\n"
                                      L"DetailsPaneVisible=\r\n"
                                      L"StatusBarVisible=いいえ\r\n"
                                      L"NewTabFolder=Desktop\r\n"));
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        AssertDefaults(s);
        LE_ASSERT_INT(6, info.warnings.size());

        // 「指定したフォルダ」なのにフォルダが空
        letest::WriteBytes(path, Utf8(L"[General]\r\nNewTabFolder=Custom\r\nNewTabCustomPath=\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(le::NewTabFolder::Current, s.newTabFolder);
        LE_ASSERT_INT(1, info.warnings.size());

        // お気に入りの件数が上限（50）を超える
        letest::WriteBytes(path, Utf8(L"[General]\r\n[Favorites]\r\nCount=1000\r\nItem0=C:\\a\r\nItem60=C:\\b\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(1, s.favorites.size());
        LE_ASSERT_STR(L"C:\\a", s.favorites[0]);
    }

    // UT-07：保存して読み直す
    TEST_METHOD(UT07_SaveAndLoad) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_roundtrip");
        std::wstring path = dir + L"\\settings.ini";
        const le::Settings saved = NonDefaultSettings();
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));

        le::Settings s;
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.showUpButton == saved.showUpButton);
        LE_ASSERT_INT(saved.newTabFolder, s.newTabFolder);
        LE_ASSERT_STR(saved.newTabCustomPath, s.newTabCustomPath);
        LE_ASSERT_INT(saved.viewCacheCount, s.viewCacheCount);
        LE_ASSERT_TRUE(s.sidePanelVisible == saved.sidePanelVisible);
        LE_ASSERT_TRUE(s.previewPaneVisible == saved.previewPaneVisible);
        LE_ASSERT_TRUE(s.detailsPaneVisible == saved.detailsPaneVisible);
        LE_ASSERT_TRUE(s.statusBarVisible == saved.statusBarVisible);
        LE_ASSERT_INT(saved.favorites.size(), s.favorites.size());
        for (size_t i = 0; i < saved.favorites.size(); ++i) LE_ASSERT_STR(saved.favorites[i], s.favorites[i]);
        LE_ASSERT_INT(saved.restartNoticeGdi, s.restartNoticeGdi);
        LE_ASSERT_INT(saved.restartNoticeMemoryMB, s.restartNoticeMemoryMB);
        LE_ASSERT_INT(saved.resourceCheckSeconds, s.resourceCheckSeconds);
        LE_ASSERT_INT(saved.tabLineColor, s.tabLineColor);
        LE_ASSERT_INT(saved.connectionCheckSeconds, s.connectionCheckSeconds);

        // 「PC」も保存・復元できる
        le::Settings pc;
        pc.newTabFolder = le::NewTabFolder::PC;
        LE_ASSERT_TRUE(le::SaveSettings(path, pc));
        le::LoadSettings(path, &s);
        LE_ASSERT_INT(le::NewTabFolder::PC, s.newTabFolder);

        // 既定値のまま保存して読み直すと既定値
        LE_ASSERT_TRUE(le::SaveSettings(path, le::Settings()));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        AssertDefaults(s);

        // お気に入りは 50 件まで保存する
        le::Settings many;
        for (int i = 0; i < 60; ++i) many.favorites.push_back(le::Fmt(L"C:\\fav\\%d", i));
        LE_ASSERT_TRUE(le::SaveSettings(path, many));
        le::LoadSettings(path, &s);
        LE_ASSERT_INT(50, s.favorites.size());
        LE_ASSERT_STR(L"C:\\fav\\49", s.favorites[49]);
        LE_ASSERT_FALSE(le::FileExists(path + L".tmp"));
    }

    // UT-31：再起動のおすすめの設定（RestartNoticeGdi・RestartNoticeMemoryMB・ResourceCheckSeconds）
    TEST_METHOD(UT31_RestartNoticeSettings) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_restart");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;
        const struct {
            const wchar_t* key;
            int le::Settings::*field;
            int def;
            std::vector<int> good;            // 範囲の端など、そのまま使う値
            std::vector<const wchar_t*> bad;  // 既定値に補正される値
        } cases[] = {
            {L"RestartNoticeGdi", &le::Settings::restartNoticeGdi, 5000, {0, 1, 9999}, {L"-1", L"10000", L"abc", L"", L"5000x"}},
            {L"RestartNoticeMemoryMB", &le::Settings::restartNoticeMemoryMB, 500, {0, 1, 100000}, {L"-1", L"100001", L"MB", L""}},
            {L"ResourceCheckSeconds", &le::Settings::resourceCheckSeconds, 600, {5, 3600}, {L"0", L"4", L"3601", L"10分", L""}},
        };
        for (const auto& c : cases) {
            for (int v : c.good) {
                letest::WriteBytes(path, Utf8(le::Fmt(L"[General]\r\n%ls=%d\r\n", c.key, v)));
                le::LoadInfo info = le::LoadSettings(path, &s);
                LE_ASSERT_INT(le::LoadResult::Ok, info.result);
                LE_ASSERT_INT(v, s.*c.field);
                LE_ASSERT_INT(0, info.warnings.size());
            }
            for (const wchar_t* v : c.bad) {
                letest::WriteBytes(path, Utf8(le::Fmt(L"[General]\r\n%ls=%ls\r\n", c.key, v)));
                le::LoadInfo info = le::LoadSettings(path, &s);
                LE_ASSERT_INT(le::LoadResult::Ok, info.result);
                LE_ASSERT_INT(c.def, s.*c.field);
                LE_ASSERT_INT(1, info.warnings.size());
            }
        }
        // 保存したファイルに 3 つの項目が書かれ、読み直すと同じ値に戻る
        le::Settings saved;
        saved.restartNoticeGdi = 1;
        saved.restartNoticeMemoryMB = 0;
        saved.resourceCheckSeconds = 3600;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        std::string bytes = letest::ReadBytes(path);
        LE_ASSERT_TRUE(bytes.find("RestartNoticeGdi=1") != std::string::npos);
        LE_ASSERT_TRUE(bytes.find("RestartNoticeMemoryMB=0") != std::string::npos);
        LE_ASSERT_TRUE(bytes.find("ResourceCheckSeconds=3600") != std::string::npos);
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_INT(1, s.restartNoticeGdi);
        LE_ASSERT_INT(0, s.restartNoticeMemoryMB);
        LE_ASSERT_INT(3600, s.resourceCheckSeconds);
    }

    // UT-32：選択中のタブの上の線の色（TabLineColor。RRGGBB、先頭の # は省略可、空は既定）
    TEST_METHOD(UT32_TabLineColor) {
        int v = 0;
        LE_ASSERT_TRUE(le::ParseColorText(L"", &v));
        LE_ASSERT_INT(-1, v);
        LE_ASSERT_TRUE(le::ParseColorText(L"FF0000", &v));
        LE_ASSERT_INT(0xFF0000, v);
        LE_ASSERT_TRUE(le::ParseColorText(L"#00ff7f", &v));
        LE_ASSERT_INT(0x00FF7F, v);
        LE_ASSERT_TRUE(le::ParseColorText(L" 0078D7 ", &v));
        LE_ASSERT_INT(0x0078D7, v);
        const wchar_t* bad[] = {L"red", L"12345", L"1234567", L"GG0000", L"#", L"#12 456"};
        for (const wchar_t* b : bad) LE_ASSERT_FALSE(le::ParseColorText(b, &v));
        LE_ASSERT_STR(L"", le::FormatColorText(-1));
        LE_ASSERT_STR(L"0078D7", le::FormatColorText(0x0078D7));
        LE_ASSERT_STR(L"FF0000", le::FormatColorText(0xFF0000));

        std::wstring dir = letest::PrepareUnitDir(L"settings_linecolor");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;
        // 読める値・空（既定）
        letest::WriteBytes(path, Utf8(L"[General]\r\nTabLineColor=#C42B1C\r\n"));
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_INT(0xC42B1C, s.tabLineColor);
        letest::WriteBytes(path, Utf8(L"[General]\r\nTabLineColor=\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_INT(-1, s.tabLineColor);
        // 不正な値は既定にし、警告を記録する
        letest::WriteBytes(path, Utf8(L"[General]\r\nTabLineColor=blue\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(1, info.warnings.size());
        LE_ASSERT_INT(-1, s.tabLineColor);
        // 保存：既定は空、指定した色は RRGGBB
        le::Settings saved;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        LE_ASSERT_TRUE(letest::ReadBytes(path).find("TabLineColor=\r\n") != std::string::npos);
        saved.tabLineColor = 0x0078D7;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        LE_ASSERT_TRUE(letest::ReadBytes(path).find("TabLineColor=0078D7") != std::string::npos);
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0x0078D7, s.tabLineColor);
    }

    // UT-35：接続の確認の間隔（ConnectionCheckSeconds。0 は確認しない、または 5〜3600 秒）
    TEST_METHOD(UT35_ConnectionCheckSeconds) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_connection");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;
        for (int v : {0, 5, 60, 3600}) {
            letest::WriteBytes(path, Utf8(le::Fmt(L"[General]\r\nConnectionCheckSeconds=%d\r\n", v)));
            le::LoadInfo info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(le::LoadResult::Ok, info.result);
            LE_ASSERT_INT(v, s.connectionCheckSeconds);
            LE_ASSERT_INT(0, info.warnings.size());
        }
        // 範囲外・数値でない値は既定（60 秒）にし、警告を記録する
        for (const wchar_t* v : {L"-1", L"1", L"4", L"3601", L"1分", L""}) {
            letest::WriteBytes(path, Utf8(le::Fmt(L"[General]\r\nConnectionCheckSeconds=%ls\r\n", v)));
            le::LoadInfo info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(le::LoadResult::Ok, info.result);
            LE_ASSERT_INT(60, s.connectionCheckSeconds);
            LE_ASSERT_INT(1, info.warnings.size());
        }
        // 保存したファイルに書かれ、読み直すと同じ値に戻る
        le::Settings saved;
        saved.connectionCheckSeconds = 0;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        LE_ASSERT_TRUE(letest::ReadBytes(path).find("ConnectionCheckSeconds=0") != std::string::npos);
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_INT(0, s.connectionCheckSeconds);
    }

    // UT-08：壊れたファイル
    TEST_METHOD(UT08_CorruptFileMovedAside) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_corrupt");
        const struct {
            const wchar_t* name;
            std::string bytes;
        } cases[] = {
            {L"invalid_utf8.ini", std::string("[General]\r\nShowUpButton=\x82\xA0\r\n")},  // Shift_JIS の「あ」
            {L"nul.ini", std::string("[General]\0\r\n", 12)},
            {L"version.ini", Utf8(L"[General]\r\nVersion=2\r\nShowUpButton=0\r\n")},  // 読めない版数
        };
        for (const auto& c : cases) {
            std::wstring path = dir + L"\\" + c.name;
            letest::WriteBytes(path, c.bytes);
            le::Settings s = NonDefaultSettings();
            le::LoadInfo info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
            AssertDefaults(s);
            // 別名で退避され、元の名前のファイルはなくなる
            LE_ASSERT_TRUE(le::IStartsWith(info.brokenPath, path + L".broken-"));
            LE_ASSERT_TRUE(le::FileExists(info.brokenPath));
            LE_ASSERT_FALSE(le::FileExists(path));
            LE_ASSERT_TRUE(info.warnings.size() >= 1);
            // 退避した後は「ファイルがない」として扱われ、保存し直せる
            LE_ASSERT_TRUE(le::SaveSettings(path, le::Settings()));
            LE_ASSERT_INT(le::LoadResult::Ok, le::LoadSettings(path, &s).result);
        }
    }
    // UT-36：タブの表示方法（TabLayout）・閉じるボタンの常時表示（TabCloseAlways）・鍵アイコンの色（LockIconColor）
    TEST_METHOD(UT36_TabBarSettings) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_tabbar");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;
        // 既定値：複数段・常に表示・灰色（-1）
        LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::MultiRow);
        LE_ASSERT_TRUE(s.tabCloseAlways);
        LE_ASSERT_INT(-1, s.lockIconColor);
        letest::WriteBytes(path, Utf8(L"[General]\r\nShowUpButton=1\r\n"));
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::MultiRow);
        LE_ASSERT_TRUE(s.tabCloseAlways);
        LE_ASSERT_INT(-1, s.lockIconColor);

        // 読める値（大文字小文字の違いも読める）
        letest::WriteBytes(path, Utf8(L"[General]\r\nTabLayout=singlerow\r\nTabCloseAlways=0\r\nLockIconColor=#C42B1C\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_FALSE(s.tabCloseAlways);
        LE_ASSERT_INT(0xC42B1C, s.lockIconColor);
        letest::WriteBytes(path, Utf8(L"[General]\r\nTabLayout=MultiRow\r\nTabCloseAlways=1\r\nLockIconColor=\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::MultiRow);
        LE_ASSERT_TRUE(s.tabCloseAlways);
        LE_ASSERT_INT(-1, s.lockIconColor);

        // 不正な値は既定値にし、警告を記録する（項目ごとに 1 件）
        const wchar_t* badLayout[] = {L"Single", L"2", L""};
        for (const wchar_t* v : badLayout) {
            letest::WriteBytes(path, Utf8(L"[General]\r\nTabLayout=" + std::wstring(v) + L"\r\n"));
            info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(1, info.warnings.size());
            LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::MultiRow);
        }
        const wchar_t* badClose[] = {L"2", L"yes"};
        for (const wchar_t* v : badClose) {
            letest::WriteBytes(path, Utf8(L"[General]\r\nTabCloseAlways=" + std::wstring(v) + L"\r\n"));
            info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(1, info.warnings.size());
            LE_ASSERT_TRUE(s.tabCloseAlways);
        }
        const wchar_t* badColor[] = {L"red", L"12345"};
        for (const wchar_t* v : badColor) {
            letest::WriteBytes(path, Utf8(L"[General]\r\nLockIconColor=" + std::wstring(v) + L"\r\n"));
            info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(1, info.warnings.size());
            LE_ASSERT_INT(-1, s.lockIconColor);
        }

        // 保存して読み直す
        le::Settings saved;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        std::string text = letest::ReadBytes(path);
        LE_ASSERT_TRUE(text.find("TabLayout=MultiRow\r\n") != std::string::npos);
        LE_ASSERT_TRUE(text.find("TabCloseAlways=1\r\n") != std::string::npos);
        LE_ASSERT_TRUE(text.find("LockIconColor=\r\n") != std::string::npos);
        saved.tabLayout = le::TabLayout::SingleRow;
        saved.tabCloseAlways = false;
        saved.lockIconColor = 0x0078D7;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.tabLayout == le::TabLayout::SingleRow);
        LE_ASSERT_FALSE(s.tabCloseAlways);
        LE_ASSERT_INT(0x0078D7, s.lockIconColor);
    }

    // UT-39：アドレスバーの履歴の一覧の表示（AddressHistoryDropdown。NAV-09）
    TEST_METHOD(UT39_AddressHistoryDropdown) {
        std::wstring dir = letest::PrepareUnitDir(L"settings_addrhistory");
        std::wstring path = dir + L"\\settings.ini";
        le::Settings s;
        LE_ASSERT_TRUE(s.addressHistoryDropdown);  // 既定値：表示する
        letest::WriteBytes(path, Utf8(L"[General]\r\nShowUpButton=1\r\n"));
        le::LoadInfo info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.addressHistoryDropdown);

        letest::WriteBytes(path, Utf8(L"[General]\r\nAddressHistoryDropdown=0\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_FALSE(s.addressHistoryDropdown);
        letest::WriteBytes(path, Utf8(L"[General]\r\nAddressHistoryDropdown=1\r\n"));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_TRUE(s.addressHistoryDropdown);

        // 不正な値は既定値にし、警告を記録する
        const wchar_t* bad[] = {L"2", L"yes"};
        for (const wchar_t* v : bad) {
            letest::WriteBytes(path, Utf8(L"[General]\r\nAddressHistoryDropdown=" + std::wstring(v) + L"\r\n"));
            info = le::LoadSettings(path, &s);
            LE_ASSERT_INT(1, info.warnings.size());
            LE_ASSERT_TRUE(s.addressHistoryDropdown);
        }

        // 保存して読み直す
        le::Settings saved;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        LE_ASSERT_TRUE(letest::ReadBytes(path).find("AddressHistoryDropdown=1\r\n") != std::string::npos);
        saved.addressHistoryDropdown = false;
        LE_ASSERT_TRUE(le::SaveSettings(path, saved));
        info = le::LoadSettings(path, &s);
        LE_ASSERT_INT(0, info.warnings.size());
        LE_ASSERT_FALSE(s.addressHistoryDropdown);
    }
};

}  // namespace LightExplorerUnitTests
