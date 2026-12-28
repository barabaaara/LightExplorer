// LightExplorer: インストール・更新・アンインストール（管理者権限なし、ユーザー単位。設計書 3.12、4.12）
//   インストール先     : %LOCALAPPDATA%\Programs\LightExplorer\LightExplorer.exe
//   スタートメニュー   : 「LightExplorer」
//   デスクトップ       : 「LightExplorer」（画面で選んだときだけ）
//   アンインストール情報: HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Uninstall\LightExplorer
#include "Installer.h"
#include "ShellLocation.h"
#include "SingleInstance.h"
#include "resource.h"

#include <tlhelp32.h>

namespace Installer {

// 取得できなければ空（空のまま続けると、ドライブの直下などの誤った場所に入れてしまうため、使う側で確かめる）
std::wstring InstallDir() {
    std::wstring base = KnownFolderPath(FOLDERID_UserProgramFiles, KF_FLAG_CREATE);
    if (base.empty()) {
        base = KnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT);
        if (!base.empty()) base += L"\\Programs";
    }
    return base.empty() ? base : base + L"\\LightExplorer";
}

namespace {
const wchar_t kUninstallKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\LightExplorer";
const wchar_t kExeName[] = L"LightExplorer.exe";
const wchar_t kTitle[] = L"LightExplorer";
const wchar_t kSetupTitle[] = L"LightExplorer セットアップ";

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
std::wstring DesktopShortcutPath() { return KnownFolderPath(FOLDERID_Desktop, KF_FLAG_DEFAULT) + L"\\LightExplorer.lnk"; }

// ショートカット lnk が、target を指しているか（lnk がなければ false）
bool ShortcutPointsTo(const std::wstring& lnk, const std::wstring& target) {
    if (!le::FileExists(lnk)) return false;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW), link.put_void()))) return false;
    if (FAILED(link.As(file)) || FAILED(file->Load(lnk.c_str(), STGM_READ))) return false;
    wchar_t path[MAX_PATH + 1] = {};
    return link->GetPath(path, MAX_PATH, nullptr, 0) == S_OK && le::IEquals(path, target);
}

HRESULT CreateShortcut(const std::wstring& lnk, const std::wstring& target) {
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> file;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW), link.put_void());
    if (FAILED(hr)) return hr;
    link->SetPath(target.c_str());
    link->SetWorkingDirectory(le::ParentDirectory(target).c_str());
    link->SetDescription(L"LightExplorer");
    hr = link.As(file);
    return SUCCEEDED(hr) ? file->Save(lnk.c_str(), TRUE) : hr;
}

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
// 「インストールされているアプリ」への登録（HKEY_CURRENT_USER のみ）
LSTATUS RegisterApp(const std::wstring& target) {
    HKEY key = nullptr;
    LSTATUS st = RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key, nullptr);
    if (st != ERROR_SUCCESS) return st;
    SetRegString(key, L"DisplayName", L"LightExplorer");
    SetRegString(key, L"DisplayVersion", LE_VERSION_TEXT);
    SetRegString(key, L"Publisher", L"LightExplorer");
    SetRegString(key, L"InstallLocation", le::ParentDirectory(target));
    SetRegString(key, L"DisplayIcon", target + L",0");
    SetRegString(key, L"UninstallString", L"\"" + target + L"\" /uninstall");
    SetRegDword(key, L"NoModify", 1);
    SetRegDword(key, L"NoRepair", 1);
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (GetFileAttributesExW(target.c_str(), GetFileExInfoStandard, &fa)) SetRegDword(key, L"EstimatedSize", fa.nFileSizeLow / 1024);
    RegCloseKey(key);
    return ERROR_SUCCESS;
}

// インストール済みの版数（登録がなければ空）
std::wstring InstalledVersion() {
    wchar_t buf[64] = {};
    DWORD cb = sizeof(buf);
    LSTATUS st = RegGetValueW(HKEY_CURRENT_USER, kUninstallKey, L"DisplayVersion", RRF_RT_REG_SZ, nullptr, buf, &cb);
    return st == ERROR_SUCCESS ? std::wstring(buf) : std::wstring();
}

