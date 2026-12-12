# PC入力制限解除 修正結果

`--explorer-pc-input-enabled` を追加した。検証用ルートを指定し、隔離環境に関する起動確認で「はい」を選んだ場合だけ、PCのナビゲーション確定後にExplorerBrowserホストのマウス・キーボード入力を許可する。起動確認の既定は「いいえ」。オプションを省略した診断モードは従来どおりPCを表示専用とする。

試験用ルートの許可判定とアプリ側のファイル変更制限は継続して適用する。Shell自体の標準コマンドはこれらを経由せずファイルを変更する場合があるため、**入力許可モードは業務ファイルや実際の共有を持ち込まない隔離VM専用**。 [実機検証手順](PC入力制限解除_手動検証手順書.md)。

## ソースコードの変更

| ファイル | 変更 |
|---|---|
| `App.xaml.cs` | 起動オプション、既存の生成データ検証、隔離VMとShellの変更操作に関する確認を接続。入力許可は当該プロセスだけに適用 |
| `ExplorerTrial.cs` | 入力許可状態をホストに渡し、タイトル・ボタン説明・PCのステータスでモードを識別。表示確定と保持済みビューの再表示で入力方針を適用 |
| `ExplorerBrowserHost.cs`／`ExplorerInterop.cs` | HWNDを初期・移動中は無効にする。Shell完了とアプリの要求世代の確認後に入力を適用。失敗した場所は再利用せず、古い要求の完了で入力を復帰させない。PCの `TabIntoCore` は有効モードと表示中の確定済みビューでフォーカス転送を試み、移ったフォーカスを確認 |
| `MainWindow.xaml.cs`／`ExplorerNetworkProbe.cs` | 表示中止時に入力を無効化し、更新後に入力状態を記録。既存のHWND検査はモード別の期待値に対応 |

ログ理由は `navigation-in-progress`、`pc-display-only`、`pc-input-enabled`、`navigation-failed`、`navigation-superseded`、`display-cancelled`。標準ペイン・標準一覧、単一ExplorerBrowser共有の既定、複数段タブは現行構成を使用。 [EnableWindow](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-enablewindow)・[IShellViewのフォーカス通知](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ishellview-uiactivate)。

## ビルドと試験の範囲

ローカルとGitHubの `main` は `7adc4f35ed99e83a53c752579fa6f37a9f46354d` で一致。既存のローカルPoCを基に変更し、参照文書・前回診断版のハッシュを別に保存した。 [開始時の記録](../../artifacts/pc-input-enabled/start.json)。

- Releaseビルドは警告・エラー0件。自己完結型のReleaseを `artifacts/pc-input-enabled/publish/self-contained` に発行。 [ビルドログ](../../artifacts/pc-input-enabled/build-release.txt)・[発行ログ](../../artifacts/pc-input-enabled/publish.txt)・[配布物ハッシュ](../../artifacts/pc-input-enabled/publish-manifest.json)。
- xUnitは20件成功、1件スキップ（ディレクトリシンボリックリンク作成権限なし）。制限付きExplorerBrowserのPC・ペイン・ローカル表示・選択・既存検索の回帰を実施。 [回帰ログ](../../artifacts/pc-input-enabled/tests-release.txt)。
- 自己完結型は制限付きモードで実行した。ペインあり／なしで、ローカルからPC、別ローカルタブ、再度PCへ移動し、ホスト・一覧・ペインの祖先を含む入力状態を検証した。待機模擬では古い結果の隔離、表示中止、F5再表示、終了保留を確認した。2ビュー保持でも別のローカルビューを再表示できた。 [ペインあり](../../artifacts/pc-input-enabled/restricted-portable/sample-01.json)・[ペインなし](../../artifacts/pc-input-enabled/restricted-list-only/sample-01.json)・[表示中止・再試行](../../artifacts/pc-input-enabled/restricted-cancel/sample-01.json)・[2ビュー保持](../../artifacts/pc-input-enabled/restricted-two-views/sample-01.json)。

安全な隔離VMが提供されていないため、入力許可モードはこの環境で起動していない。**PC-FIX-03（割り当てなし）、PC-FIX-04（切断）、PC-FIX-05（正常接続）はすべて未検証**。許可モードでの実効HWND入力状態、PCでの選択・スクロール・矢印キー・ペイン展開、戻る・進む・更新後の実操作は手動受入で確認する。
