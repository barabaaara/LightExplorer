// LightExplorer 試作（技術選定用）: エントリポイント
//
// 起動方法:
//   LightExplorerPoC.exe                      手動確認モード（共有ツリー方式、保持数 N=3）
//   LightExplorerPoC.exe /side:frames /cache:5 サイドパネル方式・保持数を指定して手動確認
//   LightExplorerPoC.exe /benchall            全パターン計測（メニュー「計測」からも実行できる）
//   LightExplorerPoC.exe /uninstall           アンインストール（「インストールされているアプリ」から呼ばれる）
#include "common.h"
#include "mainwindow.h"
#include "install.h"

namespace {

bool StartsWithI(const std::wstring& s, const wchar_t* prefix) {
    size_t n = wcslen(prefix);
    return s.size() >= n && _wcsnicmp(s.c_str(), prefix, n) == 0;
}

// 子プロセスとして自分自身を起動し、終了を待つ
bool RunChild(const std::wstring& args, DWORD timeoutMs, const std::wstring& summary, const std::wstring& label) {
    std::wstring cmd = L"\"" + ExePath() + L"\" " + args;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        AppendText(summary, Fmt(L"\n[エラー] %ls の起動に失敗しました（エラー %lu）\n", label.c_str(), GetLastError()));
        return false;
    }
    CloseHandle(pi.hThread);
    DWORD w = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (w == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        AppendText(summary, Fmt(L"\n[エラー] %ls が時間内に終わらなかったため中断しました\n", label.c_str()));
    }
    CloseHandle(pi.hProcess);
    return w == WAIT_OBJECT_0;
}

int RunBenchAll() {
    PrepareBenchFolders();
    SYSTEMTIME st;
    GetLocalTime(&st);
    std::wstring dir = ResultsDir() + Fmt(L"\\run_%04u%02u%02u_%02u%02u%02u", st.wYear, st.wMonth, st.wDay, st.wHour,
                                          st.wMinute, st.wSecond);
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring summary = dir + L"\\summary.txt";
    std::wstring tabSource;
    std::vector<std::wstring> tabs = LoadTabList(&tabSource);
    std::wstring head = L"LightExplorer 試作 計測結果\n\n" + EnvInfoText() +
                        Fmt(L"タブ一覧: %ls（%d 行）\n", tabSource.c_str(), static_cast<int>(tabs.size())) +
                        L"\n目標: 起動 1 秒以内／タブ切り替え・フォルダ移動 0.3 秒以内／メモリ 180 MB 以下\n" +
                        L"メモリの「プライベートWS」がタスクマネージャーの「メモリ」列に近い値です。\n\n";
    AppendText(summary, head);

    std::wstring out = L"/out:\"" + dir + L"\"";
    // ディスクのキャッシュを温めるための起動（計測対象外）
    RunChild(L"/bench /quick /side:tree /cache:1 " + out, 120000, summary, L"ウォームアップ");
    struct C { bool frames; int n; };
    const C configs[] = {{false, 1}, {false, 3}, {false, 5}, {true, 1}, {true, 3}, {true, 5}};
    for (const C& c : configs) {
        Sleep(2000);
        Config cfg;
        cfg.frames = c.frames;
        cfg.cacheN = c.n;
        RunChild(Fmt(L"/bench /side:%ls /cache:%d ", c.frames ? L"frames" : L"tree", c.n) + out, 600000, summary,
                 ConfigLabel(cfg));
    }
    AppendText(summary, L"\n（計測終了 " + NowText() + L"）\n");
    MessageBoxW(nullptr, (L"全パターン計測が完了しました。\n\n結果:\n" + summary).c_str(), L"LightExplorer 試作",
                MB_ICONINFORMATION | MB_SETFOREGROUND);
    return 0;
}

}  // namespace

int APIENTRY wWinMain(HINSTANCE hInst, HINSTANCE, LPWSTR, int nCmdShow) {
    g_hInst = hInst;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);

    Config cfg;
    bool benchAll = false, install = false, uninstall = false, cleanup = false;
    DWORD cleanupPid = 0;
    std::wstring cleanupDir, cleanupLog;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::wstring& a = args[i];
        if (_wcsicmp(a.c_str(), L"/benchall") == 0) benchAll = true;
        else if (_wcsicmp(a.c_str(), L"/bench") == 0) cfg.bench = true;
        else if (_wcsicmp(a.c_str(), L"/quick") == 0) cfg.quick = true;
        else if (_wcsicmp(a.c_str(), L"/side:frames") == 0) cfg.frames = true;
        else if (_wcsicmp(a.c_str(), L"/side:tree") == 0) cfg.frames = false;
        else if (StartsWithI(a, L"/cache:")) cfg.cacheN = std::max(1, std::min(50, _wtoi(a.c_str() + 7)));
        else if (StartsWithI(a, L"/out:")) cfg.outDir = a.substr(5);
        else if (_wcsicmp(a.c_str(), L"/install") == 0) install = true;
        else if (_wcsicmp(a.c_str(), L"/uninstall") == 0) uninstall = true;
        else if (_wcsicmp(a.c_str(), L"/uninstall-cleanup") == 0 && i + 2 < args.size()) {
            cleanup = true;
            cleanupPid = static_cast<DWORD>(_wtoi(args[i + 1].c_str()));
            cleanupDir = args[i + 2];
            if (i + 3 < args.size()) cleanupLog = args[i + 3];
            break;
        }
    }

    if (cleanup) return RunUninstallCleanup(cleanupPid, cleanupDir, cleanupLog);
    if (benchAll) return RunBenchAll();

    if (FAILED(OleInitialize(nullptr))) return 1;
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_TAB_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    int ret = 0;
    if (install) {
        RunInstall(nullptr);
    } else if (uninstall) {
        RunUninstall(nullptr);
    } else {
        if (cfg.bench) PrepareBenchFolders();
        MainWindow win(cfg);
        if (!win.Create(cfg.bench ? SW_SHOWNORMAL : nCmdShow)) {
            ret = 1;
        } else {
            MSG msg;
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (win.PreTranslate(&msg)) continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            ret = static_cast<int>(msg.wParam);
        }
    }
    OleUninitialize();
    return ret;
}
