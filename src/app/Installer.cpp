// LightExplorer: インストール・アンインストール（管理者権限なし、ユーザー単位）
//   インストール先     : %LOCALAPPDATA%\Programs\LightExplorer\LightExplorer.exe
//   スタートメニュー   : 「LightExplorer」
//   アンインストール情報: HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Uninstall\LightExplorer
#include "Installer.h"
#include "ShellLocation.h"
#include "SingleInstance.h"

namespace Installer {

namespace {
const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightExplorer";
const wchar_t kExeName[] = L"LightExplorer.exe";
const wchar_t kTitle[] = L"LightExplorer";

std::wstring ExePath() {
    std::vector<wchar_t> buf(MAX_PATH);
    for (;;) {
        DWORD n = GetModuleFileNameW(nullptr, buf.data(), static_cast<DWORD>(buf.size()));
        if (n == 0) return std::wstring();
        if (n < buf.size()) return std::wstring(buf.data(), n);
        buf.resize(buf.size() * 2);
    }
}

std::wstring ShortcutPath() { return KnownFolderPath(FOLDERID_Programs, KF_FLAG_CREATE) + L"\\LightExplorer.lnk"; }

// 削除対象が本アプリのフォルダであることを確かめる（誤って別のフォルダを消さないため）
bool IsOurFolder(const std::wstring& dir) {
    return dir.size() > 15 && le::IEquals(dir.substr(dir.size() - 14), L"\\LightExplorer");
}

void DeleteTree(const std::wstring& dir) {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            std::wstring p = dir + L"\\" + name;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                DeleteTree(p);
            } else if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveDirectoryW(p.c_str());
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

std::wstring InstallDir() { return KnownFolderPath(FOLDERID_UserProgramFiles, KF_FLAG_CREATE) + L"\\LightExplorer"; }

bool IsRunningFromInstallDir() {
    return le::IEquals(le::ParentDirectory(ExePath()), InstallDir());
}

std::wstring RunInstall(HWND owner) {
    std::wstring dir = InstallDir();
    if (IsRunningFromInstallDir()) {
        MessageBoxW(owner, L"すでにインストール先から起動しています。", kTitle, MB_ICONINFORMATION);
        return std::wstring();
    }
    // M05
    if (MessageBoxW(owner, (L"このPCにインストールします（管理者権限は不要です）。\n\nインストール先：\n" + dir).c_str(), kTitle,
                    MB_OKCANCEL | MB_ICONQUESTION) != IDOK) {
        return std::wstring();
    }
    LE_LOG_INFO(L"Install", L"インストール開始: %ls", ExePath().c_str());
    if (!le::CreateDirectories(dir)) {
        DWORD e = GetLastError();
        LE_LOG_ERROR(L"Install", L"インストール先フォルダを作成できません (エラー %lu)", e);
        MessageBoxW(owner, L"インストール先フォルダを作成できませんでした。", kTitle, MB_ICONERROR);
        return std::wstring();
    }
    std::wstring target = dir + L"\\" + kExeName;
    if (!CopyFileW(ExePath().c_str(), target.c_str(), FALSE)) {
        DWORD e = GetLastError();
        LE_LOG_ERROR(L"Install", L"exe をコピーできません (エラー %lu)", e);
        // M11
        MessageBoxW(owner, L"インストール済みの LightExplorer が起動中のため、インストールできません。閉じてから、もう一度実行してください。",
                    kTitle, MB_ICONERROR);
        return std::wstring();
    }
    // スタートメニューのショートカット
    ComPtr<IShellLinkW> link;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW), link.put_void());
    if (SUCCEEDED(hr)) {
        link->SetPath(target.c_str());
        link->SetWorkingDirectory(dir.c_str());
        link->SetDescription(L"LightExplorer");
        ComPtr<IPersistFile> pf;
        hr = link.As(pf);
        if (SUCCEEDED(hr)) hr = pf->Save(ShortcutPath().c_str(), TRUE);
    }
    if (FAILED(hr)) LE_LOG_ERROR(L"Install", L"ショートカットを作成できません (hr=0x%08lX)", static_cast<unsigned long>(hr));
    // 「インストールされているアプリ」への登録（HKEY_CURRENT_USER のみ）
    HKEY key = nullptr;
    LSTATUS st = RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (st == ERROR_SUCCESS) {
        SetRegString(key, L"DisplayName", L"LightExplorer");
        SetRegString(key, L"DisplayVersion", LE_VERSION_TEXT);
        SetRegString(key, L"Publisher", L"LightExplorer");
        SetRegString(key, L"InstallLocation", dir);
        SetRegString(key, L"DisplayIcon", target + L",0");
        SetRegString(key, L"UninstallString", L"\"" + target + L"\" /uninstall");
        SetRegDword(key, L"NoModify", 1);
        SetRegDword(key, L"NoRepair", 1);
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        if (GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &fa)) SetRegDword(key, L"EstimatedSize", fa.nFileSizeLow / 1024);
        RegCloseKey(key);
    } else {
        LE_LOG_ERROR(L"Install", L"アンインストール情報を登録できません (エラー %ld)", static_cast<long>(st));
    }
    LE_LOG_INFO(L"Install", L"インストール完了: %ls", target.c_str());
    // M06
    int r = MessageBoxW(owner,
                        L"インストールしました。スタートメニューの「LightExplorer」から起動できます。\n\n"
                        L"インストールした LightExplorer を起動しますか？（このウィンドウは閉じます）",
                        kTitle, MB_YESNO | MB_ICONINFORMATION);
    return r == IDYES ? target : std::wstring();
}

