// UT-41：戻る/進む履歴のファイル（tabhistory.ini）、UT-42：別スレッドでの書き込み（RST-07。設計書 4.9・5.8）
#include "TestCommon.h"
#include "../../core/AsyncFileWriter.h"
#include "../../core/TabHistory.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

namespace {

le::Location Loc(const std::wstring& path, const std::wstring& title = std::wstring(), const std::wstring& search = std::wstring()) {
    le::Location l;
    l.parsingName = path;
    l.title = title.empty() ? path : title;
    l.searchKeyword = search;
    return l;
}

le::TabSnapshot Tab(const std::wstring& path, std::vector<le::Location> back = {}, std::vector<le::Location> forward = {}) {
    le::TabSnapshot t;
    t.location = Loc(path);
    t.back = std::move(back);
    t.forward = std::move(forward);
    return t;
}

// 場所だけのタブ（読み込む側。履歴は空）
le::SessionData Tabs(std::initializer_list<const wchar_t*> paths) {
    le::SessionData s;
    for (const wchar_t* p : paths) s.tabs.push_back(Tab(p));
    return s;
}

// 履歴の並び（解析名・表示名・キーワードを「|」でつなぐ）
std::wstring Text(const std::vector<le::Location>& list) {
    std::wstring r;
    for (const auto& l : list) {
        if (!r.empty()) r += L" / ";
        r += l.parsingName + L"|" + l.title + L"|" + l.searchKeyword;
    }
    return r;
}

std::string Utf8(const std::wstring& s) { return "\xEF\xBB\xBF" + le::ToUtf8(s); }

double NowMsForTest() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
}

}  // namespace

