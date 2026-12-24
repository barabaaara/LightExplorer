// LightExplorerCore: 設定の移行（エクスポート／インポート。ETC-08。設計書 4.19・5.9）
// 設定・タブ情報・履歴を 1 つの INI ファイルにまとめて書き出し、読み込む。各ファイル（settings.ini など）と同じキーを使う
#pragma once
#include "CoreCommon.h"
#include "AddressHistory.h"
#include "Settings.h"

namespace le {

// ファイルに入れる内容（組み合わせて使う）
enum TransferItem : unsigned {
    kTransferSettings = 1u << 0,        // 設定
    kTransferTabs = 1u << 1,            // タブ（並び・ロック・選択中のタブ）
    kTransferTabHistory = 1u << 2,      // 戻る/進む履歴（タブと一緒のときだけ）
    kTransferAddressHistory = 1u << 3,  // アドレスバーの履歴
    kTransferWindow = 1u << 4,          // ウィンドウの位置・大きさ
};
constexpr unsigned kTransferAll = kTransferSettings | kTransferTabs | kTransferTabHistory | kTransferAddressHistory | kTransferWindow;
// エクスポート画面の既定の選択（ウィンドウの位置・大きさ以外。設計書 3.11）
constexpr unsigned kTransferDefaultExport = kTransferSettings | kTransferTabs | kTransferTabHistory | kTransferAddressHistory;

// 正しい組み合わせにする（知らないビットを除き、タブがなければ戻る/進む履歴も除く）
unsigned NormalizeTransferItems(unsigned items);

struct TransferData {
    unsigned contents = 0;          // 入っている内容（TransferItem の組み合わせ）
    Settings settings;
    SessionData session;            // タブ（back・forward を含む）、選択中のタブ、ウィンドウの位置・大きさ
    AddressHistory addressHistory;
    std::wstring exportedAt;        // 書き出した日時（「2026-12-21 15:30:00」）
    std::wstring appVersion;        // 書き出した LightExplorer の版数
};

// data のうち items の内容を、エクスポートのファイルの形式（設計書 5.9）の文字列にする（改行は LF）
std::wstring SerializeTransfer(const TransferData& data, unsigned items);
// エクスポートのファイルの形式の文字列を読む。[Export] がない・版数が違う・入っているはずの内容の形式が違うときは false。
// 範囲外・不正な値は既定値にして info->warnings に残す（各ファイルを読むときと同じ）
bool ParseTransfer(const std::wstring& text, TransferData* data, LoadInfo* info);
// ファイルを読む（Ok／NotFound／Corrupt）。利用者のファイルなので、読めなくても別名で退避しない
LoadInfo LoadTransfer(const std::wstring& path, TransferData* data);
bool SaveTransfer(const std::wstring& path, const TransferData& data, unsigned items, DWORD* error = nullptr);

// インポートの結果（設計書 4.19 の表）。current：今の状態、file：ファイルの内容、items：読み込む内容（ファイルにない内容は
// 読まない）、append：タブとアドレスバーの履歴を今の後ろに追加する（false は置き換える）
TransferData BuildImportResult(const TransferData& current, const TransferData& file, unsigned items, bool append);

// 今の日時（「2026-12-21 15:30:00」）
std::wstring NowText();

}  // namespace le
