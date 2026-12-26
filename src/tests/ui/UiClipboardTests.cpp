// UI テスト：クリップボード（UI-47：貼り付けの非同期化、UI-48〜52：LightExplorer の終了後の貼り付け）
// ファイル操作は testdata\work と testdata\work2 の中だけで行う。LightExplorer を終了した後の貼り付けは、テストのプロセスから、
// クリップボードの中身と貼り付け先を確かめた直後に行う（テスト設計書 2.2）
#include "UiTestCommon.h"

#include <shellapi.h>
#include <shlobj.h>

#include <thread>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;
using namespace uitest;

namespace LightExplorerUITests {

namespace {

// ログに残る文言（app\ClipboardAsync.cpp）
const wchar_t kLogWrapped[] = L"非同期モードの入れ物で置き直しました";
const wchar_t kLogAsync[] = L"非同期モードにしました";
const wchar_t kLogSavedAgain[] = L"前回の終了時に書き出したデータを非同期モードの入れ物で置き直しました";
const wchar_t kLogSaved[] = L"クリップボードに書き出しました";

bool Contains(const std::wstring& text, const std::wstring& part) { return text.find(part) != std::wstring::npos; }

// クリップボードを開く（ほかのアプリが使用中のことがあるため、少し待ってやり直す）
bool OpenClipboardRetry(HWND owner) {
    return WaitFor([&] { return OpenClipboard(owner) != FALSE; }, 2000, 50);
}

void ClearClipboard() {
    if (!OpenClipboardRetry(nullptr)) return;
    EmptyClipboard();
    CloseClipboard();
}

std::wstring ClipboardText() {
    std::wstring text;
    if (!OpenClipboardRetry(nullptr)) return text;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            text = p;
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return text;
}

void SetClipboardText(const std::wstring& text) {
    // 持ち主のウィンドウがないと置けないことがあるため、見えないウィンドウを作る
    HWND owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    bool ok = false;
    if (owner && OpenClipboardRetry(owner)) {
        EmptyClipboard();
        SIZE_T bytes = (text.size() + 1) * sizeof(wchar_t);
        if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* p = GlobalLock(h)) {
                memcpy(p, text.c_str(), bytes);
                GlobalUnlock(h);
                ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr;
            }
            if (!ok) GlobalFree(h);
        }
        CloseClipboard();
    }
    if (owner) DestroyWindow(owner);
    if (!ok) Assert::Fail(L"テスト側で、クリップボードに文字列を置けません");
}

// クリップボードに、ファイルの情報があるか
bool ClipboardHasFiles() {
    return IsClipboardFormatAvailable(CF_HDROP) || IsClipboardFormatAvailable(RegisterClipboardFormatW(CFSTR_SHELLIDLIST));
}

void PumpMessages() {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

// path の項目の、シェルの部品（IContextMenu、IDataObject）を作る
template <class T>
Com<T> ShellObjectOf(const std::wstring& path) {
    Com<T> object;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(path.c_str(), nullptr, &pidl, 0, nullptr)) || !pidl) return object;
    Com<IShellFolder> parent;
    PCUITEMID_CHILD child = nullptr;
    if (SUCCEEDED(SHBindToParent(pidl, __uuidof(IShellFolder), reinterpret_cast<void**>(parent.Put()), &child))) {
        PCUITEMID_CHILD items[1] = {child};
        parent->GetUIObjectOf(nullptr, 1, items, __uuidof(T), nullptr, reinterpret_cast<void**>(object.Put()));
    }
    CoTaskMemFree(pidl);
    return object;
}

