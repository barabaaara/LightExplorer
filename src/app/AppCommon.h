// LightExplorer: アプリ共通ヘッダー
#pragma once

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#ifndef WINVER
#define WINVER 0x0A00
#endif
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <shldisp.h>
#include <exdispid.h>
#include <psapi.h>
#include <uxtheme.h>

#include <cstdlib>
#include <map>
#include <type_traits>

#include "../core/AddressHistory.h"
#include "../core/AsyncFileWriter.h"
#include "../core/ClipboardPolicy.h"
#include "../core/Connection.h"
#include "../core/ExplorerSettings.h"
#include "../core/IniFile.h"
#include "../core/Logger.h"
#include "../core/ResourceAdvisor.h"
#include "../core/Settings.h"
#include "../core/SettingsTransfer.h"
#include "../core/SetupPolicy.h"
#include "../core/StringUtil.h"
#include "../core/TabHistory.h"
#include "../core/TabModel.h"
#include "../core/ViewPoolPolicy.h"
#include "version.h"

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dbghelp.lib")
#endif

#ifndef DISPID_FILELISTENUMDONE
#define DISPID_FILELISTENUMDONE 201
#endif

extern HINSTANCE g_hInst;

// 版数（version.h で管理する）を、ワイド文字列にしたもの
#define LE_WIDEN2(s) L##s
#define LE_WIDEN(s) LE_WIDEN2(s)
#define LE_VERSION_TEXT LE_WIDEN(LE_VERSION_STRING)

// DShellFolderViewEvents（ファイル一覧の列挙完了などの通知）
static const IID kDIID_DShellFolderViewEvents = {0x62112AA2, 0xEBE4, 0x11cf, {0xA5, 0xFB, 0x00, 0x20, 0xAF, 0xE7, 0x29, 0x2D}};
// EP_NavPane（IExplorerBrowser のナビゲーション ウィンドウ）
static const GUID kEP_NavPane = {0xcb316b22, 0x25f7, 0x42b8, {0x8a, 0x09, 0x54, 0x0d, 0x23, 0xa4, 0x3c, 0x2f}};

// 「PC」の解析名
static const wchar_t kPcParsingName[] = L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}";

// 自アプリのウィンドウ メッセージ
enum : UINT {
    WM_APP_RESOLVED = WM_APP + 1,   // ネットワーク上の場所の解析結果（LPARAM: ResolveResult*）
    WM_APP_LOCKED_NAV,              // ロック中のタブでの移動（WPARAM: タブ ID、LPARAM: PIDL）
    WM_APP_STARTUP_NOTICE,          // 起動後に表示するメッセージ
    WM_APP_CONNECTION,              // 接続の確認の結果（LPARAM: ConnectionCheckResult*）
};

// タイマー
enum : UINT_PTR {
    kTimerSaveSession = 1,  // タブ情報の保存の予約（1 秒）
    kTimerLoading = 2,      // 読み込み中の表示（0.3 秒）
    kTimerResource = 3,     // 資源の記録（1 時間ごと）
    kTimerResourceCheck = 4,  // 資源の確認（再起動のおすすめ。既定 10 分ごと）
    kTimerConnection = 5,     // 接続の確認（接続できないタブの×印。起動の 3 秒後、その後は既定 60 秒ごと）
    kTimerSaveHistory = 6,    // 戻る/進む履歴の保存（変化の 3 秒後。RST-07）
    kTimerExplorerSettings = 7,  // Windows のエクスプローラーの設定が変わったかの確認（0.2 秒後に 1 回。LST-05）
};

// Segoe MDL2 Assets の記号
namespace Glyph {
const wchar_t Back = 0xE72B;
const wchar_t Forward = 0xE72A;
const wchar_t Up = 0xE74A;
const wchar_t Refresh = 0xE72C;
const wchar_t More = 0xE712;
const wchar_t Lock = 0xE72E;
const wchar_t Close = 0xE711;
const wchar_t Add = 0xE710;
const wchar_t ChevronRight = 0xE76C;
const wchar_t ChevronLeft = 0xE76B;
const wchar_t ChevronDown = 0xE70D;
const wchar_t Search = 0xE721;
}  // namespace Glyph

inline int ScaleBy(int px, UINT dpi) { return MulDiv(px, static_cast<int>(dpi), 96); }

