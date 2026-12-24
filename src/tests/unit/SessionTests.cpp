// UT-09〜12：タブ情報（session.ini）
#include "TestCommon.h"
#include "../../core/Settings.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

const wchar_t kPcGuid[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";

le::TabSnapshot Tab(const std::wstring& path, const std::wstring& title, bool locked = false) {
    le::TabSnapshot t;
    t.location.parsingName = path;
    t.location.title = title;
    t.locked = locked;
    return t;
}

void AssertSameTabs(const le::SessionData& expected, const le::SessionData& actual) {
    LE_ASSERT_INT(expected.tabs.size(), actual.tabs.size());
    for (size_t i = 0; i < expected.tabs.size(); ++i) {
        LE_ASSERT_STR(expected.tabs[i].location.parsingName, actual.tabs[i].location.parsingName);
        LE_ASSERT_STR(expected.tabs[i].location.title, actual.tabs[i].location.title);
        LE_ASSERT_TRUE(expected.tabs[i].locked == actual.tabs[i].locked);
    }
    LE_ASSERT_INT(expected.activeIndex, actual.activeIndex);
}

std::string Utf8(const std::wstring& s) { return "\xEF\xBB\xBF" + le::ToUtf8(s); }

}  // namespace

TEST_CLASS(SessionTests) {
public:
    // UT-09：保存して読み直す（場所、名前、ロック、選択中のタブ、ウィンドウの位置）
    TEST_METHOD(UT09_SaveAndLoad) {
        std::wstring dir = letest::PrepareUnitDir(L"session_roundtrip");
        std::wstring path = dir + L"\\session.ini";
        le::SessionData saved;
        saved.tabs.push_back(Tab(dir + L"\\nav\\a", L"a"));
        saved.tabs.push_back(Tab(dir + L"\\nav\\日本語 フォルダ", L"日本語 フォルダ", true));
        saved.tabs.push_back(Tab(kPcGuid, L"PC"));
        saved.tabs.push_back(Tab(dir + L"\\nav\\a\\b", L"b", true));
        saved.activeIndex = 2;
        saved.window.valid = true;
        saved.window.left = -1200;  // 左側のモニター
        saved.window.top = 80;
        saved.window.right = -100;
        saved.window.bottom = 900;
        saved.window.maximized = true;
        LE_ASSERT_TRUE(le::SaveSession(path, saved));

        le::SessionData s;
        le::LoadInfo info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_INT(0, info.warnings.size());
        AssertSameTabs(saved, s);
        LE_ASSERT_TRUE(s.window.valid);
        LE_ASSERT_INT(-1200, s.window.left);
        LE_ASSERT_INT(80, s.window.top);
        LE_ASSERT_INT(-100, s.window.right);
        LE_ASSERT_INT(900, s.window.bottom);
        LE_ASSERT_TRUE(s.window.maximized);

        // テキストファイル（UTF-8 の INI 形式）で保存されている（ENV-07）
        std::wstring text;
        LE_ASSERT_INT(le::ReadResult::Ok, le::ReadTextFile(path, &text));
        LE_ASSERT_TRUE(text.find(L"[Session]") != std::wstring::npos);
        LE_ASSERT_TRUE(text.find(L"Title=日本語 フォルダ") != std::wstring::npos);

        // ウィンドウの位置がない（無効）ときは保存せず、読み込んでも無効のまま
        saved.window = le::WindowRect();
        LE_ASSERT_TRUE(le::SaveSession(path, saved));
        info = le::LoadSession(path, &s);
        LE_ASSERT_FALSE(s.window.valid);
        AssertSameTabs(saved, s);

        // ファイルがない
        info = le::LoadSession(dir + L"\\none.ini", &s);
        LE_ASSERT_INT(le::LoadResult::NotFound, info.result);
        LE_ASSERT_INT(0, s.tabs.size());
    }

    // UT-10：場所が空のタブ、範囲外の選択位置
    TEST_METHOD(UT10_SkipEmptyAndClampActive) {
        std::wstring dir = letest::PrepareUnitDir(L"session_invalid");
        std::wstring path = dir + L"\\session.ini";
        const std::wstring tabs =
            L"[Tab0]\r\nLocation=C:\\t\\a\r\nTitle=a\r\n"
            L"[Tab1]\r\nLocation=\r\nTitle=場所なし\r\n"
            L"[Tab2]\r\nTitle=キーなし\r\n"
            L"[Tab3]\r\nLocation=C:\\t\\d\r\nLocked=1\r\n";  // 名前がないときは場所を名前にする

        // 選択位置が範囲外（大きすぎる・負）のときは先頭
        const int badActive[] = {9, 4, -1};
        for (int active : badActive) {
            letest::WriteBytes(path, Utf8(le::Fmt(L"[Session]\r\nVersion=1\r\nTabCount=4\r\nActiveIndex=%d\r\n", active) + tabs));
            le::SessionData s;
            le::LoadInfo info = le::LoadSession(path, &s);
            LE_ASSERT_INT(le::LoadResult::Ok, info.result);
            LE_ASSERT_INT(2, s.tabs.size());  // 空のタブは読み飛ばす
            LE_ASSERT_STR(L"C:\\t\\a", s.tabs[0].location.parsingName);
            LE_ASSERT_STR(L"C:\\t\\d", s.tabs[1].location.parsingName);
            LE_ASSERT_STR(L"C:\\t\\d", s.tabs[1].location.title);
            LE_ASSERT_TRUE(s.tabs[1].locked);
            LE_ASSERT_INT(0, s.activeIndex);
            LE_ASSERT_INT(2, info.warnings.size());
        }

        // 選択していたタブの前に空のタブがあるときは、詰めた後の位置を選択する
        letest::WriteBytes(path, Utf8(L"[Session]\r\nVersion=1\r\nTabCount=4\r\nActiveIndex=3\r\n" + tabs));
        le::SessionData s;
        le::LoadSession(path, &s);
        LE_ASSERT_INT(1, s.activeIndex);

        // 小さすぎるウィンドウの位置は無効として扱う
        letest::WriteBytes(path, Utf8(L"[Session]\r\nVersion=1\r\nTabCount=1\r\n"
                                      L"[Window]\r\nLeft=0\r\nTop=0\r\nRight=100\r\nBottom=100\r\n"
                                      L"[Tab0]\r\nLocation=C:\\t\\a\r\n"));
        le::LoadSession(path, &s);
        LE_ASSERT_FALSE(s.window.valid);
        LE_ASSERT_INT(1, s.tabs.size());

        // タブの数が不正（負の数）なときは、壊れたファイルとして扱う
        letest::WriteBytes(path, Utf8(L"[Session]\r\nVersion=1\r\nTabCount=-1\r\n"));
        le::LoadInfo info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
        LE_ASSERT_INT(0, s.tabs.size());
    }

    // UT-11：本体が壊れ、.bak が正常
    TEST_METHOD(UT11_RecoverFromBackup) {
        std::wstring dir = letest::PrepareUnitDir(L"session_recover");
        std::wstring path = dir + L"\\session.ini";
        std::wstring bak = path + L".bak";

        le::SessionData first;
        first.tabs.push_back(Tab(L"C:\\t\\1 回目", L"1 回目"));
        le::SessionData second;
        second.tabs.push_back(Tab(L"C:\\t\\2 回目 A", L"2 回目 A"));
        second.tabs.push_back(Tab(L"C:\\t\\2 回目 B", L"2 回目 B", true));
        second.activeIndex = 1;
        LE_ASSERT_TRUE(le::SaveSession(path, first));
        LE_ASSERT_TRUE(le::SaveSession(path, second));  // first は .bak に残る
        LE_ASSERT_TRUE(le::FileExists(bak));

        // 本体を壊す（不正な UTF-8）→ .bak から読み込み、本体は別名で退避される
        letest::WriteBytes(path, std::string("[Session]\r\nVersion=1\r\n\xFF\xFF\r\n"));
        le::SessionData s;
        le::LoadInfo info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Recovered, info.result);
        AssertSameTabs(first, s);
        LE_ASSERT_TRUE(le::IStartsWith(info.brokenPath, path + L".broken-"));
        LE_ASSERT_TRUE(le::FileExists(info.brokenPath));
        LE_ASSERT_FALSE(le::FileExists(path));
        LE_ASSERT_TRUE(le::FileExists(bak));  // .bak はそのまま残す

        // 読めるが中身が足りない（[Session] がない）本体も同じ扱い
        LE_ASSERT_TRUE(le::WriteTextFileAtomic(path, L"[Other]\r\nKey=1\r\n", L""));
        info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Recovered, info.result);
        AssertSameTabs(first, s);
        LE_ASSERT_FALSE(le::FileExists(path));

        // 本体も .bak も壊れている → 既定（タブなし）で起動する
        letest::WriteBytes(path, std::string("\xFF\xFE\x00\x00", 4));
        letest::WriteBytes(bak, std::string("\xFF\xFE\x00\x00", 4));
        info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
        LE_ASSERT_INT(0, s.tabs.size());
        LE_ASSERT_FALSE(le::FileExists(path));
    }

    // UT-12：仮想フォルダ（::{...}）の場所
    TEST_METHOD(UT12_VirtualFolders) {
        std::wstring dir = letest::PrepareUnitDir(L"session_virtual");
        std::wstring path = dir + L"\\session.ini";
        le::SessionData saved;
        saved.tabs.push_back(Tab(kPcGuid, L"PC"));
        // コントロールパネル（すべてのコントロールパネル項目）
        saved.tabs.push_back(Tab(L"::{26EE0668-A00A-44D7-9371-BEB064C98683}\\0", L"コントロール パネル"));
        // ライブラリ（ドキュメント）
        saved.tabs.push_back(
            Tab(L"::{031E4825-7B94-4DC3-B131-E946B44C8DD5}\\Documents.library-ms", L"ドキュメント"));
        // ごみ箱
        saved.tabs.push_back(Tab(L"::{645FF040-5081-101B-9F08-00AA002F954E}", L"ごみ箱"));
        LE_ASSERT_TRUE(le::SaveSession(path, saved));

        le::SessionData s;
        le::LoadInfo info = le::LoadSession(path, &s);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        AssertSameTabs(saved, s);
    }
};

}  // namespace LightExplorerUnitTests
