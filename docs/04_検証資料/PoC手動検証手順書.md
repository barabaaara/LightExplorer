# Light Explorer PoC 手動検証手順書

## 1. 準備と起動

Windows 11 x64 と標準ユーザーを使用する。ソースからビルドする場合は .NET 10 SDK と PowerShell 7.2 以降を使用する。自己完結型を受け取った端末では、承認済みフォルダーに全ファイルを展開し `LightExplorer.App.exe` を起動できる。AppLocker、WDAC、ウイルス対策、ファイル ACL、既定アプリ設定は現在の運用に従う。

```powershell
./scripts/Build.ps1 -Configuration Debug
./scripts/Build.ps1 -Configuration Release
./scripts/Test.ps1
./scripts/Test.ps1 -FixtureSmoke
./scripts/Publish.ps1
$fixture = ./tools/TestDataGenerator.ps1
./scripts/RunPoC.ps1 -Path (Join-Path $fixture 'files-100') -NoSession
```

100,000件を試す場合は `$fixture = ./tools/TestDataGenerator.ps1 -IncludeStress` を使う。新しい固有ディレクトリを作成し、生成前に1 GiB以上の空きを確認する。環境によってダミー生成に数分かかる。手順の最後まで同じ PowerShell セッションを使い、アプリの操作対象もこの生成先と承認済みの空の SMB 試験用領域に限定する。

## 2. 機能検証

| 対象 | 操作・観察 |
|---|---|
| POC-01・TREE | WPF版と `-NativeTree` 版を同じ開始位置で起動し、同一 DPI・テーマで標準エクスプローラーと横に並べる。起動直後とドライブ・既知フォルダー展開後を撮影し、行高、アイコン、インデント、矢印、ホバー、選択、スクロール、特殊フォルダーを記録する。承認済み共有への展開時も別途記録する。NativeTree 版は比較用ネイティブ子ウィンドウで、WPF 一覧と選択を同期しない。 |
| POC-02・LIST | 100/1,000/10,000/100,000件を開く。仮想化方式を変える計測は次節。列を連続クリックし、自然順・フォルダー優先・昇降順、複数選択、Enter、ダブルクリックを試す。 |
| POC-03・NET | 承認済みの試験 UNC と既存のマップ済みドライブをアドレスバーで開く。遅延環境で読み込み開始、他タブでローカル移動、元タブの×または中止、再接続、再試行を確認。ACLを変更せず、試験用の既存アクセス不可フォルダーを利用する。UI の中止と OS 内部 I/O の完了時刻を別々に記録する。 |
| POC-04/08・TAB | 1/5/10/20/30/50タブを開き、幅を変える。段をまたいでタブを前後にドラッグする。非選択タブの×、固定の確認、グループ命名・色変更、Ctrl+Tab を試す。同じタブに戻ったとき選択・スクロール・履歴・検索語を確認する。別の試験用 Windows ユーザーでセッション保存を有効にし、終了と起動を繰り返して選択・順序・固定・色・グループを確認する。 |
| POC-05・FILE | `ops/source` と `ops/destination` に別のタブを向け、コピー、切り取り、貼り付け、名前変更、フォルダー作成、Delete を行う。同名ダミーの退避を作成し、Shell の競合表示・上書き取消・進捗・中止を確認する。複数選択、同一/異なる試験ドライブ、Ctrl/Shift の D&D を標準エクスプローラーと双方向に試し、操作前後の件数・内容・元ファイルの存否を照合する。削除は確認後にごみ箱と元の場所を確認する。 |
| POC-05・右クリック | `-NativeMenu -NoSession` で生成フォルダー内を開く。一覧の選択または背景メニューから従来形式のメニューを開く。単一ファイル・フォルダー・同じ親の複数選択・背景・業務で必要な既存拡張を列挙し、「プロパティ」などの可逆な項目から実行する。標準エクスプローラーの新旧画面と比較する。第三者拡張は管理された試験機で評価する。 |
| POC-06・SRCH | `search` で `日本語一致`、`*.txt`、`*.TXT`、`対象外` を検索して、部分一致、ワイルドカード、全階層、一致しない条件、格納場所列を確認。結果ファイルを開き、右クリックで格納フォルダーに移動。別タブ・フォルダーへの切り替えと Esc で旧結果の混入を確認。試験用リンクは配下に同じフォルダーを指すリンクを作って試し、掃除前にリンクだけを除去する。 |
| 変更監視 | 別ウィンドウで100件フォルダーのダミーを作成、更新、リネーム、削除し、ディレクトリも作成・削除する。短時間に500件を超える変更、非アクティブ時の変更、F5を試す。監視不可表示を見た場合は手動更新後に全件が一致するか確認する。 |
| POC-07・配布 | 承認された、Windows Desktop Runtime 10 未導入の別の Windows 11 x64 に自己完結型のフォルダーをコピーし、標準ユーザー・オフラインで起動する。署名や実行許可は組織手続きに従って確認する。 |

