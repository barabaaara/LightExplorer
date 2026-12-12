# ExplorerBrowser方式 検証結果報告書

**採用判定 B（条件付きで採用を推奨）**。生成フォルダーの詳細一覧とナビゲーションペインをWindows Shell自身が生成し、仮想フォルダー「PC」の一覧を開けた。単一ExplorerBrowser共有を第一候補とし、タブなどの外側のUIと、非インデックス型の再帰検索は既存実装を使う。実画面の矩形選択・左ペイン受入、変更操作の安全性とGDI、実SMBでのUI応答は、通常利用に切り替える前の条件とする。

## 対象と実装

- ローカル `main` とGitHub `main` は `7adc4f35ed99e83a53c752579fa6f37a9f46354d` で一致。開始時点で旧位置の文書2件の削除、`docs` への移設、初回・追加・最終PoCのコードと成果物の未追跡ファイルがあった。要件定義書1.0、技術選定書1.0、設計書0.9、各PoCの成果物を参照。元文書と前回の計測を保全し、ローカルPoCの差分を基に比較した。[開始時の状態と参照文書のハッシュ](../../artifacts/explorer-browser/environment.json)。
- Windows 11 26H2 26300.10248、Ryzen 5 7600、12論理CPU、.NET SDK 10.0.302。プロトタイプに `--explorer-browser <生成ルート>` を追加。`HwndHost` の子HWND上で `IExplorerBrowser` を生成し、既存のタブ、履歴、コマンド領域、セッション保存を共有する。`--explorer-views` は1、2、3、all。既定のWPF方式は引き続き起動できる。
- オプションを付けたときだけ生成済み試験ルートとPCへ移動可能。PCの内容は表示専用とし、PCからドライブ等への操作は止めている。Shell UI自身が行う変更操作に対して、このナビゲーション制限は書き込み境界にならない。試用は隔離した環境に限る。[設計変更案](ExplorerBrowser方式設計変更案.md)。

## ビルド・自動試験

- Release、別出力でのDebugは警告・エラー0件。既存のDebugプロセスが通常出力のDLLを使用していたため、起動中のプロセスを維持し、`artifacts/explorer-browser/debug-out` にビルドした。 [Releaseログ](../../artifacts/explorer-browser/build-release.txt)・[Debugログ](../../artifacts/explorer-browser/build-debug.txt)。
- Debug／Releaseの既存xUnitはいずれも21件中20件成功、1件スキップ。標準トークンではディレクトリシンボリックリンクを作成できなかった（Win32 1314）。ExplorerBrowserのPC、詳細一覧、ペイン、タブ間の選択、古い要求の隔離、既存検索、Shell検索結果投影の回帰試験に合格。生成ルート外を起動指定したときは終了コード2で拒否。 [Release回帰ログ](../../artifacts/explorer-browser/tests-release.txt)・[Shell回帰の生データ](../../artifacts/explorer-browser/regression/sample-01.json)・[生成ルートの拒否](../../artifacts/explorer-browser/fixture-guard.json)。
- Releaseの自己完結型とフレームワーク依存型を発行した。自己完結型は407ファイル、146,720,489 bytes。依存型は12ファイル、784,414 bytes。自己完結型で100件を読み込む起動試験を1回実施。別PC、Desktop Runtimeが未導入の環境、完全オフラインでの起動は未検証。 [発行ログ](../../artifacts/explorer-browser/publish.txt)・[発行物ハッシュ](../../artifacts/explorer-browser/publish-evidence.json)・[起動試験](../../artifacts/explorer-browser/portable-smoke/sample-01.json)。

## 一覧とペインの対照

| 項目 | 分類 | 確認結果・制約 |
|---|---|---|
| Shell詳細一覧と生成フォルダーの内容 | ほぼ同等（技術構成） | `IFolderView` の表示モード4と実件数を確認。`SHELLDLL_DefView`、`DirectUIHWND` 等の子HWNDを確認。列とピクセル単位の比較は実画面試験待ち |
| 左ペイン | 差異あり | PaneVisibilityの呼び出しと `NamespaceTreeControl`／`SysTreeView32` の生成を確認。Shell提供ペインの構成とWindows 11 Explorerのホスト構成は別途比較が必要。プレビュー等は非表示を要求し、子ウィンドウのクラス名で実可視性を判定していない |
| 「PC」 | 差異あり | `FOLDERID_ComputerFolder` に対応する仮想場所へ移動し、`IFolderView` の5項目を取得。個別のドライブ容量、ツリーからのPC選択、ドライブ展開は未検証。PC内の入力は比較版で停止 |
| 選択とタブ独立性 | API検証は合格、実操作は未検証 | 2件の選択を `IShellView` で適用し、別タブから戻ったときに復元。同じフォルダーの別タブに選択が混入しないこと、急速切り替えで最新タブが勝つことを確認。選択復元は64件まで、スクロールは先頭選択項目の可視化まで |
| 矩形選択、Ctrl／Shift、Ctrl+A、矢印、インクリメンタル検索 | 未検証 | マウスとキーボードの入力を送れる状態に至らなかった。APIでの選択成功と矩形選択の成功は別の試験 |
| 名前、種類、日時、サイズ、アイコン、ソート、列幅、列順、開く | 未検証 | 詳細表示モードと件数は確認。標準操作、実表示、変更後の状態保持は未確認 |
| ホーム、クイックアクセス、既知フォルダー、OneDrive、ギャラリー、ネットワーク | 未検証 | PC専用識別子と試験用の実パスを実装。その他の仮想項目の操作を許可していない。表示された名前が利用可能であるとは判定しない |
| ツリーの同期、展開、右クリック、選択・ホバー・フォーカス | 未検証 | ペインの生成までは確認。行高、字下げ、矢印、スクロール、テーマと高DPI、モニター移動は画面受入待ち |
| アドレス、検索欄、ステータス、複数段タブ | 差異あり | 既存WPFを利用。物理キーのTab／Ctrl+Tab／Ctrl+W／F5等のフォーカス移動と、独自ポップアップのAirspaceの影響は未検証 |
| 最新Windows 11 Explorerとの完全一致 | 実現困難 | `IExplorerBrowser` はフォルダービューの公開ホスト。Explorer.exeの全フレーム、最新コマンドや特殊ルートを同じ構成で提供する契約は利用していない |