// Windows のエラーの説明
std::wstring ErrorText(DWORD error) {
    wchar_t* buf = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
                   reinterpret_cast<LPWSTR>(&buf), 0, nullptr);
    std::wstring s = buf ? le::Trim(buf) : std::wstring();
    LocalFree(buf);
    return s;
}

// ---- 画面（タスク ダイアログ。設計書 3.12） ----

// タイトル バーとタスク バーに本アプリのアイコンを出す
void SetDialogIcon(HWND dlg) {
    HICON icon = LoadIconW(g_hInst, MAKEINTRESOURCEW(IDI_APP));
    SendMessageW(dlg, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(icon));
    SendMessageW(dlg, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(icon));
}

HRESULT CALLBACK IconProc(HWND dlg, UINT msg, WPARAM, LPARAM, LONG_PTR) {
    if (msg == TDN_CREATED) SetDialogIcon(dlg);
    return S_OK;
}

// ［ok］［cancel］の 2 つのボタンの画面を出し、［ok］が押されたら true。
// check が nullptr でなければチェック欄（初期値はオフ）を付け、checked に結果を入れる
bool Ask(HWND owner, const std::wstring& heading, const std::wstring& text, const wchar_t* ok, const wchar_t* cancel,
         bool defaultCancel = false, const wchar_t* check = nullptr, bool* checked = nullptr) {
    const TASKDIALOG_BUTTON buttons[] = {{IDOK, ok}, {IDCANCEL, cancel}};
    TASKDIALOGCONFIG cfg{};
    cfg.cbSize = sizeof(cfg);
    cfg.hwndParent = owner;
    cfg.hInstance = g_hInst;
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    if (owner) cfg.dwFlags |= TDF_POSITION_RELATIVE_TO_WINDOW;
    cfg.pszWindowTitle = kSetupTitle;
    cfg.pszMainIcon = MAKEINTRESOURCEW(IDI_APP);
    cfg.pszMainInstruction = heading.c_str();
    cfg.pszContent = text.c_str();
    cfg.cButtons = 2;
    cfg.pButtons = buttons;
    cfg.nDefaultButton = defaultCancel ? IDCANCEL : IDOK;
    cfg.pszVerificationText = check;
    cfg.pfCallback = IconProc;
    int button = 0;
    BOOL verified = FALSE;
    HRESULT hr = TaskDialogIndirect(&cfg, &button, nullptr, &verified);
    if (FAILED(hr)) {
        LE_LOG_ERROR(L"Install", L"画面を表示できません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        button = MessageBoxW(owner, (heading + L"\n\n" + text).c_str(), kSetupTitle,
                             MB_OKCANCEL | (defaultCancel ? MB_DEFBUTTON2 : MB_DEFBUTTON1));
    }
    if (checked) *checked = verified != FALSE;
    return button == IDOK;
}

// ---- 起動中の LightExplorer を閉じる（ENV-08。設計書 4.12） ----

struct HandleCloser {
    void operator()(void* h) const { if (h) CloseHandle(h); }
};
using HandlePtr = std::unique_ptr<void, HandleCloser>;

std::wstring ProcessPath(HANDLE process) {
    std::vector<wchar_t> buf(32768);
    DWORD n = static_cast<DWORD>(buf.size());
    return QueryFullProcessImageNameW(process, 0, buf.data(), &n) ? std::wstring(buf.data(), n) : std::wstring();
}

// インストールの前に閉じるもの
struct Running {
    std::vector<HWND> windows;
    std::vector<HandlePtr> processes;
    HWND mainWindow = nullptr;  // 普段の設定フォルダで動いているウィンドウ
    std::wstring mainExe;       // その exe
    bool denied = false;        // 終わるのを待てないプロセスがある（管理者として実行しているなど）
    bool Empty() const { return processes.empty() && !denied; }
};

