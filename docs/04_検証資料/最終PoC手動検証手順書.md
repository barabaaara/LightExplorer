# Light Explorer 最終PoC 手動検証手順

## 準備

必須の実機受入は、操作ダイアログ、業務上必要なExplorer相互運用、実SMB、外観と操作性。別ドライブとSMBはテスト用の書込み先として承認された領域を用意する。PowerShell 7でリポジトリ直下から生成・削除する。アプリでは通常のユーザー設定を変更しないよう `--no-session` を指定する。

```powershell
$test = ./tools/TestDataGenerator.ps1 -IncludeStress
$exe = './artifacts/final-poc/release/self-contained/LightExplorer.App.exe'
& $exe --no-session --path (Join-Path $test 'files-100')
```

10万件を使わない場合は `-IncludeStress` を外す。試験前後を比較する際は、元先のファイル数、元先の存在、`Get-FileHash -Algorithm SHA256 -LiteralPath <生成済みファイル>` を記録する。ログと画像にはフィクスチャ内の相対名だけを記録する。

## 必須の実機受入

| 目的・環境 | 操作 | 期待結果と記録 |
|---|---|---|
| 同名競合・スキップ・中止 | 内容の違う同名ダミーを元・先に用意。複数ファイルの先頭を通常コピーし、競合した項目をスキップまたは中止。別ケースで上書きを明示承認 | スキップ・中止時は既存の先と元を保持。承認した場合だけ先が元と一致。実画面、件数、SHA-256、完了・中止・未実行の表示を記録 |
| 進捗・操作中取消・終了 | 専用領域で多数の生成ファイルをコピーし、進捗画面で取消。別試行では進捗中に本体を閉じ、処理後に通常終了 | 進捗の場所表示行は省略。残った項目の内容とアプリの報告が整合し、書込み中に終了しない。進捗、エラー、上書き確認のキーボード操作も確認 |
| ごみ箱・完全削除 | 隔離したダミーでDeleteしてごみ箱への移動を確認し、対象だけ復元。Shift+Deleteではまず「いいえ」を選択。完全削除を実行する場合は専用ケースで明示承認 | 取消時は元とSHA-256が一致。ごみ箱非対応の位置では完全削除の可能性が表示され、無断で完全削除しない。ごみ箱の他の項目は操作しない |
| ACL・別ドライブ | テスト管理者が準備したアクセス拒否先と、承認済み別ドライブを使用。コピー、移動、コピー先消失を別々に試す | 権限拒否や先消失は成功表示を出さず元を保持。別ドライブ成功時のみ先の内容一致と元の移動を確認 |
| 標準Explorer ⇄ Light Explorer | 両アプリでそれぞれ生成フォルダーを開く。Ctrl+C/V、複数ファイルとフォルダー、通常D&DとCtrl、Shiftを同一/別ドライブで比較。競合・中止・権限エラーを別ケースで再現 | 双方向コピーでは内容一致と元保持。現候補の外部移動は受入保留で、Shiftや切り取りを試しても意図しない元削除がない。外部移動を実装した検証版では双方の削除責任と完了通知を確認 |
| 実SMB | 管理者が用意した専用共有でUNCと割当ドライブを開く。列挙・検索・監視、存在しないパス、権限拒否を別に試す。接続操作担当が読取り・書込み中に遅延/切断、再接続を行う | 画面の中止から応答と別ローカルタブ操作までを別々に計測。古い結果の混入がなく、再接続後に明示更新して現物と一致。コピー・移動では部分成功と元先の照合を記録。実I/Oの終了は画面の中止と区別 |
| 標準Explorerとの見た目・操作 | 同一端末・DPI・ウィンドウ幅・テーマで並べる。行高、アイコン、矢印、選択/フォーカス、字下げ、スクロール、ドライブ・既知フォルダー・ホーム・Quick Access・OneDrive・ギャラリー・ネットワークを見比べる | ライト、ダーク、ハイコントラスト、DPI 100/125/150%を記録。仮想項目と実パス項目を区別し、必要な操作が存在するか確認。撮影は名前が公開できる生成ファイルとテストプロファイルだけ |
| メニュー | `--native-menu` で専用フォルダーを開く。単一、フォルダー、同親複数、検索結果の複数親、背景で右クリックし、キーボードでも非破壊操作を選択 | 従来型とWin11の新形式を区別し、必要な項目の表示・実行・戻り結果を記録。外部拡張は承認済み拡張だけを専用フォルダーで試す |
| 保持と外観 | 専用プロファイルで再起動、固定・色・グループ、履歴での位置、複数起動、拡張子、アクセス拒否の検索、リンク、実監視エラーを確認 | 独立した設定プロファイルの再現手順と例外を記録。複数段の例外案は160 DIP、選択表示、×、段またぎを実際のDPIで受入してから承認 |

