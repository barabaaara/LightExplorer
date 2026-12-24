// LightExplorer 単体テスト：共通処理
#include "TestCommon.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace letest {

namespace {

int g_anchor = 0;  // この DLL の場所を調べるための目印

std::wstring WithoutTrailingSeparator(std::wstring s) {
    while (s.size() > 3 && (s.back() == L'\\' || s.back() == L'/')) s.pop_back();
    return s;
}

bool HasSolutionFile(const std::wstring& dir) { return le::FileExists(dir + L"\\LightExplorer.sln"); }

std::wstring FindSolutionDir() {
    std::vector<wchar_t> buf(32768);
    // 1. 環境変数 LE_SOLUTION_DIR（bat\test.bat が設定する）
    DWORD n = GetEnvironmentVariableW(L"LE_SOLUTION_DIR", buf.data(), static_cast<DWORD>(buf.size()));
    if (n > 0 && n < buf.size()) {
        std::wstring d = WithoutTrailingSeparator(buf.data());
        if (HasSolutionFile(d)) return d;
    }
    // 2. このテスト DLL の場所から、上のフォルダへたどる（build\x64\Release\ → ソリューション）
    HMODULE self = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&g_anchor), &self)) {
        DWORD m = GetModuleFileNameW(self, buf.data(), static_cast<DWORD>(buf.size()));
        if (m > 0 && m < buf.size()) {
            std::wstring d = le::ParentDirectory(buf.data());
            for (int i = 0; i < 8 && !d.empty(); ++i) {
                if (HasSolutionFile(d)) return d;
                std::wstring parent = le::ParentDirectory(d);
                if (parent == d) break;
                d = parent;
            }
        }
    }
    return std::wstring();
}

std::wstring FullPath(const std::wstring& path) {
    DWORD n = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (n == 0) return std::wstring();
    std::wstring out(n, L'\0');
    DWORD m = GetFullPathNameW(path.c_str(), n, &out[0], nullptr);
    if (m == 0 || m >= n) return std::wstring();
    out.resize(m);
    return WithoutTrailingSeparator(out);
}

}  // namespace

const std::wstring& SolutionDir() {
    static const std::wstring dir = FindSolutionDir();
    return dir;
}

std::wstring TestDataRoot() {
    const std::wstring& sln = SolutionDir();
    if (sln.empty()) {
        Assert::Fail(L"ソリューションのフォルダ（LightExplorer.sln のあるフォルダ）が見つかりません。"
                     L"bat\\test.bat から実行してください");
    }
    // ネットワーク上のフォルダ（サーバー）では、ファイルを作るテストを行わない
    if (sln.size() >= 2 && sln[0] == L'\\' && sln[1] == L'\\') {
        Assert::Fail(L"ネットワーク上のフォルダでは単体テストを実行しません");
    }
    if (sln.size() >= 3 && sln[1] == L':') {
        std::wstring root = sln.substr(0, 2) + L"\\";
        if (GetDriveTypeW(root.c_str()) == DRIVE_REMOTE) {
            Assert::Fail(L"ネットワークドライブ上のフォルダでは単体テストを実行しません");
        }
    }
    return sln + L"\\testdata";
}

void GuardPath(const std::wstring& path) {
    std::wstring root = FullPath(TestDataRoot());
    std::wstring full = FullPath(path);
    if (root.empty() || full.empty() || !le::IStartsWith(full, root + L"\\")) {
        std::wstring m = le::Fmt(L"testdata の外を操作しようとしたため中止しました：%ls", path.c_str());
        Assert::Fail(m.c_str());
    }
}

std::wstring PrepareUnitDir(const wchar_t* name) {
    std::wstring dir = TestDataRoot() + L"\\unit\\" + name;
    GuardPath(dir);
    if (le::DirectoryExists(dir)) RemoveTree(dir);
    MakeDir(dir);
    return dir;
}

void WriteBytes(const std::wstring& path, const std::string& bytes) {
    GuardPath(path);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::wstring m = le::Fmt(L"ファイルを作れません（エラー %lu）：%ls", GetLastError(), path.c_str());
        Assert::Fail(m.c_str());
    }
    DWORD written = 0;
    BOOL ok = bytes.empty() ? TRUE : WriteFile(h, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok) {
        std::wstring m = le::Fmt(L"ファイルに書き込めません：%ls", path.c_str());
        Assert::Fail(m.c_str());
    }
}

std::string ReadBytes(const std::wstring& path) {
    GuardPath(path);
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) {
        std::wstring m = le::Fmt(L"ファイルを開けません（エラー %lu）：%ls", GetLastError(), path.c_str());
        Assert::Fail(m.c_str());
    }
    std::string data;
    char buf[4096];
    DWORD read = 0;
    while (ReadFile(h, buf, sizeof(buf), &read, nullptr) && read > 0) data.append(buf, read);
    CloseHandle(h);
    return data;
}

void MakeDir(const std::wstring& path) {
    GuardPath(path);
    if (!le::CreateDirectories(path)) {
        std::wstring m = le::Fmt(L"フォルダを作れません（エラー %lu）：%ls", GetLastError(), path.c_str());
        Assert::Fail(m.c_str());
    }
}

void RemoveTree(const std::wstring& path) {
    GuardPath(path);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((path + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring child = path + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) {
                    RemoveDirectoryW(child.c_str());  // リンクそのものだけを消す（リンク先には入らない）
                } else {
                    RemoveTree(child);
                }
            } else {
                SetFileAttributesW(child.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(child.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(path.c_str());
}

std::vector<std::wstring> ListFiles(const std::wstring& dir) {
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) names.push_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::wstring Msg(const wchar_t* expr, int line) { return le::Fmt(L"%ls（%d 行目）", expr, line); }

int CountOf(const std::wstring& text, const std::wstring& part) {
    if (part.empty()) return 0;
    int count = 0;
    for (size_t pos = text.find(part); pos != std::wstring::npos; pos = text.find(part, pos + part.size())) ++count;
    return count;
}

}  // namespace letest
