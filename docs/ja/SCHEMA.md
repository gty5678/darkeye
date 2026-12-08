# DarkEye データベースの概要 { #darkeye-schema }

デスクトップアプリは Qt SQL で 2 つの SQLite データベースを開きます。既定のパスはデータディレクトリからの相対パスです。[データとセキュリティ](security.md)を参照してください。

| データベース | 内容 |
| --- | --- |
| `public/public.db` | 作品、出演者、タグ、メーカー、レーベルと関連するメタデータ |
| `private/private.db` | お気に入り、個人記録などのユーザーデータ |

## データベース間の関連付け { #cross-database }

通常の読み書きには各 DB の接続と Repository を使います。両方を操作する場合は、その処理の接続で一時的に `ATTACH DATABASE` を実行します。たとえばメンテナンスサービスは関連付けの再構築時に非公開 DB を `private_db` として接続します。関連付けはアプリが管理し、公開 DB の差し替え後は品番と日本語名を使って再構築できます。

## 初期化とマイグレーション { #schema-migrations }

公開 DB の初期化は `initPublicTable.sql`、非公開 DB は `initPrivateTable.sql` を使います。起動時に `SchemaManager` が種類、バージョン、既存の構造に応じてマイグレーションを適用します。現在の構造を調べる際は、カバー画像の出典テーブルを定義する `public/v2-v3/work-cover-source.sql` なども参照してください。

[SQL リソース一覧](https://github.com/gty5678/darkeye/blob/main/resources/database_sql.qrc)と [SchemaManager](https://github.com/gty5678/darkeye/blob/main/libs/database/src/database/SchemaManager.cpp)に実装があります。操作手順は[バックアップと復元](security.md#backup-restore)を参照してください。
