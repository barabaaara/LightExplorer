@echo off
rem ============================================================
rem  LightExplorer 配布用のファイル（インストーラ）を作るバッチ（開発用。製品には含めない）
rem
rem  使い方（ダブルクリックでも実行できます）:
rem    package.bat                Release / x64 ですべて作り直し、dist\LightExplorer_Setup_<版数>.exe を作る
rem    nopause を付けると、終了時に一時停止しない
rem
rem  ・作る前に、app\version.h の版数を上げておく（ファイルの名前にも使われる）
rem  ・できるファイルの中身は LightExplorer.exe と同じ。名前に「Setup」が入っていると、インストールの画面が開く
rem  ・ビルドは同じフォルダの build.bat で行う
rem ============================================================
setlocal
set "BATDIR=%~dp0"
rem ソリューションのフォルダ（bat の 1 つ上）へ移動
cd /d "%BATDIR%.."

set "PAUSE_AT_END=1"
set "EXITCODE=0"
if /i "%~1"=="nopause" set "PAUSE_AT_END="

rem ---- 版数を読み取る ----
set "VER="
for /f "tokens=3" %%v in ('findstr /b /c:"#define LE_VERSION_STRING " app\version.h') do set "VER=%%~v"
if not defined VER goto :nover

rem ---- ビルド ----
call "%BATDIR%build.bat" release rebuild nopause
if errorlevel 1 goto :buildfail

rem ---- 配布用の名前でコピーする ----
set "OUT=dist\LightExplorer_Setup_%VER%.exe"
if not exist dist mkdir dist
copy /y "build\x64\Release\LightExplorer.exe" "%OUT%" >nul
if errorlevel 1 goto :copyfail

echo.
echo ===== 配布用のファイルを作りました =====
echo 版数    : %VER%
echo ファイル: %CD%\%OUT%
echo ダブルクリックすると、インストール（または更新）の画面が開きます。
goto :end

:nover
echo [エラー] app\version.h から版数を読み取れません。
goto :stop

:buildfail
echo.
echo ===== ビルド失敗のため、配布用のファイルは作りませんでした =====
goto :stop

:copyfail
echo.
echo [エラー] %OUT% を作れませんでした。
echo 同じ名前のファイルを開いている（インストールの画面を出したままなど）場合は、閉じてからやり直してください。
goto :stop

:stop
set "EXITCODE=1"

:end
if defined PAUSE_AT_END pause
endlocal & exit /b %EXITCODE%