Running FindRunning(const std::wstring& target) {
    Running run;
    const DWORD self = GetCurrentProcessId();
    const DWORD access = SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION;
    std::vector<DWORD> pids;
    // ①普段の設定フォルダで動いているもの（どの exe から起動したかは問わない）
    std::wstring profile = KnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT) + L"\\LightExplorer";
    if (HWND hwnd = SingleInstance::FindMainWindow(le::HashHex(le::ToLower(profile)))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (pid && pid != self) {
            run.mainWindow = hwnd;
            HandlePtr process(OpenProcess(access, FALSE, pid));
            if (process) {
                run.mainExe = ProcessPath(process.get());
                run.processes.push_back(std::move(process));
            } else {
                run.denied = true;
            }
            pids.push_back(pid);
        }
    }
    // ②インストール先の exe で動いているもの（ウィンドウを閉じた後に、コピー等が終わるのを待っているものを含む）
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        for (BOOL ok = Process32FirstW(snapshot, &pe); ok; ok = Process32NextW(snapshot, &pe)) {
            const DWORD pid = pe.th32ProcessID;
            if (pid == self || !le::IEquals(pe.szExeFile, kExeName)) continue;
            if (std::find(pids.begin(), pids.end(), pid) != pids.end()) continue;
            HandlePtr process(OpenProcess(access, FALSE, pid));
            if (!process || !le::IEquals(ProcessPath(process.get()), target)) continue;
            if (WaitForSingleObject(process.get(), 0) == WAIT_OBJECT_0) continue;  // もう終わっている
            run.processes.push_back(std::move(process));
            pids.push_back(pid);
        }
        CloseHandle(snapshot);
    }
    for (HWND hwnd : SingleInstance::AllMainWindows()) {
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (std::find(pids.begin(), pids.end(), pid) != pids.end()) run.windows.push_back(hwnd);
    }
    return run;
}

bool AllExited(const std::vector<HandlePtr>& processes) {
    for (const auto& p : processes) {
        if (WaitForSingleObject(p.get(), 0) != WAIT_OBJECT_0) return false;
    }
    return true;
}

struct WaitContext {
    const std::vector<HandlePtr>* processes;
    bool exited;
};

HRESULT CALLBACK WaitProc(HWND dlg, UINT msg, WPARAM, LPARAM, LONG_PTR data) {
    auto* ctx = reinterpret_cast<WaitContext*>(data);
    if (msg == TDN_CREATED) {
        SetDialogIcon(dlg);
        SendMessageW(dlg, TDM_SET_PROGRESS_BAR_MARQUEE, TRUE, 0);
    } else if (msg == TDN_TIMER && !ctx->exited && AllExited(*ctx->processes)) {
        ctx->exited = true;
        PostMessageW(dlg, TDM_CLICK_BUTTON, IDCANCEL, 0);  // 画面を閉じて先へ進む
    }
    return S_OK;
}

