// LightExplorer: コピー等の進捗ダイアログを本体の前面に保つ
#include "ProgressDialogFront.h"
#include <atomic>

namespace ProgressDialogFront {
namespace {

const wchar_t kDialogClass[] = L"OperationStatusWindow";
const ULONGLONG kStuckMs = 700;      // 本体のメッセージ ループがこれ以上戻らなければ「固まった」とみなす
const DWORD kWatchIntervalMs = 200;  // 見張りの間隔
const DWORD kFrontIntervalMs = 50;   // 見張りの間隔（ダイアログが前面にある間。閉じたらすぐ気づけるように短くする）
const ULONGLONG kFrontGraceMs = 500;  // 前面でなくなってから閉じるまでがこの時間以内なら、前面にあるまま閉じたとみなす

HWND g_main = nullptr;
HWINEVENTHOOK g_hook = nullptr;
HANDLE g_thread = nullptr;
HANDLE g_stop = nullptr;
SRWLOCK g_lock = SRWLOCK_INIT;
std::vector<HWND> g_dialogs;            // 見つけた進捗ダイアログ（g_lock で保護）
std::atomic<ULONGLONG> g_busySince{0};  // メッセージの処理を始めた時刻（0 = メッセージ待ち）
std::atomic<bool> g_pending{false};     // 持ち主を付けていないダイアログがある
std::atomic<bool> g_closing{false};     // 本体を閉じた（もう持ち主を付けない）
std::atomic<bool> g_shownInWork{false};  // 本体のスレッドがメッセージを処理している途中に、ダイアログが表示された
HWND g_front = nullptr;                 // 前回の見張りで前面にあったダイアログ（見張りのスレッドだけが使う）
ULONGLONG g_frontAt = 0;                // g_front が最後に前面にあった時刻（同上）

bool MainIsStuck() {
    ULONGLONG since = g_busySince.load();
    return since != 0 && GetTickCount64() - since >= kStuckMs;
}

void SetOwner(HWND dialog, HWND owner) {
    SetWindowLongPtrW(dialog, GWLP_HWNDPARENT, reinterpret_cast<LONG_PTR>(owner));
}

std::vector<HWND> Snapshot() {
    AcquireSRWLockShared(&g_lock);
    std::vector<HWND> list = g_dialogs;
    ReleaseSRWLockShared(&g_lock);
    return list;
}

bool IsDialog(HWND hwnd) {
    if (!hwnd) return false;
    AcquireSRWLockShared(&g_lock);
    bool found = std::find(g_dialogs.begin(), g_dialogs.end(), hwnd) != g_dialogs.end();
    ReleaseSRWLockShared(&g_lock);
    return found;
}

bool IsOurProcess(HWND hwnd) {
    DWORD pid = 0;
    return hwnd && GetWindowThreadProcessId(hwnd, &pid) && pid == GetCurrentProcessId();
}

// 本体を前面に戻す（最小化しているときは、そのままにする）
void ReturnToMain(const wchar_t* reason) {
    if (g_closing || !IsWindowVisible(g_main) || IsIconic(g_main)) return;
    if (SetForegroundWindow(g_main)) {
        LE_LOG_INFO(L"App", L"本体を前面に戻しました（%ls）", reason);
    } else {
        LE_LOG_WARN(L"App", L"本体を前面に戻せません（%ls。前面の窓 %ls、本体の状態 %ls）", reason,
                    ClassNameOf(GetForegroundWindow()).c_str(), IsWindowEnabled(g_main) ? L"有効" : L"無効");
    }
}

// 持ち主のない表示中のダイアログに、持ち主として本体を付ける（メイン ウィンドウのスレッドで呼ぶ）
void OwnAll() {
    AcquireSRWLockExclusive(&g_lock);
    g_dialogs.erase(std::remove_if(g_dialogs.begin(), g_dialogs.end(), [](HWND h) { return !IsWindow(h); }),
                    g_dialogs.end());
    ReleaseSRWLockExclusive(&g_lock);
    for (HWND h : Snapshot()) {
        if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) continue;
        SetOwner(h, g_main);
        if (GetWindow(h, GW_OWNER) == g_main) {
            LE_LOG_INFO(L"App", L"進捗ダイアログを本体の前面に保つようにしました (%p)", static_cast<void*>(h));
        } else {
            LE_LOG_WARN(L"App", L"進捗ダイアログの持ち主を本体にできません (エラー %lu)", GetLastError());
        }
    }
}

void Track(HWND hwnd) {
    if (!g_main || hwnd == g_main || !IsWindow(hwnd)) return;
    if (GetAncestor(hwnd, GA_PARENT) != GetDesktopWindow()) return;  // 最上位の窓だけ
    if (ClassNameOf(hwnd) != kDialogClass) return;
    AcquireSRWLockExclusive(&g_lock);
    if (std::find(g_dialogs.begin(), g_dialogs.end(), hwnd) == g_dialogs.end()) g_dialogs.push_back(hwnd);
    ReleaseSRWLockExclusive(&g_lock);
    if (g_closing) return;
    if (g_busySince != 0) g_shownInWork = true;
    if (MainIsStuck()) {
        g_pending = true;  // 本体が固まっている間は付けない（メッセージ ループが戻ったら付ける）
    } else {
        OwnAll();
    }
}

// 自分のプロセスの窓が表示されたときに、メイン ウィンドウのスレッドで呼ばれる
void CALLBACK OnWinEvent(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject, LONG idChild, DWORD, DWORD) {
    if (event != EVENT_OBJECT_SHOW || idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) return;
    Track(hwnd);
}

// 前面にあったダイアログが閉じて、ほかのアプリが前面に出ていたら、本体を前面に戻す（見張りのスレッドで呼ぶ）。
// ダイアログが残っていれば、利用者がほかのアプリに切り替えたということなので、何もしない
void CheckFront() {
    HWND front = GetForegroundWindow();
    if (IsDialog(front)) {
        g_front = front;
        g_frontAt = GetTickCount64();
        return;
    }
    if (!g_front) return;
    bool closed = !IsWindowVisible(g_front);
    if (!closed && GetTickCount64() - g_frontAt < kFrontGraceMs) return;  // この後すぐ閉じるかもしれない
    g_front = nullptr;
    if (closed && !IsOurProcess(front)) ReturnToMain(L"進捗ダイアログが閉じて、ほかのアプリが前面に出たため");
}

// 見張りのスレッド: 本体が固まったら、ダイアログの持ち主を外す（ダイアログを操作できるようにする）。
// あわせて、ダイアログが閉じた後に本体が前面に戻っているかを確かめる
DWORD WINAPI WatchProc(void*) {
    while (WaitForSingleObject(g_stop, g_front ? kFrontIntervalMs : kWatchIntervalMs) == WAIT_TIMEOUT) {
        CheckFront();
        if (!MainIsStuck()) continue;
        int detached = 0;
        for (HWND h : Snapshot()) {
            if (IsWindow(h) && GetWindow(h, GW_OWNER) == g_main) {
                SetOwner(h, nullptr);
                ++detached;
            }
        }
        if (detached > 0) {
            g_pending = true;
            LE_LOG_INFO(L"App", L"本体が応答しないため、進捗ダイアログを本体から切り離しました（%d 個）", detached);
        }
    }
    return 0;
}

}  // namespace

