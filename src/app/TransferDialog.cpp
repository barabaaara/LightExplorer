// LightExplorer: 設定の移行の画面（エクスポート画面・インポート画面。ETC-08。設計書 3.11・4.19）
#include "TransferDialog.h"
#include "resource.h"

namespace {
const wchar_t kAppTitle[] = L"LightExplorer";

struct ItemControl {
    unsigned item;
    int id;
};
const ItemControl kItemControls[] = {
    {le::kTransferSettings, IDC_TR_SETTINGS},
    {le::kTransferTabs, IDC_TR_TABS},
    {le::kTransferTabHistory, IDC_TR_TABHISTORY},
    {le::kTransferAddressHistory, IDC_TR_ADDRHISTORY},
    {le::kTransferWindow, IDC_TR_WINDOW},
};

// エクスポート画面・インポート画面の状態
struct DialogState {
    bool import = false;
    const le::TransferData* data = nullptr;  // 表示する内容（エクスポート：今の状態、インポート：ファイルの内容）
    unsigned available = 0;                  // 選べる内容
    unsigned selected = 0;                   // 選んでいる内容（開くときの初期値。閉じたときに選んだ内容が入る）
    bool append = false;                     // インポート：今の後ろに追加する
    std::wstring source;                     // インポート：読み込んだファイル
    size_t warnings = 0;                     // インポート：正しくない値の数
};

size_t HistoryCount(const le::SessionData& s) {
    size_t n = 0;
    for (const auto& t : s.tabs) n += t.back.size() + t.forward.size();
    return n;
}

// ログ用の内容の名前（「設定、タブ、…」）
std::wstring ItemsText(unsigned items) {
    static const std::pair<unsigned, const wchar_t*> kNames[] = {
        {le::kTransferSettings, L"設定"},
        {le::kTransferTabs, L"タブ"},
        {le::kTransferTabHistory, L"戻る/進む履歴"},
        {le::kTransferAddressHistory, L"アドレスバーの履歴"},
        {le::kTransferWindow, L"ウィンドウの位置・大きさ"},
    };
    std::wstring r;
    for (const auto& n : kNames) {
        if (items & n.first) r += (r.empty() ? L"" : L"、") + std::wstring(n.second);
    }
    return r.empty() ? L"なし" : r;
}

// 選んでいる内容（淡色の項目は除く。戻る/進む履歴はタブと一緒のときだけ）
unsigned CheckedItems(HWND dlg) {
    unsigned items = 0;
    for (const ItemControl& c : kItemControls) {
        if (IsWindowEnabled(GetDlgItem(dlg, c.id)) && IsChecked(dlg, c.id)) items |= c.item;
    }
    return le::NormalizeTransferItems(items);
}

void UpdateControls(HWND dlg, const DialogState* st) {
    bool tabs = (st->available & le::kTransferTabs) && IsChecked(dlg, IDC_TR_TABS);
    EnableWindow(GetDlgItem(dlg, IDC_TR_TABHISTORY), tabs && (st->available & le::kTransferTabHistory));
    unsigned items = CheckedItems(dlg);
    if (st->import) {
        // 読み込み方は、タブかアドレスバーの履歴を選んでいるときだけ選べる
        bool mode = (items & (le::kTransferTabs | le::kTransferAddressHistory)) != 0;
        EnableWindow(GetDlgItem(dlg, IDC_TR_REPLACE), mode);
        EnableWindow(GetDlgItem(dlg, IDC_TR_APPEND), mode);
    }
    EnableWindow(GetDlgItem(dlg, IDOK), items != 0);  // 1 つも選んでいないときは押せない
}

void SetLabels(HWND dlg, const DialogState* st) {
    const le::TransferData& d = *st->data;
    auto label = [&](int id, unsigned item, const std::wstring& name, const std::wstring& detail) {
        std::wstring text = name;
        if (st->import && !(st->available & item)) {
            text += L"（ファイルにありません）";
        } else if (!detail.empty()) {
            text += L"（" + detail + L"）";
        }
        SetDlgItemTextW(dlg, id, text.c_str());
    };
    unsigned tabs = static_cast<unsigned>(d.session.tabs.size());
    label(IDC_TR_SETTINGS, le::kTransferSettings, L"設定", L"");
    label(IDC_TR_TABS, le::kTransferTabs, L"タブ",
          st->import ? le::Fmt(L"%u 個", tabs) : le::Fmt(L"%u 個。並び・ロック・選択中のタブ", tabs));
    label(IDC_TR_TABHISTORY, le::kTransferTabHistory, L"戻る/進む履歴",
          le::Fmt(L"計 %u 件", static_cast<unsigned>(HistoryCount(d.session))));
    label(IDC_TR_ADDRHISTORY, le::kTransferAddressHistory, L"アドレスバーの履歴",
          le::Fmt(L"%u 件", static_cast<unsigned>(d.addressHistory.Count())));
    label(IDC_TR_WINDOW, le::kTransferWindow, L"ウィンドウの位置・大きさ", L"");
}

INT_PTR CALLBACK TransferProc(HWND dlg, UINT msg, WPARAM wp, LPARAM lp) {
    auto* st = reinterpret_cast<DialogState*>(GetWindowLongPtrW(dlg, DWLP_USER));
    switch (msg) {
    case WM_INITDIALOG: {
        st = reinterpret_cast<DialogState*>(lp);
        SetWindowLongPtrW(dlg, DWLP_USER, lp);
        SetLabels(dlg, st);
        for (const ItemControl& c : kItemControls) {
            bool available = (st->available & c.item) != 0;
            EnableWindow(GetDlgItem(dlg, c.id), available);
            SetChecked(dlg, c.id, available && (st->selected & c.item));
        }
        if (st->import) {
            SetDlgItemTextW(dlg, IDC_TR_SOURCE, st->source.c_str());
            std::wstring date = st->data->exportedAt.empty() ? std::wstring() : L"（" + st->data->exportedAt + L" にエクスポート）";
            SetDlgItemTextW(dlg, IDC_TR_DATE, date.c_str());
            CheckRadioButton(dlg, IDC_TR_REPLACE, IDC_TR_APPEND, IDC_TR_REPLACE);  // 既定は置き換える
            if (st->warnings > 0) {
                std::wstring w = le::Fmt(L"正しくない値が %u 個あるため、その項目は既定値にします（詳しくはログ）。",
                                         static_cast<unsigned>(st->warnings));
                SetDlgItemTextW(dlg, IDC_TR_WARNING, w.c_str());
            }
        }
        UpdateControls(dlg, st);
        return TRUE;  // 最初の項目にフォーカス
    }
    case WM_COMMAND:
        if (!st) break;
        switch (LOWORD(wp)) {
        case IDOK:
            st->selected = CheckedItems(dlg);
            if (st->selected == 0) return TRUE;
            st->append = st->import && IsChecked(dlg, IDC_TR_APPEND);
            EndDialog(dlg, IDOK);
            return TRUE;
        case IDCANCEL:
            EndDialog(dlg, IDCANCEL);
            return TRUE;
        default:
            if (HIWORD(wp) == BN_CLICKED) UpdateControls(dlg, st);
            break;
        }
        break;
    default:
        break;
    }
    return FALSE;
}

// 保存先・読み込むファイルを選ぶ（Windows のファイルの画面）。選ばなかったら空
std::wstring PickFile(HWND owner, bool save, const std::wstring& defaultName) {
    ComPtr<IFileDialog> fd;
    HRESULT hr = CoCreateInstance(save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                  __uuidof(IFileDialog), fd.put_void());
    if (FAILED(hr)) {
        LE_LOG_ERROR(L"Transfer", L"ファイルの画面を開けません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        return std::wstring();
    }
    COMDLG_FILTERSPEC types[] = {{L"設定のファイル (*.ini)", L"*.ini"}, {L"すべてのファイル (*.*)", L"*.*"}};
    fd->SetFileTypes(2, types);
    fd->SetFileTypeIndex(1);
    fd->SetDefaultExtension(L"ini");
    fd->SetTitle(save ? L"エクスポート先のファイル" : L"インポートするファイル");
    FILEOPENDIALOGOPTIONS opts = 0;
    fd->GetOptions(&opts);
    opts |= FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | FOS_PATHMUSTEXIST;
    opts |= save ? FOS_OVERWRITEPROMPT : FOS_FILEMUSTEXIST;
    fd->SetOptions(opts);
    if (save && !defaultName.empty()) fd->SetFileName(defaultName.c_str());
    if (FAILED(fd->Show(owner))) return std::wstring();  // 取り消し
    ComPtr<IShellItem> item;
    if (FAILED(fd->GetResult(item.put()))) return std::wstring();
    PWSTR path = nullptr;
    std::wstring result;
    if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
        result = path;
        CoTaskMemFree(path);
    }
    return result;
}
}  // namespace

