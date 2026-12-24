// LightExplorer: 多重起動の防止と、起動中のウィンドウへの引数の受け渡し
#include "SingleInstance.h"

namespace {
const wchar_t kPropName[] = L"LightExplorer.InstanceKey";
const wchar_t kMainClass[] = L"LightExplorer.Main";

std::wstring MutexName(const std::wstring& key) { return L"Local\\LightExplorer." + key; }

// 識別子を 32 ビットの値にして、ウィンドウのプロパティに入れる
HANDLE KeyValue(const std::wstring& key) {
    unsigned long v = 2166136261u;
    for (wchar_t c : key) {
        v ^= static_cast<unsigned long>(c);
        v *= 16777619u;
    }
    if (v == 0) v = 1;
    return reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(v));
}

struct FindContext {
    HANDLE value;
    HWND found;
};

BOOL CALLBACK FindProc(HWND hwnd, LPARAM lp) {
    auto* ctx = reinterpret_cast<FindContext*>(lp);
    if (ClassNameOf(hwnd) == kMainClass && GetPropW(hwnd, kPropName) == ctx->value) {
        ctx->found = hwnd;
        return FALSE;
    }
    return TRUE;
}
}  // namespace

SingleInstance::SingleInstance(const std::wstring& key) {
    mutex_ = CreateMutexW(nullptr, FALSE, MutexName(key).c_str());
    first_ = mutex_ != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
}

SingleInstance::~SingleInstance() { Release(); }

void SingleInstance::Release() {
    if (mutex_) {
        CloseHandle(mutex_);
        mutex_ = nullptr;
    }
}

bool SingleInstance::IsRunning(const std::wstring& key) {
    HANDLE h = OpenMutexW(SYNCHRONIZE, FALSE, MutexName(key).c_str());
    if (!h) return false;
    CloseHandle(h);
    return true;
}

bool SingleInstance::Forward(const std::wstring& key, const std::wstring& path) {
    FindContext ctx{KeyValue(key), nullptr};
    // 起動直後でウィンドウがまだない場合に備えて、少し待ちながら探す
    for (int i = 0; i < 20 && !ctx.found; ++i) {
        EnumWindows(FindProc, reinterpret_cast<LPARAM>(&ctx));
        if (!ctx.found) Sleep(100);
    }
    if (!ctx.found) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(ctx.found, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT cds{};
    cds.dwData = kCopyDataId;
    cds.cbData = static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t));
    cds.lpData = const_cast<wchar_t*>(path.c_str());
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(ctx.found, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 5000,
                               &result) != 0;
}

void SingleInstance::MarkWindow(HWND hwnd, const std::wstring& key) { SetPropW(hwnd, kPropName, KeyValue(key)); }

void SingleInstance::UnmarkWindow(HWND hwnd) { RemovePropW(hwnd, kPropName); }