// プロセスが終わるのを待つ（［キャンセル］が押されたら false）
bool WaitForExit(HWND owner, const std::vector<HandlePtr>& processes) {
    // ふつうはすぐに終わるので、3 秒までは画面を出さずに待つ
    for (int i = 0; i < 30; ++i) {
        if (AllExited(processes)) return true;
        Sleep(100);
    }
    LE_LOG_INFO(L"Install", L"LightExplorer の終了を待っています");
    WaitContext ctx{&processes, false};
    const TASKDIALOG_BUTTON button = {IDCANCEL, L"キャンセル"};
    TASKDIALOGCONFIG cfg{};  // M20
    cfg.cbSize = sizeof(cfg);
    cfg.hwndParent = owner;
    cfg.hInstance = g_hInst;
    cfg.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT | TDF_SHOW_MARQUEE_PROGRESS_BAR | TDF_CALLBACK_TIMER;
    if (owner) cfg.dwFlags |= TDF_POSITION_RELATIVE_TO_WINDOW;
    cfg.pszWindowTitle = kSetupTitle;
    cfg.pszMainIcon = MAKEINTRESOURCEW(IDI_APP);
    cfg.pszMainInstruction = L"LightExplorer の終了を待っています";
    cfg.pszContent = L"コピーなどのファイル操作の実行中は、終わるまで待ちます。\n"
                     L"［キャンセル］を押すと、インストールを中止します（ファイル操作はそのまま続きます）。";
    cfg.cButtons = 1;
    cfg.pButtons = &button;
    cfg.pfCallback = WaitProc;
    cfg.lpCallbackData = reinterpret_cast<LONG_PTR>(&ctx);
    HRESULT hr = TaskDialogIndirect(&cfg, nullptr, nullptr, nullptr);
    if (FAILED(hr)) LE_LOG_ERROR(L"Install", L"画面を表示できません (hr=0x%08lX)", static_cast<unsigned long>(hr));
    return ctx.exited || AllExited(processes);
}

