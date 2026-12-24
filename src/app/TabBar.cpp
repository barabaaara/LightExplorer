// LightExplorer: タブバー（自前で描画。複数段／1 段と横スクロール、閉じるボタン、ロック表示、ドラッグでの並べ替え。設計書 3.3）
#include "TabBar.h"

namespace {
const wchar_t kTabBarClass[] = L"LightExplorer.TabBar";
// 拡大率 100% のときの大きさ
const int kTabHeight = 30;
const int kMinTabWidth = 90;
const int kMaxTabWidth = 220;
const int kPadLeft = 10;
const int kPadRight = 4;
const int kCloseSize = 18;
const int kLockWidth = 16;
const int kBadgeSize = 13;   // 接続できないタブの×印の大きさ（奇数にすると×がくっきりする）
const int kBadgeWidth = 19;  // ×印と、その右の余白
const COLORREF kBadgeRed = RGB(196, 43, 28);  // Windows 11 のエラーの赤（#C42B1C）
const int kPlusWidth = 32;
const int kMargin = 2;
const int kDragThreshold = 5;
// 1 段の表示（タブが収まらないとき）
const int kScrollButtonWidth = 24;  // 「‹」「›」の幅
const int kListButtonWidth = 28;    // 「∨」（タブの一覧）の幅
const int kWheelStep = 100;         // マウスホイール 1 目盛りで動かす量
const int kDragScrollZone = 24;     // ドラッグ中、表示範囲の端からこの距離に入るとスクロールする
const int kDragScrollStep = 12;     // ドラッグ中の自動スクロール 1 回で動かす量
const UINT kRepeatDelayMs = 400;    // 「‹」「›」を押し続けたとき、繰り返し始めるまでの時間
const UINT kRepeatIntervalMs = 120;  // 繰り返しの間隔
const UINT kDragScrollIntervalMs = 30;
const UINT_PTR kTimerRepeat = 1;
const UINT_PTR kTimerDragScroll = 2;
// ツールチップの番号（タブは 0 から。ボタンはタブと重ならない番号にする）
const UINT_PTR kToolScrollLeft = 0x10000;
const UINT_PTR kToolScrollRight = 0x10001;
const UINT_PTR kToolList = 0x10002;
const int kNotMeasured = -1;  // 文字の幅をまだ測っていないタブ（textWidths_）

// メニューに出す文字（& をそのまま表示する）
std::wstring MenuText(const std::wstring& s) {
    std::wstring r;
    for (wchar_t c : s) {
        if (c == L'&') r += L'&';
        r += c;
    }
    return r;
}

// タブの状態の説明（タブの一覧と UI Automation で使う。「ロック中」「接続できません」など。ふつうのタブは空）
std::wstring StatusText(const TabBarItem& it) {
    std::wstring s = it.locked ? L"ロック中" : L"";
    if (it.offline && !it.status.empty()) s += (s.empty() ? L"" : L"、") + it.status;
    return s;
}
}  // namespace

void TabBar::RegisterWindowClass() { RegisterSimpleClass(kTabBarClass, Proc); }

bool TabBar::Create(HWND parent, int controlId, ITabBarEvents* events) {
    events_ = events;
    uia_.Attach(this);
    hwnd_ = CreateWindowExW(0, kTabBarClass, L"タブバー", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent,
                            ControlId(controlId), g_hInst, this);
    if (!hwnd_) return false;
    tooltip_ = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
                               CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd_, nullptr, g_hInst,
                               nullptr);
    return true;
}

LRESULT CALLBACK TabBar::Proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = WindowSelf<TabBar>(hwnd, msg, lp);
    if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
    if (msg == WM_NCCREATE) self->hwnd_ = hwnd;
    return self->Handle(msg, wp, lp);
}