void RunExport(HWND owner, const le::TransferData& state) {
    DialogState st;
    st.data = &state;
    st.available = le::kTransferAll;
    if (!state.session.window.valid) st.available &= ~static_cast<unsigned>(le::kTransferWindow);
    st.selected = le::kTransferDefaultExport & st.available;  // ウィンドウの位置・大きさ以外（前回の選択は覚えない）
    if (DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_EXPORT), owner, TransferProc, reinterpret_cast<LPARAM>(&st)) != IDOK) return;
    SYSTEMTIME now;
    GetLocalTime(&now);
    std::wstring name = le::Fmt(L"LightExplorer_%04u%02u%02u.ini", now.wYear, now.wMonth, now.wDay);
    std::wstring path = PickFile(owner, true, name);
    if (path.empty()) return;
    le::TransferData data = state;
    data.exportedAt = le::NowText();
    data.appVersion = LE_VERSION_TEXT;
    DWORD err = 0;
    if (!le::SaveTransfer(path, data, st.selected, &err)) {
        LE_LOG_ERROR(L"Transfer", L"エクスポートのファイルに書き込めません: %ls (エラー %lu)", path.c_str(), err);
        MessageBoxW(owner, le::Fmt(L"ファイルに書き込めませんでした。（エラー：%lu）\n%ls", err, path.c_str()).c_str(), kAppTitle,
                    MB_ICONWARNING);  // M18
        return;
    }
    LE_LOG_INFO(L"Transfer", L"エクスポートしました: %ls（内容：%ls）", path.c_str(), ItemsText(st.selected).c_str());
    MessageBoxW(owner, (L"エクスポートしました。\n" + path).c_str(), kAppTitle, MB_ICONINFORMATION);  // M16
}

