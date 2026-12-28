// LightExplorer UI テスト：共通処理
//
// 安全のための決まり（テスト設計書 2.2）
// ・exe は /profile:<testdata\profile> を付けて起動する（普段の設定・タブ情報は使わない）
// ・開くフォルダ、ファイル操作は testdata の中だけ。業務フォルダ・サーバーは使わない
// ・マウス・キーボードの操作は、テスト用に起動した LightExplorer が前面にあり、
//   操作する位置にそのウィンドウがあることを確かめてから送る（ほかのアプリに送らない）
#pragma once

#include "../unit/TestCommon.h"
#include "../../core/Settings.h"
#include "../../core/SettingsTransfer.h"
#include "../../core/TabHistory.h"

#include <ole2.h>
#include <psapi.h>
#include <uiautomation.h>

#include <functional>
#include <initializer_list>
#include <iterator>

namespace uitest {

// ---- COM の参照（簡易版）----
template <class T>
class Com {
public:
    Com() = default;
    Com(const Com& o) : p_(o.p_) {
        if (p_) p_->AddRef();
    }
    Com& operator=(const Com& o) {
        if (o.p_) o.p_->AddRef();
        Reset();
        p_ = o.p_;
        return *this;
    }
    ~Com() { Reset(); }
    T* operator->() const { return p_; }
    T* Get() const { return p_; }
    T** Put() {
        Reset();
        return &p_;
    }
    void Reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }
    explicit operator bool() const { return p_ != nullptr; }

private:
    T* p_ = nullptr;
};

// ---- テストの準備・後片付け（各テストの最初と最後に呼ぶ）----
// COM の初期化、画面の拡大率への対応、テスト用のフォルダの準備、前のテストの LightExplorer の終了
void BeginTest();
void EndTest();

// ---- テスト用のフォルダ（testdata の中）----
struct Paths {
    std::wstring profile;  // testdata\profile
    std::wstring nav;      // testdata\nav（移動のテスト用。a\b\c、検索用のファイル、tabs\t01〜t30）
    std::wstring work;     // testdata\work（ファイル操作のテスト用。テストのたびに作り直す）
    std::wstring work2;    // testdata\work2（終了後の貼り付けのテストの貼り付け先。テストのたびに作り直す）
    std::wstring results;  // testdata\results
};
const Paths& P();
std::wstring Nav(const std::wstring& sub);  // testdata\nav\<sub>
void ResetWork();                           // testdata\work を作り直す（src.txt を 1 つ置く）
void WriteSession(const std::vector<std::wstring>& paths, int active, const std::vector<int>& locked = {});
void WriteSettings(const le::Settings& s);
// testdata\profile\tabhistory.ini（戻る/進む履歴。RST-07）を書く。s の各タブの場所と back／forward を使う
void WriteTabHistory(const le::SessionData& s);
std::wstring TabHistoryPath();
le::SessionData ReadSession();
// テストの既定の設定（サイドパネルは非表示。ナビゲーション ウィンドウのテストだけ表示にする）
le::Settings TestSettings();
le::Settings ReadSettings();
// testdata\profile\logs のログをすべて読む
std::wstring ReadLogs();
// クリップボードの中身が testdata の中のファイルだけか（貼り付けの前に確かめる）
bool ClipboardIsTestdataOnly();
POINT Center(const RECT& r);
// 他のプロセスの部品の文字列
std::wstring WindowTextOf(HWND hwnd);

// ---- 待ち ----
bool WaitFor(const std::function<bool()>& cond, int timeoutMs, int intervalMs = 50);
void WaitOrFail(const std::function<bool()>& cond, int timeoutMs, const wchar_t* what);

// ---- UI Automation ----
IUIAutomation* Uia();
std::wstring NameOf(IUIAutomationElement* e);
std::wstring AutomationIdOf(IUIAutomationElement* e);
RECT RectOf(IUIAutomationElement* e);
Com<IUIAutomationElement> ElementOf(HWND hwnd);
// parent の下（scope）から、種類（0 なら問わない）と名前で探す。prefix が true なら名前の前方一致
Com<IUIAutomationElement> FindByName(IUIAutomationElement* parent, long controlType, const std::wstring& name,
                                     bool prefix = false, TreeScope scope = TreeScope_Descendants);
Com<IUIAutomationElement> FindById(IUIAutomationElement* parent, const std::wstring& automationId,
                                   TreeScope scope = TreeScope_Descendants);
std::vector<Com<IUIAutomationElement>> FindAllOfType(IUIAutomationElement* parent, long controlType,
                                                     TreeScope scope = TreeScope_Descendants);
void InvokeElement(IUIAutomationElement* e);

struct TabInfo {
    std::wstring name;
    bool selected = false;
    bool locked = false;
    std::wstring status;  // 項目の状態（「ロック中」「接続できません」など。なければ空）
    RECT rect{};
};