int RunUninstall(const std::wstring& instanceKey, const std::wstring& profileDir, const std::wstring& dataDir) {
    if (SingleInstance::IsRunning(instanceKey)) {
        // M12
        MessageBoxW(nullptr, L"LightExplorer が起動中です。閉じてから、もう一度アンインストールしてください。", kTitle,
                    MB_ICONWARNING);
        return 1;
    }
    // M07
    if (MessageBoxW(nullptr, L"LightExplorer をアンインストールしますか？", kTitle, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return 1;
    LE_LOG_INFO(L"Uninstall", L"アンインストール開始: %ls", ExePath().c_str());
    std::wstring lnk = ShortcutPath();
    if (!DeleteFileW(lnk.c_str())) {
        DWORD e = GetLastError();
        if (e != ERROR_FILE_NOT_FOUND) LE_LOG_ERROR(L"Uninstall", L"ショートカットを削除できません: %ls (エラー %lu)", lnk.c_str(), e);
    }
    LSTATUS st = RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallKey);
    if (st != ERROR_SUCCESS && st != ERROR_FILE_NOT_FOUND) {
        LE_LOG_ERROR(L"Uninstall", L"アンインストール情報を削除できません (エラー %ld)", static_cast<long>(st));
    }
    // M09
    bool deleteSettings = MessageBoxW(nullptr, L"設定とタブ情報も削除しますか？", kTitle, MB_YESNO | MB_ICONQUESTION) == IDYES;
    std::wstring dir = InstallDir();
    if (IsRunningFromInstallDir()) {
        // 起動中の exe は自分では消せないため、一時フォルダに複製した exe に削除を任せる。
        // 作業フォルダもインストール先以外（一時フォルダ）にする（フォルダが使用中にならないように）
        wchar_t tmp[MAX_PATH + 1] = {};
        GetTempPathW(MAX_PATH, tmp);
        std::wstring tempDir = tmp;
        std::wstring helper = tempDir + L"LightExplorer_uninstall.exe";
        if (!CopyFileW(ExePath().c_str(), helper.c_str(), FALSE)) {
            LE_LOG_ERROR(L"Uninstall", L"削除用の exe を用意できません (エラー %lu)", GetLastError());
        }
        std::wstring cmd = le::Fmt(L"\"%ls\" /uninstall-cleanup %lu \"%ls\" %d \"%ls\" \"%ls\"", helper.c_str(),
                                   GetCurrentProcessId(), dir.c_str(), deleteSettings ? 1 : 0, profileDir.c_str(),
                                   dataDir.c_str());
        if (LaunchProcess(nullptr, cmd, tempDir.c_str())) return 0;
        LE_LOG_ERROR(L"Uninstall", L"削除用の exe を起動できません (エラー %lu)", GetLastError());
    }
    return RunUninstallCleanup(0, dir, deleteSettings, profileDir, dataDir);
}

int RunUninstallCleanup(DWORD pid, const std::wstring& installDir, bool deleteSettings, const std::wstring& profileDir,
                        const std::wstring& dataDir) {
    wchar_t tmp[MAX_PATH + 1] = {};
    GetTempPathW(MAX_PATH, tmp);
    SetCurrentDirectoryW(tmp);
    if (pid) {
        HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, pid);
        if (h) {
            WaitForSingleObject(h, 30000);
            CloseHandle(h);
        }
    }
    bool ok = true;
    if (IsOurFolder(installDir)) {
        for (int i = 0; i < 30; ++i) {
            DeleteTree(installDir);
            if (GetFileAttributesW(installDir.c_str()) == INVALID_FILE_ATTRIBUTES) break;
            Sleep(1000);
        }
        if (GetFileAttributesW(installDir.c_str()) != INVALID_FILE_ATTRIBUTES) {
            ok = false;
            LE_LOG_ERROR(L"Uninstall", L"インストール先を削除できません: %ls (エラー %lu)", installDir.c_str(), GetLastError());
        }
    }
    if (deleteSettings) {
        LE_LOG_INFO(L"Uninstall", L"設定とタブ情報、ログを削除します");
        if (IsOurFolder(profileDir)) DeleteTree(profileDir);
        if (IsOurFolder(dataDir)) DeleteTree(dataDir);
    } else {
        LE_LOG_INFO(L"Uninstall", L"アンインストール完了（インストール先の削除 %ls）", ok ? L"成功" : L"失敗");
    }
    // M08
    if (ok) {
        MessageBoxW(nullptr, L"アンインストールしました。", kTitle, MB_ICONINFORMATION);
    } else {
        MessageBoxW(nullptr, (L"一部のファイルを削除できませんでした。次のフォルダを手動で削除してください。\n" + installDir).c_str(),
                    kTitle, MB_ICONWARNING);
    }
    return ok ? 0 : 1;
}

}  // namespace Installer
