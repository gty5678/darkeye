# DarkEye 数据库导读 { #darkeye-schema }

桌面端通过 Qt SQL 分别打开两份 SQLite 数据库。默认位置相对于数据目录，具体位置见[数据与安全](security.md)。

| 数据库 | 职责 |
| --- | --- |
| `public/public.db` | 作品、演员、标签、片商、厂牌和关联等元数据 |
| `private/private.db` | 收藏、个人记录等用户数据 |

## 公私库关联 { #cross-database }

常规读写通过各自的连接与 Repository 完成。需要跨库操作时，在发起操作的连接上按任务临时执行 `ATTACH DATABASE`。例如数据库维护服务重建关联时将私库挂载为 `private_db`。公私库之间的关系由应用维护，替换公库后可按番号和日文名重新匹配。

## 建库与迁移 { #schema-migrations }

初始化脚本定义基线，启动时由 `SchemaManager` 根据库类型、版本和已有结构应用迁移。公共库使用 `initPublicTable.sql`，私有库使用 `initPrivateTable.sql`。阅读实际表结构时，应同时检查迁移脚本，例如 `public/v2-v3/work-cover-source.sql` 定义了封面来源表。

仓库入口见[数据库 SQL 资源清单](https://github.com/gty5678/darkeye/blob/main/resources/database_sql.qrc)和 [SchemaManager](https://github.com/gty5678/darkeye/blob/main/libs/database/src/database/SchemaManager.cpp)。部署、备份与恢复见[备份与恢复](security.md#backup-restore)。
