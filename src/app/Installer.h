// LightExplorer: インストール・アンインストール（管理者権限なし、ユーザー単位）
#pragma once
#include "AppCommon.h"

namespace Installer {

std::wstring InstallDir();
bool IsRunningFromInstallDir();

// インストールする。インストールした exe を起動してほしい場合は、その exe のパスを返す（それ以外は空）
std::wstring RunInstall(HWND owner);

// アンインストール（/uninstall）。instanceKey は既定の設定フォルダの識別子
int RunUninstall(const std::wstring& instanceKey, const std::wstring& profileDir, const std::wstring& dataDir);

// 一時フォルダに複製した exe が行う後片付け（/uninstall-cleanup）
int RunUninstallCleanup(DWORD pid, const std::wstring& installDir, bool deleteSettings, const std::wstring& profileDir,
                        const std::wstring& dataDir);

}  // namespace Installer
