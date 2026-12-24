// 耐久テスト（ED-01〜05。テスト設計書 4.4）
// 同じ操作を繰り返し、ならし運転の直後（W）・中間（M）・終了時（E）のプロセスの資源を比べる。
// 結果は testdata\results\endurance_summary.txt にもまとめる。
#include "UiTestCommon.h"

#include <memory>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerEnduranceTests {

namespace {

const wchar_t kSummary[] = L"endurance_summary.txt";
const int kWarmUp = 50;
int g_refreshCount = 0;  // テスト側のファイル操作がファイル一覧に反映されず、F5 で更新した回数

std::wstring Describe(const Resources& r) {
    return le::Fmt(L"コミット %.1f MB／メモリ %.1f MB／ハンドル %lu／GDI %lu／USER %lu", r.privateMB, r.privateWsMB, r.handles, r.gdi,
                   r.user);
}

Resources Measure(App& app) {
    Sleep(2000);  // 後片付け（遅れて解放されるもの）を待つ
    return MeasureResources(app.Process());
}

// 「1 回あたりの増加」で判定する場合の基準（0 は上の表の基準で判定する。テスト設計書 4.4）
struct PerOp {
    double commitMB = 0;    // コミット
    double gdiHandles = 0;  // GDI オブジェクトとハンドル
};
// 検索（ED-05c）：Windows の検索機能の内部の増加（要件定義書 6 章）
const PerOp kSearchPerOp{0.1, 0};
// ファイル・フォルダの右クリックメニュー、貼り付け、完全に削除（ED-04b・07a・07c・07d）：Windows の内部で 1 回ごとに
// GDI 1 個・約 40〜60 KB 増える（要件定義書 6 章。診断 DG-01〜04 で確認）。基準は、Windows 側の 1 に揺れ（0.3）を足した値。
// 本アプリの解放漏れが加われば 1 回あたり 2 以上になるため、見分けられる
const PerOp kWindowsOpPerOp{0.1, 1.3};

// 判定基準（テスト設計書 4.4）：M→E と W→E の増加
void Judge(const wchar_t* id, const wchar_t* label, int count, const Resources& w, const Resources& m, const Resources& e,
           const PerOp& perOp = PerOp()) {
    struct Item {
        const wchar_t* name;
        double we, me, limitWe, limitMe;
        const wchar_t* unit;
    };
    const int half = count - count / 2;
    auto item = [&](const wchar_t* name, const wchar_t* perOpName, double we, double me, double limitWe, double limitMe,
                    double perOpLimit, const wchar_t* unit) {
        return perOpLimit > 0 ? Item{perOpName, we / count, me / half, perOpLimit, perOpLimit, unit}
                              : Item{name, we, me, limitWe, limitMe, unit};
    };
    const Item items[] = {
        item(L"コミット", L"コミット（1 回あたり）", e.privateMB - w.privateMB, e.privateMB - m.privateMB, 10, 2, perOp.commitMB, L"MB"),
        item(L"ハンドル", L"ハンドル（1 回あたり）", static_cast<double>(e.handles) - w.handles,
             static_cast<double>(e.handles) - m.handles, 30, 10, perOp.gdiHandles, L""),
        item(L"GDI", L"GDI（1 回あたり）", static_cast<double>(e.gdi) - w.gdi, static_cast<double>(e.gdi) - m.gdi, 10, 5,
             perOp.gdiHandles, L""),
        {L"USER", static_cast<double>(e.user) - w.user, static_cast<double>(e.user) - m.user, 10, 5, L""},
    };
    Report(kSummary, le::Fmt(L"%ls %ls（%d 回）", id, label, count));
    Report(kSummary, L"  W（ならし運転の直後）：" + Describe(w));
    Report(kSummary, L"  M（中間）　　　　　　：" + Describe(m));
    Report(kSummary, L"  E（終了時）　　　　　：" + Describe(e));
    std::wstring failed;
    for (const auto& it : items) {
        bool ok = it.we <= it.limitWe && it.me <= it.limitMe;
        Report(kSummary, le::Fmt(L"  %ls：W→E %+.3g%ls（基準 %.3g 以下）、M→E %+.3g%ls（基準 %.3g 以下）→ %ls", it.name, it.we, it.unit,
                                 it.limitWe, it.me, it.unit, it.limitMe, ok ? L"合格" : L"不合格"));
        if (!ok) failed += (failed.empty() ? L"" : L"、") + std::wstring(it.name);
    }
    if (g_refreshCount > 0) {
        Report(kSummary, le::Fmt(L"  （テスト側のファイル操作がファイル一覧に反映されるのが遅れ、F5 で更新した回数：%d）", g_refreshCount));
    }
    if (!failed.empty()) Assert::Fail((std::wstring(id) + L"：増加が基準を超えました（" + failed + L"）").c_str());
}

// ならし運転 → W → 前半 → M → 後半 → E
// sampleEvery を指定すると、その回数ごとにメモリを記録する（増え方が落ち着くかを見るため）
template <class Op>
void Run(App& app, const wchar_t* id, const wchar_t* label, int count, Op op, int warmUp = kWarmUp, int sampleEvery = 0,
         const PerOp& perOp = PerOp()) {
    g_refreshCount = 0;
    int n = 0;
    for (int i = 0; i < warmUp; ++i) op(n++);
    Resources w = Measure(app);
    auto sample = [&](int done) {
        if (sampleEvery > 0 && done % sampleEvery == 0) {
            Resources r = MeasureResources(app.Process());
            Report(kSummary, le::Fmt(L"  %ls %d 回目：コミット %.1f MB／メモリ %.1f MB", id, done, r.privateMB, r.privateWsMB));
        }
    };
    int done = 0;
    for (int i = 0; i < count / 2; ++i) {
        op(n++);
        sample(++done);
    }
    Resources m = Measure(app);
    for (int i = 0; i < count - count / 2; ++i) {
        op(n++);
        sample(++done);
    }
    Resources e = Measure(app);
    Judge(id, label, count, w, m, e, perOp);
}

// ファイル一覧で選択する（操作の前に、表示中の場所を確かめる）
void Select(App& app, const std::wstring& name, const std::wstring& where) {
    app.ClickElement(app.WaitListItem(name, 10000, true).Get());
    app.RequireLocation(where);
}

// テスト側でのファイル操作が、ファイル一覧に反映される（present：表示される／消える）のを待つ。
// 5 秒で反映されなければ F5 で更新して、もう一度待つ（更新した回数は結果に記録する）
void WaitReflected(App& app, const std::wstring& name, bool present) {
    auto shown = [&] {
        return static_cast<bool>(FindByName(ElementOf(app.ActiveViewHost()).Get(), UIA_ListItemControlTypeId, name, true));
    };
    if (WaitFor([&] { return shown() == present; }, 5000, 100)) return;
    ++g_refreshCount;
    app.Keys({VK_F5});
    WaitOrFail([&] { return shown() == present; }, 10000,
               present ? L"ファイル一覧に表示される（F5 で更新した後）" : L"ファイル一覧から消える（F5 で更新した後）");
}

// テスト側でのファイルの削除・移動（testdata の中だけ）。直前の操作でファイルが使用中のことがあるため、できるまで繰り返す
void DeleteTestFile(const std::wstring& path) {
    letest::GuardPath(path);
    WaitOrFail(
        [&] {
            DeleteFileW(path.c_str());
            return !le::FileExists(path);
        },
        5000, L"テスト側でファイルを削除できる");
}

void MoveTestFile(const std::wstring& from, const std::wstring& to) {
    letest::GuardPath(from);
    letest::GuardPath(to);
    WaitOrFail([&] { return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE; }, 5000,
               L"テスト側でファイルを移動できる");
}

// 完全に削除の確認に「はい」で答える（確認のダイアログはテスト用の LightExplorer のもの）
void ConfirmDelete(App& app) {
    HWND confirm = app.WaitDialog([](HWND) { return true; }, 5000);
    if (!confirm) Assert::Fail(L"削除の確認が表示されません");
    Com<IUIAutomationElement> yes = FindByName(ElementOf(confirm).Get(), UIA_ButtonControlTypeId, L"はい", true);
    if (yes) {
        InvokeElement(yes.Get());
    } else {
        app.Keys({VK_RETURN});
    }
    WaitOrFail([&] { return !IsWindow(confirm) || !IsWindowVisible(confirm); }, 5000, L"削除の確認が閉じる");
}

void Begin() {
    BeginTest();
    PreparePerfData();
}

}  // namespace

