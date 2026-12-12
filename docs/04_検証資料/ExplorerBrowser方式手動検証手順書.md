# ExplorerBrowser方式 手動検証手順書

## 準備と起動

Windows 11 x64 と PowerShell 7.2 以上を使用する。ビルドにはリポジトリの `global.json` に対応した .NET SDK が必要。標準Explorerと比較するときは、専用の試験アカウントまたは隔離VMにサインインする。Shellの標準コマンドはホストのナビゲーション制約を経由しない場合がある。通常業務で使うファイル、クリップボード、ドライブを試験環境に持ち込まない。

```powershell
./scripts/Build.ps1 -Configuration Release -Offline
$fixture = ./tools/TestDataGenerator.ps1
$app = (Resolve-Path ./src/LightExplorer.App/bin/Release/net10.0-windows/LightExplorer.App.exe).Path
& $app --explorer-browser $fixture --explorer-views 1
```

`--explorer-views 2` と `3` で LRU 保持、`all` でタブごとの保持（上限30）、`--explorer-list-only` でShell一覧のみを試す。`--explorer-browser` を省略すると既存WPF方式で起動する。設定を分けたい比較起動では、既存方式に `--no-session` を付ける。

```powershell
& $app --no-session --path (Join-Path $fixture 'files-100')
& explorer.exe (Join-Path $fixture 'files-100')
```

複数セッションが同じファイルを編集しないよう、Shell版の設定保存を比べる場合は一方ずつ閉じる。`--no-session` を併用するとShell版の設定も省略できる。配布版は `./scripts/Publish.ps1 -Offline -OutputRoot artifacts/explorer-browser/publish` で発行する。

## 必須の実画面受入

| 試験 | 操作 | 合格条件・記録 |
|---|---|---|
| 矩形選択 | `files-100` を詳細表示し、列の右側かファイル行の下の余白から、複数行を横切ってドラッグ。Ctrl、Shift、Ctrl+A、矢印、先頭文字入力、Escも試す | 標準と同じ範囲のファイルが選ばれる。ドラッグ開始位置、選択件数、選択された名前を記録 |
| PC・ドライブ容量 | アプリの「PC」、次に入力欄の `shell:MyComputerFolder` で開く。標準Explorerの「PC」と項目・種類・容量列を比較 | PCは実パス不要で到達する。現ビルドではPCビュー内の入力を止めている。ドライブ配下に移動できることは、隔離版の制限設計を承認後に検証 |
| ナビゲーションペイン | `files-100` と `search` を開き、左側ペインの表示、ツリーと一覧の同期、生成フォルダーでの展開、ホバー・選択・右クリック・スクロールを比較 | 実際に操作できたルートと、表示だけのルートを記録。ホーム、クイックアクセス、デスクトップ、ドキュメント、ダウンロード、OneDrive、ギャラリー、ネットワークを個別に分類 |
| 一覧 | 列幅・並べ替え、ソート、日時・種類・サイズ、アイコン、ダブルクリック、隠しファイルと拡張子を確認。表示専用の検証には既に設定済みの試験環境を使用 | 変化を画面で確認。隠しファイルと拡張子は試験アカウントで利用可能な設定の組み合わせを記録 |
| WPFとWin32間の入力 | 各側にフォーカスしてTab、Ctrl+Tab、Ctrl+W、Ctrl+L、F5、Alt+左右。タブ右クリック、アドレス入力、検索欄を開閉して重なりを確認 | フォーカスが行き来する。ショートカットの二重実行がない。WPFの重ね表示がHwndHostの背後に隠れる場合はウィンドウ位置と再現手順を記録 |
| タブとセッション | 2段以上になる数を開き、×、段をまたぐドラッグ、固定・色・グループ、履歴、更新、選択とスクロール復元を試す。同じフォルダーを開いた2タブでも検証。PCと実フォルダーを残して通常終了し再起動 | 選択で段順が変わらず、タブ間に選択が混入しない。検索時と閲覧時の表示を区別。列、スクロール、仮想項目で復元しない項目は個別記録 |
| 外観 | 同じフォルダー・幅・高さで比較。用意済みの100、125、150% DPI、ライト、ダーク、ハイコントラスト、複数モニターの環境でリサイズと移動 | 同等／ほぼ同等／差異あり／実現困難／未検証を記録。画像は試験フォルダーのみ。個人名、ドライブ名、アカウント、業務情報が映り込む画像は保存しない |

## ファイル操作とGDI

必須の実機試験。隔離VM内で、生成済み `ops/source` と `ops/destination` の中に内容が異なる小さなファイルを新規作成する。空ファイルだけでは同名競合の誤上書きを検出できない。操作前後の両フォルダーについて相対パスとSHA-256を保存する。

```powershell
$ops = Join-Path $fixture 'ops'
Get-ChildItem -LiteralPath $ops -File -Recurse | ForEach-Object {
    [pscustomobject]@{ Item = [IO.Path]::GetRelativePath($ops, $_.FullName); SHA256 = (Get-FileHash -LiteralPath $_.FullName).Hash }
} | Export-Csv artifacts/explorer-browser/before-transfer.csv -NoTypeInformation
```

