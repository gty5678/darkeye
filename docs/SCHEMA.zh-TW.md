# DarkEye 資料庫 Schema { #darkeye-schema }

採用sqlite，主要是零配置。

設計的ERD圖片見excalidraw，整個資料庫的架構就是那樣子，還是非常的完善的，但是有很多的東西資訊非常的難獲取


使用SQLite來儲存，文字使用utf8來處理
從excel匯出的時候要導utf8
SQLite要設定utf8
因為涉及到日文的問題



狀態分類
- 主動(身心主動)
- 半推半就(身心平常，但是也能接受做愛)
- 反抗(身心都強烈抗拒)
- 沉倫(心理上的放縱，但是身體要做愛，背德感，表現出享受與放縱，沒有羞恥或抵抗，前置條件是被動)，
- 羞恥(心理上的抗拒 + 快感中混雜著道德負擔或社交焦慮，動作含蓄遮掩身體、夾腿、蜷縮，被強制，臉紅，前置條件是被動)
- 受虐快感(高強度，受虐但是渴望做愛，前置條件是被動)
- 冷漠(做愛無表情無狀態，前置條件是被動)



> 基於 `resources/sql/initTABLE.sql`（公共庫）與 `resources/sql/initPrivateTable.sql`（私有庫）整理。

---

## 一、概覽 { #_1 }

| 資料庫 | 檔案 | 用途 |
|--------|------|------|
| **public.db** | initTABLE.sql | 作品、女優、男優、標籤、製作商等公共後設資料 |
| **private.db** | initPrivateTable.sql | 收藏、擼管、做愛、晨勃等個人行為資料 |

**注意**：`tag` 表依賴 `tag_type`，`prefix_maker_relation` 依賴 `maker`。`tag_type` 與 `maker` 可能在種子資料或遷移指令碼中建立。

---

## 二、公共庫 (public.db) { #publicdb }

### 2.1 work — 作品表 { #21-work }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| work_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| serial_number | TEXT | NOT NULL, UNIQUE | 番號 |
| director | TEXT | | 導演 |
| story | TEXT | | 自定義劇情 |
| release_date | TEXT | | 釋出時間 |
| image_url | TEXT | | 封面圖片路徑 |
| video_url | TEXT | | 影片路徑 |
| cn_title | TEXT | | 中文標題 |
| jp_title | TEXT | | 日文標題 |
| cn_story | TEXT | | 中文劇情 |
| jp_story | TEXT | | 日文劇情 |
| create_time | TEXT | DEFAULT now | 建立時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |
| is_deleted | INTEGER | DEFAULT 0 | 軟刪除標記 |
| javtxt_id | INTEGER | | JavTxt 關聯 ID |

**Trigger**: `update_work_timestamp` — 更新時自動重新整理 `update_time`

---

### 2.2 actress — 女優表 { #22-actress }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| actress_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| birthday | TEXT | | 出生日期 |
| height | INTEGER | | 身高 (cm) |
| bust | INTEGER | | 胸圍 |
| waist | INTEGER | | 腰圍 |
| hip | INTEGER | | 臀圍 |
| cup | TEXT | | 罩杯 |
| debut_date | TEXT | | 出道日期 |
| need_update | INTEGER | DEFAULT 1 | 1=需爬蟲更新, 0=不需 |
| create_time | TEXT | DEFAULT now | 建立時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |
| image_urlA | TEXT | | 頭像 A |
| image_urlB | TEXT | | 頭像 B |
| minnano_url | TEXT | | Minnano 連結 |

**Trigger**: `update_actress_timestamp` — 更新時自動重新整理 `update_time`

---

### 2.3 actress_name — 女優姓名錶 { #23-actress_name }

支援多藝名與名字變更鏈。

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| actress_name_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| actress_id | INTEGER | FK → actress | 女優 ID |
| name_type | INTEGER | | 1=主名, 0=非主名 |
| cn | TEXT | | 中文名 |
| jp | TEXT | | 日文名 |
| en | TEXT | | 英文名 |
| kana | TEXT | | 假名 |
| redirect_actress_name_id | INTEGER | FK → actress_name | 名字變更鏈，NULL 表示最新名 |

---