比較ウィンドウの存在を確認したが、前面化が2回失敗し、キャプチャも背景画像だった。比較スクリーンショットは採用できる画像を取得できていない。[UI試験の記録](../../artifacts/explorer-browser/interactive-limits.txt)。

比較計測と既存WPF方式の回帰試験中に、DriveFSのレジストリ読み取りに対するアクセス拒否が標準エラーに出た。発生元のホストと表示や応答への影響は未特定。実機受入では導入済みのShell拡張を記録する。

## 検索、安全性、ネットワーク

| 項目 | 判定 | 証拠・残課題 |
|---|---|---|
| 再帰ファイル名検索 | 合格（既存経路） | 非同期直接列挙を再利用し、生成済み日本語名に対するワイルドカードを確認。ExplorerBrowserを一時非表示にし、既存の格納先列と検索用一覧を使用 |
| 直接列挙結果のネイティブ表示 | 一部合格 | 別の読み取り専用診断ビューに `FillFromObject`／`IResultsFolder` で20件追加し、Shellビューで20件を取得。段階追加、検索時の表示切替、取消、結果からの編集は製品動作に組み込んでいない |
| Windows Search | 未検証 | 公式サンプルの検索式・スコープの方法を確認。実行環境でサービス照会が拒否され、Windows Searchの稼働や索引網羅性を確認できない。非インデックス型を継続する。[Microsoftサンプル](https://learn.microsoft.com/ja-jp/windows/win32/shell/samples-explorerbrowsersearch) |
| 既存のアプリ操作 | 合格（実施範囲） | 生成データで複数ファイル・フォルダーのコピーと移動、名前変更を実行し、SHA-256と元・宛先を照合。宛先消失、重複移動、予約名拒否、転送終了までのアプリ終了保留と合成結果分類も通過。Shell比較版でアプリ側の書き込みサービスは停止。 [既存経路の安全性回帰](../../artifacts/explorer-browser/wpf-safety-regression/sample-01.json) |
| Shellキーボード、メニュー、D&D、外部Explorerとの移動 | 未検証 | Shell内部経路の元・先・ハッシュ、上書き確認、取消、部分成功、完了通知を実機で確認する。既存の `FOFX_DONTDISPLAYLOCATIONS` の効果は新経路へ引き継いだと見なせない |
| 新経路の転送時GDI・長時間安定性 | 未検証 | 閲覧反復とファイル転送を分ける。安全性の前提を満たした後、コピー・移動各100回と転送を含む30分以上を実施 |
| SMB・アクセス拒否・切断・終了 | 未検証（実共有） | 承認済み共有が提供されていない。STA上の同期Shell呼出しはナビゲーション通知待ちのタイムアウトで中断できない。ローカルでタブの世代分離を確認。既存WPF方式の疑似障害1回ではUI取消2.82 ms、ローカル遷移65.51 ms、リモート枠の追加待機1,318.70 ms、古い結果の混入なし。 [既存経路の疑似障害](../../artifacts/explorer-browser/wpf-network-regression/sample-01.json) |

## 採用の条件

優先順位は矩形選択とツリー操作の実画面受入、Shellファイル変更ごとの整合性、転送時GDIの回帰、実SMB中のローカル操作と終了、実表示・メモリの比較。標準Explorerとの外観差、単一ビューの復元範囲、計測された性能・メモリ差を利用者が承認した後に切替判断を行う。標準ペインが業務要件に不足した場合、Shell一覧に既存ツリーまたは公開APIの `INameSpaceTreeControl` を組み合わせるC案を再評価する。フルホストで安全性やUI停止を解消できない場合はWPF方式を残す。今回の判定は比較方式の推奨で、本実装を開始する承認は別に扱う。

[性能比較](ExplorerBrowser方式性能比較結果.md)・[実機の受入手順](ExplorerBrowser方式手動検証手順書.md)・[生データ](../../artifacts/explorer-browser/)。
