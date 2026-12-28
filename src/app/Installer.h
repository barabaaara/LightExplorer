// LightExplorer: インストール・更新・アンインストール（管理者権限なし、ユーザー単位。設計書 3.12、4.12）
#pragma once
#include "AppCommon.h"

namespace Installer {

std::wstring InstallDir();
bool IsRunningFromInstallDir();
// 配布用のファイル（LightExplorer_Setup_<版数>.exe）として起動したか
bool IsSetupExe();

// 配布用のファイルからのインストール・更新。続けて起動する exe のパスを返す（起動しないときは空）
std::wstring RunSetup();
// メニューの「このPCにインストール」。owner を閉じて、インストールした exe を起動するときは、そのパスを返す（それ以外は空）
std::wstring RunInstall(HWND owner);

// アンインストール（/uninstall）。instanceKey は既定の設定フォルダの識別子
int RunUninstall(const std::wstring& instanceKey, const std::wstring& profileDir, const std::wstring& dataDir);

// 一時フォルダに複製した exe が行う後片付け（/uninstall-cleanup）
int RunUninstallCleanup(DWORD pid, const std::wstring& installDir, bool deleteSettings, const std::wstring& profileDir,
                        const std::wstring& dataDir);

}  // namespace Installer
