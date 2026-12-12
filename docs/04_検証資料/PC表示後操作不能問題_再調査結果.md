# PC表示後操作不能問題 再調査結果

## 原因と範囲

PC表示が確定すると、PoCが `EnableWindow` でExplorerBrowser全体を収容する親HWNDの入力を無効にする。ファイル一覧と左ペインは、そのHWNDを祖先に持つため、子HWND自体の `IsWindowEnabled` が真でも入力を受け取れない。外側のWPFウィンドウは有効なため、タブや「検証用」ボタンは操作できる。ネットワークドライブへの応答待ちを発生させなくても、この症状を再現した。 [EnableWindowの仕様](https://learn.microsoft.com/ja-jp/windows/win32/api/winuser/nf-winuser-enablewindow)・[IsWindowEnabledの仕様](https://learn.microsoft.com/ja-jp/windows/win32/api/winuser/nf-winuser-iswindowenabled)。

前回の調査は、共有待ち行列がローカルタブを遅延させ得る経路を確認した一方で、PC表示後に継続する入力制限の照合が漏れていた。今回は、表示された状態で一覧とペインだけが操作できず、外側のWPF UIとローカル一覧を操作できる事象を対象とした。

## ソースコードでの確認

| 箇所 | 処理と目的 |
|---|---|
| `ExplorerBrowserHost.cs` 修正前101・133行目／現行102・147〜163行目付近 | ナビゲーション中にホストの入力を無効化し、完了時はローカルフォルダーだけを有効にする。PCは `ComputerLocation` が一致し、`EnableWindow(false)` が維持される。PCに並ぶ項目から試験専用ルート外やShellコマンドに触れることを制限するためのPoC仕様 |
| `ExplorerBrowserHost.cs` 現行312〜314行目 | `TabIntoCore` はPCの場合に `false` を返す。WPFからPCビューへのキーボードフォーカスの受け渡しも意図的に制限される |
| `ExplorerBrowserHost.cs` 現行395行目付近、`ExplorerTrial.cs` 現行30〜36行目 | 要求PIDLと `OnNavigationPending` の照合、試験ルートの許可判定を別経路で行う。PCを表示する明示要求を受理しても、無関係なShellナビゲーションを許可しない |
| `FileCommands.cs` 現行190行目付近 | アプリ側のファイル変更に別の制約がある。ExplorerBrowser内部の標準コマンドがこの経路を通る保証は得られていない |

`IsEnabled`、`IsHitTestVisible`、表示状態とフォーカス、リフレッシュと表示中止、ビュー切り替え、`WS_DISABLED`、子HWNDと祖先を確認した。実体は `HwndHost` が作成する中間の `Static` HWNDの無効化であり、WPFメインウィンドウの無効化は観測していない。

## 利用者の実機ログ

ローカル `main` とGitHub `main` は `7adc4f35ed99e83a53c752579fa6f37a9f46354d`。移設された文書とPoCの未コミット実装・成果物を調査した。指定の `(2)` 付き3ファイルは確認できず、ワークスペースにあった `shared.jsonl`、`two-views.jsonl`、`list-only.jsonl`、`local-recovery.jsonl` の生ログを再集計した。最初のPC要求とその後のローカル受理の値が提示値と対応し、丸めで最大0.01 msの差があった。 [参照記録](../../artifacts/pc-input/environment.json)・[原本パス・SHA-256と計算結果](../../artifacts/pc-input/user-log-analysis.json)。

| 最初のPC要求 | `BrowseToIDList` | 要求→`OnNavigationComplete` | 要求→`navigation accepted` | HRESULT |
|---|---:|---:|---:|---:|
| 単一共有 | 0.86 ms | 37.63 ms | 44.72 ms | 0 |
| 2ビュー | 1.09 ms | 53.46 ms | 87.30 ms | 0 |
| ペインなし | 1.72 ms | 29.69 ms | 32.47 ms | 0 |
| 応急表示あり | 0.94 ms | 53.44 ms | 60.67 ms | 0 |

単一共有の後続ローカル要求2件も54.36 msと51.85 msで受理された。全方式でPC受理後もDispatcherの監視記録が継続した。これらは該当のナビゲーションが戻った証拠であり、実画面の入力受理までの計測ではない。標準Explorerが同条件で直ちにPCを表示したこと、ペインなしでも一覧の操作不能が続くこと、ローカル一覧を操作できたことは利用者の実機観察。

## 割り当てなしの再現

調査環境はWindows 11 26H2 26300.10248。該当ログオンの `net use` は割り当てなし。単一ホストで生成ローカル100件→PC 5件→別の生成ローカル100件→PC 5件の順に表示した。

| 状態 | ホストの `IsWindowEnabled`／`WS_DISABLED` | 一覧とペイン | WPFホスト・メイン窓 |
|---|---|---|---|
| ローカル | 真／なし | 各子・祖先が有効 | 有効 |
| 最初のPC | 偽／あり | 子自身は有効・表示状態。無効なホストが祖先にあり実効入力は無効 | 有効・ヒットテスト可 |
| ローカルタブへ移動 | 真／なし | 各子・祖先が有効 | 有効 |
| PCへ戻る | 偽／あり | 最初のPCと同じ | 有効・ヒットテスト可 |

ペインを省略した試験でも `SHELLDLL_DefView` と一覧領域の祖先が同じ条件で無効になった。実画面でも、PCの一覧グループの折りたたみと左ペインのPC展開は反応せず、下矢印で選択は変化しなかった。外側のタブ追加と検証用ボタンは機能し、ローカルの生成データでマウス選択とホイールスクロールを確認した。PCへ戻ると再び表示専用だった。ローカル一覧の矢印キー移動は判定できていない。 [ペインありのHWNDデータ](../../artifacts/pc-input/no-mapping-frames/sample-01.json)・[ペインなしのHWNDデータ](../../artifacts/pc-input/no-mapping-list-only/sample-01.json)・[操作記録](../../artifacts/pc-input/ui-operations.txt)。

この症状を説明する直接原因はホストの入力制限。切断時に別のShell待機が併発するか、入力を許可した場合にPCの全操作が使えるかは、隔離VMでの再試験を要する。