TEST_CLASS(TabHistoryTests) {
public:
    // UT-41（文字列にして読み直す）：検索結果の履歴、「=」を含む名前、新しい順（0 が最も新しい）、各方向 50 件まで
    TEST_METHOD(UT41_SerializeAndParse) {
        le::SessionData src;
        src.tabs.push_back(Tab(L"C:\\Work\\案件A", {Loc(L"C:\\", L"ローカル ディスク (C:)"), Loc(L"C:\\Work", L"Work")},
                               {Loc(L"C:\\Work\\案件A\\資料=1", L"資料=1")}));
        src.tabs.push_back(Tab(L"C:\\Users\\me", {Loc(L"C:\\Users\\me", L"「report」の検索結果", L"report")}));
        src.tabs.push_back(Tab(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
        std::wstring text = le::SerializeTabHistory(src);
        LE_ASSERT_TRUE(text.find(L"[TabHistory]\nVersion=1\nTabCount=3\n") == 0);
        LE_ASSERT_TRUE(text.find(L"Back0=C:\\Work\nBackTitle0=Work\n") != std::wstring::npos);  // 0 が最も新しい
        LE_ASSERT_TRUE(text.find(L"BackSearch0=report\n") != std::wstring::npos);

        le::SessionData dst = Tabs({L"C:\\Work\\案件A", L"C:\\Users\\me", L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"});
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTabHistory(text, &dst, &info));
        LE_ASSERT_INT(0, info.warnings.size());
        for (size_t i = 0; i < src.tabs.size(); ++i) {
            LE_ASSERT_STR(Text(src.tabs[i].back), Text(dst.tabs[i].back));
            LE_ASSERT_STR(Text(src.tabs[i].forward), Text(dst.tabs[i].forward));
        }

        // 各方向 50 件まで（新しいものを残す）
        std::vector<le::Location> many;
        for (int i = 0; i < 60; ++i) many.push_back(Loc(le::Fmt(L"C:\\p%02d", i)));
        le::SessionData big;
        big.tabs.push_back(Tab(L"C:\\x", many, many));
        le::SessionData back = Tabs({L"C:\\x"});
        LE_ASSERT_TRUE(le::ParseTabHistory(le::SerializeTabHistory(big), &back, &info));
        LE_ASSERT_INT(50, back.tabs[0].back.size());
        LE_ASSERT_INT(50, back.tabs[0].forward.size());
        LE_ASSERT_STR(L"C:\\p10", back.tabs[0].back.front().parsingName);
        LE_ASSERT_STR(L"C:\\p59", back.tabs[0].back.back().parsingName);
    }

    // UT-41（タブとの対応）：同じ位置で場所が同じタブ、なければ場所が同じタブ。対応するタブがない履歴は捨てる
    TEST_METHOD(UT41_MatchTabs) {
        le::SessionData src;
        src.tabs.push_back(Tab(L"C:\\one", {Loc(L"C:\\one-back")}));
        src.tabs.push_back(Tab(L"C:\\two", {Loc(L"C:\\two-back")}));
        src.tabs.push_back(Tab(L"C:\\same", {Loc(L"C:\\same-a")}));
        src.tabs.push_back(Tab(L"C:\\same", {Loc(L"C:\\same-b")}));
        src.tabs.push_back(Tab(L"C:\\gone", {Loc(L"C:\\gone-back")}));
        std::wstring text = le::SerializeTabHistory(src);

        // 並べ替えたタブ（two と one が入れ替わった）、同じ場所のタブが 2 つ、履歴のないタブ（new）。gone は対応するタブがない
        le::SessionData dst = Tabs({L"C:\\TWO", L"C:\\one", L"C:\\same", L"C:\\same", L"C:\\new"});
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTabHistory(text, &dst, &info));
        LE_ASSERT_STR(L"C:\\two-back", dst.tabs[0].back.at(0).parsingName);  // 大文字・小文字の違いは同じ場所
        LE_ASSERT_STR(L"C:\\one-back", dst.tabs[1].back.at(0).parsingName);
        LE_ASSERT_STR(L"C:\\same-a", dst.tabs[2].back.at(0).parsingName);
        LE_ASSERT_STR(L"C:\\same-b", dst.tabs[3].back.at(0).parsingName);
        LE_ASSERT_INT(0, dst.tabs[4].back.size());
        LE_ASSERT_INT(1, info.warnings.size());  // gone の履歴を捨てた
    }

    // UT-41（不正な項目）：知らないキー、50 以上の番号、空の解析名、表示名が空、注釈・空白
    TEST_METHOD(UT41_InvalidEntries) {
        std::wstring text = L"; 注釈\n[TabHistory]\nVersion=1\n\n[Tab0]\n  Location = C:\\x  \nUnknown=1\nBack0=C:\\a\nBack1=\n"
                            L"BackTitle1=空\nBack2=C:\\c\nBack50=C:\\over\nBackTitle50=over\nForward0=C:\\f\nForwardTitle0=\n"
                            L"[Other]\nBack0=C:\\other\n[TabX]\nLocation=C:\\x\n";
        le::SessionData dst = Tabs({L"C:\\x"});
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTabHistory(text, &dst, &info));
        LE_ASSERT_STR(L"C:\\c|C:\\c| / C:\\a|C:\\a|", Text(dst.tabs[0].back));  // 古い順（Back2 → Back0）
        LE_ASSERT_STR(L"C:\\f|C:\\f|", Text(dst.tabs[0].forward));
    }

    // UT-41（壊れたファイル）：[TabHistory] がない・Version が違う・不正な UTF-8。ファイルがない
    TEST_METHOD(UT41_BrokenFile) {
        le::SessionData dst = Tabs({L"C:\\x"});
        le::LoadInfo info;
        LE_ASSERT_FALSE(le::ParseTabHistory(L"[Tab0]\nLocation=C:\\x\nBack0=C:\\a\n", &dst, &info));
        LE_ASSERT_FALSE(le::ParseTabHistory(L"[TabHistory]\nVersion=2\n[Tab0]\nLocation=C:\\x\nBack0=C:\\a\n", &dst, &info));
        LE_ASSERT_INT(0, dst.tabs[0].back.size());  // 形式が違うときは変えない

        std::wstring dir = letest::PrepareUnitDir(L"tab_history");
        std::wstring path = dir + L"\\tabhistory.ini";
        info = le::LoadTabHistory(path, &dst);
        LE_ASSERT_INT(le::LoadResult::NotFound, info.result);

        // 保存して読み込む
        le::SessionData src;
        src.tabs.push_back(Tab(L"C:\\x", {Loc(L"C:\\a")}, {Loc(L"C:\\b")}));
        LE_ASSERT_TRUE(le::SaveTabHistory(path, src));
        info = le::LoadTabHistory(path, &dst);
        LE_ASSERT_INT(le::LoadResult::Ok, info.result);
        LE_ASSERT_STR(L"C:\\a|C:\\a|", Text(dst.tabs[0].back));
        LE_ASSERT_STR(L"C:\\b|C:\\b|", Text(dst.tabs[0].forward));

        // 壊れたファイルは別名で退避し、履歴なしにする
        const std::string broken[] = {std::string("\xEF\xBB\xBF[TabHistory]\r\nVersion=1\r\n[Tab0]\r\nLocation=C:\\x\r\nBack0=\xFF\xFE\r\n"),
                                      Utf8(L"[TabHistory]\r\nVersion=2\r\n"), Utf8(L"[Session]\r\nVersion=1\r\n")};
        for (const std::string& bytes : broken) {
            letest::WriteBytes(path, bytes);
            le::SessionData d = Tabs({L"C:\\x"});
            info = le::LoadTabHistory(path, &d);
            LE_ASSERT_INT(le::LoadResult::Corrupt, info.result);
            LE_ASSERT_INT(0, d.tabs[0].back.size());
            LE_ASSERT_FALSE(info.brokenPath.empty());
            LE_ASSERT_TRUE(le::FileExists(info.brokenPath));
            LE_ASSERT_FALSE(le::FileExists(path));
        }
    }

    // UT-41（件数が多いとき）：30 タブ・各方向 50 件を文字列にして読み直す時間（参考値。200 ms 以内）
    TEST_METHOD(UT41_LargeHistorySpeed) {
        le::SessionData src;
        std::vector<le::Location> list;
        for (int i = 0; i < 50; ++i) {
            list.push_back(Loc(le::Fmt(L"C:\\Users\\user\\Documents\\プロジェクト\\フォルダ%02d\\サブフォルダ", i), le::Fmt(L"サブフォルダ%02d", i)));
        }
        for (int t = 0; t < 30; ++t) src.tabs.push_back(Tab(le::Fmt(L"C:\\tab%02d", t), list, list));
        le::SessionData dst;
        for (int t = 0; t < 30; ++t) dst.tabs.push_back(Tab(le::Fmt(L"C:\\tab%02d", t)));
        double start = NowMsForTest();
        std::wstring text = le::SerializeTabHistory(src);
        double serialized = NowMsForTest();
        le::LoadInfo info;
        LE_ASSERT_TRUE(le::ParseTabHistory(text, &dst, &info));
        double parsed = NowMsForTest();
        LE_ASSERT_INT(50, dst.tabs[29].back.size());
        LE_ASSERT_INT(50, dst.tabs[29].forward.size());
        Microsoft::VisualStudio::CppUnitTestFramework::Logger::WriteMessage(le::Fmt(L"UT-41：%u 文字、文字列にする %.1f ms、読み込み %.1f ms\n", static_cast<unsigned>(text.size()),
                                     serialized - start, parsed - serialized).c_str());
        LE_ASSERT_TRUE(serialized - start <= 200.0);
        LE_ASSERT_TRUE(parsed - serialized <= 200.0);
    }

    // UT-42：別スレッドでの書き込み。書いて待つ、続けて渡す（最新の内容だけが残る）、書けない場所、1 世代前のファイル、
    // 失敗の通知と書き直し、何も渡さずに待つ
    TEST_METHOD(UT42_AsyncFileWriter) {
        std::wstring dir = letest::PrepareUnitDir(L"async_writer");
        std::wstring path = dir + L"\\out.ini";
        {
            le::AsyncFileWriter w(path);
            LE_ASSERT_TRUE(w.Flush(0));  // 何も渡していなければ、すぐに戻る
            w.Write(L"[A]\nv=1\n");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_INT(0, w.LastError());
            LE_ASSERT_INT(1, w.WriteCount());
            LE_ASSERT_TRUE(letest::ReadBytes(path) == "\xEF\xBB\xBF[A]\r\nv=1\r\n");
            LE_ASSERT_FALSE(le::FileExists(path + L".tmp"));

            // 続けて渡す：最後に渡した内容が残り、書く回数は渡した回数以下
            std::wstring big(200000, L'x');
            for (int i = 0; i < 100; ++i) w.Write(big + le::Fmt(L"\n%d\n", i));
            LE_ASSERT_TRUE(w.Flush(10000));
            LE_ASSERT_INT(0, w.LastError());
            LE_ASSERT_TRUE(w.WriteCount() >= 2 && w.WriteCount() <= 101);
            std::string last = letest::ReadBytes(path);
            LE_ASSERT_TRUE(last.size() > 6 && last.compare(last.size() - 6, 6, "\r\n99\r\n") == 0);
        }
        {
            // 書けない場所（途中がファイルのパス）：エラーコードが残る
            letest::WriteBytes(dir + L"\\file.txt", "x");
            le::AsyncFileWriter w(dir + L"\\file.txt\\sub\\out.ini");
            w.Write(L"x");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_TRUE(w.LastError() != 0);
        }
        {
            // 1 世代前のファイルを残す（タブ情報の保存で使う）
            std::wstring path3 = dir + L"\\session.ini";
            le::AsyncFileWriter w(path3, path3 + L".bak");
            w.Write(L"1\n");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_FALSE(le::FileExists(path3 + L".bak"));  // 最初は、置き換える前のファイルがない
            w.Write(L"2\n");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_TRUE(letest::ReadBytes(path3) == "\xEF\xBB\xBF" "2\r\n");
            LE_ASSERT_TRUE(letest::ReadBytes(path3 + L".bak") == "\xEF\xBB\xBF" "1\r\n");
        }
        {
            // 失敗したら知らせる。書けるようになった後の書き込みでは、エラーが消える
            std::wstring path4 = dir + L"\\retry.ini";
            letest::MakeDir(path4 + L".tmp");  // 一時ファイルを作れないようにする
            int errors = 0;
            DWORD lastError = 0;
            std::wstring errorPath;
            le::AsyncFileWriter w(path4, std::wstring(), [&](const std::wstring& p, DWORD e) {
                ++errors;
                lastError = e;
                errorPath = p;
            });
            w.Write(L"x\n");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_INT(1, errors);
            LE_ASSERT_TRUE(lastError != 0 && lastError == w.LastError());
            LE_ASSERT_STR(path4, errorPath);
            letest::RemoveTree(path4 + L".tmp");
            w.Write(L"y\n");
            LE_ASSERT_TRUE(w.Flush(5000));
            LE_ASSERT_INT(1, errors);
            LE_ASSERT_INT(0, w.LastError());
            LE_ASSERT_TRUE(letest::ReadBytes(path4) == "\xEF\xBB\xBFy\r\n");
        }
        {
            // 破棄するときは、書き終わるまで待つ
            std::wstring path2 = dir + L"\\out2.ini";
            {
                le::AsyncFileWriter w(path2);
                w.Write(std::wstring(500000, L'y'));
            }
            LE_ASSERT_TRUE(le::FileExists(path2));
            LE_ASSERT_INT(3 + 500000, letest::ReadBytes(path2).size());
        }
    }
};

}  // namespace LightExplorerUnitTests
