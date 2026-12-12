# PC表示後操作不能問題 手動検証手順書

## 診断版を起動する

リポジトリのルートからWindows 11とPowerShell 7.2以降で実行する。生成ファイルを使用し、診断ログはローカルディスクに出力する。既存の割り当てはそのままにする。

```powershell
$fixture = ./tools/TestDataGenerator.ps1
$root = (Resolve-Path ./artifacts/pc-input).Path
$log = Join-Path $root "manual-$([guid]::NewGuid().ToString('N')).jsonl"
$app = (Resolve-Path ./artifacts/pc-input/publish/self-contained/LightExplorer.App.exe).Path
& $app --explorer-browser $fixture --explorer-views 1 --no-session --explorer-network-log $log
```

PC表示の直接起動は `--path 'shell:MyComputerFolder'` を追加する。ペインなしの比較は別起動に `--explorer-list-only` を加える。異なる実行ではログ名を替える。起動時に同名ログがあれば作成せず終了する。

## 現行入力制限の確認（PC-FIX-01、02）

1. 生成フォルダーのタブでマウス選択とスクロールを確認する。タブを追加し、そのタブで「PC」を開く。標準Explorerとの比較は各方式を同じログオン・ドライブ状態で行う。
2. PCの表示と完了後のメッセージを確認する。一覧のグループ見出しと左ペインのPCの展開ボタンを単クリックし、反応の有無を記録する。フォーカスの表示、矢印キーでの選択も記録する。この診断版でPC一覧とペインが反応しないことは、現行制限の再現結果になる。
3. 最初の生成フォルダータブに戻り、実際に行が見え、マウスで選択してスクロールできることを確認する。タブ色の変化だけで判定しない。再びPCのタブを選び、操作状態と時刻を記録する。
4. `OnNavigationComplete` と `navigation accepted` まで到達し、`pc-display-only` を理由に有効状態が落ちたかを照合する。切断条件では、同じ試験先で標準ExplorerのPC表示と操作時間も記録する。エラーや別の遅延があれば個別に保存する。

```powershell
Get-Content -LiteralPath $log | ForEach-Object { $_ | ConvertFrom-Json } |
    Where-Object Step -In 'EnableWindow','hwnd-input','OnNavigationComplete','navigation' |
    Select-Object Ms,Request,Thread,Step,Phase,Value,@{n='InputReason';e={$_.Input.Reason}}
```

`hwnd-input` に `Targets` が含まれる。`Window.Enabled` と `Window.DisabledStyle` は個々のHWND、`Ancestors` がその親方向の状態、`EnabledThroughAncestors` が祖先込みの計算値。PCは `host` が偽、`list-container` と `pane-container` の子自身は真でも実効値は偽になる。`Focused` は採取時点のフォーカスであり、物理入力の成否は画面で確認する。

割り当てなしの自動確認は次のとおり。出力ディレクトリ名は試行ごとに変える。

```powershell
./scripts/RunBenchmark.ps1 -DataRoot $fixture -ExplorerViews 1 -ExplorerInputProbe -Executable $app -OutputDirectory (Join-Path $root ('probe-' + [guid]::NewGuid().ToString('N')))
```

## PC入力の許可版を受け入れる条件（PC-FIX-03〜05）

今回の診断版はPC入力制限を持つ。許可版の試験には、業務データも実際の共有も持ち込まない承認済みの隔離VMと、試験専用のドライブ割り当てを使う。試験専用の許可版を用意した段階で、割り当てなし、切断、正常の順に同じ操作を行う。利用者の既存割り当てを解除して条件を作らない。

- PC表示後にマウスで項目を選択し、スクロールできる範囲でスクロールし、キーボードの矢印で選択が動くこと。
- ナビゲーションペインの展開と折りたたみ、別の生成ローカルタブの表示と操作、PCへ戻った後の再操作ができること。
- ホスト、一覧、ペインと祖先が有効で、試験範囲外へのナビゲーションと変更操作が既定の方針に従うこと。Shellコマンドの経路はナビゲーション制限とは別に受け入れる。
- 既存の割り当て・ファイルに変化がないこと。通知だけが成功した場合や、表示はできても入力できない場合は合格にしない。

対象アプリを通常終了した後、`./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf` で対象を確認し、`-WhatIf` を外して生成物を片付ける。診断ログと実施時刻を保存する。画面を保存する場合は、業務名・実パス・機器名が写らない試験環境を使う。
