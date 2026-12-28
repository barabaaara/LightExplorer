@echo off
rem ============================================================
rem  LightExplorer テスト用バッチ（開発用。製品には含めない）
rem
rem  使い方（ダブルクリックでも実行できます）:
rem    test.bat                単体テストを実行する（1 分以内）
rem    test.bat ui             UI テストを実行する（10 から 15 分。実行中は PC を操作しない）
rem    test.bat perf           性能テストを実行する（5 から 10 分。実行中は PC を操作しない）
rem    test.bat endurance      耐久テストを実行する（30 から 60 分。実行中は PC を操作しない）
rem    test.bat all            すべてのテストを実行する（1 から 1.5 時間。診断は含まない）
rem    test.bat diag           診断：資源の増え方の原因を切り分ける（10 から 15 分。実行中は PC を操作しない）
rem                            DG-03・06 は Windows のエクスプローラーのウィンドウを 1 つ開いて閉じる
rem                            （エクスプローラーのウィンドウをすべて閉じてから実行する。使わないときは only:DG01+DG02+DG04+DG05）
rem    debug を付けると Debug / x64 でビルド・実行する
rem    nopause を付けると、途中と終了時に一時停止しない
rem    sidepanel を付けると、性能テストをサイドパネル表示ありで行う（既定は非表示）
rem    only:<名前の一部> を付けると、その名前のテストだけを実行する（例：test.bat endurance only:ED05）
rem      複数のときは + でつなぐ（例：test.bat endurance only:ED04+ED07）
rem
rem  ・実行前に build.bat でビルドする（ビルドツールやテスト用の部品がなければ、テストはしない）
rem  ・テストで使うファイルは testdata\ の中だけに作る
rem  ・結果は testdata\results\ に出力する
rem      unit.trx / ui.trx / perf.trx / endurance.trx   テスト結果（全項目の合否）
rem      *_console.log                                 実行時の表示内容
rem      perf_summary.txt / endurance_summary.txt      測った値のまとめ
rem      diag.trx / diag_summary.txt                   診断の結果
rem ============================================================
setlocal
rem このバッチのフォルダ（shift で %0 が変わる前に覚えておく）
set "BATDIR=%~dp0"
rem ソリューションのフォルダ（bat の 1 つ上）へ移動
cd /d "%BATDIR%.."

set "CONFIG=Release"
set "MODE=unit"
set "PAUSE_AT_END=1"
set "EXITCODE=0"

:parse
if "%~1"=="" goto :parsed
if /i "%~1"=="release" set "CONFIG=Release"
if /i "%~1"=="debug" set "CONFIG=Debug"
if /i "%~1"=="unit" set "MODE=unit"
if /i "%~1"=="ui" set "MODE=ui"
if /i "%~1"=="perf" set "MODE=perf"
if /i "%~1"=="endurance" set "MODE=endurance"
if /i "%~1"=="all" set "MODE=all"
if /i "%~1"=="diag" set "MODE=diag"
if /i "%~1"=="nopause" set "PAUSE_AT_END="
if /i "%~1"=="sidepanel" set "LE_TEST_SIDEPANEL=1"
set "ARG=%~1"
if /i "%ARG:~0,5%"=="only:" set "ONLY=%ARG:~5%"
shift
goto :parse
:parsed

rem ---- ビルド ----
call "%BATDIR%build.bat" %CONFIG% nopause needtests
if errorlevel 1 goto :buildfail

rem ---- vstest.console.exe（Visual Studio 付属のテスト実行ツール）を探す ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novstest
set "VSTEST="
rem build.bat と同じ Visual Studio のテスト実行ツールを使う
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -version [16.0^,^) -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
  if not defined VSTEST if exist "%%i\Common7\IDE\Extensions\TestPlatform\vstest.console.exe" set "VSTEST=%%i\Common7\IDE\Extensions\TestPlatform\vstest.console.exe"
  if not defined VSTEST if exist "%%i\Common7\IDE\CommonExtensions\Microsoft\TestWindow\vstest.console.exe" set "VSTEST=%%i\Common7\IDE\CommonExtensions\Microsoft\TestWindow\vstest.console.exe"
)
if not defined VSTEST goto :novstest

set "RESULTS=testdata\results"
if not exist "%RESULTS%" mkdir "%RESULTS%"
rem テストが testdata の場所を見つけられるように、ソリューションのフォルダを渡す
set "LE_SOLUTION_DIR=%CD%"
echo vstest  : %VSTEST%

if /i "%MODE%"=="ui" goto :screen
if /i "%MODE%"=="perf" goto :screen
if /i "%MODE%"=="endurance" goto :screen
if /i "%MODE%"=="diag" goto :screen

rem ---- 単体テスト ----
call :runtests unit LightExplorer.UnitTests "" 単体テスト
if errorlevel 1 set "EXITCODE=1"
if /i not "%MODE%"=="all" goto :end

