// LightExplorer: アドレスバー（パンくず表示と編集モード）
#include "AddressBar.h"

namespace {
const wchar_t kAddressClass[] = L"LightExplorer.AddressBar";
const wchar_t kHistoryClass[] = L"LightExplorer.AddressHistory";  // 履歴の一覧（UI Automation でもこの名前で探す）
const UINT_PTR kHistoryListSubclass = 1;
const int kHistoryMaxRows = 12;  // 一覧に一度に表示する最大の行数（それより多いときはスクロール）

// 一覧に表示する文字：通常のフォルダはフルパス、仮想フォルダは表示名
std::wstring HistoryText(const le::Location& loc) {
    return IsFileSystemPath(loc.parsingName) || loc.title.empty() ? loc.parsingName : loc.title;
}
const int kCrumbPad = 6;
const int kSepWidth = 16;
const int kOverflowWidth = 22;
}  // namespace

void AddressBar::RegisterWindowClass() {
    RegisterSimpleClass(kAddressClass, Proc);
    RegisterSimpleClass(kHistoryClass, PopupProc, nullptr, CS_DROPSHADOW);  // 履歴の一覧：影を付けたポップアップ
}

bool AddressBar::Create(HWND parent, int controlId, int editId, int historyListId, IAddressBarEvents* events) {
    events_ = events;
    listId_ = historyListId;
    uia_.Attach(this);
    hwnd_ = CreateWindowExW(0, kAddressClass, L"アドレス", WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0,
                            0, 0, 0, parent, ControlId(controlId), g_hInst, this);
    if (!hwnd_) return false;
    edit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, hwnd_,
                            ControlId(editId), g_hInst, nullptr);
    return edit_ != nullptr;
}

LRESULT CALLBACK AddressBar::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<AddressBar>(hwnd, msg, lp);
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->Handle(msg, wp, lp);
}

void AddressBar::SetFonts(HFONT text, HFONT smallGlyph, UINT dpi) {
    font_ = text;
    smallGlyphFont_ = smallGlyph;
    dpi_ = dpi;
    if (edit_) SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    if (list_) {
        SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, RowHeight());
        if (HistoryVisible()) PlaceHistory();
    }
    Layout();
}

void AddressBar::SetContent(std::vector<CrumbInfo> crumbs, const std::wstring& editText, const std::wstring& suffix) {
    crumbs_ = std::move(crumbs);
    editText_ = editText;
    suffix_ = suffix;
    hover_ = -1;
    Layout();  // 編集中の場合は、入力中の文字列はそのままにする
}

