# DarkEye C++ 架構 { #darkeye-c }

## テクノロジーの ⁇ { #_1 }

| カテゴリー | 現在実現 |
| --- | --- |
| 言語と構造 | C++20、CMake 3.25+、Ninja、vcpkg マニフェスト。Windows x64 は MSVC、macOS arm64 は Apple Clang |
| GUI | Qt 6.12.0+ の Widgets、Qt SQL、Multimedia。QRhi は Qt Gui のプライベート API を使用 |
| データ | SQLite 公開データベースと私立データベース,Qt SQL アクセスベースの |
| 地元通信 | Qt HttpServer,デフォルトで聴いているだけです `127.0.0.1:56789`  |
| 外部採集 | 独立した Mosaic Bridge。既定で `127.0.0.1:56790` を待ち受け、ブラウザー拡張機能と SSE および HTTP で通信 |
| 関連図 | 図の保存/セッション,力誘導模倣,QRhi染色,MSDF字体集 |
| 公開 | CMake によるインストールと Qt の配置。`tools/package.py` が配布用・更新用パッケージを生成 |

## 層次化と依存 { #_2 }

矢印は主要な CMake 依存関係を示します。Qt と一部の共通依存関係は省略しています。

```text
apps/desktop · Darkeye
  ├─→ libs/ui
  │     ├─→ darkeye_ui
  │     ├─→ MyADS (libs/ui/layouts/myads)
  │     ├─→ mdedit (MdEdit::Editor)
  │     ├─→ cover_maker
  │     ├─→ dvd_scene ─→ render3d
  │     └─→ graph_view ─→ graph
  ├─→ libs/bridge
  └─→ libs/services ─→ database ─→ domain, infra
```

`apps/desktop` は `Application`、`MainWindow`、OS ごとのウィンドウ統合を含み、Windows では `Darkeye.exe`、macOS では `Darkeye.app` を生成します。

`libs/ui` は機能ページ、MyADS ワークスペース、ナビゲーションを、`libs/darkeye_ui` はテーマと共通ウィジェットを提供します。ナレッジベースには `libs/mdedit` の軽量エディターを組み込み、オフラインヘルプは同梱の Markdown を読み込みます。完全版の MdEdit は `apps/mdedit` で個別にビルドします。

`libs/graph_view` は `libs/graph` のセッションを使って関係グラフを描画します。DVD ビューは `libs/dvd_scene` を使用し、`libs/render3d` が glTF モデルを読み込んで棚を描画します。`libs/cover_maker` はジャケットの編集、合成、超解像処理を担当します。

`libs/resources` は共通 Qt リソース、`libs/gui_utils` は画像・メディア処理を提供します。`libs/infra` は Qt Core を使い、パス、設定、ログを扱います。

## アプリの起動 { #_3 }

1. `Application` が Qt リソースと表示言語を初期化し、起動引数を解析します。`settings::Paths` で実行ディレクトリを用意し、`settings::ensureDefaults` で既定値を補い、ログを初期化します。
2. `DatabaseManager` が公開・個人用 SQLite データベースを開いて初期化し、続いてテーマを適用します。
3. `DesktopRuntime`、`MainWindow`、`LocalApiServer` を作成し、収集と UI のイベントを接続します。ウィンドウを表示し、DVD シーンと関係グラフの QRhi 描画を準備します。
4. Qt のイベントループ開始後にローカル API を起動し、設定に応じて Collector、`llama-server`、カバーの超解像サービス、自動更新チェックを遅延実行します。

終了時は API を停止し、未完了のタスクを残してスケジューラーを一時停止します。Collector と管理下の `llama-server` を停止し、データベース接続を解放する前にウィンドウとランタイムを破棄します。

## デスクトップインターフェースと機能入力 { #_4 }

`MainWindow` はウィンドウ、テーマ、ナビゲーションバー、ショートカット、ダイアログを管理します。Ctrl/Cmd+P でコマンドパネルを開きます。

| 入り口 | 主ページ/責任 |
| --- | --- |
| 作品展会 | ランダムに抽出された作品のカバー画像を展示する. |
| 平面閲覧 |  `WorkPage`作品の閲覧,条件検索,詳細と編集をジャンプする. |
| 女優,男優 | リスト,詳細,編集ページ. |
| 管理 | 作品の登録,ラベル/映画商/工場牌/シリーズ管理,批量処理,資料収集,リサイクルステーション |
| キューバでの概要,お気に入りの女優,個人記録熱力図,統計 | 庫比人数,個人好み,個人記録と統計表. |
| 関連図 |  `ForceDirectPage`作品/人物関連閲覧 |
| DVD・場面写真 | DVD 棚、作品の詳細、場面写真のプレビューダイアログ。 |
| 任務を集める |  `InboxPage`: 列の状態と処理を収集する. |
| 出身地分布、オフラインヘルプ | 女優の出身地マップと同梱ドキュメント |
| 設定 | テーマ,ビデオ,ショートカットキー,収集,NFO,翻訳,データベースとバックアップ |

