// LightExplorerCore: 配布用のファイル（インストーラ）の判定と、版数の比較（ENV-03・08。設計書 3.12、4.12）
#pragma once
#include "CoreCommon.h"

namespace le {

// 配布用のファイル（LightExplorer_Setup_<版数>.exe）の名前かどうか。path はフォルダ付きでもよい（フォルダの名前は見ない）
bool IsSetupFileName(std::wstring_view path);

// 版数（足りない桁は 0）
struct Version {
    int part[4] = {0, 0, 0, 0};
};

// 「1.1.0」のような、「.」で区切った 1〜4 個の数字を読む。読めないときは false（v は変えない）
bool ParseVersion(std::wstring_view s, Version* v);
// a が古ければ負、同じなら 0、新しければ正
int CompareVersions(const Version& a, const Version& b);

enum class SetupKind {
    Install,    // インストールされていない
    Update,     // 新しい版にする（インストール済みの版数が分からないときを含む）
    Reinstall,  // 同じ版数を入れ直す
    Downgrade,  // 前の版に戻す
};

SetupKind DecideSetupKind(bool installed, std::wstring_view installedVersion, std::wstring_view newVersion);

}  // namespace le
