// LightExplorer: エントリポイント
//
// 起動引数:
//   LightExplorer.exe [フォルダのパス]        フォルダを新しいタブで開く（起動中なら、そのウィンドウで開く）
//   /profile:<フォルダ>                        設定・タブ情報・ログの置き場所を変える（自動テスト用）
//   /perflog:<ファイル>                        各操作の所要時間を記録する（性能テスト用）
//   /uninstall                                 アンインストール（「インストールされているアプリ」から呼ばれる）
// ファイル名が LightExplorer_Setup_<版数>.exe のときは、インストールの画面を開く（ENV-03・08。設計書 4.12）
#include "AppCommon.h"
#include "ClipboardAsync.h"
#include "Diagnostics.h"
#include "Installer.h"
#include "MainWindow.h"
#include "ProcessReference.h"
#include "ProgressDialogFront.h"
#include "ShellLocation.h"
#include "SingleInstance.h"

HINSTANCE g_hInst = nullptr;

namespace {

struct Args {
    std::wstring path;
    std::wstring profile;
    std::wstring perflog;
    bool uninstall = false;
    bool cleanup = false;
    DWORD cleanupPid = 0;
    std::wstring cleanupInstallDir;
    bool cleanupDeleteSettings = false;
    std::wstring cleanupProfileDir;
    std::wstring cleanupDataDir;
};

Args ParseArgs() {
    Args a;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& s = args[i];
        if (le::IStartsWith(s, L"/profile:")) {
            a.profile = le::Trim(s.substr(9));
        } else if (le::IStartsWith(s, L"/perflog:")) {
            a.perflog = le::Trim(s.substr(9));
        } else if (le::IEquals(s, L"/uninstall")) {
            a.uninstall = true;
        } else if (le::IEquals(s, L"/uninstall-cleanup") && i + 5 < args.size()) {
            a.cleanup = true;
            a.cleanupPid = static_cast<DWORD>(le::ToInt(args[i + 1], 0));
            a.cleanupInstallDir = args[i + 2];
            a.cleanupDeleteSettings = args[i + 3] == L"1";
            a.cleanupProfileDir = args[i + 4];
            a.cleanupDataDir = args[i + 5];
            break;
        } else if (a.path.empty() && !s.empty() && s[0] != L'/') {
            a.path = s;
        }
    }
    return a;
}

std::wstring OsBuild() {
    const wchar_t* key = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    wchar_t build[64] = {};
    DWORD cb = sizeof(build);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, build, &cb);
    DWORD ubr = 0;
    cb = sizeof(ubr);
    RegGetValueW(HKEY_LOCAL_MACHINE, key, L"UBR", RRF_RT_REG_DWORD, nullptr, &ubr, &cb);
    return le::Fmt(L"%ls.%lu", build, ubr);
}

void LogLoad(const wchar_t* what, const std::wstring& path, const le::LoadInfo& info, std::vector<std::wstring>* messages) {
    for (const auto& w : info.warnings) LE_LOG_WARN(L"Load", L"%ls: %ls", what, w.c_str());
    if (info.result == le::LoadResult::Corrupt || info.result == le::LoadResult::Recovered) {
        LE_LOG_WARN(L"Load", L"%ls のファイルが壊れていました: %ls（退避先: %ls）", what, path.c_str(), info.brokenPath.c_str());
        // M10
        std::wstring m = le::Fmt(L"%ls のファイルを読み込めなかったため、%ls起動しました。", what,
                                 info.result == le::LoadResult::Recovered ? L"1 つ前に保存した状態で" : L"初期状態で");
        if (!info.brokenPath.empty()) m += L"\n元のファイルは次の場所に保存しました。\n" + info.brokenPath;
        messages->push_back(m);
    }
}

// 履歴のファイルの読み込みの結果（壊れていても起動時のメッセージは出さず、ログに残すだけ）
void LogHistoryLoad(const wchar_t* what, const le::LoadInfo& info, const wchar_t* fallback) {
    for (const auto& w : info.warnings) LE_LOG_WARN(L"Load", L"%ls: %ls", what, w.c_str());
    if (info.result == le::LoadResult::Corrupt) {
        LE_LOG_WARN(L"Load", L"%lsのファイルが壊れていたため、%lsで起動します（退避先: %ls）", what, fallback, info.brokenPath.c_str());
    }
}

