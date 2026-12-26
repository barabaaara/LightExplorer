// 性能テスト（PF-01〜09。テスト設計書 4.3）
// testdata\perf のフォルダだけを使う。時間は /perflog の記録（アプリ内で測った時間）を読む。
// 結果は testdata\results\perf_summary.txt にもまとめる。
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerPerfTests {

namespace {

const wchar_t kSummary[] = L"perf_summary.txt";

// /perflog の引数（前回の記録は消す）
std::wstring PerfArg(const std::wstring& name) {
    DeleteResult(name);
    return L"\"/perflog:" + ResultPath(name) + L"\"";
}

std::vector<double> Times(const std::vector<PerfEntry>& entries, std::initializer_list<const wchar_t*> ops,
                          const std::wstring& detail = L"") {
    std::vector<double> v;
    for (const auto& e : entries) {
        for (const wchar_t* op : ops) {
            if (e.op == op && (detail.empty() || e.detail == detail)) v.push_back(e.ms);
        }
    }
    return v;
}

// 平均と 90% の値が limitMs 以内か。結果を記録して返す
bool Judge(const wchar_t* id, const wchar_t* label, const std::vector<double>& values, double limitMs) {
    Stat st = Stats(values);
    bool ok = st.count > 0 && st.avg <= limitMs && st.p90 <= limitMs;
    Report(kSummary, le::Fmt(L"%ls %ls：%d 回、平均 %.0f ms、90%% %.0f ms、最大 %.0f ms（基準 %.0f ms 以内）→ %ls", id, label,
                             st.count, st.avg, st.p90, st.max, limitMs, ok ? L"合格" : L"不合格"));
    return ok;
}

// Ctrl+Tab で count 回切り替える（folders：タブの並び、from：今選択中の位置）
int CycleTabs(App& app, const std::vector<std::wstring>& folders, int from, int count, int settleMs = 300) {
    int index = from;
    for (int i = 0; i < count; ++i) {
        app.Keys({VK_CONTROL, VK_TAB});
        index = (index + 1) % static_cast<int>(folders.size());
        app.WaitLocation(folders[static_cast<size_t>(index)], 10000, settleMs);
    }
    return index;
}

void BackTabs(App& app, const std::vector<std::wstring>& folders, int& index, int count) {
    for (int i = 0; i < count; ++i) {
        app.Keys({VK_CONTROL, VK_SHIFT, VK_TAB});
        index = (index + static_cast<int>(folders.size()) - 1) % static_cast<int>(folders.size());
        app.WaitLocation(folders[static_cast<size_t>(index)], 10000, 300);
    }
}

// サイドパネルの表示：既定は非表示（テスト設計書 2.2）。bat\test.bat perf sidepanel で実行したときだけ表示する
bool SidePanel() {
    wchar_t v[8] = {};
    return GetEnvironmentVariableW(L"LE_TEST_SIDEPANEL", v, 8) > 0 && v[0] == L'1';
}

void Begin() {
    BeginTest();
    PreparePerfData();
    le::Settings s = TestSettings();
    s.sidePanelVisible = SidePanel();
    WriteSettings(s);
}

}  // namespace

TEST_CLASS(PerfTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { Begin(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // PF-01：20 タブを一巡し、右クリックメニューを 1 回出した後のメモリ（プライベート ワーキング セット）
    TEST_METHOD(PF01_Memory) {
        std::vector<std::wstring> folders = PerfFolders();
        WriteSession(folders, 0);
        App app;
        CycleTabs(app, folders, 0, 20);
        app.OpenViewMenu();
        app.CloseMenus();
        Sleep(3000);
        Resources r = MeasureResources(app.Process());
        Report(kSummary, SidePanel() ? L"（サイドパネル：表示）" : L"（サイドパネル：非表示）");
        bool ok = r.privateWsMB > 0 && r.privateWsMB <= 180.0;
        Report(kSummary, le::Fmt(L"PF-01 メモリ（20 タブ一巡＋右クリックメニュー）：プライベート ワーキング セット %.1f MB、"
                                 L"コミット %.1f MB、ハンドル %lu、GDI %lu、USER %lu（基準 180 MB 以下）→ %ls",
                                 r.privateWsMB, r.privateMB, r.handles, r.gdi, r.user, ok ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(ok);
    }

    // PF-02：タブを 2 巡したときのメモリの増え方（保持数 10 を超えた後は、タブ数に比例して増えない）
    TEST_METHOD(PF02_MemoryGrowth) {
        std::vector<std::wstring> folders = PerfFolders();
        WriteSession(folders, 0);
        App app;
        int index = CycleTabs(app, folders, 0, 20);
        Sleep(3000);
        double first = MeasureResources(app.Process()).privateWsMB;
        CycleTabs(app, folders, index, 20);
        Sleep(3000);
        double second = MeasureResources(app.Process()).privateWsMB;
        bool ok = second - first <= 10.0;
        Report(kSummary, le::Fmt(L"PF-02 メモリの増え方：一巡目 %.1f MB → 二巡目 %.1f MB（差 %.1f MB。基準 10 MB 以下）→ %ls", first,
                                 second, second - first, ok ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(ok);
    }

    // PF-03：起動時間（5 回の平均。1 回目はディスクの状態を整えるため除く）
    TEST_METHOD(PF03_Startup) {
        std::vector<std::wstring> folders = PerfFolders();
        std::vector<double> times;
        for (int run = 0; run < 6; ++run) {
            WriteSession(folders, 0);
            std::wstring name = le::Fmt(L"perf_pf03_%d.csv", run);
            App app(PerfArg(name));
            std::vector<double> t;
            WaitOrFail(
                [&] {
                    t = Times(ReadPerfLog(ResultPath(name)), {L"startup"});
                    return !t.empty();
                },
                15000, L"起動時間が記録される");
            if (run > 0) times.push_back(t.front());
            app.Close();
        }
        Stat st = Stats(times);
        bool ok = st.avg <= 1000.0;
        Report(kSummary, le::Fmt(L"PF-03 起動時間：%d 回、平均 %.0f ms、最大 %.0f ms（基準 平均 1,000 ms 以内）→ %ls", st.count,
                                 st.avg, st.max, ok ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(ok);
    }

    // PF-04：タブの切り替え（保持中のタブ／保持していないタブ）
    TEST_METHOD(PF04_TabSwitch) {
        std::vector<std::wstring> folders = PerfFolders();
        WriteSession(folders, 0);
        std::wstring name = L"perf_pf04.csv";
        App app(PerfArg(name));
        // 1 巡目：保持していないタブへの切り替え
        int index = CycleTabs(app, folders, 0, 19);
        // 保持中のタブ（直近 10 個）の間を行き来する
        for (int k = 0; k < 3; ++k) {
            BackTabs(app, folders, index, 9);
            index = CycleTabs(app, folders, index, 9);
        }
        // 保持していないタブ（先頭側の 10 個）へ戻る
        CycleTabs(app, folders, index, 10);
        Sleep(500);
        std::vector<PerfEntry> log = ReadPerfLog(ResultPath(name));
        bool cached = Judge(L"PF-04", L"タブの切り替え（保持中）", Times(log, {L"switch-cached"}), 300);
        bool loaded = Judge(L"PF-04", L"タブの切り替え（保持していない）", Times(log, {L"switch-load"}), 300);
        LE_ASSERT_TRUE(cached);
        LE_ASSERT_TRUE(loaded);
    }

    // PF-05：待機中の CPU 使用率（何も操作せず 60 秒）
    TEST_METHOD(PF05_IdleCpu) {
        std::vector<std::wstring> folders = PerfFolders();
        WriteSession(folders, 0);
        App app;
        Sleep(5000);
        double c0 = CpuSeconds(app.Process());
        ULONGLONG t0 = GetTickCount64();
        Sleep(60000);
        double c1 = CpuSeconds(app.Process());
        double seconds = (GetTickCount64() - t0) / 1000.0;
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        double total = (c1 - c0) / (seconds * si.dwNumberOfProcessors) * 100.0;  // タスク マネージャーと同じ（全 CPU に対する割合）
        double single = (c1 - c0) / seconds * 100.0;                               // CPU 1 個に対する割合
        bool ok = total < 1.0;
        Report(kSummary, le::Fmt(L"PF-05 待機中の CPU 使用率：%.3f %%（CPU 1 個あたり %.3f %%、%.0f 秒間、CPU 時間 %.3f 秒）"
                                 L"（基準 1 %% 未満）→ %ls",
                                 total, single, seconds, c1 - c0, ok ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(ok);
    }

    // PF-06：フォルダの移動（ダブルクリック・アドレスバー）・上へ・戻る・進む（1,000 項目以下）
    TEST_METHOD(PF06_Navigation) {
        WriteSession({Nav(L"")}, 0);
        std::wstring name = L"perf_pf06.csv";
        App app(PerfArg(name));
        for (int rep = 0; rep < 5; ++rep) {
            app.ClickElement(app.WaitListItem(L"a").Get(), 0, true);
            app.WaitLocation(Nav(L"a"));
            app.ClickElement(app.WaitListItem(L"b").Get(), 0, true);
            app.WaitLocation(Nav(L"a\\b"));
            app.ClickControl(kIdUp);
            app.WaitLocation(Nav(L"a"));
            app.Keys({VK_MENU, VK_UP});
            app.WaitLocation(Nav(L""));
            app.ClickControl(kIdBack);
            app.WaitLocation(Nav(L"a"));
            app.Keys({VK_MENU, VK_LEFT});
            app.WaitLocation(Nav(L"a\\b"));
            app.ClickControl(kIdForward);
            app.WaitLocation(Nav(L"a"));
            app.Keys({VK_MENU, VK_RIGHT});
            app.WaitLocation(Nav(L""));
            // 1,000 項目のフォルダ（アドレスバー）と戻る
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
            app.Type(Perf(L"files1000"));
            app.Keys({VK_RETURN});
            app.WaitLocation(Perf(L"files1000"));
            app.ClickControl(kIdBack);
            app.WaitLocation(Nav(L""));
        }
        Sleep(500);
        std::vector<PerfEntry> log = ReadPerfLog(ResultPath(name));
        bool all = Judge(L"PF-06", L"移動・上へ・戻る・進む（すべて）",
                         Times(log, {L"navigate", L"navigate-view", L"up", L"back", L"forward"}), 300);
        Judge(L"PF-06", L"（内訳）ダブルクリック", Times(log, {L"navigate-view"}), 300);
        Judge(L"PF-06", L"（内訳）アドレスバー", Times(log, {L"navigate"}), 300);
        Judge(L"PF-06", L"（内訳）上へ", Times(log, {L"up"}), 300);
        Judge(L"PF-06", L"（内訳）戻る・進む", Times(log, {L"back", L"forward"}), 300);
        Judge(L"PF-06", L"（参考）1,000 項目のフォルダの一覧の読み込み完了", Times(log, {L"enumdone"}, L"files1000"), 300);
        LE_ASSERT_TRUE(all);
    }

    // PF-07：ファイルの選択（クリック・↓キーから選択状態になるまで。UI Automation で確かめる時間を含む）
    TEST_METHOD(PF07_Selection) {
        WriteSession({Perf(L"files50")}, 0);
        App app;
        app.WaitListItem(L"file0001", 10000, true);
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        auto now = [&] {
            LARGE_INTEGER c;
            QueryPerformanceCounter(&c);
            return c.QuadPart * 1000.0 / freq.QuadPart;
        };
        auto selected = [](IUIAutomationElement* e) {
            VARIANT v;
            VariantInit(&v);
            bool s = SUCCEEDED(e->GetCurrentPropertyValue(UIA_SelectionItemIsSelectedPropertyId, &v)) && v.vt == VT_BOOL &&
                     v.boolVal == VARIANT_TRUE;
            VariantClear(&v);
            return s;
        };
        auto waitSelected = [&](IUIAutomationElement* e, double start) {
            while (now() - start < 2000) {
                if (selected(e)) return now() - start;
            }
            return -1.0;
        };
        std::vector<double> clicks;
        for (int i = 1; i <= 10; ++i) {
            Com<IUIAutomationElement> item = app.WaitListItem(le::Fmt(L"file%04d", i), 10000, true);
            app.PrepareClick(Center(RectOf(item.Get())));
            Sleep(300);
            double t0 = now();
            app.MouseDownUp();
            double ms = waitSelected(item.Get(), t0);
            LE_ASSERT_TRUE(ms >= 0);
            clicks.push_back(ms);
            Sleep(300);
        }
        std::vector<double> keys;
        for (int i = 11; i <= 20; ++i) {
            Com<IUIAutomationElement> item = app.WaitListItem(le::Fmt(L"file%04d", i), 10000, true);
            Sleep(300);
            double t0 = now();
            app.KeyTap(VK_DOWN);
            double ms = waitSelected(item.Get(), t0);
            LE_ASSERT_TRUE(ms >= 0);
            keys.push_back(ms);
        }
        bool okClick = Judge(L"PF-07", L"ファイルの選択（クリック）", clicks, 100);
        bool okKey = Judge(L"PF-07", L"ファイルの選択（↓キー）", keys, 100);
        LE_ASSERT_TRUE(okClick);
        LE_ASSERT_TRUE(okKey);
    }

    // PF-08：戻る/進む履歴が多いとき（20 タブ・各方向 50 件）の起動時間と、移動したときの履歴の保存の UI スレッドの時間（RST-07）
    TEST_METHOD(PF08_LargeTabHistory) {
        std::vector<std::wstring> folders = PerfFolders();
        // 各タブに、各方向 50 件の履歴を作る（場所は testdata\perf の中）
        le::SessionData history;
        for (const auto& folder : folders) {
            le::TabSnapshot t;
            t.location.parsingName = folder;
            for (int i = 0; i < 50; ++i) {
                le::Location l;
                l.parsingName = folders[static_cast<size_t>(i) % folders.size()];
                l.title = le::Fmt(L"p%02d", i % static_cast<int>(folders.size()) + 1);
                t.back.push_back(l);
                t.forward.push_back(l);
            }
            history.tabs.push_back(t);
        }
        std::vector<double> startup;
        std::vector<double> loads;
        for (int run = 0; run < 6; ++run) {
            WriteSession(folders, 0);
            WriteTabHistory(history);
            std::wstring name = le::Fmt(L"perf_pf08_%d.csv", run);
            App app(PerfArg(name));
            std::vector<double> t;
            WaitOrFail(
                [&] {
                    t = Times(ReadPerfLog(ResultPath(name)), {L"startup"});
                    return !t.empty();
                },
                15000, L"起動時間が記録される");
            if (run > 0) {
                startup.push_back(t.front());
                std::vector<double> l = Times(ReadPerfLog(ResultPath(name)), {L"history-load"});
                if (!l.empty()) loads.push_back(l.front());
            }
            WaitOrFail([&] { return IsWindowEnabled(app.Control(kIdBack)) != FALSE; }, 5000, L"履歴が戻り、戻るボタンが押せる");
            app.Close();
        }
        Stat st = Stats(startup);
        bool startOk = st.count > 0 && st.avg <= 1000.0;
        Report(kSummary, le::Fmt(L"PF-08 起動時間（戻る/進む履歴 20 タブ・各方向 50 件）：%d 回、平均 %.0f ms、最大 %.0f ms（基準 平均 1,000 ms 以内）→ %ls",
                                 st.count, st.avg, st.max, startOk ? L"合格" : L"不合格"));
        Stat ls = Stats(loads);
        Report(kSummary, le::Fmt(L"PF-08 （参考）戻る/進む履歴の読み込み：%d 回、平均 %.1f ms、最大 %.1f ms", ls.count, ls.avg, ls.max));

        // 移動したときの履歴の保存（UI スレッドの時間。ファイルへの書き込みはワーカースレッドで行うため含まない）
        WriteSession(folders, 0);
        WriteTabHistory(history);
        std::wstring name = L"perf_pf08_save.csv";
        App app(PerfArg(name));
        app.WaitLocation(folders[0]);
        for (int i = 1; i <= 4; ++i) {
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
            app.Type(folders[static_cast<size_t>(i)]);
            app.Keys({VK_RETURN});
            app.WaitLocation(folders[static_cast<size_t>(i)]);
            Sleep(3500);  // 変化の 3 秒後に保存される
        }
        std::vector<double> saves = Times(ReadPerfLog(ResultPath(name)), {L"history-save"});
        Stat ss = Stats(saves);
        bool saveOk = ss.count > 0 && ss.max <= 50.0;
        Report(kSummary, le::Fmt(L"PF-08 戻る/進む履歴の保存（UI スレッド）：%d 回、平均 %.1f ms、最大 %.1f ms（基準 すべて 50 ms 以内）→ %ls",
                                 ss.count, ss.avg, ss.max, saveOk ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(startOk);
        LE_ASSERT_TRUE(saveOk);
    }

    // PF-09：1,000 個のファイルをコピーして終了したときの、クリップボードの書き出しの時間（LST-09）。3 回とも 0.5 秒以内
    TEST_METHOD(PF09_ClipboardSave) {
        const std::wstring folder = Perf(L"files1000");
        std::vector<double> saves;
        for (int run = 0; run < 3; ++run) {
            WriteSession({folder}, 0);
            std::wstring name = le::Fmt(L"perf_pf09_%d.csv", run);
            App app(PerfArg(name));
            app.ClickElement(app.WaitListItem(L"file0001", 10000, true).Get());
            app.RequireLocation(folder);
            app.Keys({VK_CONTROL, 'A'});
            app.Keys({VK_CONTROL, 'C'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 5000, L"クリップボードに testdata のファイルが入る");
            app.Close();
            int items = 0;
            for (const auto& e : ReadPerfLog(ResultPath(name))) {
                if (e.op != L"clipboard-save") continue;
                saves.push_back(e.ms);
                items = e.items;
            }
            LE_ASSERT_INT(1000, items);
        }
        Stat st = Stats(saves);
        bool ok = st.count == 3 && st.max <= 500.0;
        Report(kSummary, le::Fmt(L"PF-09 終了時のクリップボードの書き出し（1,000 個）：%d 回、平均 %.1f ms、最大 %.1f ms（基準 すべて 500 ms 以内）→ %ls",
                                 st.count, st.avg, st.max, ok ? L"合格" : L"不合格"));
        LE_ASSERT_TRUE(ok);
    }
};

}  // namespace LightExplorerPerfTests
