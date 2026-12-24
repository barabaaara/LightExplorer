// LightExplorer: 設定画面（左に分類の一覧、右に選んだ分類のページ。設計書 3.8）
#pragma once
#include "AppCommon.h"
#include "TransferDialog.h"

#include <functional>

enum class SettingsResult { Cancel, Ok, Import };

// [OK] で閉じたら Ok（settings を書き換える）。「設定の移行」でインポートを選んだら Import（import に選んだ内容が入る。
// settings は変えない）。currentState：エクスポートで書き出す今の状態（タブ・履歴など。設定は設定画面の内容に置き換える）
SettingsResult ShowSettingsDialog(HWND owner, le::Settings* settings, const std::function<le::TransferData()>& currentState,
                                  ImportRequest* import);
