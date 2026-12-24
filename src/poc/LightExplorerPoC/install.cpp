// LightExplorer 試作: インストール／アンインストール（管理者権限なし、ユーザー単位）
//   インストール先: %LOCALAPPDATA%\Programs\LightExplorerPoC
//   スタートメニュー: 「LightExplorer 試作」
//   アンインストール情報: HKEY_CURRENT_USER\...\Uninstall\LightExplorerPoC
#include "install.h"

namespace {
const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightExplorerPoC";
const wchar_t kExeName[] = L"LightExplorerPoC.exe";
const wchar_t kTitle[] = L"LightExplorer 試作";

std::wstring KnownPath(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p)) && p) r = p;
    if (p) CoTaskMemFree(p);
    return r;
}

std::wstring InstallDir() { return KnownPath(FOLDERID_UserProgramFiles) + L"\\LightExplorerPoC"; }
std::wstring ShortcutPath() { return KnownPath(FOLDERID_Programs) + L"\\LightExplorer 試作.lnk"; }

std::wstring ReadRegString(const wchar_t* name) {
    wchar_t buf[1024] = {};
    DWORD cb = sizeof(buf);
    if (RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, name, RRF_RT_REG_SZ, nullptr, buf, &cb) == ERROR_SUCCESS) {
        return buf;
    }
    return L"";
}

// ログは、試作をビルドしたフォルダの results に残す（アンインストール時はインストール時に記録した場所）
std::wstring LogPath() {
    std::wstring dir = ReadRegString(L"PoCResultsDir");
    if (dir.empty()) dir = ResultsDir();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return dir + L"\\install.txt";
}

void Log(const std::wstring& text) { AppendText(LogPath(), NowText() + L"\t" + text + L"\n"); }

std::wstring ErrText(DWORD err) { return Fmt(L"エラー %lu", err); }

bool SamePath(const std::wstring& a, const std::wstring& b) { return lstrcmpiW(a.c_str(), b.c_str()) == 0; }

void DeleteTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring p = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                DeleteTree(p);
            } else {
                SetFileAttributesW(p.c_str(), FILE_ATTRIBUTE_NORMAL);
                DeleteFileW(p.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

void SetRegString(HKEY key, const wchar_t* name, const std::wstring& value) {
    RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                   static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

void SetRegDword(HKEY key, const wchar_t* name, DWORD value) {
    RegSetValueExW(key, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
}
}  // namespace

void RunInstall(HWND owner) {
    std::wstring dir = InstallDir();
    if (SamePath(ExeDir(), dir)) {
        MessageBoxW(owner, L"すでにインストール先から起動しています。", kTitle, MB_ICONINFORMATION);
        return;
    }
    if (MessageBoxW(owner, (L"このPCにインストールします（管理者権限は不要です）。\n\nインストール先:\n" + dir).c_str(),
                    kTitle, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
        return;
    }
    std::wstring resultsDir = ResultsDir();
    Log(L"インストール開始: " + ExePath());

    int rc = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (rc != ERROR_SUCCESS && rc != ERROR_ALREADY_EXISTS) {
        Log(L"フォルダ作成 失敗: " + ErrText(rc));
        MessageBoxW(owner, L"インストール先フォルダを作成できませんでした。", kTitle, MB_ICONERROR);
        return;
    }
    std::wstring target = dir + L"\\" + kExeName;
    if (!CopyFileW(ExePath().c_str(), target.c_str(), FALSE)) {
        DWORD e = GetLastError();
        Log(L"exe のコピー 失敗: " + ErrText(e));
        MessageBoxW(owner, L"exe をコピーできませんでした（インストール済みの試作が起動中の場合は閉じてください）。",
                    kTitle, MB_ICONERROR);
        return;
    }
    Log(L"exe のコピー 成功: " + target);
    std::wstring tabs = FindPocDir();
    if (!tabs.empty()) CopyFileW((tabs + L"\\poc_tabs.txt").c_str(), (dir + L"\\poc_tabs.txt").c_str(), FALSE);

    // スタートメニューのショートカット
    ComPtr<IShellLinkW> link;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW),
                                  link.put_void());
    if (SUCCEEDED(hr)) {
        link->SetPath(target.c_str());
        link->SetWorkingDirectory(dir.c_str());
        link->SetDescription(kTitle);
        ComPtr<IPersistFile> pf;
        hr = link.As(pf);
        if (SUCCEEDED(hr)) hr = pf->Save(ShortcutPath().c_str(), TRUE);
    }
    Log(Fmt(L"ショートカット作成 %ls（0x%08lX）", SUCCEEDED(hr) ? L"成功" : L"失敗", static_cast<unsigned long>(hr)));

    // 「インストールされているアプリ」への登録（HKEY_CURRENT_USER のみ）
    HKEY key = nullptr;
    LSTATUS st = RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (st == ERROR_SUCCESS) {
        SetRegString(key, L"DisplayName", kTitle);
        SetRegString(key, L"DisplayVersion", L"0.0.1");
        SetRegString(key, L"Publisher", L"LightExplorer");
        SetRegString(key, L"InstallLocation", dir);
        SetRegString(key, L"DisplayIcon", target + L",0");
        SetRegString(key, L"UninstallString", L"\"" + target + L"\" /uninstall");
        SetRegString(key, L"PoCResultsDir", resultsDir);
        SetRegDword(key, L"NoModify", 1);
        SetRegDword(key, L"NoRepair", 1);
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        if (GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &fa)) SetRegDword(key, L"EstimatedSize", fa.nFileSizeLow / 1024);
        RegCloseKey(key);
    }
    Log(Fmt(L"アンインストール情報の登録 %ls（%ld）", st == ERROR_SUCCESS ? L"成功" : L"失敗", static_cast<long>(st)));
    Log(L"インストール完了");
    MessageBoxW(owner, L"インストールしました。\nスタートメニューの「LightExplorer 試作」から起動できます。", kTitle,
                MB_ICONINFORMATION);
}

void RunUninstall(HWND owner) {
    std::wstring dir = InstallDir();
    if (MessageBoxW(owner, L"LightExplorer 試作をアンインストールしますか？", kTitle, MB_OKCANCEL | MB_ICONQUESTION) !=
        IDOK) {
        return;
    }
    Log(L"アンインストール開始: " + ExePath());
    BOOL lnk = DeleteFileW(ShortcutPath().c_str());
    Log(Fmt(L"ショートカット削除 %ls", lnk ? L"成功" : L"失敗または無し"));
    std::wstring logPath = LogPath();  // レジストリ削除前に、ログの場所を確定させる
    LSTATUS st = RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    AppendText(logPath, NowText() + Fmt(L"\tアンインストール情報の削除 %ls（%ld）\n",
                                        st == ERROR_SUCCESS ? L"成功" : L"失敗", static_cast<long>(st)));

    if (SamePath(ExeDir(), dir)) {
        // 起動中の exe は自分では消せないため、一時フォルダに複製した exe に削除を任せる
        wchar_t tmp[MAX_PATH + 1] = {};
        GetTempPathW(MAX_PATH, tmp);
        std::wstring helper = std::wstring(tmp) + L"LightExplorerPoC_uninstall.exe";
        CopyFileW(ExePath().c_str(), helper.c_str(), FALSE);
        std::wstring cmd = Fmt(L"\"%ls\" /uninstall-cleanup %lu \"%ls\" \"%ls\"", helper.c_str(), GetCurrentProcessId(),
                               dir.c_str(), logPath.c_str());
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
            AppendText(logPath, NowText() + L"\t削除用の一時 exe を起動: " + helper + L"\n");
        } else {
            AppendText(logPath, NowText() + L"\t削除用の一時 exe の起動 失敗: " + ErrText(GetLastError()) + L"\n");
        }
        if (owner) PostMessageW(owner, WM_CLOSE, 0, 0);
        return;
    }
    DeleteTree(dir);
    bool gone = GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES;
    AppendText(logPath, NowText() + Fmt(L"\tインストール先の削除 %ls\n", gone ? L"成功" : L"失敗"));
    MessageBoxW(owner, gone ? L"アンインストールしました。" : L"インストール先のファイルを削除できませんでした。",
                kTitle, gone ? MB_ICONINFORMATION : MB_ICONWARNING);
}

int RunUninstallCleanup(DWORD pid, const std::wstring& dir, const std::wstring& logPath) {
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (h) {
        WaitForSingleObject(h, 30000);
        CloseHandle(h);
    }
    for (int i = 0; i < 10; ++i) {
        DeleteTree(dir);
        if (GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES) break;
        Sleep(500);
    }
    bool gone = GetFileAttributesW(dir.c_str()) == INVALID_FILE_ATTRIBUTES;
    if (!logPath.empty()) {
        AppendText(logPath, NowText() + Fmt(L"\tインストール先の削除 %ls（一時 exe: %ls は %%TEMP%% に残ります）\n",
                                            gone ? L"成功" : L"失敗", ExePath().c_str()));
    }
    MessageBoxW(nullptr, gone ? L"アンインストールしました。" : L"インストール先のファイルを削除できませんでした。",
                kTitle, gone ? MB_ICONINFORMATION : MB_ICONWARNING);
    return gone ? 0 : 1;
}