### 2.4 work_actress_relation — 作品-女優關係表 { #24-work_actress_relation- }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| work_actress_relation_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| work_id | INTEGER | FK → work, NOT NULL | 作品 ID |
| actress_id | INTEGER | FK → actress, NOT NULL | 女優 ID |
| job | TEXT | | 角色/職業（如職員、上司） |
| age | TEXT | | 年齡段（如年輕） |
| married | TEXT | | 人設（如人妻、女友） |
| state | TEXT | | 狀態（如主動） |

---

### 2.5 manufacturer — 製作商表 { #25-manufacturer }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| manufacturer_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| cn_name | TEXT | | 中文名 |
| jp_name | TEXT | | 日文名 |
| aliases | TEXT | | 別名 |
| detail | TEXT | | 其他資訊 |
| logo_url | TEXT | | Logo 路徑 |

> 注：遷移指令碼中會遷移為 `maker` 表，`prefix_maker_relation` 引用 `maker`。

---

### 2.6 label — 廠牌表 { #26-label }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| label_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| jp_name | TEXT | | 日文名 |
| detail | TEXT | | 其他資訊 |

---

### 2.7 tag — 標籤表 { #27-tag }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| tag_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| tag_name | TEXT | NOT NULL, UNIQUE | 標籤名 |
| tag_type_id | INTEGER | FK → tag_type | 標籤型別 ID |
| color | TEXT | DEFAULT '#cccccc' | 顏色（hex） |
| redirect_tag_id | INTEGER | FK → tag | 重定向目標 tag_id |
| detail | TEXT | | 說明 |

---

### 2.8 work_tag_relation — 作品-標籤關係表 { #28-work_tag_relation- }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| work_tag_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| work_id | INTEGER | FK → work | 作品 ID |
| tag_id | INTEGER | FK → tag | 標籤 ID |

**UNIQUE**(work_id, tag_id) — 防止重複關聯

---

### 2.9 actor — 男優表 { #29-actor }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| actor_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| birthday | TEXT | | 出生年份 |
| height | INTEGER | | 身高 |
| handsome | INTEGER | | 顏值 0/1/2 |
| fat | INTEGER | | 胖瘦 0/1/2 |
| need_update | INTEGER | DEFAULT 1 | 是否需更新 |
| create_time | TEXT | DEFAULT now | 建立時間 |

---

### 2.10 actor_name — 男優姓名錶 { #210-actor_name }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| actor_name_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| actor_id | INTEGER | FK → actor | 男優 ID |
| name_type | INTEGER | | 1=主名, 0=非主名 |
| cn | TEXT | | 中文名 |
| jp | TEXT | | 日文名 |
| en | TEXT | | 英文名 |
| kana | TEXT | | 假名 |

---

### 2.11 work_actor_relation — 作品-男優關係表 { #211-work_actor_relation- }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| work_actor_relation_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| work_id | INTEGER | FK → work, NOT NULL | 作品 ID |
| actor_id | INTEGER | FK → actor, NOT NULL | 男優 ID |

---

### 2.12 prefix_maker_relation — 番號字首-片商關係表 { #212-prefix_maker_relation- }

透過番號字首對映到製作商。

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| prefix_maker_relation_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| prefix | TEXT | | 番號字首（如 SSIS） |
| maker_id | INTEGER | FK → maker | 片商 ID |

---

## 三、私有庫 (private.db) { #privatedb }

### 3.1 db_version — 資料庫版本表 { #31-db_version }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| version | TEXT | NOT NULL | 版本號 |
| applied_at | DATETIME | DEFAULT now | 應用時間 |
| description | TEXT | | 說明 |

---

### 3.2 favorite_actress — 收藏女優表 { #32-favorite_actress }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| favorite_actress_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| actress_id | INTEGER | UNIQUE, NOT NULL | 公共庫 actress_id |
| jp_name | TEXT | NOT NULL | 日文名備份 |
| added_time | TEXT | NOT NULL, DEFAULT now | 收藏時間 |

---

### 3.3 favorite_work — 收藏作品表 { #33-favorite_work }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| favorite_work_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| work_id | INTEGER | UNIQUE, NOT NULL | 公共庫 work_id |
| serial_number | TEXT | UNIQUE, NOT NULL | 番號備份 |
| added_time | TEXT | NOT NULL, DEFAULT now | 收藏時間 |

---

### 3.4 love_making — 做愛記錄表 { #34-love_making }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| love_making_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| event_time | TEXT | | 時間（精確到小時） |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 滿意度 1–5 |
| comment | TEXT | | 評價 |
| create_time | TEXT | DEFAULT now | 建立時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

