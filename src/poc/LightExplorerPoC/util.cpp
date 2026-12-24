// LightExplorer 試作: 共通処理（時間計測、メモリ測定、ファイル出力、パス解析など）
#include "common.h"

HINSTANCE g_hInst = nullptr;

double NowMs() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

// プロセス生成からの経過時間（ローダーの時間を含む起動時間の計測に使う）
double ElapsedSinceProcessStartMs() {
    FILETIME create{}, exitT{}, kernel{}, user{}, now{};
    GetProcessTimes(GetCurrentProcess(), &create, &exitT, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    ULARGE_INTEGER a, b;
    a.LowPart = create.dwLowDateTime; a.HighPart = create.dwHighDateTime;
    b.LowPart = now.dwLowDateTime;    b.HighPart = now.dwHighDateTime;
    return static_cast<double>(b.QuadPart - a.QuadPart) / 10000.0;
}

std::wstring Fmt(const wchar_t* fmt, ...) {
    std::vector<wchar_t> buf(1024);
    for (int i = 0; i < 6; ++i) {
        va_list args;
        va_start(args, fmt);
        int n = vswprintf(buf.data(), buf.size(), fmt, args);
        va_end(args);
        if (n >= 0 && static_cast<size_t>(n) < buf.size()) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 4);
    }
    return L"";
}

std::wstring ExePath() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return L"";
        if (n < buf.size()) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
}

std::wstring ExeDir() {
    std::wstring p = ExePath();
    size_t pos = p.find_last_of(L'\\');
    return pos == std::wstring::npos ? p : p.substr(0, pos);
}

static bool DirExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static bool FileExists(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// exe の場所から上にたどり、ソリューションの poc フォルダを探す
std::wstring FindPocDir() {
    std::wstring dir = ExeDir();
    for (int i = 0; i < 6 && !dir.empty(); ++i) {
        std::wstring cand = dir + L"\\poc";
        if (DirExists(cand + L"\\LightExplorerPoC")) return cand;
        size_t pos = dir.find_last_of(L'\\');
        if (pos == std::wstring::npos) break;
        dir = dir.substr(0, pos);
    }
    return L"";
}

std::wstring ResultsDir() {
    std::wstring poc = FindPocDir();
    std::wstring dir = poc.empty() ? ExeDir() + L"\\results" : poc + L"\\results";
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return dir;
}

static std::string ToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], n, nullptr, nullptr);
    return s;
}

static std::wstring FromUtf8(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
}

// UTF-8（BOM 付き）で追記する
void AppendText(const std::wstring& path, const std::wstring& text) {
    HANDLE h = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    DWORD written = 0;
    if (size.QuadPart == 0) {
        const unsigned char bom[] = {0xEF, 0xBB, 0xBF};
        WriteFile(h, bom, sizeof(bom), &written, nullptr);
    }
    std::wstring t = text;
    // 改行は CRLF にそろえる
    std::wstring out;
    out.reserve(t.size() + 16);
    for (size_t i = 0; i < t.size(); ++i) {
        if (t[i] == L'\n' && (i == 0 || t[i - 1] != L'\r')) out += L'\r';
        out += t[i];
    }
    std::string u = ToUtf8(out);
    WriteFile(h, u.data(), static_cast<DWORD>(u.size()), &written, nullptr);
    CloseHandle(h);
}

std::wstring Trim(const std::wstring& s) {
    size_t b = 0, e = s.size();
    while (b < e && iswspace(s[b])) ++b;
    while (e > b && iswspace(s[e - 1])) --e;
    return s.substr(b, e - b);
}

std::wstring ExpandEnv(const std::wstring& s) {
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (n == 0) return s;
    std::wstring out(n, L'\0');
    ExpandEnvironmentStringsW(s.c_str(), &out[0], n);
    out.resize(n - 1);
    return out;
}

MemInfo GetMemInfo() {
    MemInfo m;
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        m.workingSetMB = pmc.WorkingSetSize / (1024.0 * 1024.0);
        m.commitMB = pmc.PrivateUsage / (1024.0 * 1024.0);
    }
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    size_t entries = 32768;
    std::vector<unsigned char> buf;
    for (int i = 0; i < 8; ++i) {
        size_t bytes = sizeof(PSAPI_WORKING_SET_INFORMATION) + entries * sizeof(PSAPI_WORKING_SET_BLOCK);
        buf.assign(bytes, 0);
        auto* ws = reinterpret_cast<PSAPI_WORKING_SET_INFORMATION*>(buf.data());
        if (QueryWorkingSet(GetCurrentProcess(), ws, static_cast<DWORD>(bytes))) {
            size_t priv = 0;
            for (ULONG_PTR k = 0; k < ws->NumberOfEntries; ++k) {
                if (!ws->WorkingSetInfo[k].Shared) ++priv;
            }
            m.privateWsMB = priv * static_cast<double>(si.dwPageSize) / (1024.0 * 1024.0);
            break;
        }
        if (GetLastError() != ERROR_BAD_LENGTH) break;
        entries = static_cast<size_t>(ws->NumberOfEntries) + 8192;
    }
    return m;
}