bool RunImport(HWND owner, ImportRequest* request) {
    std::wstring path = PickFile(owner, false, std::wstring());
    if (path.empty()) return false;
    le::TransferData data;
    le::LoadInfo info = le::LoadTransfer(path, &data);
    for (const auto& w : info.warnings) LE_LOG_WARN(L"Transfer", L"インポート: %ls", w.c_str());
    if (info.result != le::LoadResult::Ok) {
        MessageBoxW(owner,
                    (L"「" + path + L"」を読み込めません。LightExplorer でエクスポートしたファイルではないか、ファイルが壊れています。").c_str(),
                    kAppTitle, MB_ICONWARNING);  // M17
        return false;
    }
    DialogState st;
    st.import = true;
    st.data = &data;
    st.available = data.contents;
    st.selected = data.contents;  // ファイルに入っている内容はすべてオン
    st.source = path;
    st.warnings = info.warnings.size();
    if (DialogBoxParamW(g_hInst, MAKEINTRESOURCEW(IDD_IMPORT), owner, TransferProc, reinterpret_cast<LPARAM>(&st)) != IDOK) return false;
    LE_LOG_INFO(L"Transfer", L"インポートを選びました: %ls（内容：%ls、%ls）", path.c_str(), ItemsText(st.selected).c_str(),
                st.append ? L"今の後ろに追加" : L"置き換え");
    request->path = path;
    request->data = std::move(data);
    request->items = st.selected;
    request->append = st.append;
    return true;
}