// ---- テスト用に起動した LightExplorer ----
class App {
public:
    // args：開くフォルダなど（/profile は自動で付ける）
    explicit App(const std::wstring& args = L"");
    ~App();
    // テストが起動していないテスト用の LightExplorer（再起動で起動し直したものなど）につなぐ。excludePid のプロセスは除く
    static std::unique_ptr<App> Attach(DWORD excludePid, int timeoutMs = 15000);
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    HWND Main() const { return main_; }
    DWORD Pid() const { return pi_.dwProcessId; }
    bool Running() const;
    void Close();  // 閉じるボタンと同じ（タブ情報を保存して終了）
    void Kill();   // 強制終了
    bool Responsive(int timeoutMs = 1000) const;  // 画面が応答するか

    // 部品（コントロール ID は設計書 11.2）
    HWND Control(int id) const;
    HWND AddressEdit() const;
    std::vector<TabInfo> Tabs() const;
    int ActiveIndex() const;
    std::wstring TabNames() const;  // 「a,b,c」の形
    std::wstring Location() const;  // アドレスバーの値（表示中の場所）
    std::wstring ControlText(int id) const;  // 部品の文字列（お知らせ表示の内容など）
    bool IsEditingAddress() const;
    void WaitTabCount(size_t count, int timeoutMs = 5000) const;
    // settleMs：表示が落ち着くまで待つ時間（移動の直後にボタンを押すと、押したことにならない場合があるため）
    void WaitLocation(const std::wstring& path, int timeoutMs = 10000, int settleMs = 400) const;
    void WaitActive(int index, int timeoutMs = 5000) const;
    Com<IUIAutomationElement> TabElement(const std::wstring& automationId) const;
    Com<IUIAutomationElement> AddressElement(const std::wstring& automationId) const;

    // 表示中のファイル一覧
    HWND ActiveViewHost() const;
    // 名前で探す（prefix が true なら前方一致。拡張子が表示されない設定でも探せるように）
    Com<IUIAutomationElement> WaitListItem(const std::wstring& name, int timeoutMs = 10000, bool prefix = false) const;
    // ナビゲーション ウィンドウ（見つからなければ空）
    Com<IUIAutomationElement> FindTreeItem(const std::wstring& name) const;

    // 表示中の場所が path でなければ、操作をせずにテストを中止する（ファイル操作の前の確認）
    void RequireLocation(const std::wstring& path) const;
    bool HasNavPane() const;  // ナビゲーション ウィンドウが表示されているか
    std::wstring FocusedClass() const;  // キーボード フォーカスのある部品のクラス名

    // ---- 性能・耐久テスト用 ----
    HANDLE Process() const { return pi_.hProcess; }
    Com<IUIAutomationElement> FirstListItem(int timeoutMs = 10000) const;
    void OpenViewMenu(bool shift = false);  // ファイル一覧の空白部分を右クリックしてメニューを出す（shift：Shift を押しながら）
    void PrepareClick(POINT pt);          // 前面・位置を確かめてからマウスを動かす（クリックはしない）
    void MouseDownUp(int button = 0);     // 今の位置でクリックする（待ち時間なし。時間の計測用）
    void KeyTap(WORD vk);                 // キーを 1 回押す（待ち時間なし。時間の計測用）

    // ---- 操作（安全確認つき）----
    void Activate();
    // button: 0 左、1 右、2 中。shift：Shift を押しながらクリックする
    void ClickAt(POINT pt, int button = 0, bool doubleClick = false, bool shift = false);
    void ClickRect(const RECT& r, int button = 0, bool doubleClick = false);
    void ClickElement(IUIAutomationElement* e, int button = 0, bool doubleClick = false);
    void ClickControl(int id);
    void Drag(POINT from, POINT to);
    void Keys(std::initializer_list<WORD> keys);  // 同時押し（例：{VK_CONTROL, 'T'}）
    void Type(const std::wstring& text);
    void MoveMouse(POINT pt);
    // 右クリックメニュー・アプリのメニュー（名前の前方一致で選ぶ）
    HWND WaitMenu(int timeoutMs = 3000) const;
    bool MenuShown() const;
    int MenuItemCount() const;  // 表示中のメニューの項目の数
    void CloseMenus();
    static std::wstring ClassAt(POINT pt);  // その位置のウィンドウのクラス名（失敗したときの手がかり）
    void ChooseMenuItem(const std::wstring& namePrefix);
    // ダイアログ（メッセージ ボックス・設定画面）
    HWND WaitDialog(const std::function<bool(HWND)>& match, int timeoutMs = 5000) const;
    HWND WaitMessageBox(int timeoutMs = 5000) const;
    static std::wstring MessageText(HWND box);
    HWND OpenSettings();  // メニュー → 設定
    // 設定画面の項目（各項目はページ（子のダイアログ）の中にあるため、設定画面の子孫から ID で探す。設計書 11.2）
    static HWND SettingsItem(HWND dlg, int id);
    // 設定画面の分類の一覧で、index 番目（0 から）の分類を選ぶ（kSetPageTab など）
    static void SelectSettingsPage(HWND dlg, int index);
    static void CloseDialog(HWND dlg, int id = IDOK);

private:
    struct AttachTag {};
    explicit App(AttachTag) {}
    bool WaitMessageBoxQuiet() const;
    void EnsureForeground();
    void EnsureOurs(POINT pt);
    PROCESS_INFORMATION pi_{};
    HWND main_ = nullptr;
};