**Trigger**: `update_love_making_timestamp` — 更新時自動重新整理 `update_time`

---

### 3.5 masturbation — 擼管記錄表 { #35-masturbation }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| masturbation_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| work_id | INTEGER | | 關聯作品 ID |
| serial_number | TEXT | | 番號冗餘 |
| start_time | TEXT | | 起飛時間（精確到分鐘） |
| tool_name | TEXT | | 工具（手/飛機杯等） |
| rating | INTEGER | NOT NULL, CHECK(1-5) | 滿意度 1–5 |
| comment | TEXT | | 評論 |
| create_time | TEXT | DEFAULT now | 建立時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

---

### 3.6 sexual_arousal — 晨勃記錄表 { #36-sexual_arousal }

| 列名 | 型別 | 約束 | 說明 |
|------|------|------|------|
| sexual_arousal_id | INTEGER | PK, AUTOINCREMENT | 主鍵 |
| arousal_time | TEXT | | 晨勃時間（精確到小時） |
| comment | TEXT | | 評論（可含夢境） |
| create_time | TEXT | DEFAULT now | 建立時間 |
| update_time | TEXT | DEFAULT now | 更新時間 |

**Trigger**: `update_sexual_arousal_timestamp` — 更新時自動重新整理 `update_time`

---

## 四、依賴表（未在上述 init 指令碼中定義） { #init }

以下表被引用，但未在 `initTABLE.sql` / `initPrivateTable.sql` 中定義，可能來自種子資料或遷移指令碼：

### tag_type — 標籤型別表 { #tag_type }

| 列名 | 型別 | 說明 |
|------|------|------|
| tag_type_id | INTEGER | 主鍵 |
| tag_type_name | TEXT | 簡體中文主名稱 |
| name_ja | TEXT | 日語名稱 |
| name_zh_tw | TEXT | 繁體中文名稱 |
| name_ko | TEXT | 韓語名稱 |
| tag_order | INTEGER | 排序 |

### maker — 製作商表（由 manufacturer 遷移而來） { #maker-manufacturer }

| 列名 | 型別 | 說明 |
|------|------|------|
| maker_id | INTEGER | 主鍵 |
| jp_name | TEXT | 日文名 |
| aliases | TEXT | 別名 |
| detail | TEXT | 說明 |
| logo_url | TEXT | Logo 路徑 |

---

## 五、實體關係簡圖 { #_2 }

```
┌─────────┐       ┌──────────────────────┐       ┌─────────┐
│  work   │───────│ work_actress_relation│───────│ actress │
└────┬────┘       └──────────────────────┘       └────┬────┘
     │                                                 │
     │            ┌──────────────────────┐            │
     └────────────│ work_tag_relation    │            │
     │            └──────────┬───────────┘            │
     │                       │                        │
     │            ┌──────────▼───────────┐            │
     │            │        tag           │            │
     │            └──────────┬───────────┘            │
     │                       │                        │
     │            ┌──────────▼───────────┐     ┌──────▼──────┐
     │            │     tag_type         │     │ actress_name│
     │            └──────────────────────┘     └─────────────┘
     │
     │            ┌──────────────────────┐       ┌─────────┐
     └────────────│ work_actor_relation  │───────│  actor  │
                  └──────────────────────┘       └────┬────┘
                                                      │
                                               ┌──────▼──────┐
     ┌──────────────────────┐                  │ actor_name │
     │ prefix_maker_relation│──────────────────└─────────────┘
     └──────────┬───────────┘
                │
     ┌──────────▼───────────┐
     │       maker          │
     └──────────────────────┘

【私有库 - 引用公共库 ID】
┌─────────────────┐     actress_id     ┌─────────┐
│ favorite_actress│───────────────────→│ actress │
└─────────────────┘                    └─────────┘

┌─────────────────┐     work_id        ┌─────┐
│ favorite_work   │───────────────────→│work │
└─────────────────┘                    └─────┘

┌──────────────┐    work_id (软引用)
│ masturbation │ ────────────────────→ work
└──────────────┘
```

---

## 六、跨庫查詢說明 { #_3 }

私有庫透過 `ATTACH DATABASE` 掛載為 `priv`，公共庫為主庫。查詢示例：

```sql
-- 跨库：撸管记录关联作品
SELECT m.*, w.serial_number
FROM priv.masturbation m
LEFT JOIN work w ON m.work_id = w.work_id;
```
