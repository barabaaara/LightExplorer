// LightExplorerCore: タブの戻る/進む履歴の保存（RST-07。設計書 4.9・5.8）
// 履歴は件数が多く、フォルダを移動するたびに変わるため、タブ情報（session.ini）とは別の tabhistory.ini に保存する。
// 読み込みは件数が多くても遅くならないように、設定ファイル用の INI の処理（同じキーを探しながら読む）を使わず、1 回なめて読む
#pragma once
#include "CoreCommon.h"
#include "Settings.h"

namespace le {

// 保存する件数（各方向）。起動している間に覚えている件数と同じ
constexpr size_t kMaxSavedHistory = History::kMax;

// session の各タブの戻る/進む履歴（TabSnapshot::back／forward）を、tabhistory.ini の形式の文字列にする（改行は LF）
std::wstring SerializeTabHistory(const SessionData& session);
// tabhistory.ini の形式の文字列を読み、session のタブに履歴を入れる。タブとの対応は、同じ位置のタブの場所が同じならそのタブ、
// 違えば場所が同じタブ（まだ対応していないもの）。対応するタブがない履歴は捨てる（info に警告を残す）。
// 形式が違う（[TabHistory] がない、Version が違う）ときは false（session は変えない）
bool ParseTabHistory(const std::wstring& text, SessionData* session, LoadInfo* info);
// tabhistory.ini を読む。壊れていたら別名で退避し、履歴なしにする（LoadResult::Corrupt）
LoadInfo LoadTabHistory(const std::wstring& path, SessionData* session);
class IniDocument;
// INI の中身の [TabN] セクションにある BackK・ForwardK などのキー（tabhistory.ini と同じ）を読む・書く（エクスポートのファイル用）。
// 読むときは tab の back・forward を置き換える（知らないキーは無視する）
void ReadTabHistoryEntries(const std::vector<std::pair<std::wstring, std::wstring>>& entries, TabSnapshot* tab);
void WriteTabHistoryKeys(IniDocument* doc, const std::wstring& section, const TabSnapshot& tab);

// 書く（UI スレッドで書く場合。普段は AsyncFileWriter でワーカースレッドから書く）
bool SaveTabHistory(const std::wstring& path, const SessionData& session, DWORD* error = nullptr);

}  // namespace le
