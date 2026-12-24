// LightExplorerCore: ログ（日付ごとのファイル、7 日で削除、1 日 10 MB まで）
#include "Logger.h"
#include "StringUtil.h"

namespace le {

namespace {
// 年月日から通算日数を求める（古いログの判定用）
long long DayNumber(int y, int m, int d) {
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(y);
    st.wMonth = static_cast<WORD>(m);
    st.wDay = static_cast<WORD>(d);
    FILETIME ft;
    if (!SystemTimeToFileTime(&st, &ft)) return -1;
    ULARGE_INTEGER u;
    u.LowPart = ft.dwLowDateTime;
    u.HighPart = ft.dwHighDateTime;
    return static_cast<long long>(u.QuadPart / (10000000ULL * 86400ULL));
}

bool ParseDate8(const std::wstring& s, size_t pos, int* y, int* m, int* d) {
    if (s.size() < pos + 8) return false;
    for (size_t i = pos; i < pos + 8; ++i) {
        if (s[i] < L'0' || s[i] > L'9') return false;
    }
    *y = ToInt(s.substr(pos, 4), 0);
    *m = ToInt(s.substr(pos + 4, 2), 0);
    *d = ToInt(s.substr(pos + 6, 2), 0);
    return *y > 0 && *m >= 1 && *m <= 12 && *d >= 1 && *d <= 31;
}
}  // namespace

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

Logger::Logger() { InitializeSRWLock(&lock_); }

void Logger::Init(const std::wstring& dir, Clock clock, uint64_t maxBytesPerDay, int keepDays) {
    AcquireSRWLockExclusive(&lock_);
    dir_ = dir;
    clock_ = clock;
    maxBytes_ = maxBytesPerDay;
    keepDays_ = keepDays;
    currentDate_.clear();
    bytesToday_ = 0;
    limitNoticeWritten_ = false;
    if (!dir_.empty()) CreateDirectories(dir_);
    ReleaseSRWLockExclusive(&lock_);
}

SYSTEMTIME Logger::Now() const {
    if (clock_) return clock_();
    SYSTEMTIME st;
    GetLocalTime(&st);
    return st;
}

std::wstring Logger::CurrentFilePath() {
    SYSTEMTIME now = Now();
    return dir_ + Fmt(L"\\LightExplorer_%04u%02u%02u.log", now.wYear, now.wMonth, now.wDay);
}

void Logger::DeleteOldFiles() {
    if (dir_.empty()) return;
    SYSTEMTIME now = Now();
    long long today = DayNumber(now.wYear, now.wMonth, now.wDay);
    if (today < 0) return;
    // 本アプリが作ったファイル（LightExplorer_YYYYMMDD.log、crash_YYYYMMDD_HHMMSS.dmp）だけを対象にする
    const struct { const wchar_t* pattern; size_t datePos; } kinds[] = {
        {L"LightExplorer_*.log", 14},
        {L"crash_*.dmp", 6},
    };
    for (const auto& k : kinds) {
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((dir_ + L"\\" + k.pattern).c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring name = fd.cFileName;
            int y, m, d;
            if (!ParseDate8(name, k.datePos, &y, &m, &d)) continue;
            long long day = DayNumber(y, m, d);
            if (day >= 0 && today - day > keepDays_) DeleteFileW((dir_ + L"\\" + name).c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
}

void Logger::RollIfNeeded(const SYSTEMTIME& now) {
    std::wstring date = Fmt(L"%04u%02u%02u", now.wYear, now.wMonth, now.wDay);
    if (date == currentDate_) return;
    // 日付が変わった（または最初の書き込み）：新しいファイルに切り替え、古いものを削除する
    currentDate_ = date;
    limitNoticeWritten_ = false;
    bytesToday_ = 0;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (GetFileAttributesExW((dir_ + L"\\LightExplorer_" + date + L".log").c_str(), GetFileExInfoStandard, &fa)) {
        bytesToday_ = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
    }
    DeleteOldFiles();
}

void Logger::Write(LogLevel level, const wchar_t* module, const std::wstring& message) {
    AcquireSRWLockExclusive(&lock_);
    if (dir_.empty()) {
        ReleaseSRWLockExclusive(&lock_);
        return;
    }
    SYSTEMTIME now = Now();
    RollIfNeeded(now);
    const wchar_t* lv = level == LogLevel::Error ? L"ERROR" : level == LogLevel::Warn ? L"WARN " : L"INFO ";
    std::wstring line = Fmt(L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%ls] [%ls] ", now.wYear, now.wMonth, now.wDay,
                            now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, lv, module ? module : L"");
    line += message;
    line += L"\r\n";
    bool overLimit = bytesToday_ >= maxBytes_;
    if (overLimit) {
        if (limitNoticeWritten_) {
            ReleaseSRWLockExclusive(&lock_);
            return;
        }
        limitNoticeWritten_ = true;
        line = Fmt(L"%04u-%02u-%02u %02u:%02u:%02u.%03u [WARN ] [Logger] 1 日のログの上限に達したため、本日はこれ以上記録しません\r\n",
                   now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    }
    std::wstring path = dir_ + L"\\LightExplorer_" + currentDate_ + L".log";
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) {
        std::string bytes;
        LARGE_INTEGER size{};
        if (GetFileSizeEx(h, &size) && size.QuadPart == 0) bytes = "\xEF\xBB\xBF";
        bytes += ToUtf8(line);
        DWORD written = 0;
        WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
        bytesToday_ += written;
        CloseHandle(h);
    }
    ReleaseSRWLockExclusive(&lock_);
}

}  // namespace le
