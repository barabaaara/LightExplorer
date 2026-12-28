// LightExplorer: 場所（解析名・PIDL・表示名）の変換と、シェルの補助処理
#pragma once
#include "AppCommon.h"

PidlPtr ClonePidl(PCIDLIST_ABSOLUTE pidl);
// 解析名から PIDL を作る（失敗時は nullptr。hr に理由）
PidlPtr ParseLocation(const std::wstring& parsingName, HRESULT* hr = nullptr);
le::Location LocationFromPidl(PCIDLIST_ABSOLUTE pidl);
// まだ解析していないパスの場所（表示名は最後のフォルダ名。解析した後に正しい表示名になる）
le::Location LocationFromPath(const std::wstring& path);
// 「PC」
le::Location PcLocation();
// 検索結果の場所から、検索したフォルダの場所を作る（検索結果でなければそのまま）
le::Location WithoutSearch(le::Location loc);

// ネットワーク上の場所（UNC パス、ネットワーク ドライブ）かどうか
bool IsNetworkLocation(const std::wstring& parsingName);
// 通常のファイルシステムのパス（X:\ や \\server\...）かどうか
bool IsFileSystemPath(const std::wstring& parsingName);

enum class ItemKind { Folder, File, Unknown };
ItemKind GetItemKind(PCIDLIST_ABSOLUTE pidl);
// 親フォルダ（デスクトップのときは nullptr）
PidlPtr ParentOf(PCIDLIST_ABSOLUTE pidl);

struct CrumbInfo {
    std::wstring name;
    le::Location location;
};
// パンくず用：デスクトップを除く祖先（左から順）
std::vector<CrumbInfo> BuildCrumbs(PCIDLIST_ABSOLUTE pidl);

// Windows の決まったフォルダ（FOLDERID_...）のパス。flags は KF_FLAG_DEFAULT、KF_FLAG_CREATE など（取得できなければ空）
std::wstring KnownFolderPath(REFKNOWNFOLDERID id, DWORD flags);

// 既定のアプリで開く
HRESULT OpenItem(HWND owner, PCIDLIST_ABSOLUTE pidl);

// Windows の「エクスプローラーのオプション」（フォルダー オプション）の画面を開く（ETC-09。閉じるのは待たない）
HRESULT OpenExplorerOptions();

// プロセスを起動する（終わるのは待たない）。exe が nullptr なら commandLine の先頭を実行ファイルとする。
// 失敗したら false（理由は GetLastError）。pid が nullptr でなければ、起動したプロセスの ID を入れる
bool LaunchProcess(const wchar_t* exe, std::wstring& commandLine, const wchar_t* directory, DWORD* pid = nullptr);

// 検索結果フォルダを作る（scope 以下を keyword で検索）
HRESULT CreateSearchFolder(PCIDLIST_ABSOLUTE scope, const std::wstring& keyword, const std::wstring& displayName,
                           PidlPtr* result);
// 検索で使い回している部品を解放する（終了時、COM の終了処理の前に呼ぶ）
void ReleaseSearchResources();