// 設定・タブ情報・履歴を profile のフォルダから読み込む
MainWindow::StartupInfo LoadStartupInfo(const std::wstring& profile, const std::wstring& startupPath, const std::wstring& key) {
    MainWindow::StartupInfo info;
    info.settingsPath = profile + L"\\settings.ini";
    info.sessionPath = profile + L"\\session.ini";
    info.tabHistoryPath = profile + L"\\tabhistory.ini";
    info.historyPath = profile + L"\\history.ini";
    info.startupPath = startupPath;
    info.instanceKey = key;
    LogLoad(L"設定", info.settingsPath, le::LoadSettings(info.settingsPath, &info.settings), &info.startupMessages);
    LogLoad(L"タブ情報", info.sessionPath, le::LoadSession(info.sessionPath, &info.session), &info.startupMessages);
    // タブの戻る/進む履歴（RST-07。設計書 4.9）：タブ情報の各タブに読み込む。壊れていた場合は履歴なしで起動する
    double start = NowMs();
    LogHistoryLoad(L"戻る/進む履歴", le::LoadTabHistory(info.tabHistoryPath, &info.session), L"履歴なし");
    if (PerfLog::Instance().Enabled()) {
        size_t entries = 0;
        for (const auto& t : info.session.tabs) entries += t.back.size() + t.forward.size();
        PerfLog::Instance().Write(L"history-load", le::Fmt(L"%u tabs", static_cast<unsigned>(info.session.tabs.size())),
                                  NowMs() - start, static_cast<int>(entries));
    }
    // アドレスバーの履歴（NAV-09。設計書 4.17）：壊れていた場合は空の履歴で起動する
    LogHistoryLoad(L"アドレスバーの履歴", le::LoadAddressHistory(info.historyPath, &info.addressHistory), L"空の履歴");
    return info;
}

