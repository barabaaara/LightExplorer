// LightExplorer: 設定画面（左に分類の一覧、右に選んだ分類のページ。設計書 3.8）
//
// ページは子ダイアログ（リソースのひな形）1 つと、表示・入力チェック・保存・ボタンの処理の組で表す（kPages）。
// ページを増やすときは、ひな形を作って kPages に 1 行足す（ほかのページには手を入れない）。
// すべてのページを最初に作っておき、選んだページだけを表示する（［OK］では表示していないページも確かめて保存する）。
#include "SettingsDialog.h"
#include "ShellLocation.h"
#include "resource.h"

#include <commdlg.h>
#pragma comment(lib, "comdlg32.lib")

namespace {
const wchar_t kTitle[] = L"設定";

// ページを置く場所（設定画面のダイアログの単位。LightExplorer.rc の IDD_SETTINGS と合わせる）
const RECT kPageArea = {116, 28, 116 + 260, 28 + 180};

// 色の選択画面の「作成した色」（起動している間は覚えておく）
COLORREF g_customColors[16] = {RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255),
                               RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255),
                               RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255),
                               RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255), RGB(255, 255, 255)};

// 起動している間に最後に開いていたページ（次に開いたときに表示する）
int g_lastPage = 0;

const INT_PTR kResultImport = 100;  // 「設定の移行」でインポートを選んで閉じた

struct Context {
    le::Settings* settings = nullptr;  // 編集中の設定（［OK］のときだけ呼び出し元に返す）
    const std::function<le::TransferData()>* currentState = nullptr;  // エクスポートで書き出す今の状態
    ImportRequest* import = nullptr;   // インポートで選んだ内容
    HWND dlg = nullptr;
    HWND tree = nullptr;
    std::vector<HWND> pages;           // kPages と同じ順
    std::vector<HTREEITEM> items;      // 分類の一覧の項目（kPages と同じ順）
    int current = -1;
    HFONT titleFont = nullptr;
};

// ページの定義
struct PageDef {
    int templateId;
    const wchar_t* name;
    void (*load)(HWND page, const le::Settings& s);
    // 入力に誤りがあれば、その項目の ID とメッセージを返して false（確かめる項目がないページは nullptr）
    bool (*validate)(HWND page, int* badControl, std::wstring* message);
    void (*save)(HWND page, le::Settings* s);
    // ページの中のボタンなど（処理したら true。ボタンのないページは nullptr）
    bool (*command)(HWND page, Context* ctx, int id, int code);
};

// ---- 色の設定（見本・［変更...］・［既定に戻す］・説明の組。選択中のタブの線の色、鍵アイコンの色）----

struct ColorItem {
    int sampleId;
    int changeId;
    int defaultId;
    int noteId;
    int le::Settings::*field;     // 0xRRGGBB（-1 は既定）
    int defaultSysColor;          // 既定の色（GetSysColor の番号）
    const wchar_t* defaultText;   // 既定のときの説明
};

const ColorItem kColorItems[] = {
    {IDC_SET_LINE_SAMPLE, IDC_SET_LINE_CHANGE, IDC_SET_LINE_DEFAULT, IDC_SET_LINE_NOTE, &le::Settings::tabLineColor,
     COLOR_HIGHLIGHT, L"既定（Windows の強調色）"},  // VIEW-06
    {IDC_SET_LOCK_SAMPLE, IDC_SET_LOCK_CHANGE, IDC_SET_LOCK_DEFAULT, IDC_SET_LOCK_NOTE, &le::Settings::lockIconColor,
     COLOR_GRAYTEXT, L"既定（灰色）"},  // VIEW-07
};

COLORREF ColorOf(const le::Settings& s, const ColorItem& item) {
    COLORREF c = ToColorRef(s.*item.field);
    return c == CLR_INVALID ? GetSysColor(item.defaultSysColor) : c;
}

void ShowColor(HWND page, const le::Settings& s, const ColorItem& item) {
    int value = s.*item.field;
    std::wstring note = value < 0 ? std::wstring(item.defaultText) : L"指定した色（#" + le::FormatColorText(value) + L"）";
    SetDlgItemTextW(page, item.noteId, note.c_str());
    EnableWindow(GetDlgItem(page, item.defaultId), value >= 0);
    InvalidateRect(GetDlgItem(page, item.sampleId), nullptr, FALSE);
}