// ---- 性能・耐久テスト ----
// testdata\perf を用意する（p01〜p20：それぞれ 10×番号 個のファイル、files50・files1000）。毎回は作り直さない
void PreparePerfData();
std::vector<std::wstring> PerfFolders();      // p01〜p20
std::wstring Perf(const std::wstring& sub);   // testdata\perf\<sub>
std::wstring ResultPath(const std::wstring& name);  // testdata\results\<name>
void DeleteResult(const std::wstring& name);
struct PerfEntry {
    std::wstring op;
    std::wstring detail;
    double ms = 0;
    int items = -1;
};
std::vector<PerfEntry> ReadPerfLog(const std::wstring& path);
struct Stat {
    int count = 0;
    double avg = 0;
    double p90 = 0;  // 90% の値（測った回数の 90% がこの値以内）
    double max = 0;
};
Stat Stats(std::vector<double> values);
// 結果を記録する（テストの出力と testdata\results\<file>）
void Report(const std::wstring& file, const std::wstring& line);
struct Resources {
    double privateMB = 0;    // プライベート メモリ（コミット サイズ）
    double privateWsMB = 0;  // プライベート ワーキング セット（タスク マネージャーの「メモリ」列）
    DWORD handles = 0;
    DWORD gdi = 0;
    DWORD user = 0;
};
Resources MeasureResources(HANDLE process);
double CpuSeconds(HANDLE process);

// 2 回目の起動（多重起動のテスト用）。終了コードを返す（終わらなければ -1）
int RunSecondInstance(const std::wstring& args, int timeoutMs = 10000);

// コントロール ID（設計書 11.2。Windows 標準の部品は、コントロール ID が識別名になる）
enum : int {
    kIdTabBar = 100,
    kIdBack = 101,
    kIdForward = 102,
    kIdUp = 103,
    kIdRefresh = 104,
    kIdAddress = 105,
    kIdAddressEdit = 106,
    kIdSearch = 107,
    kIdMenu = 108,
    kIdNotice = 109,
    kIdNoticeRetry = 110,
    kIdInfoBar = 111,         // お知らせ欄（再起動のおすすめ）。ボタンはお知らせ欄の子
    kIdInfoBarRestart = 112,
    kIdInfoBarClose = 113,
    kIdAddressHistory = 114,  // アドレスバーの履歴の一覧のリスト ボックス（一覧のウィンドウの子。設計書 11.2）
    // 設定画面（分類の一覧・ページ名は設定画面の直接の子。各項目はページの中。ページの並びは kSetPage*）
    kIdSetCategory = 1020,
    kIdSetPageTitle = 1021,
    kIdSetShowUp = 1001,
    kIdSetNtCurrent = 1002,
    kIdSetNtPc = 1003,
    kIdSetNtCustom = 1004,
    kIdSetNtPath = 1005,
    kIdSetCache = 1007,
    kIdSetSidePanel = 1009,
    kIdSetLineChange = 1011,  // 選択中のタブの線の色：変更...
    kIdSetLineDefault = 1012,  // 既定に戻す
    kIdSetLineNote = 1013,     // 今の色の説明
    kIdSetAddrHistory = 1040,  // アドレスバーの編集を始めたときに、移動した場所の履歴を表示する
    kIdSetExport = 1051,       // 設定の移行：［エクスポート...］
    kIdSetImport = 1053,       // 設定の移行：［インポート...］
    kIdSetExplorerOptions = 1060,  // 表示：［エクスプローラーのオプションを開く...］
    kIdSetExplorerNote = 1061,     // その下の注意書き
    // エクスポート画面・インポート画面（設計書 11.2）
    kIdTrSettings = 1101,
    kIdTrTabs = 1102,
    kIdTrTabHistory = 1103,
    kIdTrAddrHistory = 1104,
    kIdTrWindow = 1105,
    kIdTrReplace = 1106,
    kIdTrAppend = 1107,
};

// 設定画面のページの並び（分類の一覧の順。設計書 3.8）
enum : int { kSetPageTab = 0, kSetPageTabLook = 1, kSetPageView = 2, kSetPageAddress = 3, kSetPageTransfer = 4 };

}  // namespace uitest