通常と完全削除、外部移動、ACL、SMB、競合・進捗の結果は別々に判定する。既に自動検証した100回のローカル転送、模擬待機、設定ファイル破損の単体試験は通常の手動受入で反復する必要はない。

## 追加計測と配布検証

任意の性能追試は、60 Hzの試験端末で実際のホイール、スクロールバーのドラッグ、キーの連続入力、Home/Endを実行し、WPR/WPAなどでDWMと入力のタイムスタンプを同じ時系列に取る。通常描画と `--software-rendering` は別プロセスで起動する。CPUの低い端末、DPIやモニターが異なる場合、描画品質と停止を別に記録する。異なる環境のWPFコールバック値を実フレーム間隔として比較しない。

Tablacus Explorerは承認済みの既存配布のみを使い、バージョン、有効アドオンと設定を記録する。標準Explorer・Tablacus・Light Explorerを同一端末、同一フィクスチャ、同一DPI・ビューで各ケース30回目安に実施する。外部アプリの行と、Light Explorerの実フレームまたは代理値の区分を記入する。Explorerの既存Shellプロセス共有の影響も記録する。

```csv
app,version,addons,settings,display,dpi,refresh_hz,case,run,measurement_type,first_ms,settled_ms,peak_ms,total_ws_bytes,private_ws_bytes,private_bytes,idle_cpu_pct,process_sharing,notes
```

対象ケースはウォーム起動、10タブ切替、100件/1万件の移動と表示、スクロール、ファイル名検索、10タブ時メモリ、60秒アイドル。自己完結版は、標準ユーザー、Runtimeなし、物理オフラインの承認済み別端末にフォルダー全体をコピーして起動し、組織ポリシーが有効な状態で確認する。

端末のShell構成を変えてGDIを追試する場合は、進捗の場所表示行だけを変える分離試験から始める。場所表示行を維持する対照の `default` と、配布設定を使う `production` は別プロセスで実行する。

```powershell
dotnet build tools/LightExplorer.ShellProbe/LightExplorer.ShellProbe.csproj -c Release -m:1 -p:RestoreLockedMode=true
$probe = './tools/LightExplorer.ShellProbe/bin/Release/net10.0-windows/LightExplorer.ShellProbe.dll'
dotnet $probe $test ./artifacts/final-poc/local-gdi-reference-copy.json copy default 12 280
dotnet $probe $test ./artifacts/final-poc/local-gdi-fixed-copy.json copy production 100 70
dotnet $probe $test ./artifacts/final-poc/local-gdi-fixed-move.json move production 100 70
```

新しい出力ファイル名を使い、GDIの直後・待機後・10秒アイドルと、元先の照合結果を確認する。実際の操作の確認画面は上の必須受入で別に評価する。

長時間試験を別端末で再計測する場合の例。新しい出力先を使い、保護停止時はJSONと結果件数を保存する。

```powershell
./scripts/RunBenchmark.ps1 -DataRoot $test -Executable $exe -Scenario soak -Seconds 1800 -ScanVirtualMemory -OutputDirectory artifacts/final-poc/local-soak-A
./scripts/RunBenchmark.ps1 -DataRoot $test -Executable $exe -Scenario soak -Seconds 3600 -FinalTransfers -ScanVirtualMemory -OutputDirectory artifacts/final-poc/local-soak-B
./scripts/RunBenchmark.ps1 -DataRoot $test -Executable $exe -Scenario g1-recovery -Seconds 180 -ScanVirtualMemory -OutputDirectory artifacts/final-poc/local-recovery-C
```

## 後片付け

アプリを閉じ、転送や書込みが完了したことを確認してから削除する。SMBの作成物は承認済み領域だけを各管理者の手順で処理する。

```powershell
./tools/TestDataGenerator.ps1 -Remove $test -WhatIf
./tools/TestDataGenerator.ps1 -Remove $test
```
