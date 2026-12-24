// LightExplorer 試作: インストール／アンインストール（管理者権限なし、ユーザー単位）
#pragma once
#include "common.h"

void RunInstall(HWND owner);
void RunUninstall(HWND owner);
int RunUninstallCleanup(DWORD pid, const std::wstring& dir, const std::wstring& logPath);
