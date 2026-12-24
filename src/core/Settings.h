// LightExplorerCore: 設定（settings.ini）とタブ情報（session.ini）
#pragma once
#include "CoreCommon.h"
#include "TabModel.h"

namespace le {

enum class NewTabFolder { Current, PC, Custom };
// タブの表示方法（TAB-08。設計書 3.3）：複数段に折り返す／1 段で表示して横にスクロールする
enum class TabLayout { MultiRow, SingleRow };

struct Settings {
    static constexpr int kDefaultCache = 10;
    static constexpr int kMinCache = 1;
    static constexpr int kMaxCache = 50;  // 利用者の要望で 30 → 50（2026-12-21。設計書 4.3）
    static constexpr size_t kMaxFavorites = 50;
    // 再起動のおすすめ（REL-05。設計書 4.15）
    static constexpr int kDefaultRestartNoticeGdi = 5000;
    static constexpr int kMaxRestartNoticeGdi = 9999;
    static constexpr int kDefaultRestartNoticeMemoryMB = 500;
    static constexpr int kMaxRestartNoticeMemoryMB = 100000;
    static constexpr int kDefaultResourceCheckSeconds = 600;
    static constexpr int kMinResourceCheckSeconds = 5;
    static constexpr int kMaxResourceCheckSeconds = 3600;
    // 接続できないタブの表示（TAB-12。設計書 4.16）：ネットワーク上のフォルダに接続できるかの確認の間隔（秒。0 は確認しない）
    static constexpr int kDefaultConnectionCheckSeconds = 60;
    static constexpr int kMinConnectionCheckSeconds = 5;
    static constexpr int kMaxConnectionCheckSeconds = 3600;

    bool showUpButton = true;
    NewTabFolder newTabFolder = NewTabFolder::Current;
    std::wstring newTabCustomPath;
    int viewCacheCount = kDefaultCache;
    bool sidePanelVisible = true;
    bool previewPaneVisible = false;
    bool detailsPaneVisible = false;
    bool statusBarVisible = true;
    std::vector<std::wstring> favorites;
    int restartNoticeGdi = kDefaultRestartNoticeGdi;            // 0 は判定しない
    int restartNoticeMemoryMB = kDefaultRestartNoticeMemoryMB;  // 0 は判定しない
    int resourceCheckSeconds = kDefaultResourceCheckSeconds;
    int tabLineColor = -1;  // 選択中のタブの上の線の色（0xRRGGBB。-1 は既定＝Windows の強調色）
    TabLayout tabLayout = TabLayout::MultiRow;  // タブの表示方法（TAB-08）
    bool tabCloseAlways = true;  // 閉じるボタンを、ロック中でないすべてのタブに常に表示する（false は選択中・マウスを乗せたタブだけ。TAB-02）
    int lockIconColor = -1;      // 鍵アイコンの色（0xRRGGBB。-1 は既定＝灰色 COLOR_GRAYTEXT。VIEW-07）
    int connectionCheckSeconds = kDefaultConnectionCheckSeconds;  // 0 は確認しない
    bool addressHistoryDropdown = true;  // アドレスバーの編集を始めたときに、履歴の一覧を表示する（NAV-09）
};

// 色の文字列（RRGGBB、先頭の # は省略可）を 0xRRGGBB にする。空は -1（既定）。読めなければ false
bool ParseColorText(const std::wstring& text, int* rgb);
// 0xRRGGBB を「RRGGBB」にする（負の値は空）
std::wstring FormatColorText(int rgb);

enum class LoadResult {
    Ok,        // 読み込めた
    NotFound,  // ファイルがない（既定値で起動）
    Recovered, // 本体が壊れていたため、1 世代前のファイルから読み込んだ
    Corrupt,   // 壊れていて読めなかった（既定値で起動）
};

struct LoadInfo {
    LoadResult result = LoadResult::NotFound;
    std::wstring brokenPath;              // 壊れたファイルの退避先
    std::vector<std::wstring> warnings;   // 補正した値など（ログ用）
};

// 設定・タブ情報・履歴の各ファイルに共通の読み込み。text に中身を、info->result に結果（Ok／NotFound／Corrupt）を入れ、
// 読めたら true。読めないときは info->warnings に残し、moveBroken なら文字コードの壊れたファイルを別名で退避する
bool LoadTextFile(const std::wstring& path, std::wstring* text, LoadInfo* info, bool moveBroken = true);

LoadInfo LoadSettings(const std::wstring& path, Settings* settings);
bool SaveSettings(const std::wstring& path, const Settings& settings, DWORD* error = nullptr);

class IniDocument;
// INI の中身（[General]・[Favorites]）から設定を読む・書く（settings.ini とエクスポートのファイルで使う）。
// 読むとき、版数が違えば false（settings は既定値）。範囲外・不正な値は既定値にして info->warnings に残す
bool ReadSettingsDoc(const IniDocument& doc, Settings* settings, LoadInfo* info);
void WriteSettingsDoc(IniDocument* doc, const Settings& settings);

// ---- タブ情報 ----
struct TabSnapshot {
    Location location;
    bool locked = false;
    // 戻る/進む履歴（RST-07。History::BackList／ForwardList と同じ並びで、末尾が最も新しい）。
    // session.ini には書かず、tabhistory.ini（TabHistory.h）に書く
    std::vector<Location> back;
    std::vector<Location> forward;
};

struct WindowRect {
    bool valid = false;
    int left = 0, top = 0, right = 0, bottom = 0;
    bool maximized = false;
};

struct SessionData {
    std::vector<TabSnapshot> tabs;
    int activeIndex = 0;
    WindowRect window;
};

// path の 1 世代前のファイル（path + ".bak"）
inline std::wstring SessionBackupPath(const std::wstring& path) { return path + L".bak"; }
LoadInfo LoadSession(const std::wstring& path, SessionData* session);
bool SaveSession(const std::wstring& path, const SessionData& session, DWORD* error = nullptr);
// session.ini の形式の文字列にする（改行は LF。AsyncFileWriter で書く場合）
std::wstring SerializeSession(const SessionData& session);
// INI の中身（[Session]・[Window]・[TabN] の Location・Title・Locked）からタブ情報を読む・書く（session.ini と
// エクスポートのファイルで使う）。読むとき、[Session] がない・版数が違えば false。書くとき、window.valid が false なら [Window] は書かない
bool ReadSessionDoc(const IniDocument& doc, SessionData* session, LoadInfo* info);
void WriteSessionDoc(IniDocument* doc, const SessionData& session);
// [Window] だけを読む（なければ false）・書く
bool ReadWindowDoc(const IniDocument& doc, WindowRect* window);
void WriteWindowDoc(IniDocument* doc, const WindowRect& window);

// アドレスバーの入力を正規化する（前後の空白・引用符を除き、環境変数を展開。「C:」は「C:\」にする）
std::wstring NormalizeAddressInput(const std::wstring& input);
// UNC パス（\\server\share）かどうか（文字列だけで判定する）
bool IsUncPath(const std::wstring& path);

}  // namespace le
