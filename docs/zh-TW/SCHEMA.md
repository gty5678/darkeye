# DarkEye 資料庫導覽 { #darkeye-schema }

桌面端透過 Qt SQL 分別開啟兩個 SQLite 資料庫。預設位置相對於資料目錄，詳見[資料與安全](security.md)。

| 資料庫 | 用途 |
| --- | --- |
| `public/public.db` | 作品、演員、標籤、片商、廠牌和關聯等中繼資料 |
| `private/private.db` | 收藏、個人紀錄等使用者資料 |

## 公私資料庫關聯 { #cross-database }

一般讀寫使用各自的連線和 Repository。跨庫操作可在執行該作業的連線上暫時使用 `ATTACH DATABASE`。例如維護服務重建關聯時將私人資料庫掛載為 `private_db`。程式負責維護跨庫關聯，替換公用資料庫後可依番號和日文姓名重新比對。

## 建立與移轉 { #schema-migrations }

初始化指令碼定義基準結構，程式啟動時由 `SchemaManager` 按資料庫類型、版本及既有結構套用移轉。公用資料庫使用 `initPublicTable.sql`，私人資料庫使用 `initPrivateTable.sql`。查閱實際結構時也要檢查移轉指令碼，例如 `public/v2-v3/work-cover-source.sql` 定義封面來源表。

原始碼見[資料庫 SQL 資源清單](https://github.com/gty5678/darkeye/blob/main/resources/database_sql.qrc)和 [SchemaManager](https://github.com/gty5678/darkeye/blob/main/libs/database/src/database/SchemaManager.cpp)。操作步驟見[備份與還原](security.md#backup-restore)。
