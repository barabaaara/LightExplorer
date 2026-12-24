// LightExplorer: 設定の移行の画面（エクスポート画面・インポート画面。ETC-08。設計書 3.11・4.19）
#pragma once
#include "AppCommon.h"

// インポート画面で選んだ内容
struct ImportRequest {
    std::wstring path;      // 読み込んだファイル
    le::TransferData data;  // ファイルの内容
    unsigned items = 0;     // 読み込む内容（le::TransferItem の組み合わせ）
    bool append = false;    // タブとアドレスバーの履歴を、今の後ろに追加する（false は置き換える）
};

// エクスポート：内容を選ぶ画面 → 保存先を選ぶ画面 → 書き出し（M16。書けなければ M18）。
// state：書き出す内容（設定は設定画面に表示している内容、タブなどは今の状態）
void RunExport(HWND owner, const le::TransferData& state);
// インポート：ファイルを選ぶ画面 → 読み込み（読めなければ M17）→ 内容と読み込み方を選ぶ画面。選んだら true
bool RunImport(HWND owner, ImportRequest* request);
