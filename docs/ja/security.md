# セキュリティ・ポリシー { #security-policy }

このプロジェクト** DarkEye **は,プライバシーとローカルコントロールを強調するローカルで行われているビデオメタデータ管理および分析ソフトウェアです.このドキュメントは,このプロジェクトのデータの保管場所,セキュリティ上の配慮,そしてセキュリティ上の問題を報告する方法について説明します。

## データの保存とディレクトリ構造 { #_1 }
### 1.1.2 前の { #112 }
- 公共データは `resources/public`ディレクトリに保存され,以下を含むが限らない.
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- プライベートデータ (より敏感なユーザーカスタマイズ情報など) は `resources/private`ディレクトリに保存されます.
- 日記 `log`
- `settings.ini` プロフィール
本物の必要に応じて,適切なバックアップと保護を行うために,上記のディレクトリを直接公開し,公共の共有ディスクまたは未許可の同期サービスに公開することを避けるようにお願いします。

### 1.1.2-1.2.4 { #112-124 }
- 公共データは `data/public`ディレクトリに保存され,以下を含むが限らない.
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- プライベートデータ (より敏感なユーザーカスタマイズ情報など) は `data/private`ディレクトリに保存されます.
`data`のフォルダの下には,
- `settings.ini`設定
- `shortcuts.json` ユーザーカスタマイズされたショートカットキー
- `crawler_nav_buttons.json` json 駆動の外链で,ユーザーがウェブサイトを自主編集できます

本物の必要に応じて,適切なバックアップと保護を行うために,上記のディレクトリを直接公開し,公共の共有ディスクまたは未許可の同期サービスに公開することを避けるようにお願いします。


### 1.2.5 以降の { #125 }
データは依然として公立図書館と私立図書館に分かれ,主な変更は**プログラムインストールディレクトリと実行データディレクトリを分離した **である.文脈で`<数据目录>`が現在実際に使用されているデータルーツディレクトリを表すため,それはプログラムの隣にある `data`というフォルダではない.

#### データをどこに配置するか { #_2 }

** 設定 → 通常の ** を開くと,ページ内の ** データディレクトリ (data-dir) ** を確認します。

**標準モデル (ポータブルマークなし,明らかに指定されたデータディレクトリも存在しない) **はシステム内の現在のユーザーのデータディレクトリを使用し,Qtの `AppLocalDataLocation`によって決定される.現在組織名とアプリケーション名はどちらも `Darkeye`であり,通常位置は以下の通りです:

