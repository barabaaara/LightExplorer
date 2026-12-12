# Light Explorer 最終PoC GDIリソース問題分析結果

## 再現と原因の絞り込み

G1ではコピー・移動を各36回実施すると50前後から99個へ増加した。コピー・移動を組み合わせた試験は51→152個で保護停止した。今回はG1の自己完結実行物を同じ端末で起動し、WPFのコピー単独を13回、移動単独を14回再試験した。開始→終了は50→76個と50→77個。観測したピークは93個と94個。[コピーの再現](../../artifacts/final-poc/before/copy/sample-01.json)・[移動の再現](../../artifacts/final-poc/before/move/sample-01.json)

WPFを参照しない診断プロジェクトが、アプリと同じ `ShellFileOperation.cs` と `ShellItems.cs` をコンパイルする。別プロセスでShellの各条件を試し、公開APIの `GetGuiResources` でプロセス単位のGDI/USERを取得した。診断では操作直前、操作中の10 ms間隔サンプリング、復帰直後、メッセージを処理しながら所定時間待った測定点、3秒・10秒アイドル、OLE終了後を区別した。操作は1回につきファイルとフォルダーをまとめ、SHA-256、元先の存在と件数を照合した。GDIのサンプリングピークは観測値で、10 ms未満の瞬間最大は捕捉しない。

## WPFを含まない切り分け

| 条件 | 操作数 | GDI初回待機後→最終待機後 | 10秒アイドル時 | 判定 |
|---|---:|---:|---:|---|
| 既定・コピー | 12 | 20→31 | 31 | 増加再現 |
| 既定・移動 | 12 | 20→31 | 31 | 増加再現 |
| 既定・コピーと移動の交互 | 12 | 20→31 | 31 | 増加再現 |
| 改名（従来の `FOF_SILENT`） | 12 | 0→0 | 0 | 増加なし |
| コピー・通知なし | 12 | 20→31 | 31 | 増加。実ファイルは一致、項目別判定は不明 |
| コピー・別HWNDで所有 | 12 | 20→31 | 31 | 増加再現 |
| コピー・操作ごとにSTA終了 | 12 | 20→31 | 31 | 増加再現 |
| コピー・進捗ダイアログを明示指定 | 12 | 8→8 | 8 | 増加なし、診断限定 |
| コピー・進捗表示なし | 12 | 0→0 | 0 | 増加なし、診断限定 |
| コピー・場所表示行なし | 12 | 8→8 | 8 | 増加なし |

各短試験の待機は280 ms。実データの不一致は0件。通知の有無、所有者、STAを変えても増加し、場所表示行を省くと同じ `IFileOperation` で増加が止まった。今回のWindows環境での増加を、既定進捗UIの場所表示行を使う経路に絞り込めた。個々のGDIハンドルの種類・生成元モジュールや、Shell拡張の寄与は未特定。診断プログラムの短い操作では、自プロセスの可視トップレベルウィンドウは観測できなかった。したがって進捗UI上のボタン操作の証跡には使わない。[診断データ](../../artifacts/final-poc/probe/copy-default.json)・[場所表示行なし](../../artifacts/final-poc/probe/copy-hide-locations.json)・[明示指定](../../artifacts/final-poc/probe/copy-explicit-progress.json)・[STA切り分け](../../artifacts/final-poc/probe/copy-fresh-sta.json)・[通知なし](../../artifacts/final-poc/probe/copy-no-sink.json)

## 修正と100回試験

コピー・移動だけに公開フラグ `FOFX_DONTDISPLAYLOCATIONS` を指定した。進捗UIの場所表示行は省略される。標準のダイアログをShellに任せ、進捗の無効化、確認抑制、エラーUI抑制フラグは製品候補に加えていない。ローカルの改名は従来の進捗抑制を使用する。独自コピー処理や補助プロセスへの切替は行っていない。[SetOperationFlagsの仕様](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-setoperationflags)

| 条件 | 操作数 | 初回→最終の70 ms待機点 | 観測ピーク | 10秒アイドル時 | 不一致 |
|---|---:|---:|---:|---:|---:|
| 修正後コピー | 100 | 14→17 | 24 | 11 | 0 |
| 修正後移動 | 100 | 14→17 | 24 | 11 | 0 |
| 修正後改名 | 100 | 0→0 | 0 | 0 | 0 |

短い待機点の変動と、数秒後に安定する値を区別する。コピー・移動の100回でG1のような操作ごとの単調増加は再現しなかった。[コピー100回](../../artifacts/final-poc/probe/copy-production-100.json)・[移動100回](../../artifacts/final-poc/probe/move-production-100.json)・[改名100回](../../artifacts/final-poc/probe/rename-production-100.json)

10,000件の生成ファイルを含むフォルダーを別プロセスで1回ずつコピーした。修正前は53.264秒、修正後は53.365秒。双方とも操作前に可視トップレベルウィンドウ0、進行中に1となり、完了結果と全ファイルのSHA-256が一致した。GDI観測最大は57→28個。この試験はウィンドウが表示されたことを確認する。画面内の情報やボタンを操作した受入は残る。[修正前](../../artifacts/final-poc/probe/visible-progress-default.json)・[修正後](../../artifacts/final-poc/probe/visible-progress-production.json)

## 所有権と追加受入

Shell実行は専用STAとDispatcher。操作ごとに自分で取得した `IFileOperation` と `IShellItem` を解放し、成功した `Advise` に `Unadvise` を対応させる。コールバックの `IShellItem` は借用参照。表示名を取得したCoTaskMem文字列だけを解放する。プローブのOLE初期化・終了を対にし、観測用オーナーウィンドウはそのプロセスで破棄する。明示進捗方式のプローブでは、自分で作成した `IOperationsProgressDialog` を停止し、参照を解放する。アプリではShell既定の進捗オブジェクトを所有しない。[IFileOperationProgressSink](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-ifileoperationprogresssink)・[IOperationsProgressDialog](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-ioperationsprogressdialog)

完成した見た目とキャンセル操作、別OSビルド、実SMB、必要なShell拡張での再現性は手動受入に残す。WPRは存在を確認した。WPAやハンドル生成スタックを採取できる承認済み実行環境は確認できず、他プロセスの情報を含むETL収集は行っていない。[手動検証](最終PoC手動検証手順書.md)

## WPF長時間試験

通常操作は30分完走し、GDI51→51。転送入りは60分・1,666反復を完走し、単一コピー・複数コピー・移動は各167回、照合不一致0件。GDIは51→62、観測最大74。10分から60分までの5分区間最大は74で横ばいだった。600 MiB/GDI +100の保護はいずれも発動しなかった。G1の転送反復は558.89秒・コピー/移動各27回、GDI51→152で保護停止。今回の転送入りでは単一コピーも加えたので、GDIの長期傾向と完走可否を比較した。[前回停止時](../../artifacts/g1/final/soak60-transfers/sample-01.json)・[今回60分](../../artifacts/final-poc/soak-B/sample-01.json)・[5分区間集計](性能計測結果_最終.md)
