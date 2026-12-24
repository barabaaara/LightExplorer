// LightExplorer 試作（技術選定用）: 共通ヘッダー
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

#include <string>
#include <vector>
#include <memory>
#include <algorithm>
#include <utility>
#include <cstdarg>
#include <cwchar>
#include <cwctype>
#include <initializer_list>

#ifdef _MSC_VER
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "psapi.lib")
#pragma comment(lib, "uxtheme.lib")
#endif

#ifndef DISPID_FILELISTENUMDONE
#define DISPID_FILELISTENUMDONE 201
#endif
#ifndef EBO_NOBORDER
#define EBO_NOBORDER ((EXPLORER_BROWSER_OPTIONS)0x40)
#endif

// DShellFolderViewEvents（ファイル一覧の列挙完了などの通知）
static const IID kDIID_DShellFolderViewEvents =
    {0x62112AA2, 0xEBE4, 0x11cf, {0xA5, 0xFB, 0x00, 0x20, 0xAF, 0xE7, 0x29, 0x2D}};
// EP_NavPane（IExplorerBrowser 内蔵のナビゲーション ウィンドウ）
static const GUID kEP_NavPane =
    {0xcb316b22, 0x25f7, 0x42b8, {0x8a, 0x09, 0x54, 0x0d, 0x23, 0xa4, 0x3c, 0x2f}};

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
    HRESULT As(ComPtr<U>& out) const {
        return p_ ? p_->QueryInterface(__uuidof(U), out.put_void()) : E_POINTER;
    }
private:
    T* p_ = nullptr;
};

// ---- 設定（起動引数） ----
struct Config {
    bool frames = false;     // true: IExplorerBrowser 内蔵ナビゲーション ウィンドウ / false: 共有ツリー
    int cacheN = 3;          // 表示部品を保持するタブ数
    bool bench = false;      // 自動計測モード
    bool quick = false;      // 起動時間のみ計測して終了（ウォームアップ用）
    std::wstring outDir;     // 自動計測の結果の出力先
};

// ---- util.cpp ----
extern HINSTANCE g_hInst;

double NowMs();
double ElapsedSinceProcessStartMs();
std::wstring Fmt(const wchar_t* fmt, ...);
std::wstring ExeDir();
std::wstring ExePath();
std::wstring ResultsDir();
std::wstring FindPocDir();
void AppendText(const std::wstring& path, const std::wstring& text);
std::wstring Trim(const std::wstring& s);
std::wstring ExpandEnv(const std::wstring& s);

struct MemInfo {
    double privateWsMB = 0;   // プライベート ワーキング セット（タスクマネージャーの「メモリ」列に近い値）
    double workingSetMB = 0;  // ワーキング セット
    double commitMB = 0;      // コミット サイズ
};
MemInfo GetMemInfo();
std::wstring MemText(const MemInfo& m);
std::wstring EnvInfoText();
std::wstring NowText();

PIDLIST_ABSOLUTE ParseToPidl(const std::wstring& path);
std::wstring PidlDisplayName(PCIDLIST_ABSOLUTE pidl);
std::wstring PidlParsingName(PCIDLIST_ABSOLUTE pidl);

std::wstring BenchRoot();
void PrepareBenchFolders();
std::vector<std::wstring> LoadTabList(std::wstring* sourceDesc);

std::wstring ConfigLabel(const Config& c);
std::wstring ConfigFileTag(const Config& c);
