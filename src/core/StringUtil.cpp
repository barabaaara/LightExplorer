// LightExplorerCore: 文字列・ファイルの共通処理
#include "StringUtil.h"

namespace le {

namespace {
// size 文字の buf に書けたら out に入れて true（入りきらなければ false）
bool FormatInto(wchar_t* buf, size_t size, const wchar_t* fmt, va_list args, std::wstring* out) {
    int n = vswprintf(buf, size, fmt, args);
    if (n < 0 || static_cast<size_t>(n) >= size) return false;
    out->assign(buf, static_cast<size_t>(n));
    return true;
}

wchar_t AsciiUpper(wchar_t c) { return (c >= L'a' && c <= L'z') ? static_cast<wchar_t>(c - L'a' + L'A') : c; }

// 同じ長さの a と b を、大文字・小文字を区別せずに比べる。ASCII だけの文字列は、Windows の API を呼ばずに判定する
bool IEqualsSameLength(std::wstring_view a, std::wstring_view b) {
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] == b[i]) continue;
        if (a[i] >= 0x80 || b[i] >= 0x80) {
            return CompareStringOrdinal(a.data(), static_cast<int>(a.size()), b.data(), static_cast<int>(b.size()), TRUE) ==
                   CSTR_EQUAL;
        }
        if (AsciiUpper(a[i]) != AsciiUpper(b[i])) return false;
    }
    return true;
}
}  // namespace

std::wstring Fmt(const wchar_t* fmt, ...) {
    std::wstring out;
    wchar_t local[512];  // ほとんどの文字列はこれで足りる（メモリを確保しない）
    va_list args;
    va_start(args, fmt);
    bool ok = FormatInto(local, 512, fmt, args, &out);
    va_end(args);
    if (ok) return out;
    std::vector<wchar_t> buf(512);
    for (int i = 0; i < 7; ++i) {
        buf.resize(buf.size() * 4);
        va_start(args, fmt);
        ok = FormatInto(buf.data(), buf.size(), fmt, args, &out);
        va_end(args);
        if (ok) return out;
    }
    return std::wstring();
}

std::wstring_view TrimView(std::wstring_view s) {
    size_t b = 0, e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring Trim(std::wstring_view s) { return std::wstring(TrimView(s)); }

std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

bool FromUtf8(const std::string& s, std::wstring* out) {
    out->clear();
    if (s.empty()) return true;
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return false;
    out->resize(static_cast<size_t>(n));
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), &(*out)[0], n);
    return true;
}

std::wstring ExpandEnv(const std::wstring& s) {
    if (s.find(L'%') == std::wstring::npos) return s;
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (n == 0) return s;
    std::wstring out(n, L'\0');
    DWORD m = ExpandEnvironmentStringsW(s.c_str(), &out[0], n);
    if (m == 0 || m > n) return s;
    out.resize(m - 1);
    return out;
}

std::wstring ToLower(const std::wstring& s) {
    std::wstring r = s;
    if (!r.empty()) CharLowerBuffW(&r[0], static_cast<DWORD>(r.size()));
    return r;
}

bool IEquals(std::wstring_view a, std::wstring_view b) {
    // CompareStringOrdinal は 1 文字ずつ比べるため、長さが違えば必ず「違う」になる
    return a.size() == b.size() && IEqualsSameLength(a, b);
}

bool IStartsWith(std::wstring_view s, std::wstring_view prefix) {
    return s.size() >= prefix.size() && IEqualsSameLength(s.substr(0, prefix.size()), prefix);
}

int ToInt(std::wstring_view s, int def) {
    std::wstring_view t = TrimView(s);
    if (t.empty()) return def;
    size_t i = 0;
    bool neg = false;
    if (t[0] == L'-' || t[0] == L'+') {
        neg = t[0] == L'-';
        i = 1;
    }
    if (i >= t.size()) return def;
    long long v = 0;
    for (; i < t.size(); ++i) {
        if (t[i] < L'0' || t[i] > L'9') return def;
        v = v * 10 + (t[i] - L'0');
        if (v > 0x7FFFFFFF) return def;
    }
    return static_cast<int>(neg ? -v : v);
}