std::wstring MemText(const MemInfo& m) {
    return Fmt(L"プライベートWS %.1f MB / WS %.1f MB / コミット %.1f MB", m.privateWsMB, m.workingSetMB, m.commitMB);
}

std::wstring NowText() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return Fmt(L"%04u-%02u-%02u %02u:%02u:%02u", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
}

static std::wstring RegString(HKEY root, const wchar_t* key, const wchar_t* name) {
    wchar_t buf[256] = {};
    DWORD cb = sizeof(buf);
    if (RegGetValueW(root, key, name, RRF_RT_REG_SZ, nullptr, buf, &cb) == ERROR_SUCCESS) return buf;
    return L"";
}

static DWORD RegDword(HKEY root, const wchar_t* key, const wchar_t* name) {
    DWORD v = 0, cb = sizeof(v);
    if (RegGetValueW(root, key, name, RRF_RT_REG_DWORD, nullptr, &v, &cb) == ERROR_SUCCESS) return v;
    return 0;
}

static bool IsElevated() {
    HANDLE tok = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &tok)) return false;
    TOKEN_ELEVATION el{};
    DWORD cb = 0;
    bool r = GetTokenInformation(tok, TokenElevation, &el, sizeof(el), &cb) && el.TokenIsElevated;
    CloseHandle(tok);
    return r;
}

std::wstring EnvInfoText() {
    const wchar_t* cv = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::wstring product = RegString(HKEY_LOCAL_MACHINE, cv, L"ProductName");
    std::wstring display = RegString(HKEY_LOCAL_MACHINE, cv, L"DisplayVersion");
    std::wstring build = RegString(HKEY_LOCAL_MACHINE, cv, L"CurrentBuildNumber");
    DWORD ubr = RegDword(HKEY_LOCAL_MACHINE, cv, L"UBR");
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    std::wstring s;
    s += Fmt(L"日時: %ls\n", NowText().c_str());
    s += Fmt(L"OS: %ls %ls（ビルド %ls.%lu）\n", product.c_str(), display.c_str(), build.c_str(), ubr);
    s += Fmt(L"物理メモリ: 合計 %.1f GB / 空き %.1f GB（使用率 %lu%%）\n",
             ms.ullTotalPhys / 1073741824.0, ms.ullAvailPhys / 1073741824.0, ms.dwMemoryLoad);
    s += Fmt(L"CPU 論理コア数: %lu\n", si.dwNumberOfProcessors);
    s += Fmt(L"リモートデスクトップ接続中: %ls\n", GetSystemMetrics(SM_REMOTESESSION) ? L"はい" : L"いいえ");
    s += Fmt(L"画面の拡大率: %u%%\n", GetDpiForSystem() * 100 / 96);
    s += Fmt(L"管理者として実行: %ls\n", IsElevated() ? L"はい（昇格あり）" : L"いいえ（通常起動）");
    s += Fmt(L"exe: %ls\n", ExePath().c_str());
    return s;
}

PIDLIST_ABSOLUTE ParseToPidl(const std::wstring& path) {
    std::wstring s = Trim(path);
    if (s.size() >= 2 && s.front() == L'"' && s.back() == L'"') s = s.substr(1, s.size() - 2);
    s = ExpandEnv(s);
    if (s.empty()) return nullptr;
    PIDLIST_ABSOLUTE pidl = nullptr;
    if (FAILED(SHParseDisplayName(s.c_str(), nullptr, &pidl, 0, nullptr))) return nullptr;
    return pidl;
}

static std::wstring PidlName(PCIDLIST_ABSOLUTE pidl, SIGDN sigdn) {
    if (!pidl) return L"";
    PWSTR psz = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetNameFromIDList(pidl, sigdn, &psz)) && psz) {
        r = psz;
        CoTaskMemFree(psz);
    }
    return r;
}

std::wstring PidlDisplayName(PCIDLIST_ABSOLUTE pidl) { return PidlName(pidl, SIGDN_NORMALDISPLAY); }
std::wstring PidlParsingName(PCIDLIST_ABSOLUTE pidl) { return PidlName(pidl, SIGDN_DESKTOPABSOLUTEPARSING); }

