# DarkEye C++ 架構 { #darkeye-c }

## テクノロジーの ⁇ { #_1 }

| カテゴリー | 現在実現 |
| --- | --- |
| 言語と構造 | C++20、CMake 3.25+、Ninja、MSVC 2022、vcpkg manifest |
| GUI | Qt 6.12.0：Widgets、QRhi、Qt SQL |
| データ | SQLite 公開データベースと私立データベース,Qt SQL アクセスベースの |
| 地元通信 | Qt HttpServer,デフォルトで聴いているだけです `127.0.0.1:56789`  |
| 外部採集 | 選択可能な コレクタープロセスとHTTP JSONクライアント,デフォルトポート 56790 |
| 関連図 | 図の保存/セッション,力誘導模倣,QRhi染色,MSDF字体集 |
| 公開 | CMake install,Qt 脚本部署,vcpkg 実行時に収集に依存する |

## 層次化と依存 { #_2 }

```text
apps/desktop (Darkeye.exe)
        │
        ├── libs/ui ──────────────── 页面、编辑器、对话框和导航
        ├── libs/darkeye_ui ──────── 主题、布局、通用视觉组件
        │
        ├── libs/bridge ──────────── 桌面本地 HTTP API
        ├── libs/services ────────── 采集客户端与调度、采集持久化、同步、翻译、更新、视频库维护
        ├── libs/graph_view ──────── 关系图视图、仿真和 QRhi 渲染
        │        └── libs/graph ──── 图数据、仓储和图会话
        │
        ├── libs/database ────────── SQLite、仓储、备份、维护和 WebDAV
        ├── libs/domain ──────────── 领域模型与番号解析
        ├── libs/resources ───────── 共享 Qt 资源与初始化
        ├── libs/gui_utils ───────── 图像、颜色与媒体工具
        └── libs/infra ───────────── 路径、持久化设置、日志与基础工具，仅依赖 Qt Core
```

`libs/darkeye_ui`は可複製設計システムであり,`libs/ui`はDarkEyeのビジネスページを担当している.
`libs/graph`は染料に依存しないため,`libs/graph_view`はチャットセッションをQtグラフィックビューに合わせて個別にテストできます.
グラフデータと染色論理

## アプリの起動 { #_3 }

`apps/desktop/main.cpp`は `darkeye::Application`を創った.

1. `settings::Paths`は動作に必要なディレクトリを作成し,`settings::ensureDefaults`はデフォルト設定を補完します。
2. `DatabaseManager`は公開・プライベート SQLite データベースをオープンして初期化します。
3. `ThemeService`は,読み取りと適用主題;その後,`MainWindow`,`LocalApiServer`および選択可能な`ManagedCollector`が作成されます.
4. 最初の使用プロトコルを受け取り,メインウィンドウを表示し,`ForceViewRhiWidget`のグラフィック染色体をプレヒートします。
5. Qt イベントループが起動した後,ローカル APIは`127.0.0.1:56789`を聴く;アプリケーションは設定で Collectorを起動し,更新を確認し,選択可能なローカル `llama-server`をします。

プログラムが退出すると,ローカルAPI、Collectorと管理されている`llama-server`を停止し,日記サービスを終了します。

## デスクトップインターフェースと機能入力 { #_4 }

`MainWindow`は,分割画面の作業領域管理タグを使用して,要求に応じてページを作成します。 Ctrl/Cmd+Pでコマンドパネルを開きます.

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
| 設定 | テーマ,ビデオ,ショートカットキー,収集,NFO,翻訳,データベースとバックアップ |

ページ間のQt信号伝達 ⁇ を開く詳細 ⁇ 編集 ⁇ データ修正 ⁇ 等事件.主ウィンドウは集中的にナビゲーション処理,
履歴,主題の切り替えとページ間更新が,直接他のページによる実装に依存しない.

## データを収集し,現地APIを活用する { #api }

```text
浏览器扩展 / 本机工具
          │ HTTP（127.0.0.1:56789）
          ▼
LocalApiServer ── Qt 信号 ──► MainWindow / CrawlerScheduler
                                      │
                                      ▼
                       CollectorClient（オプション、127.0.0.1:56790）
                                      │ JSON
                                      ▼
                       CrawlerPersistenceService ──► SQLite 与图片资源
```

`LocalApiServer`は,現地で重点チェックを行い,提交・拡張通知を収集します。 `CrawlerScheduler`は排列,停止,キャンセルおよび実行結果を処理する責任があります.
`CollectorClient` は設定に従って外部の情報補完サービスを呼び出します。既定では独立して動作する Mosaic Bridge を使用します。Mosaic のソースは `apps/mosaic` にあり、リリース時に個別にビルドした実行ファイルを DarkEye に同梱します。
参数,応答,ポートを表示する[HTTP インターフェースを収集する](http-api.md)。

`DatabaseManager`が管理するデータベースは,公有および私有接続である. 作品,人物,統計,引用及び私有データをカバーする領域のリポジトリである.
データベースモジュールは,トランザクション,アーキテクチャスクリプト,快照,メンテナンス,CSVとWebDAVのバックアップサービスを同時に提供します。
`settings::Paths` が解決します。標準モードは OS のユーザーデータディレクトリ、ポータブルモードは `portable.ini` を使います。[データの保存先](security.md)を参照してください。 [データベースの概要](SCHEMA.md)を参照してください。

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

## 関連図 { #_6 }

関連図は2つの層で構成されています.

- `libs/graph`:データ読み,マップストレージの維持,保管とビューセッションを担当し,全図,中央ノード近隣域およびフィルター条件を担当します。
- `libs/graph_view`:物理方向性,四叉木,ノード/サイド染色,画像覆い,QRhi小部分.

`GraphViewWidget`は `GraphManager`と `GraphViewSession`のデータを受信し,全図,中央ノード周辺域を表示します。
集合は, `msdfgen`と FreeTypeを用い文字集を作成し,Qtのグラフが動作するときに必要な DLLを部署します。

## ワークスペースのルーティングとライフサイクル { #workspace-routing }

`MainWindow` は MyADS の `WorkspaceWidget` を使います。

`MainWindow::ensurePage`はQPointerをルーティングでキャッシュする; `navigateTo`は,ページをアクティビティウィンドウに挿入するか,位置付けが既にある内容にします。
ロード形式の例:

| 経路 | ページ |
| --- | --- |
| home / mutiwork / shelf | 作品展示室,平面閲覧,DVD閲覧 |
| actress / actor | 女優と男優 |
| chart | 統計表 |
| library_overview / top_actresses / record_heatmap | キューバ人概要,好きな女優,個人記録の熱意図,それぞれ独立して開通・停留できる |
| inbox / av | 任務と闇界の知識庫 |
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

PaneWidget::ContentClosedは,実際に成功して終了した後で発送され, WorkspaceWidgetを通じて転送されます.
メインウィンドウはすぐにキャッシュを削除し,deleteLaterを実行する前にページを再開して再利用することを避ける.
移動,分幕,配置回復はこのオフシグナルを発さない.

保存して,エンティティ ID を復元し,編集者が提出していない表を保存しない.リストのスクリーニング状態は,開いたページの例に留まり;再起動すると,リストがデフォルトスクリーニングを再ロードします。

## 国境を公開する { #_7 }

CMake Installは,デスクトッププログラム,実行依存性,および`config/`と`avwiki/`を展開し,開発データやポータブルマークを生成しない.
Windowsで構築された後に使用する `windeployqt` 開発を実行するために必要なQtファイルを部署する`cmake --install` 集める
msdfgen,FreeType等を実行する際に依存する.[開発準備](development.md)。
