@echo off
rem ============================================================
rem  LightExplorer リビルド用バッチ（開発用。製品には含めない）
rem
rem  ビルドの中間ファイルを使わず、すべて作り直す。
rem  使い方（ダブルクリックでも実行できます）:
rem    rebuild.bat                Release / x64 ですべて作り直す
rem    rebuild.bat debug          Debug / x64 ですべて作り直す
rem    nopause を付けると、終了時に一時停止しない
rem
rem  処理の本体は同じフォルダの build.bat
rem ============================================================
call "%~dp0build.bat" rebuild %*
exit /b %errorlevel%