// WM_QUIT が届くまで（メイン ウィンドウが閉じるまで）メッセージを処理する
void RunMessageLoop(MainWindow& win) {
    MSG msg;
    for (;;) {
        ProgressDialogFront::OnLoopIdle();  // メッセージ待ち（本体は応答できる）
        if (GetMessageW(&msg, nullptr, 0, 0) <= 0) break;
        ProgressDialogFront::OnLoopMessage();  // メッセージの処理を始める（戻らなければ固まったとみなす）
        ClipboardAsync::OnMessage(msg);  // 貼り付けキーの検知（メッセージは処理しない）
        if (win.PreTranslate(&msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

// インストールした exe の起動
void LaunchInstalled(const std::wstring& exe) {
    std::wstring cmd = L"\"" + exe + L"\"";
    std::wstring dir = le::ParentDirectory(exe);
    DWORD pid = 0;
    if (LaunchProcess(nullptr, cmd, dir.c_str(), &pid)) {
        AllowSetForegroundWindow(pid);  // 新しいウィンドウが前面に出られるように
    } else {
        LE_LOG_ERROR(L"App", L"インストールした exe を起動できません (エラー %lu)", GetLastError());
    }
}

// お知らせ欄の［再起動］（REL-05。設計書 4.15）：同じ設定フォルダで起動し直す（フォルダのパスの引数は付けない）
void RestartSelf(const Args& args) {
    wchar_t exe[MAX_PATH * 4] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 4);
    auto quoted = [](std::wstring v) {
        while (!v.empty() && v.back() == L'\\') v.pop_back();  // 「\"」が引用符の終わりと解釈されないように
        return L" \"" + v + L"\"";
    };
    std::wstring cmd = L"\"" + std::wstring(exe) + L"\"";
    if (!args.profile.empty()) cmd += quoted(L"/profile:" + args.profile);
    if (!args.perflog.empty()) cmd += quoted(L"/perflog:" + args.perflog);
    DWORD pid = 0;
    if (LaunchProcess(exe, cmd, nullptr, &pid)) {
        AllowSetForegroundWindow(pid);  // 新しいウィンドウが前面に出られるように
    } else {
        LE_LOG_ERROR(L"App", L"再起動のための起動ができません (エラー %lu)", GetLastError());
    }
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;
    Args args = ParseArgs();
    std::wstring appData = KnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_DEFAULT) + L"\\LightExplorer";
    std::wstring localData = KnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_DEFAULT) + L"\\LightExplorer";
    std::wstring profile = args.profile.empty() ? appData : args.profile;
    std::wstring logDir = args.profile.empty() ? localData + L"\\logs" : args.profile + L"\\logs";
    le::Logger::Instance().Init(logDir);
    InstallCrashHandler(logDir);

    if (args.cleanup) {
        return Installer::RunUninstallCleanup(args.cleanupPid, args.cleanupInstallDir, args.cleanupDeleteSettings,
                                              args.cleanupProfileDir, args.cleanupDataDir);
    }
    if (args.uninstall) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        int r = Installer::RunUninstall(le::HashHex(le::ToLower(appData)), appData, localData);
        if (SUCCEEDED(hr)) CoUninitialize();
        return r;
    }

    if (Installer::IsSetupExe()) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        std::wstring exe = Installer::RunSetup();
        if (SUCCEEDED(hr)) CoUninitialize();
        if (!exe.empty()) LaunchInstalled(exe);
        return 0;
    }

    // 多重起動の防止（ETC-04）。2 回目の起動は、引数を起動中のウィンドウへ渡して終わる
    std::wstring key = le::HashHex(le::ToLower(profile));
    SingleInstance instance(key);
    if (!instance.IsFirst()) {
        if (!SingleInstance::Forward(key, args.path)) {
            // 起動中の LightExplorer のウィンドウが見つからない・応答しない（前回の LightExplorer が終了処理中など）
            LE_LOG_WARN(L"App", L"起動中の LightExplorer に切り替えられませんでした");
            MessageBoxW(nullptr,
                        L"起動中の LightExplorer に切り替えられませんでした。\n"
                        L"前回の LightExplorer が終了処理中か、応答していない可能性があります。"
                        L"しばらく待ってから起動し直すか、タスク マネージャーで LightExplorer を終了してから起動してください。",
                        L"LightExplorer", MB_ICONWARNING);
        }
        return 0;
    }
    if (!args.perflog.empty()) PerfLog::Instance().Init(args.perflog);

    if (FAILED(OleInitialize(nullptr))) {
        LE_LOG_ERROR(L"App", L"OleInitialize に失敗しました");
        return 1;
    }
    // コピー等のファイル操作を別スレッドで動かし、操作中も本体を使えるようにする（ProcessReference.h）
    ProcessReference processRef;
    processRef.Register();
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES | ICC_UPDOWN_CLASS};
    InitCommonControlsEx(&icc);
    LE_LOG_INFO(L"App", L"起動 版数 %ls / OS ビルド %ls / 設定フォルダ %ls", LE_VERSION_TEXT, OsBuild().c_str(), profile.c_str());

    int ret = 0;
    std::wstring launch;
    bool restart = false;
    {
        MainWindow win(LoadStartupInfo(profile, args.path, key));
        if (!win.Create(nCmdShow)) {
            ret = 1;
        } else {
            ClipboardAsync::Start();                 // 貼り付けによるコピー等を別スレッドで動かす
            ProgressDialogFront::Start(win.Hwnd());  // コピー等の進捗ダイアログを本体の前面に保つ
            RunMessageLoop(win);
        }
        ClipboardAsync::Stop();
        ProgressDialogFront::Stop();
        launch = win.LaunchAfterExit();
        restart = win.RestartRequested();
    }
    // 待っている間も新しく起動できるよう、多重起動の防止を先に解く（タブ情報はウィンドウを閉じたときに保存済み）
    instance.Release();
    // 実行中のコピー等があれば、終わるまで待つ（ウィンドウは閉じた後。途中で止めるとファイルが中途半端になるため）
    processRef.ReleaseAndWait();
    ReleaseSearchResources();
    OleUninitialize();
    LE_LOG_INFO(L"App", L"終了");

    // どちらも、多重起動の防止を解いた後で起動する
    if (!launch.empty()) LaunchInstalled(launch);
    if (restart) RestartSelf(args);
    return ret;
}
