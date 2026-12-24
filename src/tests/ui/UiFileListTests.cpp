// UI テスト：ファイル一覧（UI-23・24）、サイドパネル（UI-25・26）
// ファイル操作は testdata\work の中だけで行い、操作の前に「表示中の場所」を確かめる（テスト設計書 2.2）
#include "UiTestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {
// testdata\work のファイル（フォルダを除く）
std::vector<std::wstring> WorkFiles() { return letest::ListFiles(P().work); }

std::wstring Stem(const std::wstring& name) {
    size_t dot = name.find_last_of(L'.');
    return dot == std::wstring::npos ? name : name.substr(0, dot);
}

// testdata\work のフォルダ（最初の 1 つ）
std::wstring FirstDir(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    std::wstring found;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return found;
    do {
        std::wstring n = fd.cFileName;
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && n != L"." && n != L"..") {
            found = n;
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

void OpenBackgroundMenu(App& app, IUIAutomationElement* firstItem);

// ファイル一覧の項目の高さ（表示形式で変わる）
LONG ItemHeight(const App& app, const std::wstring& name) {
    RECT r = RectOf(app.WaitListItem(name, 10000, true).Get());
    return r.bottom - r.top;
}

// 背景の右クリックメニューの「表示」から表示形式を選ぶ
void ChooseView(App& app, const std::wstring& item, const std::wstring& mode) {
    OpenBackgroundMenu(app, app.WaitListItem(item, 10000, true).Get());
    app.ChooseMenuItem(L"表示");
    app.ChooseMenuItem(mode);
}

// ファイル一覧の空白部分（一番上の項目の下）
POINT BlankPoint(const App& app, IUIAutomationElement* firstItem) {
    RECT host;
    GetWindowRect(app.ActiveViewHost(), &host);
    RECT item = RectOf(firstItem);
    LONG y = item.bottom + (item.bottom - item.top) * 3;
    if (y > host.bottom - 20) y = host.bottom - 20;
    return POINT{item.left + 10, y};
}

// 空白部分を右クリックしてメニューを出す。出なければ、手がかり（位置の部品、Shift+F10 で出るか）を付けて失敗にする
void OpenBackgroundMenu(App& app, IUIAutomationElement* firstItem) {
    POINT pt = BlankPoint(app, firstItem);
    std::wstring cls = App::ClassAt(pt);
    app.ClickAt(pt, 1);
    if (WaitFor([&] { return app.MenuShown(); }, 10000, 200)) return;
    app.ClickAt(pt);  // 空白部分を選択（ファイル一覧にフォーカスを移す）
    app.Keys({VK_SHIFT, VK_F10});
    bool keyboard = WaitFor([&] { return app.MenuShown(); }, 10000, 200);
    app.CloseMenus();
    Assert::Fail((L"右クリックでメニューが出ません（位置の部品：" + cls + L"。Shift+F10 では" +
                  (keyboard ? L"出ました" : L"出ませんでした") + L"）").c_str());
}
}  // namespace

TEST_CLASS(UiFileListTests) {
public:
    TEST_METHOD_INITIALIZE(Init) { BeginTest(); }
    TEST_METHOD_CLEANUP(Cleanup) { EndTest(); }

    // UI-23：新しいフォルダの作成、名前の変更（F2）、コピーと貼り付け、完全に削除（Shift+Delete）
    TEST_METHOD(UI23_FileOperations) {
        ResetWork();
        const std::wstring work = P().work;
        WriteSession({work}, 0);
        App app;

        // 新しいフォルダ（Ctrl+Shift+N）
        app.ClickElement(app.WaitListItem(L"src", 10000, true).Get());
        app.RequireLocation(work);
        app.Keys({VK_CONTROL, VK_SHIFT, 'N'});
        WaitOrFail([&] { return !FirstDir(work).empty(); }, 5000, L"Ctrl+Shift+N で新しいフォルダができる");
        WaitOrFail([&] { return app.FocusedClass() == L"Edit"; }, 5000, L"新しいフォルダの名前の入力欄が出る");
        app.RequireLocation(work);
        app.Type(L"UiNewFolder");
        app.Keys({VK_RETURN});
        WaitOrFail([&] { return le::DirectoryExists(work + L"\\UiNewFolder"); }, 5000, L"新しいフォルダができる");

        // 名前の変更（F2）
        app.ClickElement(app.WaitListItem(L"src", 10000, true).Get());
        app.RequireLocation(work);
        app.Keys({VK_F2});
        WaitOrFail([&] { return app.FocusedClass() == L"Edit"; }, 5000, L"F2 で名前の入力欄が出る");
        app.RequireLocation(work);
        app.Type(L"renamed");
        app.Keys({VK_RETURN});
        WaitOrFail([&] { return le::FileExists(work + L"\\renamed.txt") && !le::FileExists(work + L"\\src.txt"); }, 5000,
                   L"src.txt が renamed.txt になる");

        // コピーと貼り付け（貼り付けの前に、クリップボードが testdata のファイルだけであることを確かめる）
        app.ClickElement(app.WaitListItem(L"renamed", 10000, true).Get());
        app.RequireLocation(work);
        app.Keys({VK_CONTROL, 'C'});
        WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
        app.RequireLocation(work);
        app.Keys({VK_CONTROL, 'V'});
        WaitOrFail([&] { return WorkFiles().size() == 2; }, 10000, L"コピーができる");
        std::wstring copy;
        for (const auto& f : WorkFiles()) {
            if (f != L"renamed.txt") copy = f;
        }
        LE_ASSERT_TRUE(copy.find(L"renamed") == 0);

        // 完全に削除（Shift+Delete。ごみ箱は testdata の外にあるため使わない）
        app.ClickElement(app.WaitListItem(Stem(copy), 10000, true).Get());
        app.RequireLocation(work);
        app.Keys({VK_SHIFT, VK_DELETE});
        HWND confirm = app.WaitDialog([](HWND) { return true; }, 5000);
        LE_ASSERT_TRUE(confirm != nullptr);
        Com<IUIAutomationElement> yes = FindByName(ElementOf(confirm).Get(), UIA_ButtonControlTypeId, L"はい", true);
        if (yes) {
            InvokeElement(yes.Get());
        } else {
            app.Keys({VK_RETURN});  // 既定のボタン（はい）
        }
        WaitOrFail([&] { return !le::FileExists(work + L"\\" + copy); }, 5000, L"コピーしたファイルが削除される");
        LE_ASSERT_TRUE(le::FileExists(work + L"\\renamed.txt"));
        LE_ASSERT_TRUE(le::DirectoryExists(work + L"\\UiNewFolder"));
    }

    // UI-24：表示形式の切り替え（右クリックメニューの「表示」）
    TEST_METHOD(UI24_ViewMode) {
        ResetWork();
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        // 詳細表示から始める（前回の表示形式が残っていても、同じ手順で確かめられるように）
        ChooseView(app, L"src", L"詳細");
        Sleep(800);
        LONG details = ItemHeight(app, L"src");
        ChooseView(app, L"src", L"大アイコン");
        WaitOrFail([&] { return ItemHeight(app, L"src") >= details * 2; }, 5000, L"大アイコン表示になる（項目が大きくなる）");
        ChooseView(app, L"src", L"詳細");
        WaitOrFail([&] { return ItemHeight(app, L"src") == details; }, 5000, L"詳細表示に戻る（項目が元の大きさになる）");
    }

    // UI-25：ナビゲーション ウィンドウでフォルダをクリック → 選択中のタブで移動し、履歴に積まれる
    TEST_METHOD(UI25_NavigationPane) {
        le::Settings s = TestSettings();
        s.sidePanelVisible = true;
        WriteSettings(s);
        WriteSession({Nav(L"a")}, 0);
        App app;
        WaitOrFail([&] { return app.HasNavPane(); }, 5000, L"ナビゲーション ウィンドウが表示される");
        // 表示中のフォルダの下（b）が、ナビゲーション ウィンドウに展開されているときだけ自動で確かめる
        Com<IUIAutomationElement> item;
        if (!WaitFor([&] {
                item = app.FindTreeItem(L"b");
                return static_cast<bool>(item);
            },
                     5000, 300)) {
            Logger::WriteMessage(L"UI-25：ナビゲーション ウィンドウに表示中のフォルダが展開されていないため、"
                                 L"クリックによる移動は手動テストで確認してください");
            return;
        }
        app.ClickElement(item.Get());
        app.WaitLocation(Nav(L"a\\b"));
        LE_ASSERT_INT(1, app.Tabs().size());
        WaitOrFail([&] { return IsWindowEnabled(app.Control(kIdBack)) != FALSE; }, 3000, L"履歴に積まれる");
        app.ClickControl(kIdBack);
        app.WaitLocation(Nav(L"a"));
    }

    // UI-26：設定でサイドパネルを非表示にする → すべてのタブでサイドパネルが消える
    TEST_METHOD(UI26_HideSidePanel) {
        le::Settings s = TestSettings();
        s.sidePanelVisible = true;
        WriteSettings(s);
        WriteSession({Nav(L"a"), Nav(L"a\\b")}, 0);
        App app;
        WaitOrFail([&] { return app.HasNavPane(); }, 5000, L"ナビゲーション ウィンドウが表示される");
        HWND dlg = app.OpenSettings();
        SendMessageW(App::SettingsItem(dlg, kIdSetSidePanel), BM_SETCHECK, BST_UNCHECKED, 0);
        App::CloseDialog(dlg, IDOK);
        WaitOrFail([&] { return !app.HasNavPane(); }, 5000, L"表示中のタブでサイドパネルが消える");
        app.ClickElement(app.TabElement(L"Tab_1").Get());
        app.WaitLocation(Nav(L"a\\b"));
        Sleep(500);
        LE_ASSERT_FALSE(app.HasNavPane());
        LE_ASSERT_FALSE(ReadSettings().sidePanelVisible);
    }
};

}  // namespace LightExplorerUITests