1. Shellビュー内で、キーボード、右クリック、D&Dを別々に試す。単一、複数、フォルダーに対するコピー、移動、名前変更、削除、競合、スキップ、取消、途中取消を比較する。対象と宛先は毎回一覧で照合する。標準Explorerとの双方向のコピー／切り取り／D&Dは、差分と操作完了後の元と先を両方向で確認する。他ドライブ、読み取り不可、ごみ箱非対応、宛先消失は承認済みの試験環境で行う。
2. コピーでは元を保持し、先のハッシュが同じこと。移動では完了した項目だけ元が消え、先が一致すること。キャンセル後は成功・未実行・失敗・結果不明を区別する。競合スキップでは既存のハッシュが変化しないこと。完全削除の取消では元が残ること。一件でも不一致が出た経路は停止し、再試行前に記録を保全する。
3. 基本の安全性を確認できた経路だけ、コピーと移動をそれぞれ100回。その後、転送を含む30分以上の操作を行う。毎回の開始直前、ピーク、終了直後、進捗ウィンドウ消滅後、安定待機後にGDI・USER・ハンドル・総WS・Private WS・Private Bytesを記録する。計測ツールは承認済みのプロセス監視ツール、または `GetGuiResources` と既存 `Benchmark` のカウンターを利用する。
4. GDIが開始時より100個増加、または総WSが600 MiBに達した時点で、新規操作を打ち切る。実行中の書き込みは完了まで待つか、確認済みのキャンセルで終える。Shell操作で保護停止しないこと、GDI等の継続増加がなく不整合0件であることを合格条件とする。既存WPFの転送用ハーネスはShellビュー内の操作の代用にしない。

## SMBと検索

必須の承認環境試験。現在のExplorerBrowser比較ビルドは `%TEMP%/LightExplorer.PoC` 配下の生成ルートとPCだけを受け付ける。承認済みUNC又はマップドドライブの検証は、対象を明示する専用起動モードの追加とレビュー後に実行する。まず既存WPFモードで同一試験領域を開き基準を取得する。共有やACLの変更は管理者が用意した試験条件として扱う。

1. UNCとマップドドライブで読み取り、階層移動、検索、拒否時の表示、存在しないパスを試す。切断と再接続は試験担当者が制御し、操作中にローカルタブへ移動、元のタブを閉じ、アプリを終了できるか確かめる。
2. UIが応答した時点、遅い要求が終わった時点、再接続後の正しい一覧の時点を記録する。ローカル側の内容が上書きされず、ハンドルが増加し続けないことが合格条件。書き込み試験は承認済み共有領域と基本安全性試験の完了を条件とする。
3. ローカルでは `search` で `日本語一致-1?.TXT` を入力する。全8枝から合計80件が期待値。部分一致、小文字拡張子、検索中止、即時の別タブ操作、格納先を開く動作、上限表示、ACL拒否時の部分結果を確認する。Windows Searchを比べる場合はインデックス対象内外、サービスを使えない既設環境、承認済み共有で、同じ条件の直接列挙結果を正解集合とする。

## 性能の比較と証跡

同一PC、同一データ、DPI・モニター・ビルド方式をそろえ、方式ごとに独立したプロセスで計測する。`-Stress` は `-IncludeStress` で10万件を生成した場合に指定する。

```powershell
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerComparison -Scenario standard -Iterations 30 -OutputDirectory artifacts/explorer-browser/manual-wpf
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews 1 -Scenario standard -Iterations 30 -OutputDirectory artifacts/explorer-browser/manual-shell
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews 2 -Scenario tabs -Iterations 30 -OutputDirectory artifacts/explorer-browser/manual-shell-2
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews 3 -Scenario tabs -Iterations 30 -OutputDirectory artifacts/explorer-browser/manual-shell-3
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews all -Scenario tabs -Iterations 30 -OutputDirectory artifacts/explorer-browser/manual-shell-all
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews 1 -Scenario soak -Seconds 1800 -OutputDirectory artifacts/explorer-browser/manual-readonly-soak
```

起動は `-Scenario startup -Launches 30` でプロセスを分ける。閲覧反復はファイル転送を含まない。集計スクリプトは `compare-*`、`startup-*`、`readonly-soak` というディレクトリ名を集計する。既存データを避けて実行ごとの親ディレクトリを用意すると、同じ名前で再測定できる。

```powershell
./scripts/MeasureExplorerComparison.ps1 -Directory artifacts/explorer-browser | Set-Content artifacts/explorer-browser/summary-recheck.json
```

入力から実表示までの比較は、両アプリの同一サイズ・同一モニターを撮影し、入力の時点と最後の行または目的の選択が可視になったフレームを数える。撮影フレームレート、表示リフレッシュレート、判断対象を記録する。60 Hzでホイール、スクロールバー、連続キー、Home／End、列ヘッダーでのソートを各30回。時間はp95と最大、100 msを超える停止件数を集計する。承認済みのWPR/WPAがある場合はDWM Present、UIスレッド、GCを同じ時系列で確認する。`OnNavigationComplete`、一覧件数、WPF描画コールバックは別系列に保存する。

標準ExplorerとTablacus Explorerの計測は任意。バージョン、アドオン、並べ替え、列、共有プロセスの有無を記録する。専用プロセスと分離できないExplorerのメモリは測定範囲を明記する。記録列の例は `方式, バージョン, DPI, 入力, 試行, 対象件数, 入力から表示ms, 最大停止ms, 総WS bytes, Private WS bytes, Private Bytes, GDI, USER, ハンドル, 結果`。

すべての試験窓を通常終了し、書き込みが終わったことを確認してから、次の順で生成データを片付ける。

```powershell
./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf
./tools/TestDataGenerator.ps1 -Remove $fixture
```