// ページの中の色のボタンなら処理して true
bool ColorCommand(HWND page, Context* ctx, int id) {
    for (const ColorItem& item : kColorItems) {
        if (id == item.changeId) {
            CHOOSECOLORW cc{};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = ctx->dlg;
            cc.rgbResult = ColorOf(*ctx->settings, item);
            cc.lpCustColors = g_customColors;
            cc.Flags = CC_RGBINIT | CC_FULLOPEN;
            if (ChooseColorW(&cc)) {
                ctx->settings->*item.field =
                    (GetRValue(cc.rgbResult) << 16) | (GetGValue(cc.rgbResult) << 8) | GetBValue(cc.rgbResult);
                ShowColor(page, *ctx->settings, item);
            }
            return true;
        }
        if (id == item.defaultId) {
            ctx->settings->*item.field = -1;
            ShowColor(page, *ctx->settings, item);
            // 押したボタンが淡色になるため、フォーカスを［変更...］へ移す
            SendMessageW(ctx->dlg, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(GetDlgItem(page, item.changeId)), TRUE);
            return true;
        }
    }
    return false;
}

// ---- ページ「タブ」----

void EnableCustom(HWND page) {
    bool custom = IsChecked(page, IDC_SET_NT_CUSTOM);
    EnableWindow(GetDlgItem(page, IDC_SET_NT_PATH), custom);
    EnableWindow(GetDlgItem(page, IDC_SET_NT_BROWSE), custom);
}

void BrowseFolder(HWND page, HWND owner) {
    ComPtr<IFileOpenDialog> fd;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog),
                                fd.put_void()))) {
        return;
    }
    FILEOPENDIALOGOPTIONS opts = 0;
    fd->GetOptions(&opts);
    fd->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    if (FAILED(fd->Show(owner))) return;
    ComPtr<IShellItem> item;
    if (FAILED(fd->GetResult(item.put()))) return;
    PWSTR path = nullptr;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_DESKTOPABSOLUTEPARSING, &path)) && path) {
        SetDlgItemTextW(page, IDC_SET_NT_PATH, path);
        CoTaskMemFree(path);
    }
}

le::NewTabFolder NewTabFolderOf(HWND page) {
    if (IsChecked(page, IDC_SET_NT_PC)) return le::NewTabFolder::PC;
    if (IsChecked(page, IDC_SET_NT_CUSTOM)) return le::NewTabFolder::Custom;
    return le::NewTabFolder::Current;
}

void LoadTabPage(HWND page, const le::Settings& s) {
    int radio = s.newTabFolder == le::NewTabFolder::PC       ? IDC_SET_NT_PC
                : s.newTabFolder == le::NewTabFolder::Custom ? IDC_SET_NT_CUSTOM
                                                             : IDC_SET_NT_CURRENT;
    CheckRadioButton(page, IDC_SET_NT_CURRENT, IDC_SET_NT_CUSTOM, radio);
    SetDlgItemTextW(page, IDC_SET_NT_PATH, s.newTabCustomPath.c_str());
    SendDlgItemMessageW(page, IDC_SET_CACHE_SPIN, UDM_SETRANGE32, le::Settings::kMinCache, le::Settings::kMaxCache);
    SendDlgItemMessageW(page, IDC_SET_CACHE_SPIN, UDM_SETPOS32, 0, s.viewCacheCount);
    SetDlgItemInt(page, IDC_SET_CACHE, static_cast<UINT>(s.viewCacheCount), FALSE);
    SetDlgItemTextW(page, IDC_SET_CACHE_RANGE,
                    le::Fmt(L"（%d〜%d）", le::Settings::kMinCache, le::Settings::kMaxCache).c_str());
    EnableCustom(page);
}

bool ValidateTabPage(HWND page, int* badControl, std::wstring* message) {
    BOOL ok = FALSE;
    UINT cache = GetDlgItemInt(page, IDC_SET_CACHE, &ok, FALSE);
    if (!ok || cache < static_cast<UINT>(le::Settings::kMinCache) || cache > static_cast<UINT>(le::Settings::kMaxCache)) {
        *badControl = IDC_SET_CACHE;
        *message = le::Fmt(L"「すぐ切り替えられるタブの数」は %d〜%d の数字で入力してください。", le::Settings::kMinCache,
                           le::Settings::kMaxCache);
        return false;
    }
    if (NewTabFolderOf(page) == le::NewTabFolder::Custom &&
        le::NormalizeAddressInput(WindowText(GetDlgItem(page, IDC_SET_NT_PATH))).empty()) {
        *badControl = IDC_SET_NT_PATH;
        *message = L"「指定したフォルダ」を選んだ場合は、フォルダを入力してください。";
        return false;
    }
    return true;
}

