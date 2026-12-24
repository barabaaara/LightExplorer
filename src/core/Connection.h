// LightExplorerCore: 接続できないタブの表示（TAB-12。設計書 4.16）
// タブのフォルダに接続できるかどうかの状態と、接続の確認をまとめる単位・エラーの分類を扱う（画面・シェルには依存しない）
#pragma once
#include "CoreCommon.h"

namespace le {

// 接続の確認をまとめる単位。UNC パスは「\\サーバー名」（小文字）、ドライブは「X:」（大文字）。それ以外は空
std::wstring ConnectionHostKey(const std::wstring& path);
// UNC パスがサーバー名だけか（\\server または \\server\）
bool IsUncServerOnly(const std::wstring& path);
// サーバー（ドライブ）そのものに接続できないことを表すエラーか。
// この場合は、同じサーバーのほかのフォルダも確かめずに同じ結果とする（タイムアウトを何度も待たないため）
bool IsHostLevelNetworkError(DWORD error);

// ---- ネットワークの資格情報の入力（NAV-11。設計書 4.18）----
// UNC パスの共有のルート（\\server\share）。共有名がない（サーバー名だけ）・UNC パスでないときは空
std::wstring UncShareRoot(const std::wstring& path);
// ユーザー名とパスワードが必要なことを表すエラーか（ログオンの失敗など）。
// アクセス拒否（5）は、開く場所が共有のルートそのもの（shareRoot が true）のときだけ
// （共有の中のフォルダのアクセス権が足りない場合と区別するため）
bool IsCredentialError(DWORD error, bool shareRoot);
// HRESULT が Win32 のエラーコードから作られた失敗なら、そのコードを返す（それ以外は 0）
DWORD Win32ErrorOf(HRESULT hr);
// path（UNC パスの共有フォルダ）を開けなかった理由が、資格情報のエラーか（上の 3 つをまとめたもの）
bool IsCredentialFailure(const std::wstring& path, HRESULT hr);

enum class ConnectionChange { None, BecameOffline, BecameOnline };

// タブ 1 つの接続の状態（×印を表示するかどうか）。時刻はミリ秒（起動からの経過など、増え続ける値）
class ConnectionState {
public:
    bool Offline() const { return offline_; }
    // フォルダの表示（移動）の結果で決める。変わったら true
    bool SetByNavigation(bool failed, double nowMs);
    // 場所が変わり、まだ分からない状態にする（×印は消す）
    void Reset(double nowMs);
    // startedMs に始めた確認の結果が、それより後に決まった状態（移動の結果など）より古いか
    bool IsStale(double startedMs) const { return startedMs < decidedMs_; }
    // 確認の結果で決める（古い結果は使わない）
    ConnectionChange ApplyCheck(bool reachable, double startedMs);
    // 接続が戻ったときに、表示できなかったタブを自動で読み込み直してよいか。
    // 表示に成功するまでは 1 回だけ true（読み込み直しても表示できない場合に、繰り返さないため）
    bool TakeAutoRetry();

private:
    bool offline_ = false;
    double decidedMs_ = -1;
    bool autoRetried_ = false;
};

}  // namespace le
