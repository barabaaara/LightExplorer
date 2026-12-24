// LightExplorerCore: 文字列・ファイルの共通処理
#pragma once
#include "CoreCommon.h"

namespace le {

// printf 形式で文字列を作る（文字列は %ls で渡す）
std::wstring Fmt(const wchar_t* fmt, ...);
std::wstring Trim(std::wstring_view s);
// 前後の空白を除いた範囲を返す（文字列は複製しない。s が指す元の文字列が生きている間だけ使える）
std::wstring_view TrimView(std::wstring_view s);
std::string ToUtf8(const std::wstring& w);
// 不正な UTF-8 のときは false
bool FromUtf8(const std::string& s, std::wstring* out);
std::wstring ExpandEnv(const std::wstring& s);
std::wstring ToLower(const std::wstring& s);
// 大文字・小文字を区別しない比較（言語に依存しない。CompareStringOrdinal と同じ結果）
bool IEquals(std::wstring_view a, std::wstring_view b);
bool IStartsWith(std::wstring_view s, std::wstring_view prefix);
// 整数に変換する。変換できないときは def
int ToInt(std::wstring_view s, int def);
// 64 ビットのハッシュ値（FNV-1a）を 16 進文字列で返す
std::wstring HashHex(const std::wstring& s);

// ---- ファイル ----
bool FileExists(const std::wstring& path);
bool DirectoryExists(const std::wstring& path);
// フォルダを親から順に作る
bool CreateDirectories(const std::wstring& path);
std::wstring ParentDirectory(const std::wstring& path);
// 最後の「\」より後ろ（「\」がない、または末尾が「\」のときは path のまま）。解析する前のフォルダの表示名に使う
std::wstring LastSegment(const std::wstring& path);

enum class ReadResult { Ok, NotFound, Error, InvalidEncoding };
// UTF-8（BOM 有無どちらも可）のテキストファイルを読む
ReadResult ReadTextFile(const std::wstring& path, std::wstring* text, DWORD* error = nullptr);
// UTF-8（BOM 付き）・CRLF で書く。一時ファイルに書いてから置き換える。
// backupPath が空でなければ、置き換える前のファイルをそこへ残す
bool WriteTextFileAtomic(const std::wstring& path, const std::wstring& text, const std::wstring& backupPath,
                         DWORD* error = nullptr);
// 壊れたファイルを「<元の名前>.broken-YYYYMMDDHHMMSS」に改名し、新しいパスを返す（失敗時は空）
std::wstring MoveAsBroken(const std::wstring& path);

}  // namespace le