// キーを押しているか（今処理しているメッセージの時点）
inline bool IsKeyDown(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

// マウスのメッセージの LPARAM の座標
inline POINT PointFromLParam(LPARAM lp) { return POINT{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}; }

// ---- ウィンドウの作成 ----
// CreateWindowExW に渡すコントロール ID
inline HMENU ControlId(int id) { return reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)); }

// ウィンドウ クラスを登録する（カーソルは矢印。background が nullptr なら、背景は WM_PAINT で塗る）
inline ATOM RegisterSimpleClass(const wchar_t* name, WNDPROC proc, HBRUSH background = nullptr, UINT style = 0) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = style;
    wc.lpfnWndProc = proc;
    wc.hInstance = g_hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = background;
    wc.lpszClassName = name;
    return RegisterClassExW(&wc);
}

// ウィンドウ プロシージャで、そのウィンドウを受け持つオブジェクトを得る。CreateWindowExW の最後の引数に渡した T* を
// WM_NCCREATE でウィンドウに覚えさせ、その後はそれを返す（WM_NCCREATE より前のメッセージでは nullptr）
template <class T>
T* WindowSelf(HWND hwnd, UINT msg, LPARAM lp) {
    if (msg != WM_NCCREATE) return reinterpret_cast<T*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    T* self = static_cast<T*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    return self;
}

// ---- 最小限の COM スマートポインタ ----
template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ComPtr(const ComPtr& o) : p_(o.p_) { if (p_) p_->AddRef(); }
    ComPtr(ComPtr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    ~ComPtr() { reset(); }
    ComPtr& operator=(ComPtr o) noexcept { std::swap(p_, o.p_); return *this; }
    T* operator->() const { return p_; }
    T* get() const { return p_; }
    T** put() { reset(); return &p_; }
    void** put_void() { reset(); return reinterpret_cast<void**>(&p_); }
    void reset() { if (p_) { T* t = p_; p_ = nullptr; t->Release(); } }
    explicit operator bool() const { return p_ != nullptr; }
    template <class U>
    HRESULT As(ComPtr<U>& out) const { return p_ ? p_->QueryInterface(__uuidof(U), out.put_void()) : E_POINTER; }
private:
    T* p_ = nullptr;
};

// ---- PIDL（CoTaskMemFree で解放する） ----
struct PidlDeleter {
    void operator()(void* p) const { if (p) CoTaskMemFree(p); }
};
using PidlPtr = std::unique_ptr<std::remove_pointer<PIDLIST_ABSOLUTE>::type, PidlDeleter>;

// ---- GDI オブジェクト（DeleteObject で解放する） ----
struct GdiDeleter {
    void operator()(void* h) const { if (h) DeleteObject(static_cast<HGDIOBJ>(h)); }
};
using FontPtr = std::unique_ptr<std::remove_pointer<HFONT>::type, GdiDeleter>;

// SelectObject を元に戻すための補助
class SelectGuard {
public:
    SelectGuard(HDC dc, HGDIOBJ obj) : dc_(dc), old_(obj ? SelectObject(dc, obj) : nullptr) {}
    ~SelectGuard() { if (old_) SelectObject(dc_, old_); }
    SelectGuard(const SelectGuard&) = delete;
    SelectGuard& operator=(const SelectGuard&) = delete;
private:
    HDC dc_;
    HGDIOBJ old_;
};

// ちらつき防止の描画用（WM_PAINT の中で使う）
class BufferedPaint {
public:
    BufferedPaint(HDC target, const RECT& rc) : target_(target), rc_(rc) {
        mem_ = CreateCompatibleDC(target);
        bmp_ = CreateCompatibleBitmap(target, std::max<LONG>(1, rc.right - rc.left), std::max<LONG>(1, rc.bottom - rc.top));
        old_ = SelectObject(mem_, bmp_);
        SetWindowOrgEx(mem_, rc.left, rc.top, nullptr);
    }
    ~BufferedPaint() {
        BitBlt(target_, rc_.left, rc_.top, rc_.right - rc_.left, rc_.bottom - rc_.top, mem_, rc_.left, rc_.top, SRCCOPY);
        SelectObject(mem_, old_);
        DeleteObject(bmp_);
        DeleteDC(mem_);
    }
    HDC dc() const { return mem_; }
    BufferedPaint(const BufferedPaint&) = delete;
    BufferedPaint& operator=(const BufferedPaint&) = delete;
private:
    HDC target_;
    RECT rc_;
    HDC mem_ = nullptr;
    HBITMAP bmp_ = nullptr;
    HGDIOBJ old_ = nullptr;
};

