// UT-33・34：接続できないタブの表示（TAB-12）、UT-38：ネットワークの資格情報（NAV-11）
#include "TestCommon.h"
#include "../../core/Connection.h"

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

namespace LightExplorerUnitTests {

TEST_CLASS(ConnectionTests) {
public:
    // UT-33：確認をまとめる単位（サーバー・ドライブ）、サーバー名だけの UNC パス、サーバーそのものに接続できないエラーの判定
    TEST_METHOD(UT33_HostKeyAndErrors) {
        // UNC パスはサーバー名（小文字）。共有名・フォルダが違っても同じサーバーなら同じ
        LE_ASSERT_STR(L"\\\\server01", le::ConnectionHostKey(L"\\\\Server01\\Share\\Folder"));
        LE_ASSERT_STR(L"\\\\server01", le::ConnectionHostKey(L"\\\\SERVER01\\other$"));
        LE_ASSERT_STR(L"\\\\server01", le::ConnectionHostKey(L"\\\\server01"));
        LE_ASSERT_STR(L"\\\\192.168.0.10", le::ConnectionHostKey(L"\\\\192.168.0.10\\d$\\work"));
        // ドライブは大文字の「X:」
        LE_ASSERT_STR(L"Z:", le::ConnectionHostKey(L"z:\\data"));
        LE_ASSERT_STR(L"Z:", le::ConnectionHostKey(L"Z:"));
        // それ以外（仮想フォルダ、\\?\ で始まるパスなど）は空
        LE_ASSERT_STR(L"", le::ConnectionHostKey(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
        LE_ASSERT_STR(L"", le::ConnectionHostKey(L"\\\\?\\C:\\work"));
        LE_ASSERT_STR(L"", le::ConnectionHostKey(L""));

        LE_ASSERT_TRUE(le::IsUncServerOnly(L"\\\\server01"));
        LE_ASSERT_TRUE(le::IsUncServerOnly(L"\\\\server01\\"));
        LE_ASSERT_FALSE(le::IsUncServerOnly(L"\\\\server01\\share"));
        LE_ASSERT_FALSE(le::IsUncServerOnly(L"C:\\work"));

        // サーバーそのものに接続できないエラー（同じサーバーのほかのフォルダも同じ結果とする）
        for (DWORD e : {51u, 53u, 54u, 55u, 58u, 59u, 64u, 121u, 1203u, 1222u, 1225u, 1231u, 1232u, 1234u, 1236u, 2250u}) {
            LE_ASSERT_TRUE(le::IsHostLevelNetworkError(e));
        }
        // フォルダ・共有名ごとのエラー（そのフォルダだけの結果とする）
        for (DWORD e : {0u, 2u, 3u, 5u, 67u, 1326u}) {  // 見つからない、アクセス拒否、共有名が見つからない、ログオン失敗
            LE_ASSERT_FALSE(le::IsHostLevelNetworkError(e));
        }
    }

    // UT-34：タブ 1 つの接続の状態（×印）。移動の結果・確認の結果・古い結果の扱い・自動の読み込み直しは 1 回だけ
    TEST_METHOD(UT34_ConnectionState) {
        le::ConnectionState s;
        LE_ASSERT_FALSE(s.Offline());

        // 確認の結果：接続できない → ×印。同じ結果が続いても「変化なし」
        LE_ASSERT_INT(le::ConnectionChange::BecameOffline, s.ApplyCheck(false, 100));
        LE_ASSERT_TRUE(s.Offline());
        LE_ASSERT_INT(le::ConnectionChange::None, s.ApplyCheck(false, 200));
        // 接続できるようになった → ×印を消す
        LE_ASSERT_INT(le::ConnectionChange::BecameOnline, s.ApplyCheck(true, 300));
        LE_ASSERT_FALSE(s.Offline());

        // 移動の結果：表示できない → ×印
        LE_ASSERT_TRUE(s.SetByNavigation(true, 400));
        LE_ASSERT_TRUE(s.Offline());
        LE_ASSERT_FALSE(s.SetByNavigation(true, 410));  // 変わらない
        // 移動の結果より前に始めた確認の結果は使わない（古い結果で×印を消さない）
        LE_ASSERT_TRUE(s.IsStale(350));
        LE_ASSERT_INT(le::ConnectionChange::None, s.ApplyCheck(true, 350));
        LE_ASSERT_TRUE(s.Offline());
        // 後に始めた確認の結果は使う
        LE_ASSERT_FALSE(s.IsStale(500));
        LE_ASSERT_INT(le::ConnectionChange::BecameOnline, s.ApplyCheck(true, 500));
        LE_ASSERT_FALSE(s.Offline());

        // 表示できた（移動の成功）より前に始めた「接続できない」の結果でも、×印を付けない
        s.SetByNavigation(true, 600);
        LE_ASSERT_TRUE(s.SetByNavigation(false, 700));
        LE_ASSERT_INT(le::ConnectionChange::None, s.ApplyCheck(false, 650));
        LE_ASSERT_FALSE(s.Offline());

        // 自動の読み込み直しは、表示に成功するまで 1 回だけ
        s.SetByNavigation(true, 800);
        LE_ASSERT_TRUE(s.TakeAutoRetry());
        LE_ASSERT_FALSE(s.TakeAutoRetry());
        s.SetByNavigation(true, 900);  // 読み込み直しても表示できなかった
        LE_ASSERT_FALSE(s.TakeAutoRetry());
        s.SetByNavigation(false, 1000);  // 表示できたら、また 1 回できる
        LE_ASSERT_TRUE(s.TakeAutoRetry());

        // 場所が変わった：×印を消し、まだ分からない状態に戻す（それより前の確認の結果は使わない）
        s.SetByNavigation(true, 1100);
        s.Reset(1200);
        LE_ASSERT_FALSE(s.Offline());
        LE_ASSERT_INT(le::ConnectionChange::None, s.ApplyCheck(false, 1150));
        LE_ASSERT_FALSE(s.Offline());
        LE_ASSERT_TRUE(s.TakeAutoRetry());
    }

    // UT-38：ネットワークの資格情報（NAV-11。設計書 4.18）：共有のルートの取り出し、資格情報のエラーの判定、
    // HRESULT から Win32 のエラーコードへの変換
    TEST_METHOD(UT38_CredentialErrors) {
        // 共有のルートは「\\サーバー\共有名」の形で取り出す
        LE_ASSERT_STR(L"\\\\server\\share", le::UncShareRoot(L"\\\\server\\share\\a\\b"));
        LE_ASSERT_STR(L"\\\\server\\share", le::UncShareRoot(L"\\\\server\\share"));
        LE_ASSERT_STR(L"\\\\server\\share", le::UncShareRoot(L"\\\\server\\share\\"));
        LE_ASSERT_STR(L"\\\\192.168.106.175\\d$", le::UncShareRoot(L"\\\\192.168.106.175\\d$"));
        // サーバー名だけ・UNC パスでないものは空
        LE_ASSERT_STR(L"", le::UncShareRoot(L"\\\\server"));
        LE_ASSERT_STR(L"", le::UncShareRoot(L"\\\\server\\"));
        LE_ASSERT_STR(L"", le::UncShareRoot(L"C:\\a"));
        LE_ASSERT_STR(L"", le::UncShareRoot(L"\\\\?\\UNC\\server\\share"));
        LE_ASSERT_STR(L"", le::UncShareRoot(L"::{20D04FE0-3AEA-1069-A2D8-08002B30309D}"));
        LE_ASSERT_STR(L"", le::UncShareRoot(L""));

        // 資格情報のエラー（ログオンの失敗など）
        for (DWORD e : {86u, 1244u, 1326u, 1327u, 1330u, 1331u, 1385u, 1907u, 1909u}) {
            LE_ASSERT_TRUE(le::IsCredentialError(e, false));
            LE_ASSERT_TRUE(le::IsCredentialError(e, true));
        }
        // アクセス拒否は、共有のルートのときだけ
        LE_ASSERT_TRUE(le::IsCredentialError(5, true));
        LE_ASSERT_FALSE(le::IsCredentialError(5, false));
        // 対象外：見つからない、ネットワーク パスが見つからない、共有名が見つからない、タイムアウト、資格情報の競合、取り消し
        for (DWORD e : {0u, 2u, 3u, 53u, 67u, 121u, 1219u, 1223u}) {
            LE_ASSERT_FALSE(le::IsCredentialError(e, true));
        }

        // HRESULT から Win32 のエラーコード（Win32 由来の失敗でなければ 0）
        LE_ASSERT_INT(1326, le::Win32ErrorOf(HRESULT_FROM_WIN32(1326)));
        LE_ASSERT_INT(1326, le::Win32ErrorOf(static_cast<HRESULT>(0x8007052E)));
        LE_ASSERT_INT(0, le::Win32ErrorOf(S_OK));
        LE_ASSERT_INT(0, le::Win32ErrorOf(E_FAIL));

        // まとめた判定（UNC パスの共有フォルダで、資格情報のエラー）
        LE_ASSERT_TRUE(le::IsCredentialFailure(L"\\\\192.168.106.175\\d$", static_cast<HRESULT>(0x8007052E)));
        LE_ASSERT_TRUE(le::IsCredentialFailure(L"\\\\server\\share\\folder", HRESULT_FROM_WIN32(1326)));
        LE_ASSERT_TRUE(le::IsCredentialFailure(L"\\\\server\\share", HRESULT_FROM_WIN32(5)));
        LE_ASSERT_TRUE(le::IsCredentialFailure(L"\\\\SERVER\\Share\\", HRESULT_FROM_WIN32(5)));
        LE_ASSERT_FALSE(le::IsCredentialFailure(L"\\\\server\\share\\folder", HRESULT_FROM_WIN32(5)));  // 共有の中のアクセス拒否
        LE_ASSERT_FALSE(le::IsCredentialFailure(L"\\\\server\\share", static_cast<HRESULT>(0x80070035)));  // ネットワーク パスが見つからない
        LE_ASSERT_FALSE(le::IsCredentialFailure(L"\\\\server", HRESULT_FROM_WIN32(1326)));  // サーバー名だけ
        LE_ASSERT_FALSE(le::IsCredentialFailure(L"Z:\\data", HRESULT_FROM_WIN32(1326)));    // ネットワーク ドライブ
        LE_ASSERT_FALSE(le::IsCredentialFailure(L"\\\\server\\share", E_FAIL));
    }
};

}  // namespace LightExplorerUnitTests
