// LightExplorer: 検索ボックス（文字の上下の位置、虫眼鏡、「×」ボタン。NAV-10。設計書 3.4）
#include "SearchBox.h"

namespace SearchBox {
namespace {
const UINT_PTR kSubclassId = 1;
const int kIconSlot = 24;  // 虫眼鏡・「×」の場所の幅（拡大率 100% のときの px）
const int kIconPad = 2;    // 虫眼鏡の右の余白（同）

struct State {
    HFONT iconFont = nullptr;   // 虫眼鏡の記号
    HFONT clearFont = nullptr;  // 「×」の記号
    bool hasText = false;       // 文字がある（「×」を表示している）
    bool hot = false;           // 「×」にマウスが乗っている
    bool pressed = false;       // 「×」を押している（マウスを捕まえている）
    bool tracking = false;      // 非クライアント領域からマウスが離れるのを待っている
};

enum class Part { None, Clear, Icon };

LRESULT CALLBACK BoxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref);

State* StateOf(HWND hwnd) {
    DWORD_PTR ref = 0;
    if (!hwnd || !GetWindowSubclass(hwnd, BoxProc, kSubclassId, &ref)) return nullptr;
    return reinterpret_cast<State*>(ref);
}

// 「×」と虫眼鏡の場所（検索ボックスのウィンドウの左上が原点）。右端から 枠 1 px・余白・虫眼鏡・「×」の順
void IconRects(HWND hwnd, RECT* clear, RECT* icon) {
    RECT wr;
    GetWindowRect(hwnd, &wr);
    int w = wr.right - wr.left, h = wr.bottom - wr.top;
    UINT dpi = GetDpiForWindow(hwnd);
    int slot = ScaleBy(kIconSlot, dpi);
    int right = w - 1 - ScaleBy(kIconPad, dpi);
    *icon = RECT{right - slot, 1, right, h - 1};
    *clear = RECT{right - 2 * slot, 1, right - slot, h - 1};
}

Part HitTest(HWND hwnd, const State* st, POINT screenPt) {
    RECT wr;
    GetWindowRect(hwnd, &wr);
    POINT p{screenPt.x - wr.left, screenPt.y - wr.top};
    RECT clear, icon;
    IconRects(hwnd, &clear, &icon);
    if (PtInRect(&icon, p)) return Part::Icon;
    if (st && st->hasText && PtInRect(&clear, p)) return Part::Clear;
    return Part::None;
}

// 枠・余白・虫眼鏡・「×」を描く（WM_NCPAINT と、「×」の表示・マウスの状態が変わったとき）
void PaintFrame(HWND hwnd, const State* st) {
    HDC dc = GetWindowDC(hwnd);
    if (!dc) return;
    RECT wr, cr;
    GetWindowRect(hwnd, &wr);
    GetClientRect(hwnd, &cr);
    POINT org{0, 0};
    ClientToScreen(hwnd, &org);
    OffsetRect(&cr, org.x - wr.left, org.y - wr.top);
    OffsetRect(&wr, -wr.left, -wr.top);
    ExcludeClipRect(dc, cr.left, cr.top, cr.right, cr.bottom);
    UINT dpi = GetDpiForWindow(hwnd);
    COLORREF bg = GetSysColor(COLOR_WINDOW);
    // 角を少し丸めた枠（アドレスバーと同じ）。内側は背景の色で塗り直す（「×」を消すときも）
    FrameRoundRect(dc, wr, ScaleBy(4, dpi), ShadeColor(bg, 70), bg, bg);
    RECT clear, icon;
    IconRects(hwnd, &clear, &icon);
    SetBkMode(dc, TRANSPARENT);
    if (st && st->hasText) {
        if (st->hot || st->pressed) {
            // マウスが乗っている間は薄いグレー、押している間はそれより濃いグレー（操作バーのボタンと同じ）
            int size = ScaleBy(20, dpi);
            int cx = (clear.left + clear.right) / 2, cy = (clear.top + clear.bottom) / 2;
            RECT b{cx - size / 2, cy - size / 2, cx - size / 2 + size, cy - size / 2 + size};
            FillRoundRect(dc, b, ScaleBy(4, dpi), ShadeColor(bg, (st->hot && st->pressed) ? 30 : 14), bg);
        }
        DrawGlyph(dc, st->clearFont, Glyph::Close, clear, GetSysColor(COLOR_WINDOWTEXT));
    }
    DrawGlyph(dc, st ? st->iconFont : nullptr, Glyph::Search, icon, GetSysColor(COLOR_GRAYTEXT));
    ReleaseDC(hwnd, dc);
}

// 「×」にマウスが乗っている状態を変える（変わったら描き直す）
void SetHot(HWND hwnd, State* st, bool hot) {
    if (hot == st->hot) return;
    st->hot = hot;
    PaintFrame(hwnd, st);
}

LRESULT CALLBACK BoxProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref) {
    auto* st = reinterpret_cast<State*>(ref);
    switch (msg) {
    case WM_NCCALCSIZE: {
        // wp が TRUE でも FALSE でも、lp の先頭はウィンドウの四角形（これをクライアント領域に縮める）
        RECT* r = reinterpret_cast<RECT*>(lp);
        UINT dpi = GetDpiForWindow(hwnd);
        int w = r->right - r->left, h = r->bottom - r->top;
        // 文字を書く範囲の高さは文字の高さちょうど。上下の余白は同じにし、1 px の端数は上の余白に入れる
        // （文字とカーソルが上に寄って見えないようにするため）
        int fontH = FontHeightOf(hwnd);
        int clientH = std::max(1, std::min(h - 2, fontH > 0 ? fontH : 16));
        int top = std::max(1, (h - clientH + 1) / 2);
        int left = 1 + ScaleBy(5, dpi);
        // 右側は「×」と虫眼鏡の場所を空ける（「×」を出していないときも同じ。文字の入力で範囲が変わらないように）
        int right = 1 + ScaleBy(kIconPad, dpi) + 2 * ScaleBy(kIconSlot, dpi);
        LONG x0 = r->left;
        r->left = x0 + left;
        r->right = std::max(r->left, x0 + w - right);
        r->top += top;
        r->bottom = r->top + clientH;
        return 0;
    }
    case WM_NCPAINT:
        PaintFrame(hwnd, st);
        return 0;
    case WM_NCHITTEST: {
        LRESULT hit = DefSubclassProc(hwnd, msg, wp, lp);
        // 虫眼鏡・「×」は自前で処理する（HTBORDER として受け取る）。それ以外の余白は、クリックしても入力できるように
        // ボックス全体をクライアント領域として扱う
        if (HitTest(hwnd, st, PointFromLParam(lp)) != Part::None) return HTBORDER;
        return (hit == HTNOWHERE || hit == HTBORDER) ? HTCLIENT : hit;
    }
    case WM_SETCURSOR:
        if (LOWORD(lp) == HTBORDER) {
            SetCursor(LoadCursor(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_NCMOUSEMOVE:
        if (st) {
            if (!st->tracking) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                st->tracking = TrackMouseEvent(&tme) != FALSE;
            }
            SetHot(hwnd, st, HitTest(hwnd, st, PointFromLParam(lp)) == Part::Clear);
        }
        break;
    case WM_NCMOUSELEAVE:
        if (st) {
            st->tracking = false;
            if (!st->pressed) SetHot(hwnd, st, false);
        }
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONDBLCLK:
        if (st && wp == HTBORDER) {
            Part part = HitTest(hwnd, st, PointFromLParam(lp));
            if (part == Part::Clear) {
                st->pressed = true;
                st->hot = true;
                SetCapture(hwnd);
                PaintFrame(hwnd, st);
                return 0;
            }
            if (part == Part::Icon) return 0;  // 虫眼鏡は表示だけ（押しても何もしない）
        }
        break;
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONUP:
        if (wp == HTBORDER) return 0;
        break;
    case WM_MOUSEMOVE:
        // 「×」を押している間（マウスを捕まえている）：「×」の上にあるかで見た目を変える
        if (st && st->pressed) {
            POINT pt = PointFromLParam(lp);
            ClientToScreen(hwnd, &pt);
            SetHot(hwnd, st, HitTest(hwnd, st, pt) == Part::Clear);
            return 0;
        }
        break;
    case WM_LBUTTONUP:
        if (st && st->pressed) {
            POINT pt = PointFromLParam(lp);
            ClientToScreen(hwnd, &pt);
            bool over = HitTest(hwnd, st, pt) == Part::Clear;
            st->pressed = false;
            st->hot = over;
            ReleaseCapture();
            if (over) {
                // 「×」の上で離した：入力した文字を消す（表示中の検索結果はそのまま）。続けて入力できるようにフォーカスを置く
                SetFocus(hwnd);
                SetWindowTextW(hwnd, L"");  // EN_CHANGE で「×」が消える
            }
            PaintFrame(hwnd, st);
            return 0;
        }
        break;
    case WM_CAPTURECHANGED:
        if (st && st->pressed) {
            st->pressed = false;
            PaintFrame(hwnd, st);
        }
        break;
    case WM_NCDESTROY:
        RemoveWindowSubclass(hwnd, BoxProc, id);
        delete st;
        break;
    default:
        break;
    }
    return DefSubclassProc(hwnd, msg, wp, lp);
}
}  // namespace

HWND Create(HWND parent, int controlId) {
    HWND box = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0, 0, 0, parent, ControlId(controlId),
                               g_hInst, nullptr);
    if (!box) return nullptr;
    auto* state = new State();
    if (!SetWindowSubclass(box, BoxProc, kSubclassId, reinterpret_cast<DWORD_PTR>(state))) delete state;
    return box;
}

void SetFonts(HWND box, HFONT text, HFONT icon, HFONT clear) {
    if (!box) return;
    SendMessageW(box, WM_SETFONT, reinterpret_cast<WPARAM>(text), TRUE);
    if (State* st = StateOf(box)) {
        st->iconFont = icon;
        st->clearFont = clear;
    }
}

void SyncClearButton(HWND box) {
    State* st = StateOf(box);
    if (!st) return;
    bool has = GetWindowTextLengthW(box) > 0;
    if (has == st->hasText) return;
    st->hasText = has;
    if (!has) st->hot = false;
    PaintFrame(box, st);
}

}  // namespace SearchBox