TEST_CLASS(EnduranceTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { Begin(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // ED-01：20 タブの切り替え（保持中と保持していないタブを含む）1,000 回
    TEST_METHOD(ED01_TabSwitch) {
        std::vector<std::wstring> folders = PerfFolders();
        WriteSession(folders, 0);
        App app;
        int index = 0;
        Run(app, L"ED-01", L"20 タブの切り替え", 1000, [&](int) {
            app.Keys({VK_CONTROL, VK_TAB});
            index = (index + 1) % 20;
            app.WaitLocation(folders[static_cast<size_t>(index)], 10000, 50);
        });
    }

    // ED-02：フォルダの移動・上へ・戻る・進む 500 回
    TEST_METHOD(ED02_Navigation) {
        WriteSession({Nav(L"a")}, 0);
        App app;
        Run(app, L"ED-02", L"フォルダの移動・上へ・戻る・進む", 500, [&](int n) {
            switch (n % 4) {
            case 0:  // a → a\b（アドレスバー）
                app.Keys({VK_CONTROL, 'L'});
                WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
                app.Type(Nav(L"a\\b"));
                app.Keys({VK_RETURN});
                app.WaitLocation(Nav(L"a\\b"), 10000, 50);
                break;
            case 1:  // 上へ
                app.Keys({VK_MENU, VK_UP});
                app.WaitLocation(Nav(L"a"), 10000, 50);
                break;
            case 2:  // 戻る
                app.Keys({VK_MENU, VK_LEFT});
                app.WaitLocation(Nav(L"a\\b"), 10000, 50);
                break;
            default:  // 進む
                app.Keys({VK_MENU, VK_RIGHT});
                app.WaitLocation(Nav(L"a"), 10000, 50);
                break;
            }
        });
    }

    // ED-03：タブを開いて閉じる（5 回に 1 回は、閉じたタブを開き直してから閉じる）300 回
    TEST_METHOD(ED03_OpenCloseTabs) {
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        Run(app, L"ED-03", L"タブを開いて閉じる", 300, [&](int n) {
            app.Keys({VK_CONTROL, 'T'});
            app.WaitTabCount(3);
            app.Keys({VK_CONTROL, 'W'});
            app.WaitTabCount(2);
            if (n % 5 == 4) {
                app.Keys({VK_CONTROL, VK_SHIFT, 'T'});
                app.WaitTabCount(3);
                app.Keys({VK_CONTROL, 'W'});
                app.WaitTabCount(2);
            }
        });
    }

    // ED-04：右クリックメニューを開いて閉じる（タブとファイル一覧を交互に）200 回
    // 増え方を見分けられるよう、タブのメニューとファイル一覧のメニューに分けて測る
    TEST_METHOD(ED04a_TabMenu) {
        WriteSession({Perf(L"p05"), Perf(L"p06")}, 0);
        App app;
        app.FirstListItem();
        Run(app, L"ED-04a", L"タブの右クリックメニューを開いて閉じる", 100, [&](int) {
            app.ClickElement(app.TabElement(L"Tab_0").Get(), 1);
            app.WaitMenu(5000);
            app.CloseMenus();
            WaitOrFail([&] { return !app.MenuShown(); }, 3000, L"メニューが閉じる");
        }, 20);
    }

    TEST_METHOD(ED04b_FileListMenu) {
        WriteSession({Perf(L"p05"), Perf(L"p06")}, 0);
        App app;
        app.FirstListItem();
        Run(app, L"ED-04b", L"ファイル一覧の右クリックメニューを開いて閉じる", 100, [&](int) {
            app.OpenViewMenu();
            app.CloseMenus();
            WaitOrFail([&] { return !app.MenuShown(); }, 3000, L"メニューが閉じる");
        }, 20, 0, kWindowsOpPerOp);
    }

    // ED-05：設定画面の開閉、アドレスバーの編集モードの開始と取り消し、検索（各 100 回）
    // 増え方を操作ごとに見分けられるよう、3 つに分けて測る
    TEST_METHOD(ED05a_SettingsDialog) {
        WriteSession({Perf(L"p05")}, 0);
        App app;
        app.FirstListItem();
        Run(app, L"ED-05a", L"設定画面の開閉", 100, [&](int) {
            HWND dlg = app.OpenSettings();
            App::CloseDialog(dlg, IDCANCEL);
            WaitOrFail([&] { return !IsWindow(dlg); }, 3000, L"設定画面が閉じる");
            Sleep(300);
        }, 20);
    }

    TEST_METHOD(ED05b_AddressEdit) {
        WriteSession({Perf(L"p05")}, 0);
        App app;
        app.FirstListItem();
        Run(app, L"ED-05b", L"アドレスバーの編集モードの開始と取り消し", 100, [&](int n) {
            app.Keys({VK_CONTROL, 'L'});
            WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
            std::wstring focusAfterBegin = app.FocusedClass();
            app.Keys({VK_ESCAPE});
            if (!WaitFor([&] { return !app.IsEditingAddress(); }, 3000)) {
                // 原因を調べるための手がかり：フォーカスのある部品と、もう一度 Esc を押したときの結果
                std::wstring focusAfterEsc = app.FocusedClass();
                app.Keys({VK_ESCAPE});
                bool second = WaitFor([&] { return !app.IsEditingAddress(); }, 3000);
                Assert::Fail(le::Fmt(L"%d 回目：Esc で編集モードが終わりません（フォーカス：編集の開始後 %ls、Esc の後 %ls。"
                                     L"2 回目の Esc で%ls）",
                                     n, focusAfterBegin.c_str(), focusAfterEsc.c_str(),
                                     second ? L"終わりました" : L"も終わりませんでした")
                                 .c_str());
            }
        }, 20);
    }

    TEST_METHOD(ED05c_Search) {
        WriteSession({Perf(L"p05")}, 0);
        App app;
        app.FirstListItem();
        // 検索のたびに Windows の検索機能の内部でメモリが少しずつ増える（1 回あたり約 50 KB。本アプリでは減らせない。
        // 要件定義書 6 章）。コミットは「1 回あたり 0.1 MB 以下」で判定する（テスト設計書 4.4）
        Run(app, L"ED-05c", L"検索して戻る", 300, [&](int) {
            app.Keys({VK_CONTROL, 'F'});
            app.Type(L"file0001");
            app.Keys({VK_RETURN});
            WaitOrFail([&] { return app.Tabs().front().name != L"p05"; }, 10000, L"検索結果が表示される");
            app.Keys({VK_MENU, VK_LEFT});
            WaitOrFail([&] { return app.Tabs().front().name == L"p05"; }, 10000, L"元のフォルダに戻る");
            app.WaitLocation(Perf(L"p05"), 10000, 100);
        }, 20, 50, kSearchPerOp);
    }

    // ED-07：ファイル操作（すべて testdata\work の中で行う）。増え方を見分けられるよう、操作ごとに分けて測る。
    // 元に戻す処理（コピーしたファイルの削除など）は、本アプリではなくテスト側がファイルを直接操作して行う
    TEST_METHOD(ED07a_CopyPaste) {
        App& app = StartWork();
        Run(app, L"ED-07a", L"コピーと貼り付け", 40, [&](int) {
            Select(app, L"src", P().work);
            app.Keys({VK_CONTROL, 'C'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
            app.RequireLocation(P().work);
            app.Keys({VK_CONTROL, 'V'});
            std::wstring copy;
            WaitOrFail(
                [&] {
                    for (const auto& f : letest::ListFiles(P().work)) {
                        if (f != L"src.txt") copy = f;
                    }
                    return !copy.empty();
                },
                10000, L"コピーができる");
            std::wstring shownName = copy.substr(0, copy.find_last_of(L'.'));
            app.WaitListItem(shownName, 10000, true);
            DeleteTestFile(P().work + L"\\" + copy);
            WaitReflected(app, shownName, false);
        }, 10, 0, kWindowsOpPerOp);
    }

    TEST_METHOD(ED07b_Rename) {
        App& app = StartWork();
        Run(app, L"ED-07b", L"名前の変更（F2）", 40, [&](int n) {
            std::wstring from = (n % 2 == 0) ? L"src" : L"ed_renamed";
            std::wstring to = (n % 2 == 0) ? L"ed_renamed" : L"src";
            Select(app, from, P().work);
            app.Keys({VK_F2});
            WaitOrFail([&] { return app.FocusedClass() == L"Edit"; }, 5000, L"名前の入力欄が出る");
            app.RequireLocation(P().work);
            app.Type(to);
            app.Keys({VK_RETURN});
            WaitOrFail([&] { return le::FileExists(P().work + L"\\" + to + L".txt"); }, 5000, L"名前が変わる");
            app.WaitListItem(to, 10000, true);
        }, 10);
    }

    TEST_METHOD(ED07c_CutPasteMove) {
        App& app = StartWork();
        const std::wstring dest = P().work + L"\\dest";
        Run(app, L"ED-07c", L"切り取りと貼り付け（下のフォルダへ移動）", 40, [&](int) {
            Select(app, L"src", P().work);
            app.Keys({VK_CONTROL, 'X'});
            WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
            app.ClickElement(app.WaitListItem(L"dest").Get(), 0, true);
            app.WaitLocation(dest, 10000, 300);
            RECT host;
            GetWindowRect(app.ActiveViewHost(), &host);
            app.ClickAt(Center(host));  // 空のフォルダの何もないところ（ファイル一覧にフォーカスを移す）
            app.RequireLocation(dest);
            app.Keys({VK_CONTROL, 'V'});
            WaitOrFail([&] { return le::FileExists(dest + L"\\src.txt"); }, 10000, L"ファイルが移動する");
            app.ClickControl(kIdBack);
            app.WaitLocation(P().work, 10000, 300);
            MoveTestFile(dest + L"\\src.txt", P().work + L"\\src.txt");
            WaitReflected(app, L"src", true);
        }, 10, 0, kWindowsOpPerOp);
    }

    TEST_METHOD(ED07d_PermanentDelete) {
        App& app = StartWork();
        // 削除するファイルは毎回別の名前にする（直前に本アプリで削除したのと同じ名前で作ると、一覧への反映が遅れるため）
        Run(app, L"ED-07d", L"完全に削除（Shift+Delete）", 40, [&](int n) {
            const std::wstring name = le::Fmt(L"ed_delete_%03d", n);
            const std::wstring path = P().work + L"\\" + name + L".txt";
            letest::WriteBytes(path, "x");
            WaitReflected(app, name, true);
            Select(app, name, P().work);
            app.Keys({VK_SHIFT, VK_DELETE});
            ConfirmDelete(app);
            WaitOrFail([&] { return !le::FileExists(path); }, 5000, L"ファイルが削除される");
            WaitReflected(app, name, false);
        }, 10, 0, kWindowsOpPerOp);
    }

    TEST_METHOD(ED07e_NewFolder) {
        App& app = StartWork();
        Run(app, L"ED-07e", L"新しいフォルダの作成（Ctrl+Shift+N）", 40, [&](int) {
            Select(app, L"src", P().work);
            app.Keys({VK_CONTROL, VK_SHIFT, 'N'});
            WaitOrFail([&] { return app.FocusedClass() == L"Edit"; }, 5000, L"新しいフォルダの名前の入力欄が出る");
            app.RequireLocation(P().work);
            app.Type(L"ed_folder");
            app.Keys({VK_RETURN});
            WaitOrFail([&] { return le::DirectoryExists(P().work + L"\\ed_folder"); }, 5000, L"新しいフォルダができる");
            app.WaitListItem(L"ed_folder", 10000);
            letest::RemoveTree(P().work + L"\\ed_folder");
            WaitReflected(app, L"ed_folder", false);
        }, 10);
    }

private:
    std::unique_ptr<App> app_;

    // testdata\work（src.txt と空のフォルダ dest）を開いて起動する
    App& StartWork() {
        ResetWork();
        letest::MakeDir(P().work + L"\\dest");
        WriteSession({P().work}, 0);
        app_ = std::make_unique<App>();
        app_->WaitListItem(L"src", 10000, true);
        Sleep(2000);  // 起動直後は、テスト側のファイル操作がファイル一覧に反映されないことがあるため、落ち着くまで待つ
        return *app_;
    }
};

}  // namespace LightExplorerEnduranceTests
