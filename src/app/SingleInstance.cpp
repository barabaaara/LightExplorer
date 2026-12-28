// LightExplorer: 多重起動の防止、起動中のウィンドウの検索と引数の受け渡し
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

BOOL CALLBACK CollectProc(HWND hwnd, LPARAM lp) {
    if (ClassNameOf(hwnd) == kMainClass) reinterpret_cast<std::vector<HWND>*>(lp)->push_back(hwnd);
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

std::vector<HWND> SingleInstance::AllMainWindows() {
    std::vector<HWND> windows;
    EnumWindows(CollectProc, reinterpret_cast<LPARAM>(&windows));
    return windows;
}

HWND SingleInstance::FindMainWindow(const std::wstring& key) {
    HANDLE value = KeyValue(key);
    for (HWND hwnd : AllMainWindows()) {
        if (GetPropW(hwnd, kPropName) == value) return hwnd;
    }
    return nullptr;
}

bool SingleInstance::Forward(const std::wstring& key, const std::wstring& path) {
    // 起動直後でウィンドウがまだない場合に備えて、少し待ちながら探す
    HWND found = nullptr;
    for (int i = 0; i < 20 && !found; ++i) {
        found = FindMainWindow(key);
        if (!found) Sleep(100);
    }
    if (!found) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(found, &pid);
    AllowSetForegroundWindow(pid);
    COPYDATASTRUCT cds{};
    cds.dwData = kCopyDataId;
    cds.cbData = static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t));
    cds.lpData = const_cast<wchar_t*>(path.c_str());
    DWORD_PTR result = 0;
    return SendMessageTimeoutW(found, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&cds), SMTO_ABORTIFHUNG, 5000,
                               &result) != 0;
}

void SingleInstance::MarkWindow(HWND hwnd, const std::wstring& key) { SetPropW(hwnd, kPropName, KeyValue(key)); }

void SingleInstance::UnmarkWindow(HWND hwnd) { RemovePropW(hwnd, kPropName); }