std::wstring HashHex(const std::wstring& s) {
    unsigned long long h = 1469598103934665603ULL;
    for (wchar_t c : s) {
        h ^= static_cast<unsigned long long>(static_cast<unsigned short>(c));
        h *= 1099511628211ULL;
    }
    return Fmt(L"%016llx", h);
}

bool FileExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool DirectoryExists(const std::wstring& path) {
    DWORD a = GetFileAttributesW(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring ParentDirectory(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return std::wstring();
    return path.substr(0, pos);
}

std::wstring LastSegment(const std::wstring& path) {
    size_t pos = path.find_last_of(L'\\');
    if (pos == std::wstring::npos || pos + 1 >= path.size()) return path;
    return path.substr(pos + 1);
}

bool CreateDirectories(const std::wstring& path) {
    if (path.empty()) return false;
    if (DirectoryExists(path)) return true;
    std::wstring parent = ParentDirectory(path);
    if (!parent.empty() && parent != path && !DirectoryExists(parent)) {
        // ドライブ名（C:）や UNC のサーバー部分で止める
        if (parent.size() > 2 && !(parent.size() == 2 && parent[1] == L':')) CreateDirectories(parent);
    }
    if (CreateDirectoryW(path.c_str(), nullptr)) return true;
    return GetLastError() == ERROR_ALREADY_EXISTS && DirectoryExists(path);
}

ReadResult ReadTextFile(const std::wstring& path, std::wstring* text, DWORD* error) {
    text->clear();
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        if (error) *error = e;
        return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? ReadResult::NotFound : ReadResult::Error;
    }
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(h, &size) || size.QuadPart > 64LL * 1024 * 1024) {
        if (error) *error = GetLastError();
        CloseHandle(h);
        return ReadResult::Error;
    }
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    BOOL ok = data.empty() ? TRUE : ReadFile(h, &data[0], static_cast<DWORD>(data.size()), &read, nullptr);
    DWORD e = GetLastError();
    CloseHandle(h);
    if (!ok) {
        if (error) *error = e;
        return ReadResult::Error;
    }
    data.resize(read);
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF) {
        data.erase(0, 3);
    }
    if (data.find('\0') != std::string::npos) return ReadResult::InvalidEncoding;
    if (!FromUtf8(data, text)) return ReadResult::InvalidEncoding;
    return ReadResult::Ok;
}

// path に bytes を書き、ディスクに書き終わるまで待つ
static bool WriteAll(const std::wstring& path, const std::string& bytes, DWORD* error) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        if (error) *error = GetLastError();
        return false;
    }
    DWORD written = 0;
    BOOL ok = WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
              written == bytes.size();
    if (ok) ok = FlushFileBuffers(h);
    DWORD e = GetLastError();
    CloseHandle(h);
    if (!ok && error) *error = e;
    return ok != FALSE;
}

bool WriteTextFileAtomic(const std::wstring& path, const std::wstring& text, const std::wstring& backupPath,
                         DWORD* error) {
    if (error) *error = 0;
    std::wstring dir = ParentDirectory(path);
    if (!dir.empty()) CreateDirectories(dir);
    // 改行を CRLF にそろえる
    std::wstring crlf;
    crlf.reserve(text.size() + text.size() / 16);
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == L'\n' && (i == 0 || text[i - 1] != L'\r')) crlf += L'\r';
        crlf += text[i];
    }
    std::string bytes = "\xEF\xBB\xBF" + ToUtf8(crlf);
    std::wstring tmp = path + L".tmp";
    if (!WriteAll(tmp, bytes, error)) return false;

    if (FileExists(path)) {
        if (!backupPath.empty()) {
            if (ReplaceFileW(path.c_str(), tmp.c_str(), backupPath.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr,
                             nullptr)) {
                return true;
            }
            // ReplaceFile が使えない環境向け：バックアップを複製してから置き換える
            CopyFileW(path.c_str(), backupPath.c_str(), FALSE);
        }
    }
    if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
    if (error) *error = GetLastError();
    DeleteFileW(tmp.c_str());
    return false;
}

std::wstring MoveAsBroken(const std::wstring& path) {
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wstring dest = path + Fmt(L".broken-%04u%02u%02u%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
                                   st.wMinute, st.wSecond);
    if (MoveFileExW(path.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) return dest;
    return std::wstring();
}

}  // namespace le