void SaveTabPage(HWND page, le::Settings* s) {
    s->newTabFolder = NewTabFolderOf(page);
    s->newTabCustomPath = le::NormalizeAddressInput(WindowText(GetDlgItem(page, IDC_SET_NT_PATH)));
    s->viewCacheCount = static_cast<int>(GetDlgItemInt(page, IDC_SET_CACHE, nullptr, FALSE));
}

bool TabPageCommand(HWND page, Context* ctx, int id, int code) {
    if (code != BN_CLICKED) return false;
    switch (id) {
    case IDC_SET_NT_CURRENT:
    case IDC_SET_NT_PC:
    case IDC_SET_NT_CUSTOM:
        EnableCustom(page);
        return true;
    case IDC_SET_NT_BROWSE:
        BrowseFolder(page, ctx->dlg);
        return true;
    default:
        return false;
    }
}

// ---- ページ「タブの見た目」----

void LoadTabLookPage(HWND page, const le::Settings& s) {
    CheckRadioButton(page, IDC_SET_LAYOUT_MULTI, IDC_SET_LAYOUT_SINGLE,
                     s.tabLayout == le::TabLayout::SingleRow ? IDC_SET_LAYOUT_SINGLE : IDC_SET_LAYOUT_MULTI);
    SetChecked(page, IDC_SET_CLOSE_ALWAYS, s.tabCloseAlways);
    for (const ColorItem& item : kColorItems) ShowColor(page, s, item);
}

void SaveTabLookPage(HWND page, le::Settings* s) {
    s->tabLayout = IsChecked(page, IDC_SET_LAYOUT_SINGLE) ? le::TabLayout::SingleRow : le::TabLayout::MultiRow;
    s->tabCloseAlways = IsChecked(page, IDC_SET_CLOSE_ALWAYS);
    // 色（tabLineColor・lockIconColor）は、［変更...］［既定に戻す］の時点で編集中の設定に入れている
}

bool TabLookPageCommand(HWND page, Context* ctx, int id, int code) {
    if (code != BN_CLICKED) return false;
    return ColorCommand(page, ctx, id);
}

// ---- ページ「表示」----

void LoadViewPage(HWND page, const le::Settings& s) {
    SetChecked(page, IDC_SET_SHOWUP, s.showUpButton);
    SetChecked(page, IDC_SET_SIDEPANEL, s.sidePanelVisible);
}

void SaveViewPage(HWND page, le::Settings* s) {
    s->showUpButton = IsChecked(page, IDC_SET_SHOWUP);
    s->sidePanelVisible = IsChecked(page, IDC_SET_SIDEPANEL);
}

bool ViewPageCommand(HWND, Context* ctx, int id, int code) {
    if (code != BN_CLICKED || id != IDC_SET_EXPLORER_OPTIONS) return false;
    // Windows の設定のため、変更はその画面の［適用］［OK］で保存される（この設定画面の［OK］［キャンセル］とは関係しない。ETC-09）
    HRESULT hr = OpenExplorerOptions();
    if (FAILED(hr)) {
        LE_LOG_ERROR(L"Settings", L"エクスプローラーのオプションを開けません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        MessageBoxW(ctx->dlg,
                    le::Fmt(L"「エクスプローラーのオプション」を開けませんでした。（エラー：0x%08lX）\n"
                            L"Windows のエクスプローラーの「…」メニューの「オプション」から開いてください。",
                            static_cast<unsigned long>(hr)).c_str(),
                    kTitle, MB_ICONWARNING);  // M19
    }
    return true;
}

// ---- ページ「アドレスバー・検索」----

void LoadAddressPage(HWND page, const le::Settings& s) {
    SetChecked(page, IDC_SET_ADDR_HISTORY, s.addressHistoryDropdown);
}

void SaveAddressPage(HWND page, le::Settings* s) {
    s->addressHistoryDropdown = IsChecked(page, IDC_SET_ADDR_HISTORY);  // NAV-09
}

// ---- ページ「設定の移行」（ETC-08。設計書 3.8・3.11）----

// 表示していないページも含めて確かめ、設定画面の内容を out に集める（誤りがあれば、そのページに切り替えて知らせ、false）
bool CollectSettings(Context* ctx, le::Settings* out);

