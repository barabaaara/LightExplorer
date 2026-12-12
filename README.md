# Light Explorer

Windows 11 x64 向けのファイルエクスプローラー PoC。タブを複数段に折り返し、全タブで単一の詳細一覧を使い、フォルダー列挙や再帰検索をバックグラウンドで実行する。画面は WPF、C# 14、.NET 10 LTS。公開 Windows Shell API を使う。

## ビルド・起動

Windows 11 x64、.NET SDK 10.0.302（同フィーチャーバンドの新しいパッチでも可）、PowerShell 7.2 以降が必要。リポジトリのルートから実行する。

```powershell
./scripts/Build.ps1 -Configuration Release
$fixture = ./tools/TestDataGenerator.ps1
./scripts/RunPoC.ps1 -Path (Join-Path $fixture 'files-100') -NoSession
```

`-Offline` は事前に取得した SDK、NuGet パッケージ、発行向けの Windows x64 ランタイムパックがある検証用環境で指定できる。通常の復元では NuGet の監査を有効にする。

自己完結型フォルダーを作って起動する手順。

```powershell
./scripts/Publish.ps1
./scripts/RunPoC.ps1 -Published -Path (Join-Path $fixture 'files-100') -NoSession
```

配布するときは `artifacts/publish/self-contained` 内の全ファイルをまとめ、展開先で `LightExplorer.App.exe` を起動する。

## ExplorerBrowser比較PoC

Windows Shellのフォルダービューとナビゲーションペインを `HwndHost` で開く比較モード。生成データだけを使う隔離環境で起動する。通常起動は既存のWPF方式。

```powershell
$app = (Resolve-Path ./src/LightExplorer.App/bin/Release/net10.0-windows/LightExplorer.App.exe).Path
& $app --explorer-browser $fixture --explorer-views 1
./scripts/Test.ps1 -ExplorerBrowser
```

`--explorer-views 2`／`3` はビューのLRU保持、`all` はタブごとの保持（上限30）。「PC」でShell名前空間の仮想フォルダーを表示できる。操作上の制限、計測方法、移行条件は [ExplorerBrowser方式検証結果報告書](docs/04_検証資料/ExplorerBrowser方式検証結果報告書.md) と [手動検証手順書](docs/04_検証資料/ExplorerBrowser方式手動検証手順書.md) を参照。

## テスト・計測

```powershell
./scripts/Test.ps1 -Configuration Release
./scripts/Test.ps1 -FixtureSmoke
./scripts/RunBenchmark.ps1 -DataRoot $fixture -Scenario standard -Idle
# アプリと計測が終了してから実施する
./tools/TestDataGenerator.ps1 -Remove $fixture -WhatIf
./tools/TestDataGenerator.ps1 -Remove $fixture
```

計測は Release の同じ画面を使用し、JSON を `artifacts/benchmarks` に出力する。30分間の反復、100,000件、仮想化方式の切替や別アプリとの比較は手動検証手順書を参照。

## 操作と制約

- `Ctrl+T` で追加、`Ctrl+Tab` で切り替え、×または `Ctrl+W` で閉じる。固定タブは閉じる前に確認。タブの右クリックからグループ名と識別色を設定できる。
- `Alt+←` / `Alt+→`、`F5`、`Ctrl+L` でナビゲーション。検索欄の Enter で現在のフォルダー配下の名前を検索し、Esc または「中止」で中断する。
- ファイル操作はダミーデータを使う。削除前に、ごみ箱に入らず完全削除される可能性を含めて確認する。従来形式の Shell メニューは `-NativeMenu` を指定した起動で、生成済みダミーデータ内に限り開ける。
- 通常起動時は `%LOCALAPPDATA%\LightExplorer\settings.json` と `.bak` にパスや表示設定が残る。`-NoSession` では読み書きしない。
- CommunityToolkit.Mvvm 8.4.2（MIT）を同梱する。テストに xUnit.net v3 4.0.1（Apache-2.0）を使用する。発行物には後述の第三者通知を同梱する。

## 構成

| 場所 | 内容 |
|---|---|
| `LightExplorer.slnx` | アプリと試験のソリューション |
| `docs/01_要件定義書/`、`docs/02_技術選定書/`、`docs/03_設計書/` | 要件・技術選定・設計の原本 |
| `src/LightExplorer.App` | WPF、画面制御、Windows Shell、計測モード |
| `src/LightExplorer.Core` | タブ状態・要求世代・ファイル表示モデル・LRU |
| `src/LightExplorer.Infrastructure` | ファイル列挙・検索・監視・設定保存 |
| `tests/LightExplorer.Tests` | xUnit の単体試験と実ファイルシステム統合試験 |
| `tools/TestDataGenerator.ps1` | 一時領域でのダミーデータ作成・削除 |
| `scripts/`、`artifacts/` | ビルド・発行・再現計測と測定結果 |

- [PoC検証結果報告書](docs/04_検証資料/PoC検証結果報告書.md)
- [性能計測結果](docs/04_検証資料/性能計測結果.md)
- [技術選定見直し案](docs/04_検証資料/技術選定見直し案.md)
- [PoC手動検証手順書](docs/04_検証資料/PoC手動検証手順書.md)

## G1 追加PoC

G1の自己完結型は `artifacts/g1/final/release/self-contained/LightExplorer.App.exe`。発行し直す場合は `./scripts/Publish.ps1 -Offline -OutputRoot artifacts/g1/release-local` を使用する。計測スクリプト `RunG1Benchmarks.ps1` は条件ごとにプロセスを起動し、`GetG1Results.ps1` は保存JSONから起動・一覧・反復試験を集計する。

G1では外部アプリケーションとのファイル移動を受入保留とし、コピーを提供する。アプリ内の切り取り・貼り付けは同じインスタンスが移動を担当する。検証には生成したダミーデータを使用する。

- [追加PoC検証結果報告書](docs/04_検証資料/追加PoC検証結果報告書.md)
- [性能計測結果の再検証](docs/04_検証資料/性能計測結果_再検証.md)
- [メモリ分析結果](docs/04_検証資料/メモリ分析結果.md)
- [設計差分案](docs/04_検証資料/設計差分案.md)
- [追加PoC手動検証手順書](docs/04_検証資料/追加PoC手動検証手順書.md)

## 最終PoC

自己完結型の最終PoCは `artifacts/final-poc/release/self-contained/LightExplorer.App.exe`。転送時のGDI対策と、取消・全件スキップの判定を含む。WPFを持たないShell診断は `tools/LightExplorer.ShellProbe` に分離した。

- [最終PoC検証結果報告書](docs/04_検証資料/最終PoC検証結果報告書.md)
- [GDIリソース問題分析結果](docs/04_検証資料/GDIリソース問題分析結果.md)
- [安全性検証結果](docs/04_検証資料/安全性検証結果.md)
- [性能計測結果 最終](docs/04_検証資料/性能計測結果_最終.md)
- [設計確定案](docs/04_検証資料/設計確定案.md)
- [最終PoC手動検証手順書](docs/04_検証資料/最終PoC手動検証手順書.md)