`PageRegistry` は `PageDescriptor` にタイトル、ファクトリ、コマンド表示、復元条件を登録します。リダイレクト先の判定には人物と参照データのリポジトリを使います。

アプリが唯一の `DesktopRuntime` を所有し、参照で `MainWindow` に渡します。テストとデモでは呼び出し側が所有します。

`PageRegistry::resolve` が経路の形式と復元可否を判定し、ページ作成時に対象の存在を確認します。`CoverSourceDraft` は保存済み、手動編集、未保存の収集元を区別します。`WorkRepository::Update` は変更内容と更新前の期待値を分けます。フォーム保存後の自動削除は、現プロセスで書き込み時のハッシュを記録し、内容が一致し参照がない管理画像に限ります。出所不明の画像は残して警告します。

`DesktopRuntime` が共有の `GraphManager` を所有し、データベースのコミット通知を受け取ります。各ページは自身のグラフセッションを管理し、データを必要に応じて読み込みます。`darkeye_services` は `crawler` を維持し、他のサービスを `collection`、`capture`、`media`、`graph`、`external` に分類します。

`DataChangeNotifier` は保存済みの変更をまとめます。初期化済みのページだけを更新し、関係グラフでは作品 ID 単位の更新も行います。

## データを収集し,現地APIを活用する { #api }

```text
ブラウザー拡張機能 / ローカルツール
  │ HTTP または Mosaic 経由
  ▼
LocalApiServer (127.0.0.1:56789)
  │ Qt シグナル。CaptureCoordinator がキューへ追加
  ▼
CrawlerScheduler
  ├─↔ CollectorClient
  │      ↕ HTTP リクエスト / JSON 応答
  │    Mosaic Bridge (127.0.0.1:56790)
  │      ↕ SSE で指示 / HTTP で応答
  │    Chrome / Firefox 拡張機能
  │
  └─→ 収集結果 ─→ CrawlerPersistenceService ─→ 公開 SQLite データベース + 画像
```

`LocalApiServer` は登録済みデータの確認、収集要求、拡張機能の通知を受け付けます。収集要求は `CaptureCoordinator` から `CrawlerScheduler` に入り、`CollectorClient` が Mosaic を呼び出します。受信結果は `CrawlerPersistenceService` が保存します。登録確認は公開データベースを直接参照し、通知はメインウィンドウが処理します。

Mosaic のソースは `apps/mosaic` にあり、リリース時に個別にビルドします。ポート、要求、応答の詳細は[収集用 HTTP API](http-api.md)を参照してください。