void AddressBar::Layout() {
    crumbRects_.assign(crumbs_.size(), RECT{});
    crumbWidths_.assign(crumbs_.size(), 0);
    overflowRect_ = RECT{};
    suffixRect_ = RECT{};
    firstVisible_ = 0;
    if (!hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    if (edit_) {
        int eh = S(20);
        SetWindowPos(edit_, nullptr, S(6), (rc.bottom - eh) / 2, std::max(0, static_cast<int>(rc.right) - S(12)), eh,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    if (!font_) return;
    HDC dc = GetDC(hwnd_);
    int suffixWidth = 0;
    {
        SelectGuard g(dc, font_);
        for (size_t i = 0; i < crumbs_.size(); ++i) {
            SIZE sz{};
            GetTextExtentPoint32W(dc, crumbs_[i].name.c_str(), static_cast<int>(crumbs_[i].name.size()), &sz);
            crumbWidths_[i] = sz.cx + S(kCrumbPad) * 2;
        }
        if (!suffix_.empty()) {
            SIZE sz{};
            GetTextExtentPoint32W(dc, suffix_.c_str(), static_cast<int>(suffix_.size()), &sz);
            suffixWidth = sz.cx + S(kCrumbPad) * 2;
        }
    }
    ReleaseDC(hwnd_, dc);
    // 右端から入るだけ入れ、入らない分は左側を「«」にまとめる
    int avail = rc.right - S(4) - S(4) - suffixWidth - (suffix_.empty() ? 0 : S(kSepWidth)) - S(24);
    int total = 0;
    size_t first = crumbs_.size();
    for (size_t k = crumbs_.size(); k > 0; --k) {
        size_t i = k - 1;
        int need = crumbWidths_[i] + (i + 1 < crumbs_.size() ? S(kSepWidth) : 0);
        int overflow = (i > 0) ? S(kOverflowWidth) : 0;
        if (total + need + overflow > avail && first < crumbs_.size()) break;
        total += need;
        first = i;
    }
    firstVisible_ = first;
    int x = S(4);
    if (firstVisible_ > 0) {
        overflowRect_ = RECT{x, 0, x + S(kOverflowWidth), rc.bottom};
        x += S(kOverflowWidth);
    }
    for (size_t i = firstVisible_; i < crumbs_.size(); ++i) {
        crumbRects_[i] = RECT{x, S(3), x + crumbWidths_[i], rc.bottom - S(3)};
        x += crumbWidths_[i];
        if (i + 1 < crumbs_.size() || !suffix_.empty()) x += S(kSepWidth);
    }
    if (!suffix_.empty()) suffixRect_ = RECT{x, S(3), x + suffixWidth, rc.bottom - S(3)};
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int AddressBar::HitCrumb(POINT pt) const {
    if (firstVisible_ > 0 && PtInRect(&overflowRect_, pt)) return -2;
    for (size_t i = firstVisible_; i < crumbRects_.size(); ++i) {
        if (PtInRect(&crumbRects_[i], pt)) return static_cast<int>(i);
    }
    return -1;
}

void AddressBar::Paint(HDC dc, const RECT& rc) {
    COLORREF bg = GetSysColor(COLOR_WINDOW);
    COLORREF border = ShadeColor(bg, 70);
    COLORREF text = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF gray = GetSysColor(COLOR_GRAYTEXT);
    COLORREF hot = BlendColor(bg, GetSysColor(COLOR_HIGHLIGHT), 15);
    // 角を少し丸めた枠（角の外側は操作バーの背景と同じ色）
    FrameRoundRect(dc, rc, S(4), border, bg, bg);
    if (editing_) return;
    SetBkMode(dc, TRANSPARENT);
    SelectGuard g(dc, font_);
    if (firstVisible_ > 0) {
        if (hover_ == -2) {
            RECT o{overflowRect_.left + S(2), S(3), overflowRect_.right, overflowRect_.bottom - S(3)};
            FillRoundRect(dc, o, S(3), hot, bg);
        }
        SetTextColor(dc, text);
        RECT r = overflowRect_;
        DrawTextW(dc, L"«", 1, &r, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }
    for (size_t i = firstVisible_; i < crumbs_.size(); ++i) {
        RECT r = crumbRects_[i];
        if (hover_ == static_cast<int>(i)) FillRoundRect(dc, r, S(3), hot, bg);
        SetTextColor(dc, text);
        DrawTextW(dc, crumbs_[i].name.c_str(), static_cast<int>(crumbs_[i].name.size()), &r,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (i + 1 < crumbs_.size() || !suffix_.empty()) {
            DrawGlyph(dc, smallGlyphFont_, Glyph::ChevronRight, RECT{r.right, r.top, r.right + S(kSepWidth), r.bottom}, gray);
        }
    }
    if (!suffix_.empty()) {
        SetTextColor(dc, gray);
        RECT r = suffixRect_;
        DrawTextW(dc, suffix_.c_str(), static_cast<int>(suffix_.size()), &r,
                  DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
}

void AddressBar::ShowHiddenMenu() {
    if (firstVisible_ == 0) return;
    HMENU menu = CreatePopupMenu();
    for (size_t i = firstVisible_; i > 0; --i) {
        AppendMenuW(menu, MF_STRING, i, crumbs_[i - 1].name.c_str());
    }
    POINT pt{overflowRect_.left, overflowRect_.bottom};
    ClientToScreen(hwnd_, &pt);
    UINT cmd = static_cast<UINT>(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_, nullptr));
    DestroyMenu(menu);
    if (cmd >= 1 && cmd <= firstVisible_) {
        le::Location loc = crumbs_[cmd - 1].location;
        events_->OnAddressCrumb(loc);
    }
}

void AddressBar::SetEditText(const std::wstring& text) {
    settingText_ = true;  // 自分で設定した文字では、履歴を絞り込まない
    SetWindowTextW(edit_, text.c_str());
    settingText_ = false;
}

void AddressBar::OpenEditor(const std::wstring& text) {
    editing_ = true;
    hover_ = -1;
    SetEditText(text);
    ShowWindow(edit_, SW_SHOW);
    SetFocus(edit_);
    SendMessageW(edit_, EM_SETSEL, 0, -1);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void AddressBar::BeginEdit() {
    if (!edit_) return;
    OpenEditor(editText_);
    // 履歴の一覧（NAV-09）：編集を始めた直後は、今の場所の文字では絞り込まずにすべてを表示する
    userTyped_ = false;
    filter_.clear();
    if (historyEnabled_ && editing_) ShowHistory();
}

void AddressBar::ResumeEdit(const std::wstring& text) {
    if (!edit_) return;
    OpenEditor(text);
    // 入力し直す途中のため、一覧は自動では出さない（↓ や F4 で出したときは、入力した文字で絞り込む）
    userTyped_ = true;
    filter_ = text;
}

void AddressBar::EndEdit() {
    HideHistory();
    if (!editing_) return;
    editing_ = false;
    ShowWindow(edit_, SW_HIDE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

bool AddressBar::HandleEditKey(const MSG& msg) {
    if (msg.hwnd != edit_) return false;
    bool ctrl = IsKeyDown(VK_CONTROL);
    if (msg.message == WM_SYSKEYDOWN) {
        // Alt+↓：履歴の一覧の表示／非表示
        if (msg.wParam == VK_DOWN && !ctrl && historyEnabled_) {
            ToggleHistory();
            return true;
        }
        return false;
    }
    if (msg.message != WM_KEYDOWN) return false;
    switch (msg.wParam) {
    case VK_F4:
        if (ctrl || !historyEnabled_ || IsKeyDown(VK_MENU)) return false;  // Ctrl+F4 はタブを閉じる
        ToggleHistory();
        return true;
    case VK_DOWN:
    case VK_UP:
    case VK_NEXT:
    case VK_PRIOR:
        if (!historyEnabled_ || ctrl) return false;
        if (!HistoryVisible()) {
            if (msg.wParam != VK_DOWN && msg.wParam != VK_UP) return false;
            ShowHistory();
            return HistoryVisible();
        }
        MoveHistorySelection(msg.wParam);
        return true;
    default:
        break;
    }
    if (msg.wParam == VK_RETURN) {
        std::wstring text = WindowText(edit_);
        if (HistoryVisible()) {
            // ↑↓ で選んだ行、または一覧の行と同じ文字（仮想フォルダの表示名など）なら、その場所へ移動する
            int index = keySel_;
            if (index < 0) {
                std::wstring t = le::Trim(text);
                for (size_t i = 0; i < shown_.size(); ++i) {
                    if (le::IEquals(HistoryText(shown_[i]), t)) {
                        index = static_cast<int>(i);
                        break;
                    }
                }
            }
            if (index >= 0) {
                OpenHistory(index);
                return true;
            }
            HideHistory();
        }
        if (events_->OnAddressSubmit(text)) {
            EndEdit();
            events_->OnAddressEditEnd();
        } else {
            // 移動できなかった（M03）：入力した文字のまま編集モードを続ける（NAV-06）。
            // メッセージ ボックスにフォーカスが移ったときに編集モードが終わっているため、入力し直せるように戻す
            ResumeEdit(text);
        }
        return true;
    }
    if (msg.wParam == VK_ESCAPE) {
        // 一覧を開いているときは、一覧だけを閉じる（編集モードは続ける）
        if (HistoryVisible()) {
            HideHistory();
            return true;
        }
        EndEdit();
        events_->OnAddressEditEnd();
        return true;
    }
    return false;
}

LRESULT AddressBar::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        {
            BufferedPaint bp(dc, rc);
            Paint(bp.dc(), rc);
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SIZE:
        Layout();
        if (HistoryVisible()) PlaceHistory();
        return 0;
    case WM_MOVE:
        if (HistoryVisible()) PlaceHistory();  // タブバーの段数が変わったときなど
        return 0;
    case WM_MOUSEMOVE: {
        if (editing_) return 0;
        if (!tracking_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&tme) != FALSE;
        }
        int h = HitCrumb(PointFromLParam(lp));
        if (h != hover_) {
            hover_ = h;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        if (hover_ != -1) {
            hover_ = -1;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_LBUTTONUP: {
        if (editing_) return 0;
        int h = HitCrumb(PointFromLParam(lp));
        if (h == -2) {
            ShowHiddenMenu();
        } else if (h >= 0) {
            le::Location loc = crumbs_[static_cast<size_t>(h)].location;
            events_->OnAddressCrumb(loc);
        } else {
            BeginEdit();  // 空白部分のクリックで編集モード
        }
        return 0;
    }
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(lp) == edit_) {
            if (HIWORD(wp) == EN_KILLFOCUS) {
                EndEdit();
            } else if (HIWORD(wp) == EN_CHANGE && editing_ && !settingText_) {
                OnEditChanged();
            }
        }
        return 0;
    case WM_GETOBJECT: {
        LRESULT r = 0;
        if (uia_.HandleGetObject(wp, lp, &r)) return r;
        break;
    }
    case WM_APP_UIA_ACTION:
        OnUiaAction(LOWORD(wp), HIWORD(wp), static_cast<int>(lp));
        return 0;
    case WM_DESTROY:
        uia_.Disconnect();
        break;
    case WM_CTLCOLOREDIT:
        SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---- 履歴の一覧（NAV-09。設計書 3.5）----
void AddressBar::SetHistoryEnabled(bool enabled) {
    historyEnabled_ = enabled;
    if (!enabled) HideHistory();
}

bool AddressBar::HistoryVisible() const { return popup_ && IsWindowVisible(popup_); }

void AddressBar::HideHistory() {
    keySel_ = -1;
    pressed_ = -1;
    if (list_ && GetCapture() == list_) ReleaseCapture();
    if (HistoryVisible()) ShowWindow(popup_, SW_HIDE);
}

bool AddressBar::EnsurePopup() {
    if (popup_) return true;
    HWND owner = GetAncestor(hwnd_, GA_ROOT);
    // WS_EX_NOACTIVATE：クリックしても活性化せず、アドレスバーの入力を続けられるようにする
    popup_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kHistoryClass, L"アドレスの履歴", WS_POPUP | WS_CLIPCHILDREN,
                             0, 0, 0, 0, owner, nullptr, g_hInst, this);
    if (!popup_) {
        LE_LOG_ERROR(L"Address", L"履歴の一覧を作れません (エラー %lu)", GetLastError());
        return false;
    }
    list_ = CreateWindowExW(0, L"LISTBOX", L"アドレスの履歴",
                            WS_CHILD | WS_VISIBLE | WS_VSCROLL | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS | LBS_NOINTEGRALHEIGHT,
                            0, 0, 0, 0, popup_, ControlId(listId_), g_hInst, nullptr);
    if (!list_) {
        LE_LOG_ERROR(L"Address", L"履歴の一覧を作れません (エラー %lu)", GetLastError());
        DestroyWindow(popup_);
        popup_ = nullptr;
        return false;
    }
    SetWindowSubclass(list_, ListProc, kHistoryListSubclass, reinterpret_cast<DWORD_PTR>(this));
    SendMessageW(list_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
    SendMessageW(list_, LB_SETITEMHEIGHT, 0, RowHeight());
    return true;
}

void AddressBar::ShowHistory() {
    if (!history_ || !editing_ || !historyEnabled_) {
        HideHistory();
        return;
    }
    shown_.clear();
    for (size_t i : history_->Filter(userTyped_ ? filter_ : std::wstring())) shown_.push_back(history_->Items()[i]);
    if (shown_.empty() || !EnsurePopup()) {
        HideHistory();  // 一致する場所がないときは閉じる
        return;
    }
    keySel_ = -1;
    pressed_ = -1;
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list_, LB_RESETCONTENT, 0, 0);
    for (const auto& loc : shown_) SendMessageW(list_, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(HistoryText(loc).c_str()));
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    PlaceHistory();
    InvalidateRect(list_, nullptr, TRUE);
    if (!IsWindowVisible(popup_)) ShowWindow(popup_, SW_SHOWNOACTIVATE);
}

void AddressBar::ToggleHistory() {
    if (HistoryVisible()) {
        HideHistory();
    } else {
        ShowHistory();
    }
}

void AddressBar::PlaceHistory() {
    if (!popup_) return;
    RECT ar;
    GetWindowRect(hwnd_, &ar);
    int rowH = std::max(1, RowHeight());
    int rows = std::min(static_cast<int>(shown_.size()), kHistoryMaxRows);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(MonitorFromRect(&ar, MONITOR_DEFAULTTONEAREST), &mi);
    const RECT& wa = mi.rcWork;
    // アドレスバーのすぐ下に出す。画面の下に入りきらないときは行数を減らし、3 行も入らないときは上に出す
    int gap = S(1);
    int below = (static_cast<int>(wa.bottom) - (static_cast<int>(ar.bottom) + gap) - 2) / rowH;
    int above = ((static_cast<int>(ar.top) - gap) - static_cast<int>(wa.top) - 2) / rowH;
    bool up = below < std::min(rows, 3) && above > below;
    rows = std::max(1, std::min(rows, up ? above : below));
    int h = rows * rowH + 2;
    int y = up ? static_cast<int>(ar.top) - gap - h : static_cast<int>(ar.bottom) + gap;
    SetWindowPos(popup_, HWND_TOP, ar.left, y, ar.right - ar.left, h, SWP_NOACTIVATE);
}

int AddressBar::HistoryItemAt(LPARAM clientPt) const {
    if (!list_) return -1;
    POINT pt = PointFromLParam(clientPt);
    RECT rc;
    GetClientRect(list_, &rc);
    if (!PtInRect(&rc, pt)) return -1;
    LRESULT r = SendMessageW(list_, LB_ITEMFROMPOINT, 0, MAKELPARAM(pt.x, pt.y));
    if (HIWORD(r) != 0) return -1;  // 項目の外
    int index = LOWORD(r);
    return (index >= 0 && static_cast<size_t>(index) < shown_.size()) ? index : -1;
}

void AddressBar::SelectHistory(int index) {
    if (index < 0 || static_cast<size_t>(index) >= shown_.size()) return;
    keySel_ = index;
    SendMessageW(list_, LB_SETCURSEL, static_cast<WPARAM>(index), 0);  // 見える位置まで動く
    // 選んだ場所の文字をアドレスバーに入れる（この文字では絞り込まない）
    std::wstring text = HistoryText(shown_[static_cast<size_t>(index)]);
    SetEditText(text);
    SendMessageW(edit_, EM_SETSEL, static_cast<WPARAM>(text.size()), static_cast<LPARAM>(text.size()));
}

void AddressBar::MoveHistorySelection(WPARAM vk) {
    int count = static_cast<int>(shown_.size());
    if (count == 0) return;
    RECT rc{};
    GetClientRect(list_, &rc);
    int page = std::max(1, static_cast<int>(rc.bottom) / std::max(1, RowHeight()) - 1);
    // ↑↓ で選んでいないとき（マウスを乗せた行があれば、そこから）
    int cur = keySel_ >= 0 ? keySel_ : static_cast<int>(SendMessageW(list_, LB_GETCURSEL, 0, 0));
    int next;
    if (cur < 0 || cur >= count) {
        next = (vk == VK_UP || vk == VK_PRIOR) ? count - 1 : 0;
    } else if (vk == VK_DOWN) {
        next = std::min(count - 1, cur + 1);
    } else if (vk == VK_UP) {
        next = std::max(0, cur - 1);
    } else if (vk == VK_NEXT) {
        next = std::min(count - 1, cur + page);
    } else {
        next = std::max(0, cur - page);
    }
    SelectHistory(next);
}

void AddressBar::OpenHistory(int index) {
    if (index < 0 || static_cast<size_t>(index) >= shown_.size()) return;
    le::Location loc = shown_[static_cast<size_t>(index)];
    EndEdit();  // 一覧も閉じる
    events_->OnAddressHistory(loc);
}

void AddressBar::OnEditChanged() {
    // 利用者が文字を変えた：入力した文字で絞り込む（一致する場所がなければ閉じ、できたらまた出す）
    userTyped_ = true;
    filter_ = WindowText(edit_);
    if (historyEnabled_) ShowHistory();
}

void AddressBar::DrawHistoryItem(const DRAWITEMSTRUCT* di) {
    if (di->itemID == static_cast<UINT>(-1) || di->itemID >= shown_.size()) return;
    HDC dc = di->hDC;
    RECT rc = di->rcItem;
    COLORREF bg = GetSysColor(COLOR_WINDOW);
    FillSolid(dc, rc, bg);
    if (di->itemState & ODS_SELECTED) {
        // 選んでいる行（マウスを乗せた行）：角を少し丸めた四角で、背景を薄い強調色にする
        RECT r{rc.left + S(3), rc.top + S(1), rc.right - S(3), rc.bottom - S(1)};
        FillRoundRect(dc, r, S(4), BlendColor(bg, GetSysColor(COLOR_HIGHLIGHT), 25), bg);
    }
    const le::Location& loc = shown_[di->itemID];
    std::wstring text = HistoryText(loc);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    SelectGuard g(dc, font_);
    RECT tr{rc.left + S(10), rc.top, rc.right - S(8), rc.bottom};
    UINT fmt = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | (IsFileSystemPath(loc.parsingName) ? DT_PATH_ELLIPSIS : DT_END_ELLIPSIS);
    DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &tr, fmt);
}

LRESULT CALLBACK AddressBar::PopupProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<AddressBar>(hwnd, msg, lp);
    if (self && self->popup_ == hwnd) return self->HandlePopup(hwnd, msg, wp, lp);
    if (self && msg == WM_MEASUREITEM) {
        // リスト ボックスを作る途中（popup_ を覚える前）に届く場合
        reinterpret_cast<MEASUREITEMSTRUCT*>(lp)->itemHeight = static_cast<UINT>(self->RowHeight());
        return TRUE;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT AddressBar::HandlePopup(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_ERASEBKGND: {
        // 1 画素の枠（アドレスバーの枠と同じ色）。内側はリスト ボックスが覆う
        RECT rc;
        GetClientRect(hwnd, &rc);
        FillSolid(reinterpret_cast<HDC>(wp), rc, ShadeColor(GetSysColor(COLOR_WINDOW), 70));
        return 1;
    }
    case WM_SIZE:
        if (list_) MoveWindow(list_, 1, 1, std::max(0, LOWORD(lp) - 2), std::max(0, HIWORD(lp) - 2), TRUE);
        return 0;
    case WM_MEASUREITEM:
        reinterpret_cast<MEASUREITEMSTRUCT*>(lp)->itemHeight = static_cast<UINT>(RowHeight());
        return TRUE;
    case WM_DRAWITEM:
        DrawHistoryItem(reinterpret_cast<const DRAWITEMSTRUCT*>(lp));
        return TRUE;
    case WM_CTLCOLORLISTBOX:
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
    case WM_NCDESTROY:
        // メイン ウィンドウ（持ち主）を閉じるときに、一緒に破棄される
        popup_ = nullptr;
        list_ = nullptr;
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT CALLBACK AddressBar::ListProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hwnd, ListProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }
    auto* self = reinterpret_cast<AddressBar*>(ref);
    LRESULT r = self ? self->HandleList(msg, lp) : -1;
    return r != -1 ? r : DefSubclassProc(hwnd, msg, wp, lp);
}

// リスト ボックスのマウス操作は自前で処理する（標準の処理はクリックでフォーカスを取り、アドレスバーの編集が終わるため）。
// 処理しないメッセージは -1 を返す
LRESULT AddressBar::HandleList(UINT msg, LPARAM lp) {
    switch (msg) {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        // マウスを乗せた行を選んだ見た目にする（↑↓ で選んだことにはしない）
        int index = HistoryItemAt(lp);
        if (index >= 0 && index != static_cast<int>(SendMessageW(list_, LB_GETCURSEL, 0, 0))) {
            SendMessageW(list_, LB_SETCURSEL, static_cast<WPARAM>(index), 0);
            keySel_ = -1;
        }
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        pressed_ = HistoryItemAt(lp);
        SetCapture(list_);
        return 0;
    case WM_LBUTTONUP: {
        int index = HistoryItemAt(lp);
        int pressed = pressed_;
        pressed_ = -1;
        if (GetCapture() == list_) ReleaseCapture();
        if (index >= 0 && index == pressed) OpenHistory(index);  // 押した行の上で離したら、その場所へ移動する
        return 0;
    }
    case WM_CAPTURECHANGED:
        pressed_ = -1;
        return 0;
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
        return 0;
    default:
        return -1;
    }
}

// ---- UI Automation ----
std::vector<UiaNode> AddressBar::UiaChildren(const UiaNode& node) const {
    std::vector<UiaNode> c;
    if (!node.IsRoot()) return c;
    if (firstVisible_ > 0) c.push_back(UiaNode{kUiaOverflow, 0});
    for (size_t i = 0; i < crumbs_.size(); ++i) c.push_back(UiaNode{kUiaCrumb, static_cast<int>(i)});
    return c;
}

bool AddressBar::UiaValid(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return true;
    case kUiaCrumb: return node.index >= 0 && static_cast<size_t>(node.index) < crumbs_.size();
    case kUiaOverflow: return firstVisible_ > 0;
    default: return false;
    }
}

long AddressBar::UiaControlType(const UiaNode& node) const {
    return node.IsRoot() ? UIA_ToolBarControlTypeId : UIA_ButtonControlTypeId;
}

std::wstring AddressBar::UiaName(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return L"アドレス";
    case kUiaCrumb: return crumbs_[static_cast<size_t>(node.index)].name;
    default: return L"前の階層";
    }
}

std::wstring AddressBar::UiaAutomationId(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return L"AddressBar";
    case kUiaCrumb: return le::Fmt(L"Crumb_%d", node.index);
    default: return L"CrumbOverflow";
    }
}

RECT AddressBar::UiaBounds(const UiaNode& node) const {
    if (editing_) return RECT{};  // 編集中はパンくずを表示していない
    size_t i = static_cast<size_t>(node.index);
    switch (node.kind) {
    case kUiaCrumb: return i < crumbRects_.size() ? crumbRects_[i] : RECT{};
    case kUiaOverflow: return overflowRect_;
    default: return RECT{};
    }
}

UiaNode AddressBar::UiaHitTest(POINT clientPt) const {
    if (editing_) return UiaNode{};
    int h = HitCrumb(clientPt);
    if (h == -2) return UiaNode{kUiaOverflow, 0};
    if (h >= 0) return UiaNode{kUiaCrumb, h};
    return UiaNode{};
}

void AddressBar::OnUiaAction(int kind, int action, int index) {
    if (action != kUiaActionInvoke || !UiaValid(UiaNode{kind, index})) return;
    if (kind == kUiaOverflow) {
        ShowHiddenMenu();
    } else if (kind == kUiaCrumb) {
        le::Location loc = crumbs_[static_cast<size_t>(index)].location;
        events_->OnAddressCrumb(loc);
    }
}
