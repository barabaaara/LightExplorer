@echo off
rem ============================================================
rem  LightExplorer ビルド用バッチ（開発用。製品には含めない）
rem
rem  使い方（ダブルクリックでも実行できます）:
rem    build.bat                  Release / x64 でビルド（変更があった部分だけ）
rem    build.bat debug            Debug / x64 でビルド
rem    build.bat rebuild          すべて作り直す（rebuild.bat と同じ）
rem    nopause を付けると、終了時に一時停止しない（ビルドツールのインストールの確認も出さない）
rem    needtests を付けると、テスト用の部品がないときにエラーにする（test.bat から呼ぶとき用）
rem
rem  ・このバッチはソリューションの bat フォルダに置く
rem  ・Visual Studio 2019 以降、または Build Tools for Visual Studio の C++ ビルド環境を自動で探して使う
rem    （複数入っているときは最も新しいもの。コンパイラはその標準のもの）
rem  ・見つからないときは、最新の Build Tools for Visual Studio を自動でインストールするかを確認する
rem  ・テスト用の部品（Microsoft C++ 単体テスト フレームワーク）がないときは、本体だけをビルドする
rem  ・ビルドのログは build\build.log に出力する
rem ============================================================
setlocal
rem ソリューションのフォルダ（bat の 1 つ上）へ移動
cd /d "%~dp0.."

set "CONFIG=Release"
set "TARGET=Build"
set "PAUSE_AT_END=1"
set "NEEDTESTS="
set "EXITCODE=0"

:parse
if "%~1"=="" goto :parsed
if /i "%~1"=="release" set "CONFIG=Release"
if /i "%~1"=="debug" set "CONFIG=Debug"
if /i "%~1"=="rebuild" set "TARGET=Rebuild"
if /i "%~1"=="nopause" set "PAUSE_AT_END="
if /i "%~1"=="needtests" set "NEEDTESTS=1"
shift
goto :parse
:parsed

rem ---- C++ のビルド環境を探す ----
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
rem MSBuild と MSVC x86/x64 が揃っている最新の Visual Studio（Build Tools を含む）を使う
set "VSREQ=-latest -version [16.0^,^) -products * -requires Microsoft.Component.MSBuild Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
call :findtools
if not defined MSBUILD goto :notfound

:found
rem コンパイラの版（表示用）
set "MSVCVER="
set "VERFILE=%VSPATH%\VC\Auxiliary\Build\Microsoft.VCToolsVersion.default.txt"
if exist "%VERFILE%" set /p MSVCVER=<"%VERFILE%"

rem テスト用の部品がなければ、本体だけをビルドする
set "BUILDTARGETS=%TARGET%"
set "SCOPE=すべて（本体とテスト）"
if exist "%VSPATH%\VC\Auxiliary\VS\UnitTest\include\CppUnitTest.h" goto :build
if defined NEEDTESTS goto :notests
set "SCOPE=本体だけ"
set "BUILDTARGETS=LightExplorer"
if /i "%TARGET%"=="Rebuild" set "BUILDTARGETS=LightExplorerCore:Rebuild;LightExplorer:Rebuild"

:build
if not exist build mkdir build
echo 使うもの: %VSNAME%（コンパイラ MSVC %MSVCVER%）
echo MSBuild : %MSBUILD%
echo 構成    : %CONFIG% / x64 / %TARGET%
echo 対象    : %SCOPE%
if "%SCOPE%"=="本体だけ" echo 　　　　　テスト用の部品（Microsoft C++ 単体テスト フレームワーク）がないため、テストはビルドしません。
echo.
"%MSBUILD%" LightExplorer.sln "/t:%BUILDTARGETS%" /p:Configuration=%CONFIG% /p:Platform=x64 /m /nologo /v:minimal "/flp:LogFile=build\build.log;Encoding=UTF-8;Verbosity=normal"
if errorlevel 1 goto :fail

echo.
echo ===== ビルド成功 =====
echo 出力先: %CD%\build\x64\%CONFIG%\
goto :end