// テストのプロセスから、testdata\work2 に Windows 標準の「貼り付け」をする（エクスプローラーでフォルダを右クリックして
// ［貼り付け］を選んだときと同じ部品）。done：貼り付けが終わったか
void PasteIntoWork2(const std::function<bool()>& done) {
    const std::wstring target = P().work2;
    letest::GuardPath(target);
    std::wstring error;
    // シェルの部品は STA のスレッドで使う（テストのスレッドは MTA）
    std::thread worker([&] {
        if (FAILED(OleInitialize(nullptr))) {
            error = L"OLE を使えません";
            return;
        }
        {
            Com<IContextMenu> menu = ShellObjectOf<IContextMenu>(target);
            HMENU popup = CreatePopupMenu();
            if (!menu || !popup || FAILED(menu->QueryContextMenu(popup, 0, 1, 0x7FFF, CMF_NORMAL))) {
                error = L"貼り付け先のフォルダのメニューを作れません";
            } else if (!ClipboardIsTestdataOnly()) {
                error = L"クリップボードの中身が testdata の中のファイルだけではないため、貼り付けを中止しました";
            } else {
                CMINVOKECOMMANDINFOEX ici{};
                ici.cbSize = sizeof(ici);
                ici.fMask = CMIC_MASK_UNICODE | CMIC_MASK_NOASYNC;
                ici.lpVerb = "paste";
                ici.lpVerbW = L"paste";
                ici.nShow = SW_SHOWNORMAL;
                HRESULT hr = menu->InvokeCommand(reinterpret_cast<CMINVOKECOMMANDINFO*>(&ici));
                if (FAILED(hr)) {
                    error = le::Fmt(L"貼り付けに失敗しました（0x%08lX）", static_cast<unsigned long>(hr));
                } else if (!WaitFor([&] { PumpMessages(); return done(); }, 15000)) {
                    error = L"15 秒待っても、貼り付けが終わりません";
                }
            }
            if (popup) DestroyMenu(popup);
        }
        OleUninitialize();
    });
    worker.join();
    if (!error.empty()) Assert::Fail(error.c_str());
}

// ほかのアプリ（エクスプローラー）の代わりに、ファイルをクリップボードに置く。Stop まで動き続け、データの要求に応える
class OtherAppCopy {
public:
    explicit OtherAppCopy(const std::wstring& path) {
        letest::GuardPath(path);
        ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        stop_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        thread_ = std::thread([this, path] { Run(path); });
        WaitForSingleObject(ready_, 10000);
    }
    ~OtherAppCopy() {
        Stop();
        CloseHandle(ready_);
        CloseHandle(stop_);
    }
    OtherAppCopy(const OtherAppCopy&) = delete;
    OtherAppCopy& operator=(const OtherAppCopy&) = delete;
    bool Placed() const { return placed_; }
    void Stop() {
        SetEvent(stop_);
        if (thread_.joinable()) thread_.join();
    }

private:
    void Run(const std::wstring& path) {
        if (SUCCEEDED(OleInitialize(nullptr))) {
            {
                Com<IDataObject> data = ShellObjectOf<IDataObject>(path);
                placed_ = data && WaitFor([&] { return SUCCEEDED(OleSetClipboard(data.Get())); }, 2000);
                SetEvent(ready_);
                while (placed_ && MsgWaitForMultipleObjects(1, &stop_, FALSE, INFINITE, QS_ALLINPUT) != WAIT_OBJECT_0) PumpMessages();
                // まだ自分のデータなら片付ける（LightExplorer が置き直していれば、触らない）
                if (placed_ && OleIsCurrentClipboard(data.Get()) == S_OK) OleSetClipboard(nullptr);
            }
            OleUninitialize();
        }
        SetEvent(ready_);
    }
    HANDLE ready_ = nullptr;
    HANDLE stop_ = nullptr;
    bool placed_ = false;  // ready_ の通知の後に読む
    std::thread thread_;
};

// testdata\work（src.txt、フォルダ sub とその中の inner.txt）と、空の testdata\work2 を作り直す
void PrepareFolders() {
    ResetWork();
    letest::MakeDir(P().work + L"\\sub");
    letest::WriteBytes(P().work + L"\\sub\\inner.txt", "inner");
    if (le::DirectoryExists(P().work2)) letest::RemoveTree(P().work2);
    letest::MakeDir(P().work2);
}

// 表示中の一覧の項目 item を選ぶ。all：続けて、すべての項目を選ぶ
void Select(App& app, const std::wstring& folder, const std::wstring& item, bool all = false) {
    app.ClickElement(app.WaitListItem(item, 10000, true).Get());
    app.RequireLocation(folder);
    if (all) app.Keys({VK_CONTROL, 'A'});
}

// Ctrl+C（'C'）か Ctrl+X（'X'）を押し、クリップボードに testdata のファイルだけが入るのを待つ
void CopyKey(App& app, WORD key) {
    app.Keys({VK_CONTROL, key});
    WaitOrFail([] { return ClipboardIsTestdataOnly(); }, 3000, L"クリップボードに testdata のファイルが入る");
}