:screen
rem ---- 画面を操作するテスト（UI・性能・耐久）----
echo.
echo ===== 画面を操作するテストの前に =====
if /i "%MODE%"=="ui" echo ・UI テストは 10 から 15 分かかります。
if /i "%MODE%"=="perf" echo ・性能テストは 5 から 10 分かかります。
if /i "%MODE%"=="endurance" echo ・耐久テストは 30 から 60 分かかります。
if /i "%MODE%"=="all" echo ・UI・性能・耐久テストで 1 時間から 1 時間半かかります。
if /i "%MODE%"=="diag" echo ・診断は 10 から 15 分かかります。画面の中央に右クリックメニューが何度も表示されます。
if /i "%MODE%"=="diag" echo ・DG-03・DG-06 では Windows のエクスプローラーのウィンドウを 1 つ開き、testdata\work を表示して、終わったら閉じます。
if /i "%MODE%"=="diag" echo 　エクスプローラーのウィンドウは、すべて閉じておいてください（開いていると DG-03・DG-06 は中止します）。
echo ・実行中はマウスとキーボードを操作しないでください。
echo ・リモートデスクトップの画面は最小化しないでください（画面の操作ができなくなります）。
echo ・テスト用の LightExplorer が何度も起動・終了します（普段使っているものはそのままで大丈夫です）。
echo ・クリップボードの内容は、コピーのテストで上書きされます。
echo.
if defined PAUSE_AT_END pause
if /i "%MODE%"=="perf" goto :perf
if /i "%MODE%"=="endurance" goto :endurance
if /i "%MODE%"=="diag" goto :diag
call :runtests ui LightExplorer.UITests LightExplorerUITests UI テスト
if errorlevel 1 set "EXITCODE=1"
if /i not "%MODE%"=="all" goto :end
:perf
if exist "%RESULTS%\perf_summary.txt" del /q "%RESULTS%\perf_summary.txt"
call :runtests perf LightExplorer.UITests LightExplorerPerfTests 性能テスト
if errorlevel 1 set "EXITCODE=1"
call :showsummary "%RESULTS%\perf_summary.txt"
if /i not "%MODE%"=="all" goto :end
:endurance
if exist "%RESULTS%\endurance_summary.txt" del /q "%RESULTS%\endurance_summary.txt"
call :runtests endurance LightExplorer.UITests LightExplorerEnduranceTests 耐久テスト
if errorlevel 1 set "EXITCODE=1"
call :showsummary "%RESULTS%\endurance_summary.txt"
goto :end

rem ---- 診断（資源の増え方の原因の切り分け。合否は判定せず、測った値を diag_summary.txt に記録する）----
:diag
if exist "%RESULTS%\diag_summary.txt" del /q "%RESULTS%\diag_summary.txt"
call :runtests diag LightExplorer.UITests LightExplorerDiagnostics 診断
if errorlevel 1 set "EXITCODE=1"
call :showsummary "%RESULTS%\diag_summary.txt"
goto :end

rem ---- 測った値のまとめ（UTF-8）を表示する。文字化けしないよう、表示の間だけコード ページを UTF-8 にする ----
:showsummary
if not exist "%~1" exit /b 0
set "OLDCP="
for /f "tokens=2 delims=:" %%c in ('chcp') do set "OLDCP=%%c"
set "OLDCP=%OLDCP: =%"
set "OLDCP=%OLDCP:.=%"
echo.
chcp 65001 >nul
type "%~1"
if defined OLDCP chcp %OLDCP% >nul
echo.
exit /b 0

rem ---- テストの実行（%1: 結果の名前、%2: テストの DLL 名、%3: 実行するテストの名前空間（"" はすべて）、%4 以降: 表示名）----
:runtests
set "RUNNAME=%~1"
set "TESTDLL=build\x64\%CONFIG%\%~2.dll"
set "FILTER="
if not "%~3"=="" set "FILTER=/Tests:%~3"
if defined ONLY set "FILTER=/Tests:%ONLY:+=,%"
set "TITLE=%4 %5"
if not exist "%TESTDLL%" goto :nodll
if exist "%RESULTS%\%RUNNAME%.trx" del /q "%RESULTS%\%RUNNAME%.trx"
if exist "%RESULTS%\%RUNNAME%_console.log" del /q "%RESULTS%\%RUNNAME%_console.log"
echo.
echo ===== %TITLE% =====
echo テスト  : %CD%\%TESTDLL%
echo.
"%VSTEST%" "%TESTDLL%" %FILTER% /Platform:x64 "/Logger:trx;LogFileName=%RUNNAME%.trx" "/ResultsDirectory:%RESULTS%" > "%RESULTS%\%RUNNAME%_console.log" 2>&1
set "RC=%errorlevel%"
type "%RESULTS%\%RUNNAME%_console.log"
echo.
if not "%RC%"=="0" goto :runfail
echo ===== %TITLE% 成功 =====
echo 結果: %CD%\%RESULTS%\%RUNNAME%.trx
exit /b 0
:runfail
echo ===== %TITLE% 失敗あり =====
echo 結果: %CD%\%RESULTS%\%RUNNAME%.trx
echo 表示: %CD%\%RESULTS%\%RUNNAME%_console.log
exit /b 1
:nodll
echo [エラー] テスト用の DLL が見つかりません: %CD%\%TESTDLL%
exit /b 1

:buildfail
echo.
echo ===== ビルド失敗のため、テストを実行しませんでした =====
echo ログ: %CD%\build\build.log
set "EXITCODE=1"
goto :end

:novstest
echo [エラー] vstest.console.exe（テスト実行ツール）が見つかりません。
echo 「Visual Studio Installer」の［変更］→［個別のコンポーネント］で「テスト ツールのコア機能」を追加してください。
set "EXITCODE=1"
goto :end

:end
if defined PAUSE_AT_END pause
endlocal & exit /b %EXITCODE%