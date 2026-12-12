# Light Explorer G1 手動検証手順書

## 準備と起動

PowerShell 7でリポジトリ直下から実行する。業務ファイルと切り離した専用データを作る。検証先のSMB・別ドライブ・別端末は組織の承認を受けた環境を使う。

```powershell
./scripts/Build.ps1 -Configuration Debug -Offline
./scripts/Build.ps1 -Configuration Release -Offline
./scripts/Test.ps1 -FixtureSmoke
./scripts/Publish.ps1 -Offline -OutputRoot artifacts/g1/local-publish
$fixture = ./tools/TestDataGenerator.ps1 -IncludeStress
& ./artifacts/g1/local-publish/self-contained/LightExplorer.App.exe --no-session --path (Join-Path $fixture 'files-100')
```

自己完結型はフォルダー全体を同じ場所に展開する。通常の開発ビルドでは `./scripts/RunPoC.ps1 -Path (Join-Path $fixture 'files-100') -NoSession` を使用できる。終了してからデータを片付ける。

発行済みの最終版は `artifacts/g1/final/release/self-contained/LightExplorer.App.exe`。10万件の負荷試験を省く場合は `-IncludeStress` を外して生成する。

## 必須の手動受入

| 試験・対象 | 操作と判定 |
|---|---|
| AT-06 Shell転送 | 検証フォルダー内に異なる内容のダミー A/B と下位フォルダーを作る。単一・複数コピー、フォルダーコピー、改名、新規フォルダー、移動ごとに `Get-FileHash -Algorithm SHA256 -LiteralPath ...` で内容を照合する。コピー後は元を保持し、移動後は先に一組だけ存在することを確認する。承認済みの別ドライブでも繰り返す。 |
| AT-07 競合・削除 | 既存側とコピー元で内容の異なる同名ファイルを使う。競合でキャンセル／スキップし、双方のSHA-256を照合する。権限拒否の準備済みテスト領域、宛先消失、操作中の切断も別々に試す。通常削除ではテストファイルだけを対象とし、ごみ箱の結果を照合する。Shift+Delete はまず確認を取り消し、元が残り、ハッシュが一致することを確認。完全削除を実行するケースは許可済みの専用ケースで明示確認する。 |
| AT-06 Explorer ⇄ OLE | 同一ドライブ、別ドライブ、1件と複数、コピー、切り取り、Ctrl/Shift付きD&Dを組み合わせる。操作前後と中止時の元先・件数・ハッシュを記録する。G1の通常起動では外部移動は検証保留。外部からの切り取り要求は中止し、アプリ内の切り取りはアプリ内貼付で確認する。外部移動の契約確認は、承認済みの専用検証ビルドで実施する。 |
| AT-08 メニュー | `./scripts/RunPoC.ps1 -Path (Join-Path $fixture 'files-100') -NativeMenu -NoSession` 。隔離データでファイル、フォルダー、同親複数、複数親を含む検索結果、一覧背景を別々に選択する。実際の画面、キーボード、プロパティ等の非破壊項目を確認する。必要な外部拡張は承認済み端末で応答性も記録する。 |
| AT-12 実SMB | 管理者が準備した空のテスト共有と承認済み既存マップ済みドライブを指定する。UNC・割当ドライブ、ACL拒否、存在しないパス、低速、切断・再接続、監視再取得を別ケースにする。切断はテスト側の操作担当者が行う。中止・タブ閉鎖・検索中止後もローカルで移動し、遅れて返る共有の一覧が混入しないことを確認する。UI中止の時刻と、共有が回復しI/O枠が空く時刻は別記録。 |
| AT-03/13/16 外観とタブ | WPF、`-NativeTree`、同じOSの標準Explorerを同じ幅・DPIで並べる。行高、矢印、アイコン、ホバー、フォーカス、選択、字下げ、スクロール、クイックアクセス・OneDrive・ギャラリー・既知フォルダー・ドライブ・ネットワークを比較。100/125/150%とライト/ダーク/ハイコントラストは設定済みの承認環境で確認する。タブ1/5/10/20/30/50でサイズを変え、通常時の全表示、各×、段をまたぐD&D、固定、色、選択位置の不変と一覧の高さを記録する。個人情報は画像へ含めない。 |
| AT-02/13 セッション | 専用Windowsユーザーでタブを保存し、再起動時に順序・固定・色・グループ・選択・UNCエラーハンドリングを確認。複数ウィンドウを開き、先に保存した状態を後から閉じた古いウィンドウが上書きしないことを確認する。破損復旧はテストユーザーの設定の退避を確認してから行う。 |
| AT-15 配布 | Windows Desktop Runtime 10なし、標準ユーザー、物理オフラインの承認端末へ自己完結型フォルダーをコピーする。AppLocker、WDAC、AVの設定で許可される場合だけ起動する。起動、移動、検索と終了を記録する。 |