void TabBar::SetFonts(HFONT text, HFONT glyph, HFONT smallGlyph, UINT dpi) {
    font_ = text;
    glyphFont_ = glyph;
    smallGlyphFont_ = smallGlyph;
    dpi_ = dpi;
    textWidths_.clear();  // すべて測り直す
    MeasureTexts();
    layoutWidth_ = -1;
    if (tooltip_) SendMessageW(tooltip_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), FALSE);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TabBar::SetItems(std::vector<TabBarItem> items, uint32_t activeId) {
    // 選択中のタブ・タブの数が変わったときだけ、選択中のタブが見える位置まで動かす（それ以外は手で動かした位置を保つ）
    bool follow = activeId != activeId_ || items.size() != items_.size();
    // 名前が変わっていないタブは、前に測った幅を使う（移動・切り替えのたびに全タブの文字を測り直さないため）
    textWidths_.resize(items.size(), kNotMeasured);
    for (size_t i = 0; i < items.size(); ++i) {
        if (i >= items_.size() || items_[i].title != items[i].title) textWidths_[i] = kNotMeasured;
    }
    items_ = std::move(items);
    activeId_ = activeId;
    hover_ = Hit();
    MeasureTexts();
    layoutWidth_ = -1;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    Layout(rc.right);
    if (follow) EnsureActiveVisible();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TabBar::MeasureTexts() {
    textWidths_.resize(items_.size(), kNotMeasured);
    if (!hwnd_ || !font_ || std::find(textWidths_.begin(), textWidths_.end(), kNotMeasured) == textWidths_.end()) return;
    HDC dc = GetDC(hwnd_);
    {
        SelectGuard sel(dc, font_);
        for (size_t i = 0; i < items_.size(); ++i) {
            if (textWidths_[i] != kNotMeasured) continue;
            SIZE sz{};
            GetTextExtentPoint32W(dc, items_[i].title.c_str(), static_cast<int>(items_[i].title.size()), &sz);
            textWidths_[i] = sz.cx;
        }
    }
    ReleaseDC(hwnd_, dc);
}

void TabBar::Layout(int width) {
    if (width == layoutWidth_ && rects_.size() == items_.size()) return;
    layoutWidth_ = width;
    size_t n = items_.size();
    widths_.assign(n, 0);
    for (size_t i = 0; i < n; ++i) {
        int text = i < textWidths_.size() ? std::max(0, textWidths_[i]) : 0;  // まだ測っていなければ 0
        int w = S(kPadLeft) + (items_[i].offline ? S(kBadgeWidth) : 0) + (items_[i].locked ? S(kLockWidth) : 0) + text +
                S(kCloseSize) + S(kPadRight) * 2;
        widths_[i] = std::max(S(kMinTabWidth), std::min(S(kMaxTabWidth), w));
    }
    rects_.assign(n, RECT{});
    if (style_.singleRow) {
        LayoutSingleRow(width);
    } else {
        LayoutMultiRow(width);
    }
    RebuildTooltips();
}

// 複数段：横に収まらないタブは次の段へ折り返す
void TabBar::LayoutMultiRow(int width) {
    overflow_ = false;
    scrollX_ = 0;
    maxScroll_ = 0;
    scrollLeftRect_ = scrollRightRect_ = listRect_ = RECT{};
    int h = S(kTabHeight);
    int left = S(kMargin);
    int x = left, y = S(kMargin);
    rows_ = 1;
    for (size_t i = 0; i < widths_.size(); ++i) {
        int w = widths_[i];
        if (x + w > width - S(kMargin) && x > left) {
            x = left;
            y += h;
            ++rows_;
        }
        rects_[i] = RECT{x, y, x + w, y + h};
        x += w + 1;
    }
    int pw = S(kPlusWidth);
    if (x + pw > width - S(kMargin) && x > left) {
        x = left;
        y += h;
        ++rows_;
    }
    plusRect_ = RECT{x, y, x + pw, y + h};
    stripRect_ = RECT{0, 0, std::max(0, width), y + h};
}

// 1 段：すべてのタブを 1 段に並べる。収まらないときは「‹」・表示範囲・「›」・「+」・「∨」の順に並べる
void TabBar::LayoutSingleRow(int width) {
    int h = S(kTabHeight);
    int m = S(kMargin);
    int y = m;
    rows_ = 1;
    offsets_.assign(widths_.size(), 0);
    int total = 0;
    for (size_t i = 0; i < widths_.size(); ++i) {
        offsets_[i] = total;
        total += widths_[i] + 1;
    }
    int pw = S(kPlusWidth);
    overflow_ = m + total + pw > width - m;
    if (!overflow_) {
        scrollLeftRect_ = scrollRightRect_ = listRect_ = RECT{};
        stripRect_ = RECT{m, y, std::max(m, width - m), y + h};
        plusRect_ = RECT{m + total, y, m + total + pw, y + h};
        maxScroll_ = 0;
    } else {
        int bw = S(kScrollButtonWidth);
        int lw = S(kListButtonWidth);
        scrollLeftRect_ = RECT{m, y, m + bw, y + h};
        listRect_ = RECT{width - m - lw, y, width - m, y + h};
        plusRect_ = RECT{listRect_.left - pw, y, listRect_.left, y + h};
        scrollRightRect_ = RECT{plusRect_.left - bw, y, plusRect_.left, y + h};
        stripRect_ = RECT{scrollLeftRect_.right, y, std::max(scrollLeftRect_.right, scrollRightRect_.left), y + h};
        maxScroll_ = std::max(0, total - 1 - static_cast<int>(stripRect_.right - stripRect_.left));
    }
    ApplyScroll();
}

void TabBar::ApplyScroll() {
    if (!style_.singleRow) return;
    scrollX_ = std::max(0, std::min(scrollX_, maxScroll_));
    for (size_t i = 0; i < rects_.size() && i < offsets_.size(); ++i) {
        int left = stripRect_.left + offsets_[i] - scrollX_;
        rects_[i] = RECT{left, stripRect_.top, left + widths_[i], stripRect_.bottom};
    }
}

void TabBar::ScrollTo(int x) {
    if (!Scrollable()) return;
    int old = scrollX_;
    scrollX_ = x;
    ApplyScroll();
    if (scrollX_ == old) return;
    // 動いた後のマウスの下の部品で、マウスが乗った表示を決め直す
    if (tracking_ && GetCapture() != hwnd_) {
        POINT pt;
        GetCursorPos(&pt);
        ScreenToClient(hwnd_, &pt);
        hover_ = HitTest(pt);
    }
    RebuildTooltips();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void TabBar::ScrollStep(int direction) {
    if (!Scrollable()) return;
    int stripW = stripRect_.right - stripRect_.left;
    int target = scrollX_;
    if (direction < 0) {
        // 左側で隠れているタブのうち、いちばん右のものを左端に合わせる
        target = 0;
        for (size_t i = 0; i < offsets_.size(); ++i) {
            if (offsets_[i] >= scrollX_) break;
            target = offsets_[i];
        }
    } else {
        // 右側で隠れているタブのうち、いちばん左のものを右端に合わせる
        target = maxScroll_;
        for (size_t i = 0; i < offsets_.size(); ++i) {
            int right = offsets_[i] + widths_[i];
            if (right > scrollX_ + stripW) {
                target = right - stripW;
                break;
            }
        }
    }
    ScrollTo(target);
}

void TabBar::EnsureVisible(int index) {
    if (!Scrollable() || index < 0 || static_cast<size_t>(index) >= offsets_.size()) return;
    int stripW = stripRect_.right - stripRect_.left;
    int l = offsets_[static_cast<size_t>(index)];
    int r = l + widths_[static_cast<size_t>(index)];
    int target = scrollX_;
    if (l < scrollX_ || r - l >= stripW) {
        target = l;
    } else if (r > scrollX_ + stripW) {
        target = r - stripW;
    }
    ScrollTo(target);
}

void TabBar::EnsureActiveVisible() { EnsureVisible(IndexOf(activeId_)); }

int TabBar::IndexOf(uint32_t id) const {
    for (size_t i = 0; i < items_.size(); ++i) {
        if (items_[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

RECT TabBar::PartRect(const Hit& hit) const {
    switch (hit.part) {
    case Part::Tab:
    case Part::Close: return hit.index >= 0 ? VisibleTabRect(static_cast<size_t>(hit.index)) : RECT{};
    case Part::Plus: return plusRect_;
    case Part::ScrollLeft: return scrollLeftRect_;
    case Part::ScrollRight: return scrollRightRect_;
    case Part::List: return listRect_;
    default: return RECT{};
    }
}

void TabBar::SetHover(const Hit& hit) {
    if (hit == hover_) return;
    // マウスが乗った見た目が変わるのは、離れた部品と乗った部品だけ
    const RECT before = PartRect(hover_), after = PartRect(hit);
    hover_ = hit;
    if (!IsRectEmpty(&before)) InvalidateRect(hwnd_, &before, FALSE);
    if (!IsRectEmpty(&after)) InvalidateRect(hwnd_, &after, FALSE);
}

RECT TabBar::VisibleTabRect(size_t index) const {
    if (index >= rects_.size()) return RECT{};
    if (!Scrollable()) return rects_[index];
    RECT r{};
    if (!IntersectRect(&r, &rects_[index], &stripRect_)) return RECT{};
    return r;
}

void TabBar::UpdateDragScroll(POINT pt) {
    dragPt_ = pt;
    int dir = 0;
    if (Scrollable()) {
        if (pt.x < stripRect_.left + S(kDragScrollZone)) {
            dir = -1;
        } else if (pt.x >= stripRect_.right - S(kDragScrollZone)) {
            dir = 1;
        }
    }
    if (dir == dragScrollDir_) return;
    dragScrollDir_ = dir;
    if (dir != 0) {
        SetTimer(hwnd_, kTimerDragScroll, kDragScrollIntervalMs, nullptr);
    } else {
        KillTimer(hwnd_, kTimerDragScroll);
    }
}

void TabBar::StopDragScroll() {
    dragScrollDir_ = 0;
    KillTimer(hwnd_, kTimerDragScroll);
}

void TabBar::StopRepeat() {
    repeatDir_ = 0;
    KillTimer(hwnd_, kTimerRepeat);
}

int TabBar::HeightForWidth(int width) {
    Layout(width);
    return rows_ * S(kTabHeight) + S(kMargin);
}

RECT TabBar::CloseRect(const RECT& tab) const {
    int sz = S(kCloseSize);
    int top = tab.top + (tab.bottom - tab.top - sz) / 2;
    return RECT{tab.right - S(kPadRight) - sz, top, tab.right - S(kPadRight), top + sz};
}

TabBar::Hit TabBar::HitTest(POINT pt) const {
    Hit h;
    if (Scrollable()) {
        if (PtInRect(&scrollLeftRect_, pt)) {
            h.part = Part::ScrollLeft;
            return h;
        }
        if (PtInRect(&scrollRightRect_, pt)) {
            h.part = Part::ScrollRight;
            return h;
        }
        if (PtInRect(&listRect_, pt)) {
            h.part = Part::List;
            return h;
        }
        if (PtInRect(&plusRect_, pt)) {
            h.part = Part::Plus;
            return h;
        }
        if (!PtInRect(&stripRect_, pt)) return h;  // 表示範囲の外にあるタブには当たらない
    }
    for (size_t i = 0; i < rects_.size(); ++i) {
        if (PtInRect(&rects_[i], pt)) {
            h.index = static_cast<int>(i);
            RECT cr = CloseRect(rects_[i]);
            h.part = (!items_[i].locked && PtInRect(&cr, pt)) ? Part::Close : Part::Tab;
            return h;
        }
    }
    if (PtInRect(&plusRect_, pt)) h.part = Part::Plus;
    return h;
}

size_t TabBar::InsertIndexAt(POINT pt, RECT* indicator) const {
    size_t n = rects_.size();
    if (n == 0) return 0;
    // 1 段の表示では、表示範囲の外は端として扱う（自動スクロールで見えてから入れる）
    if (Scrollable()) pt.x = std::max(stripRect_.left, std::min(pt.x, stripRect_.right - 1));
    // マウスの高さにある段を決める（上下にはみ出したら最初・最後の段）
    LONG rowTop = rects_[0].top;
    if (pt.y >= rects_[n - 1].top) {
        rowTop = rects_[n - 1].top;
    } else {
        for (size_t i = 0; i < n; ++i) {
            if (pt.y >= rects_[i].top && pt.y < rects_[i].bottom) {
                rowTop = rects_[i].top;
                break;
            }
        }
    }
    size_t lastInRow = 0;
    bool found = false;
    for (size_t i = 0; i < n; ++i) {
        if (rects_[i].top != rowTop) continue;
        lastInRow = i;
        found = true;
        LONG center = (rects_[i].left + rects_[i].right) / 2;
        if (pt.x < center) {
            if (indicator) *indicator = RECT{rects_[i].left - S(1), rects_[i].top, rects_[i].left + S(1), rects_[i].bottom};
            return i;
        }
    }
    if (!found) return n;
    if (indicator) {
        const RECT& r = rects_[lastInRow];
        *indicator = RECT{r.right - S(1), r.top, r.right + S(1), r.bottom};
    }
    return lastInRow + 1;
}

void TabBar::RebuildTooltips() {
    if (!tooltip_) return;
    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = hwnd_;
    for (int i = 0; i < toolCount_; ++i) {
        ti.uId = static_cast<UINT_PTR>(i);
        SendMessageW(tooltip_, TTM_DELTOOL, 0, reinterpret_cast<LPARAM>(&ti));
    }
    for (UINT_PTR id : {kToolScrollLeft, kToolScrollRight, kToolList}) {
        ti.uId = id;
        SendMessageW(tooltip_, TTM_DELTOOL, 0, reinterpret_cast<LPARAM>(&ti));
    }
    toolCount_ = 0;
    auto add = [&](UINT_PTR id, const RECT& r) {
        TOOLINFOW t{};
        t.cbSize = sizeof(t);
        t.uFlags = TTF_SUBCLASS;
        t.hwnd = hwnd_;
        t.uId = id;
        t.rect = r;
        t.lpszText = LPSTR_TEXTCALLBACKW;
        SendMessageW(tooltip_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&t));
    };
    for (size_t i = 0; i < rects_.size(); ++i) {
        add(i, VisibleTabRect(i));  // 1 段の表示では、見えている部分だけ
        ++toolCount_;
    }
    if (Scrollable()) {
        add(kToolScrollLeft, scrollLeftRect_);
        add(kToolScrollRight, scrollRightRect_);
        add(kToolList, listRect_);
    }
}

void TabBar::SetLineColor(COLORREF color) {
    lineColor_ = color;
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TabBar::SetStyle(const TabBarStyle& style) {
    bool layoutChanged = style.singleRow != style_.singleRow;
    style_ = style;
    if (layoutChanged && hwnd_) {
        scrollX_ = 0;
        layoutWidth_ = -1;
        RECT rc;
        GetClientRect(hwnd_, &rc);
        Layout(rc.right);
        EnsureActiveVisible();
    }
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
}

void TabBar::Paint(HDC dc, const RECT& dirty) {
    COLORREF barBg = GetSysColor(COLOR_3DFACE);
    COLORREF activeBg = GetSysColor(COLOR_WINDOW);
    COLORREF hotBg = BlendColor(barBg, activeBg, 55);
    COLORREF text = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF gray = GetSysColor(COLOR_GRAYTEXT);
    // 選択中のタブの上の線の色（設定。既定は Windows の強調色）
    COLORREF accent = lineColor_ == CLR_INVALID ? GetSysColor(COLOR_HIGHLIGHT) : lineColor_;
    COLORREF sep = ShadeColor(barBg, 60);
    // 鍵アイコンの色（設定。既定は灰色。VIEW-07）
    COLORREF lockColor = style_.lockColor == CLR_INVALID ? gray : style_.lockColor;
    FillSolid(dc, dirty, barBg);
    SetBkMode(dc, TRANSPARENT);

    // 1 段の表示でタブが収まらないときは、表示範囲の中だけに描く
    bool clip = Scrollable();
    int saved = 0;
    if (clip) {
        saved = SaveDC(dc);
        IntersectClipRect(dc, stripRect_.left, stripRect_.top, stripRect_.right, stripRect_.bottom);
    }
    for (size_t i = 0; i < items_.size() && i < rects_.size(); ++i) {
        const RECT& r = rects_[i];
        if (clip && (r.right <= stripRect_.left || r.left >= stripRect_.right)) continue;  // 見えないタブ
        // 描き直す範囲の外にあるタブ（区切りの線は、タブの右端の 1 画素外側に描く）
        if (r.right + 1 <= dirty.left || r.left >= dirty.right || r.bottom <= dirty.top || r.top >= dirty.bottom) continue;
        bool active = items_[i].id == activeId_;
        bool hot = hover_.index == static_cast<int>(i) && hover_.part != Part::Plus;
        if (active) {
            FillSolid(dc, r, activeBg);
            FillSolid(dc, RECT{r.left, r.top, r.right, r.top + S(2)}, accent);
        } else {
            if (hot) FillSolid(dc, r, hotBg);
            FillSolid(dc, RECT{r.right, r.top + S(7), r.right + 1, r.bottom - S(7)}, sep);
        }
        int x = r.left + S(kPadLeft);
        if (items_[i].offline) {
            // 接続できないタブ：先頭に赤い丸の×印（TAB-12）
            int n = S(kBadgeSize);
            if (n % 2 == 0) --n;
            int top = r.top + (r.bottom - r.top - n) / 2;
            COLORREF tabBg = active ? activeBg : (hot ? hotBg : barBg);
            DrawErrorBadge(dc, RECT{x, top, x + n, top + n}, kBadgeRed, RGB(255, 255, 255), tabBg);
            x += S(kBadgeWidth);
        }
        if (items_[i].locked) {
            DrawGlyph(dc, smallGlyphFont_, Glyph::Lock, RECT{x, r.top, x + S(kLockWidth), r.bottom}, lockColor, DT_LEFT);
            x += S(kLockWidth);
        }
        RECT cr = CloseRect(r);
        RECT tr{x, r.top, cr.left - S(2), r.bottom};
        {
            SelectGuard g(dc, font_);
            SetTextColor(dc, text);
            DrawTextW(dc, items_[i].title.c_str(), static_cast<int>(items_[i].title.size()), &tr,
                      DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        // 閉じるボタン：既定はロック中でないすべてのタブ。設定で、選択中のタブとマウスを乗せたタブだけにできる（TAB-02）
        if (!items_[i].locked && (style_.closeAlways || active || hot)) {
            if (hover_.index == static_cast<int>(i) && hover_.part == Part::Close) {
                COLORREF tabBg = active ? activeBg : hotBg;
                FillRoundRect(dc, cr, S(4), ShadeColor(tabBg, 35), tabBg);  // 角を少し丸める
            }
            DrawGlyph(dc, smallGlyphFont_, Glyph::Close, cr, text);
        }
    }
    if (clip) {
        if (dragging_) FillSolid(dc, dropIndicator_, accent);
        RestoreDC(dc, saved);
    }
    // 「+」ボタン
    auto button = [&](const RECT& r, HFONT font, wchar_t glyph, Part part, bool enabled) {
        // マウスが乗っている間は、角を少し丸めた四角（タブの高さより少し小さく）で明るくする。使えないときは淡色
        if (hover_.part == part && enabled) {
            FillRoundRect(dc, RECT{r.left + S(2), r.top + S(3), r.right - S(2), r.bottom - S(3)}, S(4), hotBg, barBg);
        }
        DrawGlyph(dc, font, glyph, r, enabled ? text : gray);
    };
    button(plusRect_, glyphFont_, Glyph::Add, Part::Plus, true);
    // 1 段の表示でタブが収まらないとき：「‹」「›」（端まで動いたら淡色）と「∨」
    if (Scrollable()) {
        button(scrollLeftRect_, smallGlyphFont_, Glyph::ChevronLeft, Part::ScrollLeft, scrollX_ > 0);
        button(scrollRightRect_, smallGlyphFont_, Glyph::ChevronRight, Part::ScrollRight, scrollX_ < maxScroll_);
        button(listRect_, smallGlyphFont_, Glyph::ChevronDown, Part::List, true);
    }
    if (!clip && dragging_) FillSolid(dc, dropIndicator_, accent);
}

void TabBar::ShowTabList() {
    if (items_.empty()) return;
    // メニューを出している間にタブが変わることがあるため、ID を控えておく
    std::vector<uint32_t> ids;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    for (size_t i = 0; i < items_.size(); ++i) {
        const TabBarItem& it = items_[i];
        std::wstring text = MenuText(it.title);
        std::wstring status = StatusText(it);
        if (!status.empty()) text += L"\t" + status;
        AppendMenuW(menu, MF_STRING | (it.id == activeId_ ? MF_CHECKED : 0), i + 1, text.c_str());
        ids.push_back(it.id);
    }
    POINT pt{listRect_.right, listRect_.bottom};
    ClientToScreen(hwnd_, &pt);
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd_,
                             nullptr);
    DestroyMenu(menu);
    if (cmd <= 0 || static_cast<size_t>(cmd) > ids.size()) return;
    uint32_t id = ids[static_cast<size_t>(cmd) - 1];
    events_->OnTabBarSelect(id);
    EnsureVisible(IndexOf(id));  // すでに選択中のタブを選んだときも、見える位置まで動かす
}

void TabBar::ShowContextMenu(int index, POINT screenPt) {
    if (index < 0 || static_cast<size_t>(index) >= items_.size()) return;
    uint32_t id = items_[static_cast<size_t>(index)].id;
    bool locked = items_[static_cast<size_t>(index)].locked;
    bool single = items_.size() <= 1;
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | ((locked || single) ? MF_GRAYED : 0), 1, L"閉じる(&C)\tCtrl+W");
    // 他のタブを閉じる（TAB-10）：閉じられるタブ（このタブ以外で、ロック中でないもの）がなければ淡色
    bool canCloseOthers = false;
    for (size_t i = 0; i < items_.size(); ++i) {
        if (static_cast<int>(i) != index && !items_[i].locked) canCloseOthers = true;
    }
    AppendMenuW(menu, MF_STRING | (canCloseOthers ? 0 : MF_GRAYED), 5, L"他のタブを閉じる(&O)");
    AppendMenuW(menu, MF_STRING, 2, L"複製(&D)");
    AppendMenuW(menu, MF_STRING, 3, locked ? L"ロックを解除(&L)" : L"ロック(&L)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (events_->OnTabBarCanReopen() ? 0 : MF_GRAYED), 4,
                L"閉じたタブを開き直す(&R)\tCtrl+Shift+T");
    int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, screenPt.x, screenPt.y, 0, hwnd_,
                             nullptr);
    DestroyMenu(menu);
    switch (cmd) {
    case 1: events_->OnTabBarCommand(id, TabCommand::Close); break;
    case 5: events_->OnTabBarCommand(id, TabCommand::CloseOthers); break;
    case 2: events_->OnTabBarCommand(id, TabCommand::Duplicate); break;
    case 3: events_->OnTabBarCommand(id, TabCommand::ToggleLock); break;
    case 4: events_->OnTabBarCommand(id, TabCommand::Reopen); break;
    default: break;
    }
}

LRESULT TabBar::Handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd_, &ps);
        {
            BufferedPaint bp(dc, ps.rcPaint);  // 描き直しが必要な範囲だけ
            Paint(bp.dc(), ps.rcPaint);
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_SIZE:
        Layout(LOWORD(lp));
        EnsureActiveVisible();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        POINT pt = PointFromLParam(lp);
        if (!tracking_) {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd_, 0};
            tracking_ = TrackMouseEvent(&tme) != FALSE;
        }
        if (dragIndex_ >= 0 && GetCapture() == hwnd_) {
            bool started = !dragging_ && (std::abs(pt.x - dragStart_.x) > S(kDragThreshold) ||
                                          std::abs(pt.y - dragStart_.y) > S(kDragThreshold));
            if (started) dragging_ = true;
            if (dragging_) {
                const RECT before = dropIndicator_;
                dropIndex_ = InsertIndexAt(pt, &dropIndicator_);
                UpdateDragScroll(pt);  // 1 段の表示で、表示範囲の端に近づけたらスクロールする
                // 挿入位置の線が動いたときだけ描き直す
                if (started || !EqualRect(&before, &dropIndicator_)) InvalidateRect(hwnd_, nullptr, FALSE);
            }
            return 0;
        }
        SetHover(HitTest(pt));
        return 0;
    }
    case WM_MOUSELEAVE:
        tracking_ = false;
        SetHover(Hit());
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt = PointFromLParam(lp);
        Hit h = HitTest(pt);
        pressed_ = h;
        if (h.part == Part::None) return 0;
        if (h.part == Part::List) {
            pressed_ = Hit();
            ShowTabList();
            return 0;
        }
        SetCapture(hwnd_);
        if (h.part == Part::ScrollLeft || h.part == Part::ScrollRight) {
            // 押したらすぐ動かし、押し続けたら繰り返す
            repeatDir_ = h.part == Part::ScrollLeft ? -1 : 1;
            ScrollStep(repeatDir_);
            SetTimer(hwnd_, kTimerRepeat, kRepeatDelayMs, nullptr);
            return 0;
        }
        if (h.part == Part::Tab) {
            dragIndex_ = h.index;
            dragStart_ = pt;
            dragging_ = false;
            uint32_t id = items_[static_cast<size_t>(h.index)].id;
            events_->OnTabBarSelect(id);
            EnsureVisible(IndexOf(id));  // 一部が隠れたタブをクリックしたときは、全部見える位置まで動かす
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        POINT pt = PointFromLParam(lp);
        // ReleaseCapture で状態が消えるため、先に控えておく
        bool dragging = dragging_;
        int dragIndex = dragIndex_;
        size_t dropIndex = dropIndex_;
        Hit pressed = pressed_;
        StopRepeat();
        StopDragScroll();
        if (GetCapture() == hwnd_) ReleaseCapture();
        dragging_ = false;
        dragIndex_ = -1;
        pressed_ = Hit();
        Hit h = HitTest(pt);
        if (dragging && dragIndex >= 0 && static_cast<size_t>(dragIndex) < items_.size()) {
            uint32_t id = items_[static_cast<size_t>(dragIndex)].id;
            events_->OnTabBarMove(id, dropIndex);
        } else if (pressed.part == Part::Close && h == pressed) {
            events_->OnTabBarClose(items_[static_cast<size_t>(h.index)].id);
        } else if (pressed.part == Part::Plus && h.part == Part::Plus) {
            events_->OnTabBarNewTab();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        if (dragging_) InvalidateRect(hwnd_, nullptr, FALSE);
        dragging_ = false;
        dragIndex_ = -1;
        pressed_ = Hit();
        StopRepeat();
        StopDragScroll();
        return 0;
    case WM_TIMER:
        if (wp == kTimerRepeat) {
            // 「‹」「›」を押し続けている間は繰り返す（ボタンからマウスが外れている間は動かさない）
            if (repeatDir_ != 0 && GetCapture() == hwnd_) {
                POINT pt;
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                Part part = HitTest(pt).part;
                if ((repeatDir_ < 0 && part == Part::ScrollLeft) || (repeatDir_ > 0 && part == Part::ScrollRight)) {
                    ScrollStep(repeatDir_);
                }
                SetTimer(hwnd_, kTimerRepeat, kRepeatIntervalMs, nullptr);
            } else {
                StopRepeat();
            }
            return 0;
        }
        if (wp == kTimerDragScroll) {
            if (dragging_ && dragScrollDir_ != 0 && Scrollable()) {
                ScrollTo(scrollX_ + dragScrollDir_ * S(kDragScrollStep));
                dropIndex_ = InsertIndexAt(dragPt_, &dropIndicator_);
                InvalidateRect(hwnd_, nullptr, FALSE);
            } else {
                StopDragScroll();
            }
            return 0;
        }
        break;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL: {
        // 1 段の表示でタブが収まらないとき：左右にスクロールする（奥に回すと左、手前に回すと右。横ホイールは倒した方向）
        if (!Scrollable()) break;
        int amount = MulDiv(GET_WHEEL_DELTA_WPARAM(wp), S(kWheelStep), WHEEL_DELTA);
        ScrollTo(scrollX_ + (msg == WM_MOUSEWHEEL ? -amount : amount));
        return 0;
    }
    case WM_MBUTTONUP: {
        POINT pt = PointFromLParam(lp);
        Hit h = HitTest(pt);
        if ((h.part == Part::Tab || h.part == Part::Close) && h.index >= 0) {
            events_->OnTabBarClose(items_[static_cast<size_t>(h.index)].id);
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt = PointFromLParam(lp);
        Hit h = HitTest(pt);
        if (h.index >= 0) {
            POINT sp = pt;
            ClientToScreen(hwnd_, &sp);
            ShowContextMenu(h.index, sp);
        }
        return 0;
    }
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
    case WM_NOTIFY: {
        auto* hdr = reinterpret_cast<NMHDR*>(lp);
        if (hdr->hwndFrom == tooltip_ && hdr->code == TTN_GETDISPINFOW) {
            auto* di = reinterpret_cast<NMTTDISPINFOW*>(lp);
            size_t i = static_cast<size_t>(di->hdr.idFrom);
            if (di->hdr.idFrom == kToolScrollLeft) {
                di->lpszText = const_cast<wchar_t*>(L"左へスクロール");
            } else if (di->hdr.idFrom == kToolScrollRight) {
                di->lpszText = const_cast<wchar_t*>(L"右へスクロール");
            } else if (di->hdr.idFrom == kToolList) {
                di->lpszText = const_cast<wchar_t*>(L"タブの一覧");
            } else {
                di->lpszText = const_cast<wchar_t*>(i < items_.size() ? items_[i].tooltip.c_str() : L"");
            }
            SendMessageW(tooltip_, TTM_SETMAXTIPWIDTH, 0, S(600));
            return 0;
        }
        break;
    }
    default:
        break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---- UI Automation ----
std::vector<UiaNode> TabBar::UiaChildren(const UiaNode& node) const {
    std::vector<UiaNode> c;
    if (node.IsRoot()) {
        for (size_t i = 0; i < items_.size(); ++i) c.push_back(UiaNode{kUiaTab, static_cast<int>(i)});
        c.push_back(UiaNode{kUiaPlus, 0});
        if (Scrollable()) {
            c.push_back(UiaNode{kUiaScrollLeft, 0});
            c.push_back(UiaNode{kUiaScrollRight, 0});
            c.push_back(UiaNode{kUiaList, 0});
        }
    } else if (node.kind == kUiaTab && UiaValid(UiaNode{kUiaClose, node.index})) {
        c.push_back(UiaNode{kUiaClose, node.index});  // ロック中のタブには閉じるボタンがない
    }
    return c;
}

UiaNode TabBar::UiaParent(const UiaNode& node) const {
    if (node.kind == kUiaClose) return UiaNode{kUiaTab, node.index};
    return UiaNode{};
}

bool TabBar::UiaValid(const UiaNode& node) const {
    bool inRange = node.index >= 0 && static_cast<size_t>(node.index) < items_.size();
    switch (node.kind) {
    case 0: return true;
    case kUiaTab: return inRange;
    case kUiaClose: return inRange && !items_[static_cast<size_t>(node.index)].locked;
    case kUiaPlus: return true;
    case kUiaScrollLeft:
    case kUiaScrollRight:
    case kUiaList: return Scrollable();  // 1 段の表示でタブが収まらないときだけ
    default: return false;
    }
}

long TabBar::UiaControlType(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return UIA_TabControlTypeId;
    case kUiaTab: return UIA_TabItemControlTypeId;
    default: return UIA_ButtonControlTypeId;
    }
}

std::wstring TabBar::UiaName(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return L"タブ";
    case kUiaTab: return items_[static_cast<size_t>(node.index)].title;
    case kUiaClose: return L"閉じる";
    case kUiaScrollLeft: return L"左へスクロール";
    case kUiaScrollRight: return L"右へスクロール";
    case kUiaList: return L"タブの一覧";
    default: return L"新しいタブ";
    }
}

std::wstring TabBar::UiaAutomationId(const UiaNode& node) const {
    switch (node.kind) {
    case 0: return L"TabBar";
    case kUiaTab: return le::Fmt(L"Tab_%d", node.index);
    case kUiaClose: return le::Fmt(L"TabClose_%d", node.index);
    case kUiaScrollLeft: return L"TabScrollLeft";
    case kUiaScrollRight: return L"TabScrollRight";
    case kUiaList: return L"TabListButton";
    default: return L"NewTabButton";
    }
}

std::wstring TabBar::UiaItemStatus(const UiaNode& node) const {
    if (node.kind != kUiaTab) return std::wstring();
    return StatusText(items_[static_cast<size_t>(node.index)]);
}

RECT TabBar::UiaBounds(const UiaNode& node) const {
    size_t i = static_cast<size_t>(node.index);
    switch (node.kind) {
    case kUiaTab: return VisibleTabRect(i);  // 1 段の表示で表示範囲の外にあるタブは空（画面外）
    case kUiaClose: {
        if (i >= rects_.size()) return RECT{};
        RECT cr = CloseRect(rects_[i]);
        if (!Scrollable()) return cr;
        RECT r{};
        return IntersectRect(&r, &cr, &stripRect_) ? r : RECT{};
    }
    case kUiaPlus: return plusRect_;
    case kUiaScrollLeft: return scrollLeftRect_;
    case kUiaScrollRight: return scrollRightRect_;
    case kUiaList: return listRect_;
    default: return RECT{};
    }
}

UiaNode TabBar::UiaHitTest(POINT clientPt) const {
    Hit h = HitTest(clientPt);
    switch (h.part) {
    case Part::Tab: return UiaNode{kUiaTab, h.index};
    case Part::Close: return UiaNode{kUiaClose, h.index};
    case Part::Plus: return UiaNode{kUiaPlus, 0};
    case Part::ScrollLeft: return UiaNode{kUiaScrollLeft, 0};
    case Part::ScrollRight: return UiaNode{kUiaScrollRight, 0};
    case Part::List: return UiaNode{kUiaList, 0};
    default: return UiaNode{};
    }
}

bool TabBar::UiaCanInvoke(const UiaNode& node) const {
    return node.kind == kUiaClose || node.kind == kUiaPlus || node.kind == kUiaScrollLeft ||
           node.kind == kUiaScrollRight || node.kind == kUiaList;
}

bool TabBar::UiaSelectable(const UiaNode& node) const { return node.kind == kUiaTab; }

bool TabBar::UiaSelected(const UiaNode& node) const {
    return node.kind == kUiaTab && items_[static_cast<size_t>(node.index)].id == activeId_;
}

void TabBar::OnUiaAction(int kind, int action, int index) {
    if (!UiaValid(UiaNode{kind, index})) return;
    if (kind == kUiaTab && action == kUiaActionSelect) {
        events_->OnTabBarSelect(items_[static_cast<size_t>(index)].id);
        EnsureVisible(index);
    } else if (kind == kUiaClose && action == kUiaActionInvoke) {
        events_->OnTabBarClose(items_[static_cast<size_t>(index)].id);
    } else if (kind == kUiaPlus && action == kUiaActionInvoke) {
        events_->OnTabBarNewTab();
    } else if ((kind == kUiaScrollLeft || kind == kUiaScrollRight) && action == kUiaActionInvoke) {
        ScrollStep(kind == kUiaScrollLeft ? -1 : 1);
    } else if (kind == kUiaList && action == kUiaActionInvoke) {
        ShowTabList();
    }
}