void Start(HWND mainWindow) {
    if (g_hook || !mainWindow) return;
    g_main = mainWindow;
    g_hook = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, OnWinEvent, GetCurrentProcessId(), 0,
                             WINEVENT_OUTOFCONTEXT);
    if (!g_hook) LE_LOG_WARN(L"App", L"進捗ダイアログの見張りを始められません (エラー %lu)", GetLastError());
    g_stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (g_stop) g_thread = CreateThread(nullptr, 0, WatchProc, nullptr, 0, nullptr);
    if (!g_thread) LE_LOG_WARN(L"App", L"本体の応答の見張りを始められません (エラー %lu)", GetLastError());
}

void OnLoopIdle() {
    g_busySince = 0;
    if (g_closing || !g_main) return;
    bool own = g_pending.exchange(false);
    bool back = g_shownInWork.exchange(false);
    if (own) OwnAll();
    // 本体のスレッドで動いていた操作が終わった: ダイアログはこの後すぐ閉じるため、前面にある間に本体へ切り替えておく
    // （閉じた後だと、Windows がほかのアプリを前面に出すことがある）
    if (back && IsDialog(GetForegroundWindow())) ReturnToMain(L"ファイル操作が終わったため");
}

void OnLoopMessage() { g_busySince = GetTickCount64(); }

void DetachAll() {
    g_closing = true;
    for (HWND h : Snapshot()) {
        if (IsWindow(h) && GetWindow(h, GW_OWNER) == g_main) SetOwner(h, nullptr);
    }
}

void Stop() {
    if (g_thread) {
        SetEvent(g_stop);
        if (WaitForSingleObject(g_thread, 2000) == WAIT_OBJECT_0) {
            CloseHandle(g_thread);
            CloseHandle(g_stop);
        } else {
            // 見張りのスレッドが終わらない場合は、使用中のハンドルを閉じない（プロセスの終了時に片付く）
            LE_LOG_WARN(L"App", L"本体の応答の見張りを止められません");
        }
        g_thread = nullptr;
        g_stop = nullptr;
    } else if (g_stop) {
        CloseHandle(g_stop);
        g_stop = nullptr;
    }
    if (g_hook) {
        UnhookWinEvent(g_hook);
        g_hook = nullptr;
    }
    DetachAll();
    AcquireSRWLockExclusive(&g_lock);
    g_dialogs.clear();
    ReleaseSRWLockExclusive(&g_lock);
    g_main = nullptr;
}

}  // namespace ProgressDialogFront