// 単色で塗る（ブラシを作らない）
inline void FillSolid(HDC dc, const RECT& rc, COLORREF color) {
    COLORREF old = SetDCBrushColor(dc, color);
    FillRect(dc, &rc, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    SetDCBrushColor(dc, old);
}

inline COLORREF BlendColor(COLORREF a, COLORREF b, int percentB) {
    auto mix = [&](int x, int y) { return (x * (100 - percentB) + y * percentB) / 100; };
    return RGB(mix(GetRValue(a), GetRValue(b)), mix(GetGValue(a), GetGValue(b)), mix(GetBValue(a), GetBValue(b)));
}

// 記号（Segoe MDL2 Assets）を rc の上下の中央に描く。align は DT_CENTER か DT_LEFT（背景は塗らない。SetBkMode は呼び出し元で行う）
inline void DrawGlyph(HDC dc, HFONT font, wchar_t glyph, RECT rc, COLORREF color, UINT align = DT_CENTER) {
    SelectGuard g(dc, font);
    SetTextColor(dc, color);
    DrawTextW(dc, &glyph, 1, &rc, DT_SINGLELINE | DT_VCENTER | align | DT_NOPREFIX);
}

// 部品の文字の高さ（px。部品に設定されているフォント。分からなければ 0）
inline int FontHeightOf(HWND hwnd) {
    HDC dc = GetDC(hwnd);
    if (!dc) return 0;
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(hwnd, WM_GETFONT, 0, 0));
    TEXTMETRICW tm{};
    {
        SelectGuard g(dc, font ? static_cast<HGDIOBJ>(font) : GetStockObject(DEFAULT_GUI_FONT));
        GetTextMetricsW(dc, &tm);
    }
    ReleaseDC(hwnd, dc);
    return static_cast<int>(tm.tmHeight);
}

// 色の少し違う枠・区切りの線（背景の色 bg に、影の色を percent % 混ぜる）
inline COLORREF ShadeColor(COLORREF bg, int percent) { return BlendColor(bg, GetSysColor(COLOR_3DSHADOW), percent); }

inline std::wstring WindowText(HWND hwnd) {
    int len = GetWindowTextLengthW(hwnd);
    std::wstring s(static_cast<size_t>(len) + 1, L'\0');
    GetWindowTextW(hwnd, &s[0], len + 1);
    s.resize(static_cast<size_t>(len));
    return s;
}

// ダイアログのチェック ボックス・ラジオ ボタン
inline bool IsChecked(HWND dlg, int id) { return IsDlgButtonChecked(dlg, id) == BST_CHECKED; }
inline void SetChecked(HWND dlg, int id, bool checked) { CheckDlgButton(dlg, id, checked ? BST_CHECKED : BST_UNCHECKED); }

inline std::wstring ClassNameOf(HWND hwnd) {
    wchar_t buf[64] = {};
    GetClassNameW(hwnd, buf, 64);
    return buf;
}

// 角を丸めた四角形を、角を背景となめらかに混ぜて塗る（outer：角の外側＝下にある背景の色。DrawUtil.cpp）
void FillRoundRect(HDC dc, const RECT& rc, int radius, COLORREF fill, COLORREF outer);
// 角を丸めた 1 画素の枠と、その内側を描く
void FrameRoundRect(HDC dc, const RECT& rc, int radius, COLORREF border, COLORREF inside, COLORREF outer);
// 丸の中に×の印を描く（接続できないタブの印。rc は正方形。fill：丸の色、mark：×の色、outer：丸の外側の背景の色）
void DrawErrorBadge(HDC dc, const RECT& rc, COLORREF fill, COLORREF mark, COLORREF outer);
// 設定の色（0xRRGGBB。負の値は「既定」）を COLORREF にする（既定は CLR_INVALID）
inline COLORREF ToColorRef(int rgb) {
    return rgb < 0 ? CLR_INVALID : RGB((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

double NowMs();