rem ---- ビルド環境が見つからないとき ----
:notfound
echo.
echo ===== C++ のビルドツールが見つかりません =====
echo ビルドには、Microsoft の C++ ビルドツール（Visual Studio 2019 以降、または Build Tools for Visual Studio の
echo 「C++ によるデスクトップ開発」）が必要です。
if not defined PAUSE_AT_END goto :guide_nopause
where winget >nul 2>nul
if errorlevel 1 goto :nowinget
echo.
echo 最新の Build Tools for Visual Studio を、自動でインストールできます。
echo ・入れるもの: 「C++ によるデスクトップ開発」の標準の構成（Visual Studio の画面は入りません）
echo ・容量      : 6 GB 前後。インターネットからダウンロードするため、時間がかかります。
echo ・権限      : 管理者権限が必要です。途中で Windows の確認画面が出たら［はい］を選んでください。
echo ・ライセンス: インストールすると、Microsoft のライセンス条項に同意したことになります。
echo 　　　　　　　https://visualstudio.microsoft.com/license-terms/
echo ・会社の PC では、インストールしてよいかを先に確認してください。
echo.
choice /c YN /n /m "インストールしますか？（y: インストールしてビルドする / n: やめる）: "
if errorlevel 2 goto :declined
if not errorlevel 1 goto :declined

echo.
echo ===== Build Tools for Visual Studio のインストール =====
winget install --id Microsoft.VisualStudio.BuildTools --exact --source winget --override "--passive --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
set "INSTALLRC=%errorlevel%"
rem 終了コードは再起動の要否などでも変わるため、使える状態になったかを探し直して判断する
call :findtools
if not defined MSBUILD goto :installfail
if "%VSREBOOT%"=="1" goto :needreboot
echo.
echo ===== インストール完了。続けてビルドします =====
goto :found

:needreboot
echo.
echo ===== インストール完了。PC の再起動が必要です =====
echo 再起動してから、もう一度このバッチを実行してください。
goto :stop

:installfail
echo.
echo [エラー] ビルドツールをインストールできませんでした（winget の終了コード: %INSTALLRC%）。
echo 確認画面で［いいえ］を選んだ場合のほか、会社の PC では winget やダウンロードが制限されていることがあります。
goto :guide

:nowinget
echo.
echo この PC では winget コマンドが使えないため、自動ではインストールできません。
goto :guide

:declined
echo.
echo インストールしませんでした。
goto :guide

:guide_nopause
echo.
echo build.bat をダブルクリックで実行すると、自動でインストールするかを選べます。
goto :guide

:guide
echo.
echo 手動でインストールする場合:
echo   1. https://aka.ms/vs/stable/vs_buildtools.exe をダウンロードして実行する
echo   2. 「C++ によるデスクトップ開発」にチェックを付けて、［インストール］を押す
echo   3. 終わったら、もう一度このバッチを実行する
echo   ※ Visual Studio や Build Tools がすでに入っている場合は、スタートメニューの「Visual Studio Installer」を開き、
echo      ［変更］から「C++ によるデスクトップ開発」を追加してください。
goto :stop

:notests
echo.
echo [エラー] テスト用の部品（Microsoft C++ 単体テスト フレームワーク）が見つからないため、テストをビルドできません。
echo 使おうとしたもの: %VSNAME%
echo 「Visual Studio Installer」の［変更］→［個別のコンポーネント］で「テスト ツールのコア機能」を追加してください。
echo 追加しても見つからない場合は、Visual Studio（Community など）の「C++ によるデスクトップ開発」が必要です。
echo 本体だけなら build.bat でビルドできます。
goto :stop

:fail
echo.
echo ===== ビルド失敗 =====
echo ログ: %CD%\build\build.log
goto :stop

:stop
set "EXITCODE=1"

:end
if defined PAUSE_AT_END pause
endlocal & exit /b %EXITCODE%

rem ---- C++ のビルド環境を探す（VSPATH: 場所、VSNAME: 名前、VSREBOOT: 再起動が必要なら 1、MSBUILD: MSBuild.exe。なければ空）----
:findtools
set "VSPATH="
set "VSNAME="
set "VSREBOOT="
set "MSBUILD="
if not exist "%VSWHERE%" exit /b 0
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" %VSREQ% -property installationPath`) do (
  if not defined VSPATH set "VSPATH=%%i"
)
if not defined VSPATH exit /b 0
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" %VSREQ% -property displayName`) do (
  if not defined VSNAME set "VSNAME=%%i"
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" %VSREQ% -property isRebootRequired`) do (
  if not defined VSREBOOT set "VSREBOOT=%%i"
)
if /i "%VSREBOOT%"=="true" set "VSREBOOT=1"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" %VSREQ% -find MSBuild\**\Bin\MSBuild.exe`) do (
  if not defined MSBUILD set "MSBUILD=%%i"
)
exit /b 0