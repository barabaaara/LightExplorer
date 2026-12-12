# PC入力制限解除 手動検証手順書

## 試験環境と実行ファイル

**PC入力許可モードは、業務ファイル、実際の共有、ホストとの共有フォルダーを持ち込まないWindows 11隔離VM専用。** Windows Shellの標準コマンドは、アプリのナビゲーション制限やファイル変更制限を経由せず実行される場合がある。試験用ネットワークドライブには専用のダミーデータを使用する。

実行ファイルはリポジトリの `artifacts/pc-input-enabled/publish/self-contained/LightExplorer.App.exe`。VMへ移すときは自己完結型フォルダー一式と `tools/TestDataGenerator.ps1` を、以下のコマンドで参照できる同じ相対位置に置く。前回の診断版は `artifacts/pc-input/publish/self-contained/LightExplorer.App.exe` にある。

## 起動コマンド

隔離VMのリポジトリルートでPowerShell 7.2以上を使う。

```powershell
$fixture = ./tools/TestDataGenerator.ps1
$out = (Resolve-Path ./artifacts/pc-input-enabled).Path
$app = (Resolve-Path ./artifacts/pc-input-enabled/publish/self-contained/LightExplorer.App.exe).Path
$log = Join-Path $out "pc-enabled-$([guid]::NewGuid().ToString('N')).jsonl"
& $app --explorer-browser $fixture --explorer-views 1 --no-session --explorer-network-log $log --explorer-pc-input-enabled
```

起動時に隔離環境とShellの変更操作に関する確認が出る。準備したVMで「はい」を選ぶと、タイトルに **PC 入力許可（隔離試験用）** と表示される。既定の「いいえ」を選ぶと終了する。PCを直接開くには `--path 'shell:MyComputerFolder'` を追加できる。ペインを確認する試験では `--explorer-list-only` を付けない。

同じバイナリの制限付き診断モードは、PC入力許可オプションを省略して起動する。タイトルは **ExplorerBrowser 検証用**。PCを開くと表示専用の説明が出る。

```powershell
$logRestricted = Join-Path $out "pc-restricted-$([guid]::NewGuid().ToString('N')).jsonl"
& $app --explorer-browser $fixture --explorer-views 1 --no-session --explorer-network-log $logRestricted
```

## 試験と合格条件

| ID | 隔離VMの試験条件 |
|---|---|
| PC-FIX-03 | 試験用ドライブの割り当てなし |
| PC-FIX-04 | 割り当ては残したまま、試験共有を切断した状態 |
| PC-FIX-05 | 試験用ドライブが正常接続している状態 |

各条件で別起動と別ログを使用する。切断や接続はあらかじめ用意された隔離用試験共有で行い、既存の割り当てを解除しない。

1. 通常の生成フォルダーのタブを残してもう1枚を追加し、「PC」を開く。PC一覧が描画され、「PC 入力許可（隔離試験用）」と表示されることを確認する。
2. PCで試験ドライブをマウスで単クリックして選択、矢印キーで選択を移動、件数が収まらない領域でホイールを回す。Tabキーで外側のUIから一覧にフォーカスを移せるかも確認する。ナビゲーションペインでは三角ボタンで展開と折りたたみを確認する。全項目が表示されてスクロールが発生しない場合は、ウィンドウを縮めて検証条件を作る。
3. 別のローカルタブで生成ファイルを選択してPCタブへ戻り、同じ操作を繰り返す。アドレスの戻る・進む、更新ボタンとF5も確認する。読み込み中に表示中止やタブ切り替えができた場合、遅れて戻った結果が表示を上書きせず、PCを再表示すると正しい場所と入力状態に戻ることを確認する。
4. 操作前後に試験ファイルの件数、サイズ、必要に応じてSHA-256を照合し、意図しない変更がないことを確認する。Shellのコンテキストメニューからの削除、改名、上書きなどは今回の入力確認に含めない。

ログの `EnableWindow` で `pc-input-enabled-end` の要求値1を確認する。同じ要求の `hwnd-input`、`navigation-accepted` でホストの `Enabled=true`、`DisabledStyle=false`、一覧・ペインの `EnabledThroughAncestors=true`、可視性を照合し、`shell-focus` と画面上の選択移動も確認する。標準Shellコマンドの実行可否や入力成功をHWNDの値だけで判断しない。入力許可・祖先の有効性・フォーカス・完了通知が確認できても実画面が停止する場合は、そのログを次のShell調査の起点にする。

```powershell
Get-Content -LiteralPath $log | ForEach-Object { $_ | ConvertFrom-Json } |
    Where-Object { $_.Step -in 'EnableWindow','hwnd-input','OnNavigationComplete','shell-focus' } |
    Select-Object Ms,Request,Step,Phase,Value,Input
```

アプリを通常終了してログを保管する。試験書き込みがないことを確認し、`./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf` で対象を確認してから、`./tools/TestDataGenerator.ps1 -Remove $fixture` を実行する。
