// LightExplorer: プロセス参照（SetProcessReference）
#include "ProcessReference.h"

namespace {
// SetProcessReference は shcore.dll にある（shlwapi.h で宣言。Windows 8 以降）。インポート ライブラリに頼らず、
// DLL から名前で探して呼ぶ（shcore.dll → shlwapi.dll の順）
using SetProcessReferenceFn = void(WINAPI*)(IUnknown*);
SetProcessReferenceFn GetSetProcessReference() {
    static SetProcessReferenceFn fn = [] {
        const wchar_t* const dlls[] = {L"shcore.dll", L"shlwapi.dll"};
        for (const wchar_t* dll : dlls) {
            HMODULE mod = GetModuleHandleW(dll);
            if (!mod) mod = LoadLibraryExW(dll, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!mod) continue;
            if (auto p = reinterpret_cast<SetProcessReferenceFn>(GetProcAddress(mod, "SetProcessReference"))) return p;
        }
        return static_cast<SetProcessReferenceFn>(nullptr);
    }();
    return fn;
}
// 終了時、進捗や確認の画面が出ていない状態がこれだけ続いたら、参照が残っていても待つのをやめる
const ULONGLONG kNoWindowGraceMs = 5000;

BOOL CALLBACK FindVisibleWindowProc(HWND hwnd, LPARAM lp) {
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(hwnd)) return TRUE;
    wchar_t cls[64] = {};
    GetClassNameW(hwnd, cls, 64);
    if (lstrcmpiW(cls, L"tooltips_class32") == 0) return TRUE;
    *reinterpret_cast<bool*>(lp) = true;
    return FALSE;
}

// 自分のプロセスの、表示中の最上位の窓があるか（メイン ウィンドウを閉じた後なので、あればコピー等の進捗・確認の画面）
bool HasVisibleWindow() {
    bool found = false;
    EnumWindows(FindVisibleWindowProc, reinterpret_cast<LPARAM>(&found));
    return found;
}
}  // namespace

ProcessReference::ProcessReference() { done_ = CreateEventW(nullptr, TRUE, FALSE, nullptr); }

ProcessReference::~ProcessReference() {
    if (registered_) {
        if (auto fn = GetSetProcessReference()) fn(nullptr);
    }
    if (done_) CloseHandle(done_);
}

void ProcessReference::Register() {
    auto fn = GetSetProcessReference();
    if (!fn) {
        // 見つからない場合は従来どおり（コピー中は本体を操作できない）で動かす
        LE_LOG_WARN(L"App", L"SetProcessReference が見つかりません（コピー中は本体を操作できません）");
        return;
    }
    fn(this);
    registered_ = true;
    LE_LOG_INFO(L"App", L"プロセス参照を登録しました（コピー等を別スレッドで実行）");
}

void ProcessReference::ReleaseAndWait() {
    if (released_) return;
    released_ = true;
    ULONG remaining = Release();
    if (remaining != 0 && done_) {
        LE_LOG_INFO(L"App", L"実行中のファイル操作（コピー等）の完了を待って終了します（残りの参照 %lu）", remaining);
        // 進捗ダイアログ等が動けるように、メッセージを処理しながら待つ。
        // ただし、進捗や確認の画面が出ていない状態が続いたら待つのをやめる。Windows の部品がプロセス参照を持ったまま、
        // ネットワークの応答待ちなどで止まっていることがあり、その場合は参照が 0 にならず、いつまでも終わらないため
        bool finished = false;
        ULONGLONG noWindowSince = 0;
        for (;;) {
            DWORD r = MsgWaitForMultipleObjects(1, &done_, FALSE, 500, QS_ALLINPUT);
            if (r == WAIT_OBJECT_0) {
                finished = true;  // 参照が 0 になった
                break;
            }
            if (r == WAIT_OBJECT_0 + 1) {
                MSG msg;
                while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
                    if (msg.message == WM_QUIT) continue;  // ここでは終了の合図は既に受け取っている
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
            } else if (r != WAIT_TIMEOUT) {
                break;  // 待てない
            }
            if (HasVisibleWindow()) {
                noWindowSince = 0;
                continue;
            }
            ULONGLONG now = GetTickCount64();
            if (noWindowSince == 0) {
                noWindowSince = now;
            } else if (now - noWindowSince >= kNoWindowGraceMs) {
                break;
            }
        }
        if (finished) {
            LE_LOG_INFO(L"App", L"ファイル操作が終わりました");
        } else {
            LE_LOG_WARN(L"App", L"進捗の画面が出ていないため、待つのをやめて終了します（残りの参照 %ld）", ref_);
        }
    }
    if (registered_) {
        if (auto fn = GetSetProcessReference()) fn(nullptr);
        registered_ = false;
    }
}

STDMETHODIMP ProcessReference::QueryInterface(REFIID riid, void** ppv) {
    if (!ppv) return E_POINTER;
    if (riid == IID_IUnknown) {
        *ppv = static_cast<IUnknown*>(this);
        AddRef();
        return S_OK;
    }
    *ppv = nullptr;
    return E_NOINTERFACE;
}

STDMETHODIMP_(ULONG) ProcessReference::AddRef() { return static_cast<ULONG>(InterlockedIncrement(&ref_)); }

STDMETHODIMP_(ULONG) ProcessReference::Release() {
    LONG r = InterlockedDecrement(&ref_);
    if (r == 0 && done_) SetEvent(done_);  // 寿命は wWinMain が管理するので delete しない
    return static_cast<ULONG>(r < 0 ? 0 : r);
}
