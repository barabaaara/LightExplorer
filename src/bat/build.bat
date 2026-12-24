@echo off
rem ============================================================
rem  LightExplorer ビルド用バッチ（開発用。製品には含めない）
rem
rem  使い方（ダブルクリックでも実行できます）:
rem    build.bat                  Release / x64 でビルド（変更があった部分だけ）
rem    build.bat debug            Debug / x64 でビルド
rem    build.bat rebuild          すべて作り直す（rebuild.bat と同じ）
rem    nopause を付けると、終了時に一時停止しない
rem
rem  ・このバッチはソリューションの bat フォルダに置く
rem  ・Visual Studio 2019 以降の C++ ビルド環境を自動で探して使う
rem  ・ビルドのログは build\build.log に出力する
rem ============================================================
setlocal
rem ソリューションのフォルダ（bat の 1 つ上）へ移動
cd /d "%~dp0.."

set "CONFIG=Release"
set "TARGET=Build"
set "PAUSE_AT_END=1"
set "EXITCODE=0"

:parse
if "%~1"=="" goto :parsed
if /i "%~1"=="release" set "CONFIG=Release"
if /i "%~1"=="debug" set "CONFIG=Debug"
if /i "%~1"=="rebuild" set "TARGET=Rebuild"
if /i "%~1"=="nopause" set "PAUSE_AT_END="
shift
goto :parse
:parsed

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :novswhere

rem MSBuild と MSVC x86/x64 が揃っている最新の Visual Studio を使う
set "MSBUILD="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -version [16.0^,^) -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -find MSBuild\**\Bin\MSBuild.exe`) do (
  if not defined MSBUILD set "MSBUILD=%%i"
)
if not defined MSBUILD goto :nomsbuild

if not exist build mkdir build
echo MSBuild : %MSBUILD%
echo 構成    : %CONFIG% / x64 / %TARGET%
echo.
"%MSBUILD%" LightExplorer.sln /t:%TARGET% /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:minimal "/flp:LogFile=build\build.log;Encoding=UTF-8;Verbosity=normal"
if errorlevel 1 goto :fail

echo.
echo ===== ビルド成功 =====
echo 出力先: %CD%\build\x64\%CONFIG%\
goto :end

:novswhere
echo [エラー] vswhere.exe が見つかりません。Visual Studio 2019 以降がインストールされているか確認してください。
goto :fail

:nomsbuild
echo [エラー] C++ ビルド環境が見つかりません。Visual Studio 2019 以降の「C++ によるデスクトップ開発」がインストールされているか確認してください。
goto :fail

:fail
echo.
echo ===== ビルド失敗 =====
echo ログ: %CD%\build\build.log
set "EXITCODE=1"

:end
if defined PAUSE_AT_END pause
endlocal & exit /b %EXITCODE%
