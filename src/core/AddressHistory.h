// LightExplorerCore: アドレスバーの履歴（NAV-09。設計書 4.17）
// 移動した場所を新しい順に最大 kMax 件持ち、入力した文字での絞り込みと history.ini の読み書きを行う（画面に依存しない）
#pragma once
#include "CoreCommon.h"
#include "Settings.h"
#include "TabModel.h"

namespace le {

class AddressHistory {
public:
    static constexpr size_t kMax = 25;

    // 履歴に記録する移動の種類か（通常の移動・上へ・戻る・進む。検索・読み込み・更新は記録しない）
    static bool Records(NavKind kind);
    // 移動先を先頭に入れる。同じ場所（解析名が同じ。大文字・小文字は区別しない）は先頭へ移し、表示名を新しくする。
    // 空の場所・検索結果は入れない。kMax 件を超えたら古いものから捨てる。変わったら true
    bool Add(const Location& loc);
    const std::vector<Location>& Items() const { return items_; }
    size_t Count() const { return items_.size(); }
    bool Empty() const { return items_.empty(); }
    // text（前後の空白は除く）を解析名か表示名に含む項目の位置を、並び順のまま返す（大文字・小文字は区別しない）。
    // text が空ならすべて
    std::vector<size_t> Filter(const std::wstring& text) const;
    void Clear();
    // 保存が必要か（Add で変わった）
    bool Dirty() const { return dirty_; }
    void ClearDirty() { dirty_ = false; }

private:
    std::vector<Location> items_;  // 新しい順
    bool dirty_ = false;
};

class IniDocument;
// INI の中身（[AddressHistory]）から読む・書く（history.ini とエクスポートのファイルで使う）。読むとき、形式が違えば false
bool ReadAddressHistoryDoc(const IniDocument& doc, AddressHistory* history, LoadInfo* info);
void WriteAddressHistoryDoc(IniDocument* doc, const AddressHistory& history);

// history.ini を読む。壊れていたら別名で退避し、空の履歴にする（LoadResult::Corrupt）
LoadInfo LoadAddressHistory(const std::wstring& path, AddressHistory* history);
bool SaveAddressHistory(const std::wstring& path, const AddressHistory& history, DWORD* error = nullptr);
// history.ini の形式の文字列にする（改行は LF。AsyncFileWriter で書く場合）
std::wstring SerializeAddressHistory(const AddressHistory& history);

}  // namespace le
