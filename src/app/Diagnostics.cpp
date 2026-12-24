// LightExplorer: 診断用の処理（性能計測ログ、異常終了時の記録、資源の記録）
#include "Diagnostics.h"

#include <dbghelp.h>

double NowMs() {
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

double ElapsedSinceProcessStartMs() {
    FILETIME create{}, exitT{}, kernel{}, user{}, now{};
    GetProcessTimes(GetCurrentProcess(), &create, &exitT, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = create.dwLowDateTime;
    a.HighPart = create.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;
    b.HighPart = now.dwHighDateTime;
    return static_cast<double>(b.QuadPart - a.QuadPart) / 10000.0;
}

// ---- 性能計測ログ ----
PerfLog& PerfLog::Instance() {
    static PerfLog instance;
    return instance;
}

void PerfLog::Init(const std::wstring& path) {
    path_ = path;
    if (!path_.empty()) le::CreateDirectories(le::ParentDirectory(path_));
}

void PerfLog::Write(const wchar_t* op, const std::wstring& detail, double ms, int items) {
    if (path_.empty()) return;
    std::wstring d = detail;
    std::replace(d.begin(), d.end(), L',', L' ');
    std::wstring line = le::Fmt(L"%ls,%ls,%.1f,%d\r\n", op, d.c_str(), ms, items);
    HANDLE h = CreateFileW(path_.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    std::string bytes;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(h, &size) && size.QuadPart == 0) bytes = "\xEF\xBB\xBF" + le::ToUtf8(L"操作,対象,ミリ秒,項目数\r\n");
    bytes += le::ToUtf8(line);
    DWORD written = 0;
    WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(h);
}

// ---- 異常終了時の記録 ----
namespace {
wchar_t g_crashDir[MAX_PATH] = {};

LONG WINAPI CrashFilter(EXCEPTION_POINTERS* info) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    wchar_t path[MAX_PATH + 64];
    swprintf(path, MAX_PATH + 64, L"%ls\\crash_%04u%02u%02u_%02u%02u%02u.dmp", g_crashDir, st.wYear, st.wMonth,
             st.wDay, st.wHour, st.wMinute, st.wSecond);
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei{};
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = info;
        mei.ClientPointers = FALSE;
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), h, MiniDumpNormal, &mei, nullptr, nullptr);
        CloseHandle(h);
    }
    LE_LOG_ERROR(L"Crash", L"予期しないエラーで終了します（例外コード 0x%08lX、記録: %ls）",
                 static_cast<unsigned long>(info && info->ExceptionRecord ? info->ExceptionRecord->ExceptionCode : 0),
                 path);
    return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace

void InstallCrashHandler(const std::wstring& logDir) {
    le::CreateDirectories(logDir);
    wcsncpy(g_crashDir, logDir.c_str(), MAX_PATH - 1);
    SetUnhandledExceptionFilter(CrashFilter);
}

// ---- 資源の記録 ----
void LogResourceUsage(size_t tabCount, size_t viewCount) {
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
    DWORD handles = 0;
    GetProcessHandleCount(GetCurrentProcess(), &handles);
    DWORD gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    DWORD user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
    LE_LOG_INFO(L"Resource",
                L"プライベート %.1f MB / ワーキングセット %.1f MB / ハンドル %lu / GDI %lu / USER %lu / タブ %u / 表示部品 %u",
                pmc.PrivateUsage / 1048576.0, pmc.WorkingSetSize / 1048576.0, handles, gdi, user,
                static_cast<unsigned>(tabCount), static_cast<unsigned>(viewCount));
}

le::ResourceSample CurrentResources() {
    le::ResourceSample s;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        s.memoryMB = pmc.PrivateUsage / 1048576.0;
    }
    s.gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    return s;
}
