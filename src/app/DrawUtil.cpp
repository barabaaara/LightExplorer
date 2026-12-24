// LightExplorer: 描画の共通処理（角を丸めた四角形。設計書 3.4。接続できないタブの×印。設計書 3.3）
// GDI の RoundRect は角がギザギザになるため、角の画素だけ、円の内側に入る割合で背景の色と混ぜて描く。
// ブラシやペンを作らない（GDI オブジェクトを増やさない）。
#include "AppCommon.h"

#include <cmath>

namespace {

// 3 つの色を重みで混ぜる（重みの合計は 1）
COLORREF Mix(COLORREF a, double wa, COLORREF b, double wb, COLORREF c, double wc) {
    auto ch = [&](int x, int y, int z) { return static_cast<int>(x * wa + y * wb + z * wc + 0.5); };
    return RGB(ch(GetRValue(a), GetRValue(b), GetRValue(c)), ch(GetGValue(a), GetGValue(b), GetGValue(c)),
               ch(GetBValue(a), GetBValue(b), GetBValue(c)));
}

// framed：1 画素の枠を付ける（border の色）。inside：内側の色。outer：角の外側（下にある背景）の色
void PaintRounded(HDC dc, const RECT& rc, int radius, bool framed, COLORREF border, COLORREF inside, COLORREF outer) {
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return;
    int r = std::min(radius, std::min(w, h) / 2);
    if (r <= 1) {
        if (framed) {
            FillSolid(dc, rc, border);
            FillSolid(dc, RECT{rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1}, inside);
        } else {
            FillSolid(dc, rc, inside);
        }
        return;
    }
    // 角以外（十字の形）
    if (framed) {
        FillSolid(dc, RECT{rc.left + r, rc.top, rc.right - r, rc.bottom}, border);
        FillSolid(dc, RECT{rc.left, rc.top + r, rc.right, rc.bottom - r}, border);
        FillSolid(dc, RECT{rc.left + r, rc.top + 1, rc.right - r, rc.bottom - 1}, inside);
        FillSolid(dc, RECT{rc.left + 1, rc.top + r, rc.right - 1, rc.bottom - r}, inside);
    } else {
        FillSolid(dc, RECT{rc.left + r, rc.top, rc.right - r, rc.bottom}, inside);
        FillSolid(dc, RECT{rc.left, rc.top + r, rc.right, rc.bottom - r}, inside);
    }
    // 左上の角の 1 画素ごとの色を求め（1 画素を 4×4 に分けて、円の内側に入る割合を数える）、4 つの角に反転して使う
    const double R = r, Rin = r - 1.0;
    std::vector<COLORREF> corner(static_cast<size_t>(r) * static_cast<size_t>(r));
    for (int y = 0; y < r; ++y) {
        for (int x = 0; x < r; ++x) {
            int inOuter = 0, inInner = 0;
            for (int sy = 0; sy < 4; ++sy) {
                for (int sx = 0; sx < 4; ++sx) {
                    double px = x + (sx + 0.5) / 4.0 - R, py = y + (sy + 0.5) / 4.0 - R;
                    double d2 = px * px + py * py;
                    if (d2 <= R * R) {
                        ++inOuter;
                        if (d2 <= Rin * Rin) ++inInner;
                    }
                }
            }
            double wOuter = (16 - inOuter) / 16.0;
            corner[static_cast<size_t>(y) * r + x] =
                framed ? Mix(outer, wOuter, border, (inOuter - inInner) / 16.0, inside, inInner / 16.0)
                       : Mix(outer, wOuter, inside, inOuter / 16.0, inside, 0);
        }
    }
    for (int y = 0; y < r; ++y) {
        for (int x = 0; x < r; ++x) {
            COLORREF c = corner[static_cast<size_t>(y) * r + x];
            SetPixelV(dc, rc.left + x, rc.top + y, c);
            SetPixelV(dc, rc.right - 1 - x, rc.top + y, c);
            SetPixelV(dc, rc.left + x, rc.bottom - 1 - y, c);
            SetPixelV(dc, rc.right - 1 - x, rc.bottom - 1 - y, c);
        }
    }
}

}  // namespace

void FillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF outer) {
    PaintRounded(dc, rc, radius, false, fill, fill, outer);
}

void FrameRoundRect(HDC dc, const RECT& rc, int radius, COLORREF border, COLORREF inside, COLORREF outer) {
    PaintRounded(dc, rc, radius, true, border, inside, outer);
}

void DrawErrorBadge(HDC dc, const RECT& rc, COLORREF fill, COLORREF mark, COLORREF outer) {
    int n = std::min(rc.right - rc.left, rc.bottom - rc.top);
    if (n <= 0) return;
    // 1 画素を 4×4 に分け、丸の外・丸（×以外）・×のどこに入るかを数えて色を混ぜる
    const double R = n / 2.0;
    const double L = R * 0.5;                        // ×の線の長さ（中心から端まで）
    const double halfT = std::max(1.25, R * 0.3) / 2;  // ×の線の太さの半分
    const double k = 0.70710678118654752;            // 1/√2
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            int out = 0, inFill = 0, inMark = 0;
            for (int sy = 0; sy < 4; ++sy) {
                for (int sx = 0; sx < 4; ++sx) {
                    double dx = x + (sx + 0.5) / 4.0 - R, dy = y + (sy + 0.5) / 4.0 - R;
                    if (dx * dx + dy * dy > R * R) {
                        ++out;
                        continue;
                    }
                    double a = std::abs(dx + dy) * k, b = std::abs(dx - dy) * k;  // 2 本の斜めの線の方向の成分
                    bool cross = (a <= L && b <= halfT) || (b <= L && a <= halfT);
                    if (cross) {
                        ++inMark;
                    } else {
                        ++inFill;
                    }
                }
            }
            SetPixelV(dc, rc.left + x, rc.top + y, Mix(outer, out / 16.0, fill, inFill / 16.0, mark, inMark / 16.0));
        }
    }
}