転送の受入では、成功・上書き許可・スキップ・中止・部分成功について、元の存在、先の件数とハッシュ、アプリが表示した項目別集計を一組で保存する。進捗中の中止は、生成済みテストデータで進捗ウィンドウを確認してから実行する。取消後の残留ファイルは実データと区別できる専用フォルダーで確認する。外部移動機能の受入は、OLEの移動責任と完了通知が実装された検証版で行う。

## 性能計測と任意の追加試験

```powershell
./scripts/RunG1Benchmarks.ps1 -DataRoot $fixture -OutputDirectory artifacts/g1/local-after
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 3600 -WithTransfers -ScanVirtualMemory -OutputDirectory artifacts/g1/local-soak60
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario g1-recovery -Seconds 180 -ScanVirtualMemory -OutputDirectory artifacts/g1/local-recovery
```

現行前世代との比較は、保管したベースライン実行ファイルに `-Baseline -Executable artifacts/g1/before/runtime/LightExplorer.App.exe` を指定して別ディレクトリへ記録する。Release、同一データ、ウィンドウ寸法、表示列、ソート、モニター条件とビルド種別をそろえる。計測中は最小化・遮蔽を避ける。タイムアウトでは通常のウィンドウ終了を要求し、書き込み中のプロセスは強制終了しない。

```powershell
./scripts/RunG1Benchmarks.ps1 -Baseline -Executable artifacts/g1/before/runtime/LightExplorer.App.exe -DataRoot $fixture -OutputDirectory artifacts/g1/local-before
./scripts/GetG1Results.ps1 -Before artifacts/g1/local-before -After artifacts/g1/local-after |
    ConvertTo-Json -Depth 12 | Set-Content artifacts/g1/local-comparison.json
```

比較前は `-WithTransfers`、`-ScanVirtualMemory` と各G1固有シナリオに対応していないため、対応する前後の反復は共通操作で比較する。コピー・移動を含む強化反復は改善後の別系列として記録する。UIの設定値や適用モードも保存JSONで照合する。同じ組み合わせを再試行する場合は、診断書き込みの残りに依存しないよう試行一式に新しいフィクスチャと出力先を使う。

性能の目標と単位は [性能計測結果](性能計測結果_再検証.md) を使用。WPF描画コールバックは代理値。60 Hzの表示フレームや入力からの遅延は、承認済み試験機でWPR/WPAとDWMを利用して記録する。モード切替で同一プロセスを使い回さず、同じ作業の回数、p95、最大、WS・Private WS・Private Bytes・GC・GDI・USER・スレッド・ハンドル・Watcher数を対照する。Working Set 150MBは10進の理想値。600 MiBおよびGDI100増加は自動試験だけの停止条件。

G1で転送反復がGDIの保護条件に達した。比較・切り分け用に、操作中のShell進捗表示とGDI/USERの推移を記録し、必要に応じて承認済み環境でWPR/WPAまたはProcess Explorerを使う。上限に達したときは試験のJSONと操作結果を保存する。原因または上限に達しないことを確認できるまで、業務データを使った反復を受入手順に含めない。

```powershell
$skip = @('tabs','switch','navigate','scroll','sort','search','resize','watch','rename')
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 330 -WithTransfers -ScanVirtualMemory -SkipStep ($skip + 'move') -OutputDirectory artifacts/g1/local-copy-only
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 330 -WithTransfers -ScanVirtualMemory -SkipStep ($skip + 'copy') -OutputDirectory artifacts/g1/local-move-only
```

### Tablacus Explorer・Windows Explorerとの比較記録

既存のTablacus Explorerのバージョン、アドオン、タブ・表示列・仮想化の設定を記録する。OS、ディスプレイ、同一データ、同一表示条件で、起動・移動・切替・100件/10,000件・スクロール・名前検索・10タブメモリ・60秒アイドルCPUを記録する。各ケース30回、順序を交替して操作し、画面録画や既存トレースで初回と全件確定を分ける。Explorerは既存Shellプロセス共有の有無も記録する。別アプリへの他の利用者操作を含むメモリ差は比較値から除外する。

```csv
app,version,addons,operation,case,run,dpi,refresh_hz,first_ms,complete_ms,working_set_bytes,private_working_set_bytes,private_bytes,cpu_percent,process_sharing,notes
```

## 後片付け

```powershell
./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf
./tools/TestDataGenerator.ps1 -Remove $fixture
```

実行ファイルを閉じ、実行中のShell操作の終了を確認してから削除する。試験で追加したジャンクションやシンボリックリンクは、リンク自身と参照先を確認して手動で除去してから掃除する。ベンチマークのJSONと比較用CSVは削除対象とは別に保存する。