// 起動中の LightExplorer を、［×］と同じ手順で閉じて、終わるまで待つ（強制終了はしない）。やめるときは false。
// closedExe には、普段の設定フォルダのウィンドウを閉じたときに、その exe のパスを入れる（中止・失敗したときに起動し直すため）
bool CloseRunning(HWND owner, const std::wstring& target, std::wstring* closedExe) {
    for (;;) {
        Running run = FindRunning(target);
        if (run.Empty()) return true;
        // M11
        const wchar_t* problem = nullptr;
        for (HWND hwnd : run.windows) {
            // 設定画面・メッセージなどが開いている。閉じると入力の途中の内容が失われるため、利用者に任せる
            if (!IsWindowEnabled(hwnd)) {
                problem = L"LightExplorer で設定画面やメッセージなどが開いているため、閉じられません。\n"
                          L"その画面を閉じてから、［再試行］を押してください。";
            }
        }
        const wchar_t* const kCannotClose = L"LightExplorer を閉じられませんでした。\n"
                                            L"手動で閉じてから、［再試行］を押してください。";
        if (!problem && run.denied) problem = kCannotClose;
        if (!problem) {
            for (HWND hwnd : run.windows) {
                if (!PostMessageW(hwnd, WM_CLOSE, 0, 0) && IsWindow(hwnd)) problem = kCannotClose;
            }
        }
        if (!problem) {
            LE_LOG_INFO(L"Install", L"起動中の LightExplorer を閉じます（%u 個）", static_cast<unsigned>(run.processes.size()));
            bool exited = WaitForExit(owner, run.processes);
            if (run.mainWindow && (exited || !IsWindow(run.mainWindow))) *closedExe = run.mainExe;
            return exited;
        }
        LE_LOG_WARN(L"Install", L"起動中の LightExplorer を閉じられません");
        if (MessageBoxW(owner, problem, kSetupTitle, MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY) return false;
    }
}

// ---- インストール・更新 ----

// 自分自身を target に置く。別名でコピーしてから入れ替えるので、失敗しても今までの exe はそのまま残る。
// 失敗したら false（step にできなかったこと、error に理由）
bool PlaceExe(const std::wstring& target, const wchar_t** step, DWORD* error) {
    *step = L"インストール先のフォルダを作成できません。";
    if (!le::CreateDirectories(le::ParentDirectory(target))) {
        *error = GetLastError();
        return false;
    }
    *step = L"ファイルをコピーできません。";
    const std::wstring temp = target + L".new";
    SetFileAttributesW(temp.c_str(), FILE_ATTRIBUTE_NORMAL);  // 前に失敗したときの残り（あれば上書きする）
    if (!CopyFileW(ExePath().c_str(), temp.c_str(), FALSE)) {
        *error = GetLastError();
        DeleteFileW(temp.c_str());
        return false;
    }
    SetFileAttributesW(temp.c_str(), FILE_ATTRIBUTE_NORMAL);  // 読み取り専用の属性は引き継がない
    if (le::FileExists(target)) SetFileAttributesW(target.c_str(), FILE_ATTRIBUTE_NORMAL);
    *step = L"LightExplorer.exe を入れ替えられません。";
    for (int i = 0;; ++i) {
        if (MoveFileExW(temp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        *error = GetLastError();
        // セキュリティソフトの検査などで一時的に使用中のことがあるため、少し待って繰り返す
        if (i >= 20 || (*error != ERROR_ACCESS_DENIED && *error != ERROR_SHARING_VIOLATION)) break;
        Sleep(250);
    }
    DeleteFileW(temp.c_str());
    return false;
}

// 中止・失敗したときに、閉じた LightExplorer を起動し直す
void Relaunch(const std::wstring& exe) {
    if (exe.empty()) return;
    LE_LOG_INFO(L"Install", L"閉じた LightExplorer を起動し直します: %ls", exe.c_str());
    std::wstring cmd = L"\"" + exe + L"\"";
    DWORD pid = 0;
    if (LaunchProcess(nullptr, cmd, le::ParentDirectory(exe).c_str(), &pid)) {
        AllowSetForegroundWindow(pid);
    } else {
        LE_LOG_ERROR(L"Install", L"起動できません (エラー %lu)", GetLastError());
    }
}

enum class Origin { SetupFile, Menu };

std::wstring Install(HWND owner, Origin origin) {
    const std::wstring dir = InstallDir();
    if (dir.empty()) {
        LE_LOG_ERROR(L"Install", L"インストール先のフォルダを取得できません");
        MessageBoxW(owner, L"インストールできませんでした。\n\nインストール先のフォルダを取得できません。", kSetupTitle, MB_ICONERROR);
        return std::wstring();
    }
    const std::wstring target = dir + L"\\" + kExeName;
    const bool installed = le::FileExists(target);
    const std::wstring oldVersion = installed ? InstalledVersion() : std::wstring();
    const le::SetupKind kind = le::DecideSetupKind(installed, oldVersion, LE_VERSION_TEXT);
    const bool running = !FindRunning(target).Empty();
    const bool hasDesktop = ShortcutPointsTo(DesktopShortcutPath(), target);

    // M05：インストールの画面
    std::wstring heading;
    const wchar_t* button = nullptr;
    switch (kind) {
    case le::SetupKind::Install:
        heading = L"LightExplorer " LE_VERSION_TEXT L" をインストールします";
        button = L"インストール";
        break;
    case le::SetupKind::Update:
        heading = L"LightExplorer を " LE_VERSION_TEXT L" に更新します";
        button = L"更新";
        break;
    case le::SetupKind::Reinstall:
        heading = L"LightExplorer " LE_VERSION_TEXT L" を入れ直します";
        button = L"入れ直す";
        break;
    case le::SetupKind::Downgrade:
        heading = L"LightExplorer を前の版（" LE_VERSION_TEXT L"）に戻します";
        button = L"前の版に戻す";
        break;
    }
    std::wstring text = L"インストール先：\n" + dir + L"\n\n";
    if (installed) text += L"インストールされている版数：" + (oldVersion.empty() ? std::wstring(L"不明") : oldVersion) + L"\n";
    text += L"このファイルの版数：" LE_VERSION_TEXT L"\n\n管理者権限は不要です。";
    if (installed) text += L"設定とタブ情報はそのまま使えます。";
    if (running) text += L"\n起動中の LightExplorer は、タブ情報を保存して閉じます。";
    bool desktop = false;
    if (!Ask(owner, heading, text, button, L"キャンセル", kind == le::SetupKind::Downgrade,
             hasDesktop ? nullptr : L"デスクトップにショートカットを作る", &desktop)) {
        return std::wstring();
    }

    LE_LOG_INFO(L"Install", L"インストール開始: %ls（%ls → %ls）", ExePath().c_str(),
                installed ? (oldVersion.empty() ? L"不明" : oldVersion.c_str()) : L"なし", LE_VERSION_TEXT);
    std::wstring closedExe;
    if (!CloseRunning(owner, target, &closedExe)) {
        LE_LOG_INFO(L"Install", L"インストールを中止しました");
        Relaunch(closedExe);
        return std::wstring();
    }
    const wchar_t* step = L"";
    DWORD error = 0;
    if (!PlaceExe(target, &step, &error)) {
        LE_LOG_ERROR(L"Install", L"%ls (エラー %lu)", step, error);
        // M21
        std::wstring m = le::Fmt(L"インストールできませんでした。\n\n%ls（エラー：%lu）\n%ls", step, error, ErrorText(error).c_str());
        if (installed) m += L"\n\n今までの LightExplorer は、そのまま使えます。";
        MessageBoxW(owner, m.c_str(), kSetupTitle, MB_ICONERROR);
        Relaunch(closedExe);
        return std::wstring();
    }

    // ここから先は、失敗しても exe は使えるため、中止せずに知らせるだけにする
    std::wstring failed;
    HRESULT hr = CreateShortcut(ShortcutPath(), target);
    if (FAILED(hr)) {
        LE_LOG_ERROR(L"Install", L"スタートメニューのショートカットを作成できません (hr=0x%08lX)", static_cast<unsigned long>(hr));
        failed += L"\n・スタートメニューのショートカットの作成";
    }
    if (desktop) {
        hr = CreateShortcut(DesktopShortcutPath(), target);
        if (FAILED(hr)) {
            LE_LOG_ERROR(L"Install", L"デスクトップのショートカットを作成できません (hr=0x%08lX)", static_cast<unsigned long>(hr));
            failed += L"\n・デスクトップのショートカットの作成";
        }
    }
    LSTATUS st = RegisterApp(target);
    if (st != ERROR_SUCCESS) {
        LE_LOG_ERROR(L"Install", L"アンインストール情報を登録できません (エラー %ld)", static_cast<long>(st));
        failed += L"\n・「インストールされているアプリ」への登録";
    }
    LE_LOG_INFO(L"Install", L"インストール完了: %ls", target.c_str());

    // 配布用のファイルからの更新・入れ直しは、確認せずに起動する
    if (origin == Origin::SetupFile && kind != le::SetupKind::Install && failed.empty()) return target;
    // M06
    text = L"スタートメニューの「LightExplorer」から起動できます。";
    if (!failed.empty()) text = L"次の処理はできませんでした（詳しくはログ）：" + failed + L"\n\nインストール先：\n" + target;
    if (origin == Origin::Menu) text += L"\n\n［起動する］を押すと、このウィンドウを閉じて、インストールした LightExplorer を起動します。";
    return Ask(owner, L"インストールしました", text, L"起動する", L"あとで") ? target : std::wstring();
}
}  // namespace

bool IsRunningFromInstallDir() {
    return le::IEquals(le::ParentDirectory(ExePath()), InstallDir());
}

bool IsSetupExe() { return le::IsSetupFileName(ExePath()); }

std::wstring RunSetup() { return Install(nullptr, Origin::SetupFile); }

std::wstring RunInstall(HWND owner) {
    if (IsRunningFromInstallDir()) {
        MessageBoxW(owner, L"すでにインストール先から起動しています。", kTitle, MB_ICONINFORMATION);
        return std::wstring();
    }
    return Install(owner, Origin::Menu);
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
    // デスクトップのショートカットは、インストール先の exe を指すものだけを消す（利用者が別の用途で作ったものは残す）
    std::wstring desktop = DesktopShortcutPath();
    if (ShortcutPointsTo(desktop, InstallDir() + L"\\" + kExeName) && !DeleteFileW(desktop.c_str())) {
        LE_LOG_ERROR(L"Uninstall", L"ショートカットを削除できません: %ls (エラー %lu)", desktop.c_str(), GetLastError());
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