void LoadTransferPage(HWND, const le::Settings&) {}
void SaveTransferPage(HWND, le::Settings*) {}

bool TransferPageCommand(HWND, Context* ctx, int id, int code) {
    if (code != BN_CLICKED) return false;
    if (id == IDC_SET_EXPORT) {
        // 設定は、この画面に表示している内容（［OK］を押す前の変更を含む）を書き出す
        le::Settings s = *ctx->settings;
        if (!CollectSettings(ctx, &s)) return true;
        le::TransferData state = (ctx->currentState && *ctx->currentState) ? (*ctx->currentState)() : le::TransferData();
        state.settings = s;
        RunExport(ctx->dlg, state);
        return true;
    }
    if (id == IDC_SET_IMPORT) {
        // インポートを選んだら、設定画面も閉じる（変更中の内容は保存しない）。読み込みと起動し直しは呼び出し元が行う
        if (ctx->import && RunImport(ctx->dlg, ctx->import)) EndDialog(ctx->dlg, kResultImport);
        return true;
    }
    return false;
}

// ---- ページの一覧（分類の一覧に、この順で並ぶ）----
const PageDef kPages[] = {
    {IDD_SETPAGE_TAB, L"タブ", LoadTabPage, ValidateTabPage, SaveTabPage, TabPageCommand},
    {IDD_SETPAGE_TABLOOK, L"タブの見た目", LoadTabLookPage, nullptr, SaveTabLookPage, TabLookPageCommand},
    {IDD_SETPAGE_VIEW, L"表示", LoadViewPage, nullptr, SaveViewPage, ViewPageCommand},
    {IDD_SETPAGE_ADDRESS, L"アドレスバー・検索", LoadAddressPage, nullptr, SaveAddressPage, nullptr},
    {IDD_SETPAGE_TRANSFER, L"設定の移行", LoadTransferPage, nullptr, SaveTransferPage, TransferPageCommand},
};
const int kPageCount = static_cast<int>(sizeof(kPages) / sizeof(kPages[0]));

// ---- 設定画面の本体 ----

Context* g_ctx = nullptr;  // 表示中の設定画面（キー操作の横取りで使う。設定画面は同時に 1 つだけ）
HHOOK g_hook = nullptr;

void ShowPage(Context* ctx, int index) {
    if (index < 0 || index >= static_cast<int>(ctx->pages.size()) || index == ctx->current || !ctx->pages[index]) return;
    int old = ctx->current;
    // 隠すページの項目にフォーカスがあれば、先に分類の一覧へ移す（隠れた部品にキー入力が行かないように）
    HWND focus = GetFocus();
    if (old >= 0 && ctx->pages[old] && focus && IsChild(ctx->pages[old], focus)) {
        SendMessageW(ctx->dlg, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(ctx->tree), TRUE);
    }
    ctx->current = index;
    g_lastPage = index;
    SetDlgItemTextW(ctx->dlg, IDC_SET_PAGE_TITLE, kPages[index].name);
    ShowWindow(ctx->pages[index], SW_SHOWNA);
    if (old >= 0 && ctx->pages[old]) ShowWindow(ctx->pages[old], SW_HIDE);
    // 分類の一覧の選択を合わせる（選択の変更の通知で、もう一度ここに来ても current が同じなので何もしない）
    if (TreeView_GetSelection(ctx->tree) != ctx->items[static_cast<size_t>(index)]) {
        TreeView_SelectItem(ctx->tree, ctx->items[static_cast<size_t>(index)]);
    }
}

