// LightExplorer: 表示エリアのお知らせ表示（フォルダを表示できないとき、接続中・読み込み中）
#include "ViewArea.h"

static const wchar_t kNoticeClass[] = L"LightExplorer.Notice";

void NoticePanel::RegisterWindowClass() {
    RegisterSimpleClass(kNoticeClass, Proc, reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1));
}

bool NoticePanel::Create(HWND parent, int controlId, int retryCommandId) {
    retryId_ = retryCommandId;
    hwnd_ = CreateWindowExW(0, kNoticeClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent,
                            ControlId(controlId), g_hInst, this);
    if (!hwnd_) return false;
    button_ = CreateWindowExW(0, L"BUTTON", L"再試行", WS_CHILD | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_,
                              ControlId(retryCommandId), g_hInst, nullptr);
    return button_ != nullptr;
}

LRESULT CALLBACK NoticePanel::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<NoticePanel>(hwnd, msg, lp);
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->Handle(msg, wp, lp);
}

void NoticePanel::SetFont(HFONT font, UINT dpi) {
    font_ = font;
    dpi_ = dpi;
    if (button_) SendMessageW(button_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    LayoutButton();
}

void NoticePanel::Show(const std::wstring& text, bool retry, const RECT& rc) {
    text_ = text;
    retry_ = retry;
    visible_ = true;
    SetWindowTextW(hwnd_, text.c_str());  // UI Automation の名前として使う
    SetWindowPos(hwnd_, HWND_TOP, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_SHOWWINDOW | SWP_NOACTIVATE);
    LayoutButton();
    ShowWindow(button_, retry ? SW_SHOW : SW_HIDE);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void NoticePanel::Hide() {
    if (!visible_) return;
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

void NoticePanel::SetBounds(const RECT& rc) {
    if (!hwnd_) return;
    SetWindowPos(hwnd_, nullptr, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER | SWP_NOACTIVATE);
    LayoutButton();
}

void NoticePanel::LayoutButton() {
    if (!button_ || !hwnd_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = ScaleBy(96, dpi_), h = ScaleBy(28, dpi_);
    SetWindowPos(button_, nullptr, (rc.right - w) / 2, rc.bottom / 2 + ScaleBy(24, dpi_), w, h,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

LRESULT NoticePanel::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        FillSolid(dc, rc, GetSysColor(COLOR_WINDOW));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
        SelectGuard g(dc, font_);
        RECT tr{rc.left + ScaleBy(24, dpi_), rc.top, rc.right - ScaleBy(24, dpi_), rc.bottom / 2 + ScaleBy(16, dpi_)};
        RECT calc = tr;
        DrawTextW(dc, text_.c_str(), static_cast<int>(text_.size()), &calc, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX | DT_CALCRECT);
        int h = calc.bottom - calc.top;
        tr.top = std::max(tr.top, tr.bottom - h);
        DrawTextW(dc, text_.c_str(), static_cast<int>(text_.size()), &tr, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SIZE:
        LayoutButton();
        InvalidateRect(hwnd_, nullptr, TRUE);
        return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == retryId_) {
            SendMessageW(GetParent(hwnd_), WM_COMMAND, MAKEWPARAM(retryId_, BN_CLICKED), reinterpret_cast<LPARAM>(button_));
            return 0;
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---- お知らせ欄（再起動のおすすめ）----
static const wchar_t kInfoBarClass[] = L"LightExplorer.InfoBar";

void InfoBar::RegisterWindowClass() {
    RegisterSimpleClass(kInfoBarClass, Proc);
}

bool InfoBar::Create(HWND parent, int controlId, int actionId, int closeId) {
    actionId_ = actionId;
    closeId_ = closeId;
    hwnd_ = CreateWindowExW(0, kInfoBarClass, L"", WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent,
                            ControlId(controlId), g_hInst, this);
    if (!hwnd_) return false;
    action_ = CreateWindowExW(0, L"BUTTON", L"再起動", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_,
                              ControlId(actionId), g_hInst, nullptr);
    close_ = CreateWindowExW(0, L"BUTTON", L"閉じる", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 0, 0, hwnd_,
                             ControlId(closeId), g_hInst, nullptr);
    return action_ != nullptr && close_ != nullptr;
}

LRESULT CALLBACK InfoBar::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<InfoBar>(hwnd, msg, lp);
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->Handle(msg, wp, lp);
}

void InfoBar::SetFont(HFONT font, UINT dpi) {
    font_ = font;
    dpi_ = dpi;
    if (action_) SendMessageW(action_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    if (close_) SendMessageW(close_, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    LayoutButtons();
}

void InfoBar::Show(const std::wstring& text) {
    text_ = text;
    visible_ = true;
    SetWindowTextW(hwnd_, text.c_str());  // UI Automation の名前として使う
    ShowWindow(hwnd_, SW_SHOWNA);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

void InfoBar::Hide() {
    if (!visible_) return;
    visible_ = false;
    ShowWindow(hwnd_, SW_HIDE);
}

int InfoBar::Height() const { return visible_ ? ScaleBy(34, dpi_) : 0; }

void InfoBar::SetBounds(int x, int y, int width) {
    if (!hwnd_) return;
    SetWindowPos(hwnd_, HWND_TOP, x, y, width, ScaleBy(34, dpi_), SWP_NOACTIVATE);
    LayoutButtons();
}

void InfoBar::LayoutButtons() {
    if (!hwnd_ || !action_ || !close_) return;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    int w = ScaleBy(80, dpi_), h = ScaleBy(26, dpi_), gap = ScaleBy(6, dpi_);
    int y = (rc.bottom - h) / 2;
    int x = rc.right - gap - w;
    SetWindowPos(close_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    x -= gap + w;
    SetWindowPos(action_, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    InvalidateRect(hwnd_, nullptr, TRUE);
}

// 文言を描く範囲（ボタンの左まで）
RECT InfoBar::TextRect() const {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    RECT btn{};
    if (action_) {
        GetWindowRect(action_, &btn);
        MapWindowPoints(nullptr, hwnd_, reinterpret_cast<POINT*>(&btn), 2);
    }
    return RECT{rc.left + ScaleBy(10, dpi_), rc.top, std::max(rc.left + ScaleBy(10, dpi_), btn.left - ScaleBy(10, dpi_)), rc.bottom};
}

LRESULT InfoBar::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc;
        GetClientRect(hwnd_, &rc);
        FillSolid(dc, rc, GetSysColor(COLOR_INFOBK));
        RECT line{rc.left, rc.bottom - 1, rc.right, rc.bottom};
        FillSolid(dc, line, ShadeColor(GetSysColor(COLOR_WINDOW), 50));
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, GetSysColor(COLOR_INFOTEXT));
        SelectGuard g(dc, font_);
        RECT tr = TextRect();
        DrawTextW(dc, text_.c_str(), static_cast<int>(text_.size()), &tr,
                  DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        LayoutButtons();
        return 0;
    case WM_CTLCOLORBTN:
        return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_INFOBK));
    case WM_COMMAND:
        if (LOWORD(wp) == actionId_ || LOWORD(wp) == closeId_) {
            // 親（メイン ウィンドウ）で処理する（ボタンを押した処理の中でこの部品を隠すため、いったんメッセージ ループに戻す）
            PostMessageW(GetParent(hwnd_), WM_COMMAND, MAKEWPARAM(LOWORD(wp), BN_CLICKED), 0);
            return 0;
        }
        break;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}