`DatabaseManager`が管理するデータベースは,公有および私有接続である. 作品,人物,統計,引用及び私有データをカバーする領域のリポジトリである.
データベースモジュールは,トランザクション,アーキテクチャスクリプト,快照,メンテナンス,CSVとWebDAVのバックアップサービスを同時に提供します。
`settings::Paths` が解決します。標準モードは OS のユーザーデータディレクトリ、ポータブルモードは `portable.ini` を使います。 [ディレクトリとデータ](development.md#runtime-data)を参照してください。

### データ アクセスモデル { #_5 }

C++ 版は Qt SQL、Repository、サービス層、短いトランザクションを使います。

- ** Repository ** 作品,人物,引用,個人データなどの領域を封筒に問及し書き込み;ページと会話ボックスは優先的に呼び出しされます
  領域インターフェース,新設されていない事業向け裸 SQLまたは通用データベース補助関数.
- **サービス層 **組織は,持続,同期,批量処理,維持などの使用例を集める.
  全体の成功,失敗,一致の境界線を定義しなければならない.
- ** 事務 **は,できるだけ短く,原子事業をカバーする書き込みである. `Transaction`が未提出時に自動的に回転し,Repositoryを横切る
  原子操作は,各 Repository の個別提交に依存するのではなく,同じ接続と同一の処理を共有すべきです.
- ** 直接Qt SQL ** はデータベースインフラストラクチャ (データベース構築/移行,バックアップ,復元・メンテナンス) の内側でのみ使用されます.
  Qt Model を読み取るために必要なこと.新しい UI ビジネスコードは `QSqlQuery` を直接構成すべきではない.
- **線と接続する **: `QSqlDatabase`接続は線間使用を禁止します。 後台任務では,その線が個人的に作成され,利用され,破壊されます.
  `SqliteConnection`;主線連結は作業線に渡されない.SQLiteのWAL,外鍵制限と busy timeoutは
  `SqliteConnection`統一配置

SQLiteは同じ物理データベースに1人のライターのみを許可します。実行指標が書き込みの存在を確認した場合,物理データベースによる分割を加えることができます.
文字を並行するローカル・コーディネーターのみ;読み込みは同期であり,線路のプライベート接続を使用します。 全局FIFOキューですべてのデータベースを並行することはできません.
任務は,並列を取引の一致性の代替品としても考えてはならない.

`ReferenceBatchService` は分類やメーカーの接頭辞の一括編集をトランザクション内で保存します。コミット成功後にページが変更を通知します。`DataQualityRepository` はデータ品質の検査用クエリを担当します。

### 作品の編集と画像の復旧

作品編集画面は `saveWorkEdit` に表紙、場面写真、関連 ID、表紙の取得元を渡します。サービスは新しい画像を書き込んでから作品リポジトリで変更をコミットします。古い画像の削除に失敗した場合は警告を返します。

公開データベースの横にある `.darkeye-op-*` ディレクトリには、スナップショットの復元や自作表紙の保存に必要な作業記録が置かれます。設定の画像整合性チェックでは、欠落画像、参照が見つからない画像、確認が必要な作業記録を読み取り専用で一覧表示します。関係グラフのワーカースレッドは `SqliteConnection` で読み取り専用接続を開きます。

## 関連図 { #_6 }

関連図は2つの層で構成されています.

- `libs/graph`:データ読み,マップストレージの維持,保管とビューセッションを担当し,全図,中央ノード近隣域およびフィルター条件を担当します。
- `libs/graph_view`:物理方向性,四叉木,ノード/サイド染色,画像覆い,QRhi小部分.

`GraphViewWidget`は `GraphManager`と `GraphViewSession`のデータを受信し,全図,中央ノード周辺域を表示します。
集合は, `msdfgen`と FreeTypeを用い文字集を作成し,Qtのグラフが動作するときに必要な DLLを部署します。

## ワークスペースのルーティングとライフサイクル { #workspace-routing }

`MainWindow` は MyADS の `WorkspaceWidget` を使います。

`PageRegistry` が `SelectionProvider` と `SelectionConsumer` を登録します。タブの移動時は購読を維持し、閉じた時点で解除します。 `WorkspaceContext` は関係グラフとタイムラインが参照する選択元を個別に管理します。DVD の選択に追従するのは切り替え用の人物詳細だけです。

`WorkspaceController` はコンテンツ ID ごとに `QPointer` を保持し、移動履歴、プリセット、名前付きワークスペース、遅延保存を管理します。既存のタブを優先し、新規タブはアクティブなペインに開きます。サイドバーがアクティブな場合はルートペインを使います。
ロード形式の例:

| 経路 | ページ |
| --- | --- |
| home / mutiwork / shelf | 作品展示室,平面閲覧,DVD閲覧 |
| actress / actor | 女優と男優 |
| chart | 統計表 |
| library_overview / top_actresses / record_heatmap | キューバ人概要,好きな女優,個人記録の熱意図,それぞれ独立して開通・停留できる |
| inbox / av | 任務と闇界の知識庫 |
| actress_birthplace / help | 出身地分布、オフラインヘルプ |
| actress_detail/ID | 独立女優の詳細 |
| actor_works/ID | DVDで男子の作品を閲覧する |
| work_detail/ID / work_edit/ID | 3D書架の定位作品/独立作品編集 |
| modify_actress/ID / modify_actor/ID | 独立人物編集 |
| local_graph | 焦点とスクリーニングで更新されたダイナミック関係図 |
| timeline / work_filters | 作品の時間軸と作品フィルター |
| tag/ID | タグ作品のビュー |
| maker/ID / label/ID / series/ID / director/ENCODED_NAME | DVDで作品を閲覧する |
| search/ENCODED_QUERY | 完全な検索結果,サポート継続加載 |
| manage_* | 分断後の管理機能 |

PaneWidget::contentClosedは,実際に成功して終了した後で発送され, WorkspaceWidgetを通じて転送されます.
コントローラーはキャッシュと購読を即座に解除し、`deleteLater()` 待ちのページを再利用しません。
移動と分割ではページを維持します。レイアウト復元時は新しいレイアウトから除外されたコンテンツだけに終了通知が届きます。

保存して,エンティティ ID を復元し,編集者が提出していない表を保存しない.リストのスクリーニング状態は,開いたページの例に留まり;再起動すると,リストがデフォルトスクリーニングを再ロードします。

ワークスペースの配置と復元可能なタブの情報は、ユーザーデータディレクトリの `workspace-v2.json` に保存します。

## 国境を公開する { #_7 }

CMake Install はデスクトップアプリ、Qt などの実行時依存関係、`config/`、ナレッジベースの初期データ `avwiki/`、オフライン文書 `docs/` を配置します。標準・ポータブルの配布用構成はリリース工程で組み立てます。

`tools/package.py` は Windows x64 用の 7z / EXE、macOS arm64 用の ZIP / DMG、各プラットフォームの自動更新パッケージと `latest.json` を生成します。Mosaic は個別にビルドして同梱します。[開発・ビルド・リリース](development.md#packaging-options)を参照してください。