std::wstring BenchRoot() {
    wchar_t tmp[MAX_PATH + 1] = {};
    GetTempPathW(MAX_PATH, tmp);
    std::wstring t = tmp;
    if (!t.empty() && t.back() == L'\\') t.pop_back();
    return t + L"\\LightExplorerPoC\\bench";
}

static void CreateEmptyFile(const std::wstring& p) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
}

// 計測用のフォルダ（%TEMP%\LightExplorerPoC\bench）を作る
void PrepareBenchFolders() {
    std::wstring root = BenchRoot();
    SHCreateDirectoryExW(nullptr, (root + L"\\files1000").c_str(), nullptr);
    SHCreateDirectoryExW(nullptr, (root + L"\\small").c_str(), nullptr);
    SHCreateDirectoryExW(nullptr, (root + L"\\tree\\a\\b\\c").c_str(), nullptr);
    if (!FileExists(root + L"\\files1000\\f0999.txt")) {
        for (int i = 0; i < 1000; ++i) CreateEmptyFile(Fmt(L"%ls\\files1000\\f%04d.txt", root.c_str(), i));
    }
    if (!FileExists(root + L"\\small\\s49.txt")) {
        for (int i = 0; i < 50; ++i) CreateEmptyFile(Fmt(L"%ls\\small\\s%02d.txt", root.c_str(), i));
    }
}

static bool ReadUtf8File(const std::wstring& path, std::wstring* out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    BOOL ok = data.empty() ? TRUE : ReadFile(h, &data[0], static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(h);
    if (!ok) return false;
    data.resize(read);
    if (data.size() >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB && static_cast<unsigned char>(data[2]) == 0xBF) {
        data = data.substr(3);
    }
    *out = FromUtf8(data);
    return true;
}

static std::wstring KnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DEFAULT, nullptr, &p)) && p) r = p;
    if (p) CoTaskMemFree(p);
    return r;
}

// タブとして開くフォルダの一覧。poc_tabs.txt があればそれを使い、なければ既定の 20 件
std::vector<std::wstring> LoadTabList(std::wstring* sourceDesc) {
    std::vector<std::wstring> cands = {ExeDir() + L"\\poc_tabs.txt"};
    std::wstring poc = FindPocDir();
    if (!poc.empty()) cands.push_back(poc + L"\\poc_tabs.txt");
    for (const auto& file : cands) {
        std::wstring text;
        if (!ReadUtf8File(file, &text)) continue;
        std::vector<std::wstring> list;
        size_t start = 0;
        while (start <= text.size()) {
            size_t end = text.find(L'\n', start);
            if (end == std::wstring::npos) end = text.size();
            std::wstring line = Trim(text.substr(start, end - start));
            if (!line.empty() && line[0] != L'#') list.push_back(line);
            start = end + 1;
        }
        if (!list.empty()) {
            if (sourceDesc) *sourceDesc = file;
            return list;
        }
    }
    if (sourceDesc) *sourceDesc = L"既定の一覧（poc_tabs.txt に有効な行がないため）";
    std::wstring sysDrive = ExpandEnv(L"%SystemDrive%");
    std::wstring winDir = ExpandEnv(L"%SystemRoot%");
    std::wstring temp = ExpandEnv(L"%TEMP%");
    std::wstring bench = BenchRoot();
    return {
        KnownFolder(FOLDERID_Profile),
        KnownFolder(FOLDERID_Desktop),
        KnownFolder(FOLDERID_Documents),
        KnownFolder(FOLDERID_Downloads),
        KnownFolder(FOLDERID_Pictures),
        KnownFolder(FOLDERID_Music),
        KnownFolder(FOLDERID_Videos),
        KnownFolder(FOLDERID_RoamingAppData),
        KnownFolder(FOLDERID_LocalAppData),
        temp,
        sysDrive + L"\\",
        sysDrive + L"\\Users",
        KnownFolder(FOLDERID_ProgramFiles),
        KnownFolder(FOLDERID_ProgramFilesX86),
        winDir,
        winDir + L"\\System32",
        L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}",  // PC
        L"::{645FF040-5081-101B-9F08-00AA002F954E}",  // ごみ箱
        bench,
        bench + L"\\files1000",
    };
}

std::wstring ConfigLabel(const Config& c) {
    return Fmt(L"サイドパネル=%ls, 保持数N=%d", c.frames ? L"標準内蔵方式" : L"共有ツリー方式", c.cacheN);
}

std::wstring ConfigFileTag(const Config& c) {
    return Fmt(L"%ls_N%d", c.frames ? L"frames" : L"tree", c.cacheN);
}