// 表示中の folder（testdata\work の中）に、Ctrl+V で貼り付ける
void PasteKey(App& app, const std::wstring& folder) {
    letest::GuardPath(folder);
    app.RequireLocation(folder);
    LE_ASSERT_TRUE(ClipboardIsTestdataOnly());
    app.Keys({VK_CONTROL, 'V'});
}

// 終了時の書き出しのログの行（なければ空）。kind・count のとおりに書き出され、ファイルの場所が残っていないことも確かめる
void CheckSavedLog(const wchar_t* kind, int count) {
    std::wstring logs = ReadLogs();
    size_t pos = logs.find(kLogSaved);
    if (pos == std::wstring::npos) Assert::Fail(L"終了時に、クリップボードに書き出した記録がありません");
    std::wstring line = logs.substr(pos, logs.find(L'\n', pos) - pos);
    if (!Contains(line, le::Fmt(L"（%ls、%d 件、", kind, count))) Assert::Fail((L"書き出した記録の内容が違います：" + line).c_str());
    LE_ASSERT_FALSE(Contains(line, L"src"));
    LE_ASSERT_FALSE(Contains(line, L"\\"));
}

}  // namespace

TEST_CLASS(UiClipboardTests) {
public:
    TEST_METHOD_INITIALIZE(Init) {
        BeginTest();
        PrepareFolders();
        ClearClipboard();
    }
    TEST_METHOD_CLEANUP(Cleanup) {
        EndTest();
        ClearClipboard();
    }

    // UI-47：貼り付けの前に、クリップボードのデータが非同期モードになる。同じコピーを続けて 2 回貼り付けられる
    TEST_METHOD(UI47_AsyncPaste) {
        const std::wstring work = P().work;
        WriteSession({work}, 0);
        App app;
        Select(app, work, L"src");
        CopyKey(app, 'C');
        PasteKey(app, work);
        WaitOrFail([&] { return letest::ListFiles(work).size() == 2; }, 10000, L"1 回目の貼り付けでコピーができる");
        Sleep(500);
        PasteKey(app, work);
        WaitOrFail([&] { return letest::ListFiles(work).size() == 3; }, 10000, L"2 回目の貼り付けでコピーができる");
        std::wstring logs = ReadLogs();
        LE_ASSERT_TRUE(Contains(logs, kLogWrapped) || Contains(logs, kLogAsync));
    }

    // UI-48：Ctrl+C の後、貼り付けも右クリックもせずに終了しても、貼り付けられる
    TEST_METHOD(UI48_PasteAfterExitCopy) {
        const std::wstring work = P().work;
        const std::wstring work2 = P().work2;
        WriteSession({work}, 0);
        App app;
        Select(app, work, L"src", true);
        CopyKey(app, 'C');
        app.Close();

        LE_ASSERT_TRUE(ClipboardIsTestdataOnly());
        PasteIntoWork2([&] { return le::FileExists(work2 + L"\\src.txt") && le::FileExists(work2 + L"\\sub\\inner.txt"); });
        LE_ASSERT_TRUE(le::FileExists(work + L"\\src.txt"));
        LE_ASSERT_TRUE(le::FileExists(work + L"\\sub\\inner.txt"));
        CheckSavedLog(L"コピー", 2);
        LE_ASSERT_FALSE(Contains(ReadLogs(), kLogWrapped));  // 入れ物で包んでいない（コピーして終了しただけの）場合の確認になっている
    }

    // UI-49：Ctrl+X の後に終了しても、貼り付けると移動になる
    TEST_METHOD(UI49_PasteAfterExitCut) {
        const std::wstring work = P().work;
        const std::wstring work2 = P().work2;
        WriteSession({work}, 0);
        App app;
        Select(app, work, L"src", true);
        CopyKey(app, 'X');
        app.Close();

        LE_ASSERT_TRUE(le::FileExists(work + L"\\src.txt"));  // 貼り付けるまでは、元の場所にある
        LE_ASSERT_TRUE(ClipboardIsTestdataOnly());
        PasteIntoWork2([&] {
            return le::FileExists(work2 + L"\\src.txt") && le::FileExists(work2 + L"\\sub\\inner.txt") &&
                   !le::FileExists(work + L"\\src.txt") && !le::DirectoryExists(work + L"\\sub");
        });
        CheckSavedLog(L"切り取り", 2);
        // 参考（合否には含めない。設計書 13 章 V-08）
        Report(L"ui_clipboard.txt", ClipboardHasFiles() ? L"UI-49：移動した後も、クリップボードにファイルの情報が残る"
                                                        : L"UI-49：移動した後は、クリップボードにファイルの情報が残らない");
    }

    // UI-50：終了して起動し直した LightExplorer に貼り付けられる。貼り付けの前に、入れ物で置き直される
    TEST_METHOD(UI50_PasteAfterRestart) {
        const std::wstring work = P().work;
        WriteSession({work}, 0);
        {
            App app;
            Select(app, work, L"src");
            CopyKey(app, 'C');
            app.Close();
        }
        App app;
        app.WaitLocation(work);
        Select(app, work, L"src");
        PasteKey(app, work);
        WaitOrFail([&] { return letest::ListFiles(work).size() == 2; }, 10000, L"起動し直した LightExplorer でコピーができる");
        LE_ASSERT_TRUE(Contains(ReadLogs(), kLogSavedAgain));
    }

    // UI-51①：アドレスバーでコピーした文字列は、終了しても変わらない
    TEST_METHOD(UI51_KeepAddressText) {
        const std::wstring work = P().work;
        WriteSession({work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        app.Keys({VK_CONTROL, 'L'});
        WaitOrFail([&] { return app.IsEditingAddress(); }, 3000, L"アドレスバーが編集モードになる");
        app.Keys({VK_CONTROL, 'A'});
        app.Keys({VK_CONTROL, 'C'});
        WaitOrFail([&] { return le::IEquals(ClipboardText(), work); }, 3000, L"クリップボードにパスの文字列が入る");
        app.Close();
        LE_ASSERT_STR(work, ClipboardText());
        LE_ASSERT_FALSE(ClipboardHasFiles());
    }

    // UI-51②：ほかのアプリが置いた文字列は、終了しても変わらない
    TEST_METHOD(UI51_KeepOtherAppText) {
        const std::wstring text = L"LightExplorer のクリップボードのテスト用";
        WriteSession({P().work}, 0);
        App app;
        app.WaitListItem(L"src", 10000, true);
        SetClipboardText(text);
        app.Close();
        LE_ASSERT_STR(text, ClipboardText());
    }

    // UI-51③：切り取って LightExplorer の中で貼り付けた（移動した）後に終了すると、ファイルの情報は残らない
    TEST_METHOD(UI51_ClearAfterMove) {
        const std::wstring work = P().work;
        const std::wstring sub = work + L"\\sub";
        WriteSession({work, sub}, 0);
        App app;
        app.WaitLocation(work);
        Select(app, work, L"src");
        CopyKey(app, 'X');
        app.Keys({VK_CONTROL, VK_TAB});
        app.WaitLocation(sub);
        Select(app, sub, L"inner");
        PasteKey(app, sub);
        WaitOrFail([&] { return le::FileExists(sub + L"\\src.txt") && !le::FileExists(work + L"\\src.txt"); }, 10000,
                   L"src.txt が sub へ移動する");
        app.Close();
        LE_ASSERT_FALSE(ClipboardHasFiles());
        LE_ASSERT_FALSE(Contains(ReadLogs(), kLogSaved));
    }

    // UI-52：ほかのアプリでコピーしたファイルを LightExplorer で貼り付けて終了しても、もう一度貼り付けられる
    TEST_METHOD(UI52_KeepOtherAppFiles) {
        const std::wstring work = P().work;
        const std::wstring work2 = P().work2;
        const std::wstring sub = work + L"\\sub";
        WriteSession({sub}, 0);
        App app;
        app.WaitLocation(sub);
        OtherAppCopy other(work + L"\\src.txt");
        LE_ASSERT_TRUE(other.Placed());
        Select(app, sub, L"inner");
        PasteKey(app, sub);
        WaitOrFail([&] { return le::FileExists(sub + L"\\src.txt"); }, 10000, L"LightExplorer で貼り付けられる");
        Sleep(500);
        app.Close();
        other.Stop();  // コピー元のアプリも終わっても、残っている
        PasteIntoWork2([&] { return le::FileExists(work2 + L"\\src.txt"); });
        LE_ASSERT_TRUE(le::FileExists(work + L"\\src.txt"));
    }
};

}  // namespace LightExplorerUITests