// Ctrl+Tab／Ctrl+PageDown（次）、Ctrl+Shift+Tab／Ctrl+PageUp（前）。設定画面のどこにフォーカスがあっても効くよう、
// ダイアログのメッセージ処理の前に横取りする
LRESULT CALLBACK MsgFilterProc(int code, WPARAM wp, LPARAM lp) {
    if (code == MSGF_DIALOGBOX && g_ctx && lp) {
        const MSG* msg = reinterpret_cast<const MSG*>(lp);
        if (msg->message == WM_KEYDOWN && (msg->hwnd == g_ctx->dlg || IsChild(g_ctx->dlg, msg->hwnd)) &&
            IsKeyDown(VK_CONTROL) && !IsKeyDown(VK_MENU)) {
            bool shift = IsKeyDown(VK_SHIFT);
            int step = 0;
            if (msg->wParam == VK_TAB) step = shift ? -1 : 1;
            else if (msg->wParam == VK_NEXT && !shift) step = 1;
            else if (msg->wParam == VK_PRIOR && !shift) step = -1;
            if (step != 0 && kPageCount > 1) {
                ShowPage(g_ctx, (g_ctx->current + step + kPageCount) % kPageCount);
                return 1;  // 処理した（ダイアログには渡さない）
            }
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

// 項目の説明（灰色の文字で表示する）か
bool IsNote(int id) {
    return id == IDC_SET_CACHE_NOTE || id == IDC_SET_CLOSE_NOTE || id == IDC_SET_ADDR_HISTORY_NOTE ||
           id == IDC_SET_EXPORT_NOTE || id == IDC_SET_IMPORT_NOTE || id == IDC_SET_EXPLORER_NOTE;
}

INT_PTR CALLBACK PageProc(HWND page, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<Context*>(GetWindowLongPtrW(page, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG:
        SetWindowLongPtrW(page, DWLP_USER, lp);
        return FALSE;  // フォーカスは設定画面の本体が決める
    case WM_CTLCOLORSTATIC:
        // 項目の説明は灰色の文字にする
        if (IsNote(GetDlgCtrlID(reinterpret_cast<HWND>(lp)))) {
            HDC dc = reinterpret_cast<HDC>(wp);
            SetTextColor(dc, GetSysColor(COLOR_GRAYTEXT));
            SetBkColor(dc, GetSysColor(COLOR_3DFACE));
            return reinterpret_cast<INT_PTR>(GetSysColorBrush(COLOR_3DFACE));
        }
        break;
    case WM_DRAWITEM: {
        // 色の見本（枠付きの四角）
        auto* di = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if (!di || !ctx) break;
        for (const ColorItem& item : kColorItems) {
            if (di->CtlID != static_cast<UINT>(item.sampleId)) continue;
            FillSolid(di->hDC, di->rcItem, GetSysColor(COLOR_3DSHADOW));
            RECT inner{di->rcItem.left + 1, di->rcItem.top + 1, di->rcItem.right - 1, di->rcItem.bottom - 1};
            FillSolid(di->hDC, inner, ColorOf(*ctx->settings, item));
            SetWindowLongPtrW(page, DWLP_MSGRESULT, TRUE);
            return TRUE;
        }
        break;
    }
    case WM_COMMAND: {
        if (!ctx) break;
        for (size_t i = 0; i < ctx->pages.size(); ++i) {
            if (ctx->pages[i] == page && kPages[i].command) {
                if (kPages[i].command(page, ctx, LOWORD(wp), HIWORD(wp))) return TRUE;
                break;
            }
        }
        break;
    }
    default:
        break;
    }
    return FALSE;
}

void SetupCategoryList(Context* ctx) {
    // エクスプローラーのナビゲーション ウィンドウと同じ見た目にし、項目の高さを文字の約 1.8 倍にする（クリックしやすく）
    SetWindowTheme(ctx->tree, L"Explorer", nullptr);
    TreeView_SetExtendedStyle(ctx->tree, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);
    int height = FontHeightOf(ctx->tree);
    if (height > 0) TreeView_SetItemHeight(ctx->tree, height * 9 / 5);
}

void SetupTitleFont(Context* ctx) {
    // ページ名は、ダイアログの文字を太字にして 1.25 倍にする
    HFONT base = reinterpret_cast<HFONT>(SendMessageW(ctx->dlg, WM_GETFONT, 0, 0));
    LOGFONTW lf{};
    if (!base || !GetObjectW(base, sizeof(lf), &lf)) return;
    lf.lfWeight = FW_BOLD;
    lf.lfHeight = MulDiv(lf.lfHeight, 5, 4);
    ctx->titleFont = CreateFontIndirectW(&lf);
    if (ctx->titleFont) SendDlgItemMessageW(ctx->dlg, IDC_SET_PAGE_TITLE, WM_SETFONT, reinterpret_cast<WPARAM>(ctx->titleFont), FALSE);
}

bool CreatePages(Context* ctx, LPARAM param) {
    RECT area = kPageArea;
    MapDialogRect(ctx->dlg, &area);
    for (int i = 0; i < kPageCount; ++i) {
        HWND page = CreateDialogParamW(g_hInst, MAKEINTRESOURCEW(kPages[i].templateId), ctx->dlg, PageProc, param);
        if (!page) {
            LE_LOG_ERROR(L"Settings", L"設定画面のページ「%ls」を作れません (エラー %lu)", kPages[i].name, GetLastError());
            return false;
        }
        // Tab キーの順：分類の一覧の次にページの項目、その後に［OK］［キャンセル］
        SetWindowPos(page, ctx->tree, area.left, area.top, area.right - area.left, area.bottom - area.top,
                     SWP_NOACTIVATE);
        kPages[i].load(page, *ctx->settings);
        ctx->pages.push_back(page);

        TVINSERTSTRUCTW ins{};
        ins.hParent = TVI_ROOT;
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_PARAM;
        ins.item.pszText = const_cast<LPWSTR>(kPages[i].name);
        ins.item.lParam = i;
        ctx->items.push_back(TreeView_InsertItem(ctx->tree, &ins));
    }
    return true;
}

bool CollectSettings(Context* ctx, le::Settings* out) {
    // 表示していないページも含めて確かめる。誤りがあれば、そのページに切り替えて知らせる
    for (int i = 0; i < kPageCount; ++i) {
        if (!kPages[i].validate) continue;
        int bad = 0;
        std::wstring message;
        if (!kPages[i].validate(ctx->pages[static_cast<size_t>(i)], &bad, &message)) {
            ShowPage(ctx, i);
            MessageBoxW(ctx->dlg, message.c_str(), kTitle, MB_ICONWARNING);
            HWND control = GetDlgItem(ctx->pages[static_cast<size_t>(i)], bad);
            if (control) SendMessageW(ctx->dlg, WM_NEXTDLGCTL, reinterpret_cast<WPARAM>(control), TRUE);
            return false;
        }
    }
    for (int i = 0; i < kPageCount; ++i) kPages[i].save(ctx->pages[static_cast<size_t>(i)], out);
    return true;
}

void OnOk(Context* ctx) {
    if (!CollectSettings(ctx, ctx->settings)) return;
    EndDialog(ctx->dlg, IDOK);
}

INT_PTR CALLBACK DialogProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* ctx = reinterpret_cast<Context*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        ctx = reinterpret_cast<Context*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        ctx->dlg = dlg;
        ctx->tree = GetDlgItem(dlg, IDC_SET_CATEGORY);
        SetupTitleFont(ctx);
        SetupCategoryList(ctx);
        if (!CreatePages(ctx, lp)) {
            MessageBoxW(dlg, L"設定画面を表示できませんでした。", kTitle, MB_ICONERROR);
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        }
        g_ctx = ctx;
        g_hook = SetWindowsHookExW(WH_MSGFILTER, MsgFilterProc, nullptr, GetCurrentThreadId());
        ShowPage(ctx, std::min(std::max(g_lastPage, 0), kPageCount - 1));
        SetFocus(ctx->tree);
        return FALSE;  // フォーカスは設定済み
    }
    case WM_NOTIFY: {
        const auto* nm = reinterpret_cast<const NMHDR*>(lp);
        if (ctx && nm && nm->idFrom == IDC_SET_CATEGORY && (nm->code == TVN_SELCHANGEDW || nm->code == TVN_SELCHANGEDA)) {
            const auto* tv = reinterpret_cast<const NMTREEVIEWW*>(lp);
            ShowPage(ctx, static_cast<int>(tv->itemNew.lParam));
            return TRUE;
        }
        break;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDOK:
            if (ctx) OnOk(ctx);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        default:
            break;
        }
        break;
    case WM_DESTROY:
        if (g_hook) {
            UnhookWindowsHookEx(g_hook);
            g_hook = nullptr;
        }
        g_ctx = nullptr;
        break;
    default:
        break;
    }
    return FALSE;
}
}  // namespace

SettingsResult ShowSettingsDialog(HWND owner, le::Settings* settings, const std::function<le::TransferData()>& currentState,
                                  ImportRequest* import) {
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_TREEVIEW_CLASSES | ICC_UPDOWN_CLASS};
    InitCommonControlsEx(&icc);
    le::Settings work = *settings;
    Context ctx;
    ctx.settings = &work;
    ctx.currentState = &currentState;
    ctx.import = import;
    INT_PTR r = DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_SETTINGS), owner, DialogProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.titleFont) DeleteObject(ctx.titleFont);
    if (r == -1) LE_LOG_ERROR(L"Settings", L"設定画面を開けません (エラー %lu)", GetLastError());
    if (r == kResultImport) return SettingsResult::Import;
    if (r != IDOK) return SettingsResult::Cancel;
    *settings = work;
    return SettingsResult::Ok;
}