## 3. 性能計測

計測中はウィンドウを最小化・遮蔽せず、Release・デバッガ未接続で行う。OSビルド、CPU、RAM、ドライブ種別、電源条件、解像度・リフレッシュレート・拡大率、他アプリの負荷を記録する。60 Hz の評価はその条件が利用できる端末で行い、設定変更が許可された環境でのみ切り替える。

```powershell
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario standard -Iterations 30 -Idle
foreach ($mode in 'None','Standard','Recycling') {
    ./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario matrix -Virtualization $mode -OutputDirectory "artifacts/benchmarks/matrix-$mode"
}
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario matrix -Stress
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario matrix -NoIcons
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario tabs
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario tree -NativeTree
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario startup -Launches 30 -Distribution framework-dependent -OutputDirectory artifacts/benchmarks/startup-fdd
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario startup -Launches 30 -Distribution self-contained -OutputDirectory artifacts/benchmarks/startup-scd
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 1800
# 安定性の原因切り分け
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 90 -WithoutShell -OutputDirectory artifacts/benchmarks/soak-without-shell-local
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario soak -Seconds 90 -ShellOnly -OutputDirectory artifacts/benchmarks/soak-shell-only-local
```

`-Stress` は100,000件を生成した場合だけ指定する。仮想化なしで100,000行を実体化する試験は、隔離環境で明示的に `-Virtualization None -Stress` を指定し、メモリの上昇を監視する。ウォーム起動は一度起動した後に再試行する。コールド起動を測る場合は、組織で許容される再起動後の初回を別ディレクトリに保存する。`samples` に生データ、`summaries` に最小・中央値・平均・nearest-rank p95・最大、`resources` に Working Set、Private Bytes、GC、GDI、USER、ハンドル、スレッド、監視数を保存する。`first-to-frame-proxy` と `complete-to-frame-proxy` は WPF の描画コールバックを観測する。実際の表示フレームや入力遅延を確定する場合は WPR/WPA の入力と DWM/描画トレースを併記する。

### 比較対象の記録

標準エクスプローラーと、既に業務で利用している Tablacus Explorer を同じディスプレイで、同じテストデータ、詳細列、ソート列・順序、同じ幅とタブ数にそろえる。Tablacus Explorer は「ヘルプ → バージョン情報」とアドオン一覧を記録する。無断インストールやアドオン変更を行わず、追加構成を試せる場合は別々に計測する。

起動はプロセス開始またはウィンドウを開く明示操作から最初の一覧描画まで、フォルダー移動とタブ切替は Enter またはクリックから描画までを画面録画のフレームや WPR/WPA で計測する。各条件30回を目安に、冷・温・再試行を混ぜず `app,version,addons,operation,case,run,first_ms,complete_ms,working_set_bytes,private_bytes,notes` を CSV に保存する。一覧の先頭表示と全件確認を区別する。検索は同じ範囲と文字列で索引有無、結果数、初回・完了を記録する。Explorer.exe の既存 Shell プロセスとウィンドウが処理を共有する場合は PID・ウィンドウ数・起動前後を併記し、Light Explorer の専有プロセスと単純な差分を算出しない。

## 4. 後片付けとトラブルシューティング

```powershell
# 生成時と同じユーザー、PowerShell の一時ディレクトリを使用する。
./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf
./tools/TestDataGenerator.ps1 -Remove $fixture
```

検証アプリを閉じてから削除する。生成先・GUID・内容一致のマーカー・再解析ポイントの検査に失敗した場合はパスを確認する。検証用に作ったリンクだけを対象と確認して取り除いた後、削除コマンドを再実行する。業務フォルダーを削除対象に渡さない。

- SDK や NuGet が不足した場合は承認済み環境で依存を取得する。SDK がインストール済みなら `dotnet --list-sdks` で確認する。
- 復元先に問題がある場合は `-NoSession` で起動する。アプリをすべて閉じた状態で自分の設定だけを確認し、初期化する場合は settings.json と settings.json.bak を別名に退避する。
- 計測が失敗した場合は JSON に対応する `.error` を確認する。非対話セッションや最小化されたウィンドウでは描画待ちがタイムアウトし得る。
- 進捗・競合のダイアログが出たら内容を確認する。ファイル操作の途中でプロセスを強制終了すると部分操作の整合性が分からなくなるため、OS の確認・中止 UI と操作元/先を確認する。