| システム | デフォルトデータディレクトリ |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Darkeye\Darkeye` |
| macOS | `~/Library/Application Support/Darkeye/Darkeye` |

これらのディレクトリは,現在のシステムユーザのものであり,モバイルプログラムファイルはデータの位置を変更しない.

** ポータブルモデル **は `portable.ini`によって指定されたデータカタログで,公式ポータブルバッグの布局は:

| システム | 携帯マーク位置 | 標識の配置 | 実際のデータ位置 |
| --- | --- | --- | --- |
| Windows | `DarkEye/app-<版本>/portable.ini` | `DataDirectory=../data` | `DarkEye/data/` |
| macOS |  `DarkEye/portable.ini`と, `Darkeye.app` 同級者 |  `DataDirectory=data`  |  `DarkEye/data/`  |

設定は `[Portable]` グループ化.相対的な経路は **`portable.ini` カテゴリー**基准として,起動時に行列を基準にしない. `.app` 外部;ポータブルバッグは書き込み可能なディレクトリで運行する必要があります.

高級用法では `--data-dir`によって別のデータディレクトリを指定することができる.完全な優先順位は: ** `--data-dir` → `DARKEYE_DATA_DIR` 環境変数 → `portable.ini` → システムユーザーデータディレクトリ **.命令行相対路径が起動時に作業ディレクトリを基準とする.環境変数が相対路径をプログラムが実行可能なファイルのディレクトリに基準とする.ディレクトリの切り替えは,別のデータセットを使用することを意味し,元のディレクトリ内容を自動的に移動しない;携帯配置損傷またはデータディレクトリが書き換えられないときエラーを報告する,静かな切り替えを他のデータベースにしない.

#### データの保存方法 { #_3 }

デフォルトディレクトリの構造は以下のとおり.一部のファイルは,その機能を使用した後に生成され,データベース,画像およびバックアップ位置がパス配置によって別々に変更される:

```text
<数据目录>/
├── public/
│   ├── public.db                  # 公開 SQLite データベース
│   ├── workcovers/                # 作品のカバー画像
│   ├── fanart/                    # 作品の場面写真
│   ├── actressimages/             # 女優の画像
│   ├── actorimages/               # 男優の画像
│   └── public_backup/             # 公開データベースのバックアップ
├── private/
│   ├── private.db                 # 個人 SQLite データベース
│   └── private_backup/            # 個人データベースのバックアップ
├── settings.ini                   # ユーザー設定とパス設定
├── shortcuts.json                 # カスタムショートカット
├── crawler_nav_buttons.json       # 作品の外部リンク設定
├── actress_nav_buttons.json       # 女優の外部リンク設定
├── actor_nav_buttons.json         # 男優の外部リンク設定
├── add_work_workspace_layout.json # 作品追加のワークスペースレイアウト
├── tag_management_workspace_layout.json # タグ管理のワークスペースレイアウト
├── logs/darkeye.log               # 動作ログ
├── cache/                        # 画像・関係グラフ・翻訳などのキャッシュ
└── temp/                         # 一時ファイル
```

- **構造化データ**はローカルの SQLite ファイルに保存されます。`public.db` は作品や人物のメタデータ、`private.db` はコレクションや個人の活動記録などを保存します。「公開データベース」はデータの分類名です。外部に公開されたりアップロードされたりすることはありません。
- **カバー画像、場面写真、人物画像**は画像ディレクトリの個別ファイルです。データベースには関連レコードが入ります。`.db` ファイルを単独でコピーしても画像は移りません。
- **設定と画面構成**は、それぞれ INI と JSON 形式で保存されます。 翻訳 API キーを設定すると、`settings.ini` の `Translation` セクションにある `ApiKey` に保存されます。
- **個人データベースは暗号化されません。** 通常の SQLite を使い、INI、JSON、画像、ログもローカルの一般ファイルです。WebDAV のパスワードは OS の資格情報ストアに保存されます。ポータブルデータを別の端末へ移す際は、再入力が必要になることがあります。

#### 公開データベース `public/public.db`（スキーマバージョン 3） { #public-database }

| テーブル | 保存内容 | フィールド |
| --- | --- | --- |
| `work` | 作品のメタデータ。`serial_number` は一意の品番、`is_deleted` は論理削除フラグ | `work_id`, `serial_number`, `director`, `runtime`, `notes`, `release_date`, `image_url`, `video_url`, `cn_title`, `jp_title`, `cn_story`, `jp_story`, `maker_id`, `label_id`, `series_id`, `create_time`, `update_time`, `is_deleted`, `javtxt_id`, `on_dan`, `zh_tw_title`, `zh_tw_story`, `ko_title`, `ko_story`, `image2_url`, `fanza_video_id`, `fanza_dvd_id`, `duga_id`, `mgs_id` |
| `work_cover_source` | カバー画像の出典 URL。`work_id` と `url` を複合主キーに使用 | `work_id`, `url` |
| `work_fanart` | 場面写真の出典 URL、ローカルファイル名、表示順。写真 1 枚につき 1 レコード | `fanart_id`, `work_id`, `position`, `url`, `local_file` |
| `actor` | 男優のプロフィール、メモ、アバター | `actor_id`, `birthday`, `height`, `handsome`, `fat`, `notes`, `need_update`, `create_time`, `image_url`, `avatar_locked` |
| `actor_name` | 男優の主名、別名、多言語表記 | `actor_name_id`, `actor_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `zh_tw`, `ko` |
| `actress` | 女優のプロフィール、メモ、画像、出典 URL | `actress_id`, `birthday`, `height`, `bust`, `waist`, `hip`, `cup`, `debut_date`, `notes`, `need_update`, `create_time`, `update_time`, `image_urlA`, `image_urlB`, `minnano_url`, `birthplace`, `avatar_locked` |
| `actress_name` | 女優の主名、別名、多言語表記。名前のリダイレクトに対応 | `actress_name_id`, `actress_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `redirect_actress_name_id`, `zh_tw`, `ko` |
| `maker` | メーカー名、別名、説明、ロゴの URL | `maker_id`, `jp_name`, `aliases`, `detail`, `logo_url` |
| `label` | レーベル名、別名、説明 | `label_id`, `jp_name`, `aliases`, `detail` |
| `series` | シリーズ名、別名、説明、関連シリーズの ID | `series_id`, `cn_name`, `jp_name`, `aliases`, `detail`, `related_series` |
| `prefix_maker_relation` | 品番の接頭辞とメーカーの対応 | `prefix_maker_relation_id`, `prefix`, `maker_id` |
| `tag` | タグ、種類、色、言語、説明、リダイレクト | `tag_id`, `tag_name`, `tag_type_id`, `color`, `redirect_tag_id`, `detail`, `name_language` |
| `tag_type` | タグの分類、並び順、多言語名 | `tag_type_id`, `tag_type_name`, `tag_order`, `name_ja`, `name_zh_tw`, `name_ko` |
| `work_actor_relation` | 作品と男優の多対多の関連 | `work_actor_relation_id`, `work_id`, `actor_id` |
| `work_actress_relation` | 作品と女優の多対多の関連、および作品内での役柄の属性 | `work_actress_relation_id`, `work_id`, `actress_id`, `job`, `age`, `married`, `state` |
| `work_tag_relation` | 作品とタグの多対多の関連。作品とタグの組み合わせは一意 | `work_tag_id`, `work_id`, `tag_id` |
| `db_version` | 公開データベースのスキーマバージョンと移行履歴 | `id`, `version`, `applied_at`, `description` |

各作品はメーカー、レーベル、シリーズをそれぞれ 1 件ずつ持てます。出演者、タグ、カバー画像の出典は複数登録できます。出演者の名前は `actor_id` または `actress_id` で同一人物にひも付きます。`redirect_actress_name_id` と `redirect_tag_id` はそれぞれ同じテーブル内の別レコードを参照します。`work_fanart` は `work_id` で作品とひも付き、`local_file` には場面写真ディレクトリ内のファイル名を保存します。

#### 個人データベース `private/private.db`（スキーマバージョン 2） { #private-database }

| テーブル | 保存内容 | フィールド |
| --- | --- | --- |
| `favorite_work` | お気に入りの作品、関連を復元するための品番、登録日時 | `favorite_work_id`, `work_id`, `serial_number`, `added_time` |
| `favorite_actress` | お気に入りの女優、関連を復元するための日本語名、登録日時 | `favorite_actress_id`, `actress_id`, `jp_name`, `added_time` |
| `love_making` | 性行為の記録。日時、評価、メモを含む | `love_making_id`, `event_time`, `rating`, `comment`, `create_time`, `update_time` |
| `masturbation` | 自慰の記録。任意の関連作品、開始時刻、道具、評価、メモを含む | `masturbation_id`, `work_id`, `serial_number`, `start_time`, `tool_name`, `rating`, `comment`, `create_time`, `update_time` |
| `sexual_arousal` | 朝の勃起の記録。発生時刻とメモを含む | `sexual_arousal_id`, `arousal_time`, `comment`, `create_time`, `update_time` |

データベース間の関連はアプリが管理します。`favorite_work.work_id` と `masturbation.work_id` は公開データベースの `work.work_id` に、`favorite_actress.actress_id` は `actress.actress_id` に対応します。公開データベースの交換後は、個人データベースに保存した品番を `work.serial_number` と照合し、日本語名を `actress_name.jp` と照合することで関連を復元できます。作成と移行の入口は[データベース概要](SCHEMA.md)を参照してください。

#### 古いデータ移行とバックアップ { #_4 }

1.1.2 から1.2.4 にアップグレードする際には,古いプログラムを退却し,古いプログラムをバックアップします。 `<程序目录>/data/`そしてそれを**総複製**準備が整った新しいデータディレクトリへ `<数据目录>/public/public.db`レイヤを1層以上にするな `data/data/`・ポータル版を上記の表にコピーする `DarkEye/data/`標準模式は,設定から実際のディレクトリを確認し,プログラム退出後に移動する.既存のデータディレクトリは,直接混合覆いではなく,先にバックアップされるべきである.

古い`settings.ini`の経路配置は起動時に新しい`Paths/Version=2`規則に変換されます:元の`data/`前線が削除され,新しい相対的な経路はデータディレクトリに根付けられ;絶対的な経路は変わらない.他の旧的自定义相対的な経路はプログラムディレクトリに基づく絶対的な経路に変換される. **は設定を調整するのみであり,外部ファイル **を移動しないので,古いディレクトリから移動する前に自定義的な経路をチェックする必要があります.

移行前にアプリを終了します。SQLite の書き込み中は `.db-wal` や `.db-shm` が存在する場合があるので、実行中はアプリのバックアップ機能を使います。[バックアップと復元](#backup-restore)も参照してください。

ポータブル版アップグレードで保存 `data/` そしてすでに `portable.ini`プログラム部分のみを交換する;同じデータセットにアクセスする複数のバージョンを同時に実行しないでください.[双プラットフォームのコンパイルとパッケージング](cross-platform-packaging.md)。

## バックアップと復元 { #backup-restore }

設定のデータベースページで、バックアップ範囲を選びます。

| 種類 | 内容と復元方法 |
| --- | --- |
| 公開データベースの完全バックアップ | 公開 DB、カバー、場面写真、人物画像を保存します。完全復元ではスナップショットの `meta.json` を選びます |
| 公開データベースの簡易バックアップ | 公開 DB のみを保存します。簡易復元ではバックアップの `.db` を選びます |
| 非公開データベースのバックアップ | 非公開 DB のみを保存します。復元時はバックアップの `.db` を選びます |

データ全体を移すときは、アプリを終了してデータディレクトリをコピーし、設定で別の場所を指定した DB や画像も保存します。起動中は SQLite に WAL などの付随ファイルが存在する場合があるため、アプリ内の機能でバックアップしてください。公開 DB の差し替え後にお気に入りなどの関連付けが崩れた場合は、公開 DB と非公開 DB の関連付けを再構築できます。

### WebDAV バックアップ { #webdav-backup }

同じ設定ページで WebDAV を有効にして、`Profile`、`Base URL`、`Remote Root` を入力し、資格情報を保存して接続をテストします。バックアップ後の自動アップロードと、直近のローカルバックアップの手動アップロードに対応しています。リモートのバックアップを閲覧できます。クラウドから復元すると現在の公開 DB が上書きされます。

資格情報は Windows の資格情報マネージャー、macOS のキーチェーンに保存されます。キーチェーンはアクセス許可を求めることがあります。データディレクトリのコピーや別の端末への移行後、移行先に資格情報がなければ再登録してください。

## データとプライバシー (Data & Privacy) { #data-privacy }

- DarkEyeは,デフォルトでローカルで動作し,データベースコンテンツやカバー画像画像などのデータを開発者管理のサーバーに主動的にアップロードしない.
- プログラムが実行する日記,キャッシュなどのファイルには以下が含まれます.
  - 訪問したサイトのURL
  - ローカルファイル経路
  - 作品のタイトル,演員名など)
- 共有日記やスクリープの前に,個人プライバシーや敏感な情報をご自身で確認してください。

## ファイルとインターネットアクセス { #_5 }

- このプログラムでは,以下の種類のローカル資源が読み取れます.
  - `public/`と `private/`のデータファイルや画像,および路径配置指定された外部位置が現在のデータディレクトリの下にある.
  - `settings.ini`,日記ファイルなどのプロフィールとキャッシュディレクトリ.
- デスクトップアプリは Qt HTTP Server を使い、ブラウザー拡張機能からの要求を既定で `127.0.0.1:56789` で受け付けます。外部収集ブリッジの既定のアドレスは `127.0.0.1:56790` です。[収集用 HTTP API](http-api.md)を参照してください。
