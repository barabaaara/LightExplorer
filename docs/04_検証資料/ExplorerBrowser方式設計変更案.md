# ExplorerBrowser方式 設計変更案

## 比較PoCの構成

既存WPFシェルが複数段タブ、アドレス、検索欄、戻る／進む、更新、ステータスを担当する。コンテンツ領域に `HwndHost` を置き、所有する子HWNDに `IExplorerBrowser` を初期化する。`EBO_SHOWFRAMES` と `IExplorerPaneVisibility` でナビゲーションペインを求め、詳細、プレビュー、コマンドペイン等を抑制する。`--explorer-list-only` で一覧単独と比較できる。通常起動と既存のWPF一覧・ツリーは継続利用できる。公開APIの [IExplorerBrowser](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nn-shobjidl_core-iexplorerbrowser)、[ペイン状態](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-iexplorerpanevisibility-getpanestate)。

`BuildWindowCore` で子HWND、Site、Browser、イベント購読を生成する。同じWPF STAのメッセージループで初期化・操作・破棄する。`OnWindowPositionChanged` では実クライアントRECTを渡す。終了は `Unadvise`、`Destroy`、`SetSite(null)`、所有RCWとPCのPIDLの解放、子HWNDの破棄の順。`OnViewCreated` のポインターは借用扱い。`GetCurrentView` で取得したRCWや列挙で返るPIDLを使い終えた時点で解放する。Detailsビュー、Win32ウィンドウのフォーカス、DPI、高コントラストはWindows 11 Explorerのホストと同等という契約がない。HWND上にWPF要素を重ねるUIは避け、メニューとアドレス入力をホストの上端や別ウィンドウに配置して受入を確認する。 [WPF と Win32 の相互運用](https://learn.microsoft.com/en-us/dotnet/desktop/wpf/advanced/wpf-and-win32-interoperation)。

## タブ、状態、ナビゲーション

| 対象 | PoCでの扱い | 確定前の変更案 |
|---|---|---|
| 現在位置と再起動 | 実パスまたはPC専用の `shell:MyComputerFolder`。PCは `FOLDERID_ComputerFolder` を毎回PIDLに解決。既存JSONを検証ルート専用の保存先に使用 | `FileSystemPath`、`KnownFolder`、検証済みのShell解析名を種別付きで保持する。起動時に再解決できない項目はエラーを表示して許可される場所へ戻す。COMポインターと生PIDLは保存しない |
| 独立した履歴 | アプリ側の既存のタブ履歴を使用。ExplorerBrowserの旅程ログを抑制。コールバックのPIDLが現在の要求と一致し、かつ世代と選択タブが有効な場合に表示を確定 | ナビゲーションの要求ID・失敗時の表示を含め、Shell側の二重履歴が発生しないかキーボードで確認 |
| 選択状態 | ファイルシステム上の選択項目を最大64件記憶し、復元時に先頭の選択項目を可視化する。同じ場所を開いた別タブにも個別に適用 | `IFolderView2` による列・ソート・フォーカスの状態取得を別途検証。選択の完全復元、数値スクロール位置、グループや列幅の永続化が必要か決定 |
| 表示形式、ソート、列 | Shellに詳細表示を要求する。保持ビューの内部状態と、再生成後のShell既定値は動作が異なり得る | 利用者の列変更を尊重し、セッション・タブ・フォルダーのどの粒度で復元するか承認する。仮想フォルダーは列スキーマ別に扱う |
| お気に入り | 現行経路を継続。任意のShell仮想項目を保存・再解決する汎用機構は要検証 | 実パスの既存設定を後方互換で読み込み、任意解析名は入力検証と解決失敗テストを追加 |
| タブ保有ビュー | 単一共有、2・3件LRU、全タブ保持上限30を起動時に選択 | 単一共有を既定候補。実表示速度や状態保持で不足し、メモリ増を許容できる場合に2件を検討。全タブ保有を通常運用の前提から外す |
| 異常・古い通知 | 同じブラウザーへの同時移動を抑え、完了通知のPIDL照合とタブ世代を使用 | `SHParseDisplayName`、`BrowseToIDList` 自体のブロック時には同じSTAで待ち時間を打ち切れない。実SMBでUIスレッド停止と回復を測り、重大な場合は既存の独立列挙経路を残すかホスト境界を再設計 |

## 検索と操作の境界

- 検索要件の正解集合は、既存の非同期再帰列挙で作る。日本語、ワイルドカード、再解析ポイント、権限拒否、キャンセル、上限の既存経路を利用する。今の検索画面には格納先列を引き続き表示する。ネイティブ表示候補として、専用の空 `IExplorerBrowser` を `FillFromObject` で生成し `IResultsFolder` で結果を追加する経路を計測内で試す。段階追加、取消、検索中切替、検索結果での操作、位置列はプリビューの採用要件として別途確認する。 [FillFromObject](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-iexplorerbrowser-fillfromobject)。
- Windows Searchは `ISearchFolderItemFactory` とファイル名条件で標準ビューを構成する候補。Windows Searchサービス、索引対象外、共有の検索可否で結果が変わる。索引方式は直接列挙と一致するか利用者に明示できる条件で試す。 [MicrosoftのExplorerBrowserSearchサンプル](https://learn.microsoft.com/ja-jp/windows/win32/shell/samples-explorerbrowsersearch)。
- 既存WPF方式の `ShellFileOperation` と `FOFX_DONTDISPLAYLOCATIONS`、項目別結果通知は維持。ShellビューのCtrl+V、コンテキストメニュー、D&D、削除の実行経路はWindows側にある。既存アプリの監査やGDI対策がShell内部にも適用されたとは判断しない。`FWF_NODROP` とナビゲーション制約の効果だけで安全を認定できないため、明示起動かつ隔離された試験環境に限定する。製品化には操作経路別の内容・元／先・結果通知の証跡が必要。

## 文書と既存コードへの影響

| 対象 | 変更材料 | 承認・受入 |
|---|---|---|
| 要件定義書の一覧・ツリー・Shell連携 | 動作要件にドラッグ矩形選択と、Shell仮想フォルダーのPC／ドライブ操作を具体化。外観差の許容範囲は実機の比較で定める。既存のタブ、検索、履歴、設定、ファイル安全性の要件を継続 | 操作とUIの受入 |
| 技術選定書の一覧・ツリー・Interop | WPF + .NET 10のホストを継続し、閲覧は `IExplorerBrowser`、`HwndHost`、PIDLを第一候補にする。手書きInteropを公開SDKと照合し、追加依存は導入済み環境で別途比較 | 安全性、60 Hz実表示、SMBの結果を条件とする |
| 設計書 DEC-01／02 | ネイティブブラウザー内ペインを優先。標準Explorerとの差が大きい場合は一覧＋連携ツリー（既存TreeViewまたは `INameSpaceTreeControl`）の構成を候補にする。メニューの受入は絶対項目と第三者拡張を分ける | UIの受入と更新経路の安全性確認 |
| DEC-03／04 | 複数段タブの通常時全表示、×、装飾、並べ替えを継続。ビュー保持は1を初期候補。極端な場合の折り返しと限界は既存の未決事項を継承 | 例外表示と性能・メモリの許容値の承認 |
| DEC-05／09 | 直接列挙検索を継続。Shell検索結果の段階表示は追加評価。実SMBに対するNative STAの停止と終了を移行条件にする | 共有を使った確認、代替経路の承認 |
| DEC-06／07／08 | 自己完結型配布を継続候補。既定場所とセッション識別子、テーマ・表示設定の粒度を決める。PCを「既定のホーム」にする判断は分ける | 標準権限・別PCで起動、破損設定時の復元、初期場所の承認 |

既存のWPF一覧、ツリー、検索エンジン、テスト、転送、ログは比較基準と回帰確認に利用する。本実装で閲覧経路をShellに一本化できた場合、WPF閲覧の一覧キャッシュ、アイコン取得、ツリー同期、ファイル監視の重複箇所が置き換えの候補になる。検索とネットワークのフォールバックに使うため、今回のPoCで削除しない。
