# 安全策略（Security Policy） { #security-policy }

本專案 **DarkEye** 是一款本地執行的影片後設資料管理與分析軟體，強調隱私與本地控制。本檔案說明本專案的資料存放位置、安全考慮，以及如何報告安全問題。

## 資料儲存與目錄結構 { #_1 }
### 1.1.2之前 { #112 }
- 公共資料存放在 `resources/public` 目錄，包括但不限於：
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 私有資料（如更敏感的使用者自定義資訊）存放在 `resources/private` 目錄。
- 日誌 `log`
- 配置檔案`settings.ini`
請根據實際需要妥善備份與保護上述目錄，避免將這些目錄直接暴露到公共共享盤或未經授權的同步服務中。

### 1.1.2-1.2.4 { #112-124 }
- 公共資料存放在 `data/public` 目錄，包括但不限於：
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 私有資料（如更敏感的使用者自定義資訊）存放在 `data/private` 目錄。
`data`資料夾下面還有
- `settings.ini` 設定
- `shortcuts.json`使用者自定義快捷鍵
- `crawler_nav_buttons.json`json驅動的外鏈，使用者可以自行編輯網站

請根據實際需要妥善備份與保護上述目錄，避免將這些目錄直接暴露到公共共享盤或未經授權的同步服務中。


### 1.2.5及以後 { #125 }
資料仍分為公共庫和私有庫，主要變化是**程式安裝目錄與執行資料目錄分離**。下文用 `<数据目录>` 表示當前實際使用的資料根目錄，它不一定是程式旁名為 `data` 的資料夾。

#### 資料具體放在哪裡 { #_2 }

開啟 **設定 → 常規**，檢視頁面中的 **資料目錄（data-dir）**，即可確認本次執行實際使用的位置。

**標準模式（沒有便攜標記，也沒有顯式指定資料目錄）**使用系統當前使用者的資料目錄，由 Qt 的 `AppLocalDataLocation` 確定。當前組織名和應用名均為 `Darkeye`，通常位置如下：

| 系統 | 預設資料目錄 |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Darkeye\Darkeye` |
| macOS | `~/Library/Application Support/Darkeye/Darkeye` |

這些目錄屬於當前系統使用者，移動程式檔案不會改變資料的位置。

**便攜模式**由 `portable.ini` 指定資料目錄，官方便攜包的佈局為：

| 系統 | 便攜標記位置 | 標記中的配置 | 實際資料位置 |
| --- | --- | --- | --- |
| Windows | `DarkEye/app-<版本>/portable.ini` | `DataDirectory=../data` | `DarkEye/data/` |
| macOS | `DarkEye/portable.ini`，與 `Darkeye.app` 同級 | `DataDirectory=data` | `DarkEye/data/` |

配置寫在 `[Portable]` 分組中。相對路徑以 **`portable.ini` 所在目錄**為基準，不以啟動時的工作目錄為基準。macOS 的資料位於 `.app` 外；便攜包需要放在可寫目錄中執行。

高階用法可以透過 `--data-dir` 指定另一套資料目錄。完整優先順序是：**`--data-dir` → `DARKEYE_DATA_DIR` 環境變數 → `portable.ini` → 系統使用者資料目錄**。命令列相對路徑以啟動時的工作目錄為基準，環境變數相對路徑以程式可執行檔案所在目錄為基準。切換目錄意味著使用另一套資料，不會自動把原目錄內容搬過去；便攜配置損壞或資料目錄不可寫時會報錯，不會靜默切換到其他資料庫。

#### 資料怎麼存 { #_3 }

預設目錄結構如下；部分檔案在使用相應功能後才生成，資料庫、圖片和備份位置也可以透過路徑配置單獨修改：

```text
<数据目录>/
├── public/
│   ├── public.db                  # 公共 SQLite 数据库
│   ├── workcovers/                # 作品封面
│   ├── fanart/                    # 作品剧照
│   ├── actressimages/             # 女优图片
│   ├── actorimages/               # 男优图片
│   └── public_backup/             # 公共库备份
├── private/
│   ├── private.db                 # 私有 SQLite 数据库
│   └── private_backup/            # 私有库备份
├── settings.ini                   # 用户设置及路径配置
├── shortcuts.json                 # 自定义快捷键
├── crawler_nav_buttons.json       # 作品外链配置
├── actress_nav_buttons.json       # 女优外链配置
├── actor_nav_buttons.json         # 男優外部連結設定
├── add_work_workspace_layout.json # 添加作品工作区布局
├── tag_management_workspace_layout.json # 標籤管理工作區配置
├── logs/darkeye.log               # 运行日志
├── cache/                        # 图片、图谱、翻译等缓存
└── temp/                         # 临时文件
```

- **結構化資料**儲存在本地 SQLite 檔案中：`public.db` 存作品、人物等後設資料，`private.db` 存收藏和個人行為記錄等私有資訊。“公共庫”表示資料分類，不表示對外公開或上傳。
- **封面、劇照和人物圖片**作為獨立檔案儲存在圖片目錄中，資料庫儲存相關記錄。僅複製 `.db` 檔案不包含這些圖片。
- **設定和介面配置**分別使用 INI、JSON 檔案儲存。 如果已設定翻譯 API 金鑰，`settings.ini` 會將它儲存在 `Translation` 區段的 `ApiKey` 項目。
- **私有庫並不等於加密庫**：當前資料庫使用普通 SQLite 儲存，INI、JSON、圖片和日誌也是本地普通檔案，不能僅靠目錄名稱保護隱私。WebDAV 密碼由系統憑據儲存儲存，通常不隨便攜目錄遷移，換機器可能需要重新輸入。

#### 公共資料庫 `public/public.db`（結構版本 3） { #public-database }

| 資料表 | 儲存內容 | 欄位 |
| --- | --- | --- |
| `work` | 作品中繼資料。`serial_number` 是唯一番號，`is_deleted` 標記軟刪除 | `work_id`, `serial_number`, `director`, `runtime`, `notes`, `release_date`, `image_url`, `video_url`, `cn_title`, `jp_title`, `cn_story`, `jp_story`, `maker_id`, `label_id`, `series_id`, `create_time`, `update_time`, `is_deleted`, `javtxt_id`, `on_dan`, `zh_tw_title`, `zh_tw_story`, `ko_title`, `ko_story`, `image2_url`, `fanza_video_id`, `fanza_dvd_id`, `duga_id`, `mgs_id` |
| `work_cover_source` | 封面來源網址，以 `work_id` 和 `url` 為複合主鍵 | `work_id`, `url` |
| `work_fanart` | 劇照來源網址、本機檔名及顯示順序，每張劇照一筆 | `fanart_id`, `work_id`, `position`, `url`, `local_file` |
| `actor` | 男優資料、備註及頭像 | `actor_id`, `birthday`, `height`, `handsome`, `fat`, `notes`, `need_update`, `create_time`, `image_url`, `avatar_locked` |
| `actor_name` | 男優的主要姓名、別名及多語寫法 | `actor_name_id`, `actor_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `zh_tw`, `ko` |
| `actress` | 女優資料、備註、圖片及來源網址 | `actress_id`, `birthday`, `height`, `bust`, `waist`, `hip`, `cup`, `debut_date`, `notes`, `need_update`, `create_time`, `update_time`, `image_urlA`, `image_urlB`, `minnano_url`, `birthplace`, `avatar_locked` |
| `actress_name` | 女優的主要姓名、別名及多語寫法，支援姓名重新導向 | `actress_name_id`, `actress_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `redirect_actress_name_id`, `zh_tw`, `ko` |
| `maker` | 片商名稱、別名、說明及標誌網址 | `maker_id`, `jp_name`, `aliases`, `detail`, `logo_url` |
| `label` | 廠牌名稱、別名及說明 | `label_id`, `jp_name`, `aliases`, `detail` |
| `series` | 系列名稱、別名、說明及相關系列 ID | `series_id`, `cn_name`, `jp_name`, `aliases`, `detail`, `related_series` |
| `prefix_maker_relation` | 番號前綴與片商的對應關係 | `prefix_maker_relation_id`, `prefix`, `maker_id` |
| `tag` | 標籤、類型、顏色、語言、說明及重新導向 | `tag_id`, `tag_name`, `tag_type_id`, `color`, `redirect_tag_id`, `detail`, `name_language` |
| `tag_type` | 標籤分類、排序及多語名稱 | `tag_type_id`, `tag_type_name`, `tag_order`, `name_ja`, `name_zh_tw`, `name_ko` |
| `work_actor_relation` | 作品與男優的多對多關聯 | `work_actor_relation_id`, `work_id`, `actor_id` |
| `work_actress_relation` | 作品與女優的多對多關聯，以及作品中的角色屬性 | `work_actress_relation_id`, `work_id`, `actress_id`, `job`, `age`, `married`, `state` |
| `work_tag_relation` | 作品與標籤的多對多關聯，每組作品與標籤的組合唯一 | `work_tag_id`, `work_id`, `tag_id` |
| `db_version` | 公共資料庫的結構版本及遷移記錄 | `id`, `version`, `applied_at`, `description` |

每部作品可分別關聯一個片商、廠牌及系列，也可關聯多位演員、多個標籤和封面來源。演員的姓名記錄以 `actor_id` 或 `actress_id` 連到同一人物。`redirect_actress_name_id` 和 `redirect_tag_id` 各自指向同一資料表中的另一筆記錄。`work_fanart` 以 `work_id` 連到作品，`local_file` 儲存劇照目錄中的檔名。

#### 私有資料庫 `private/private.db`（結構版本 2） { #private-database }

| 資料表 | 儲存內容 | 欄位 |
| --- | --- | --- |
| `favorite_work` | 作品收藏、供重建關聯使用的番號及收藏時間 | `favorite_work_id`, `work_id`, `serial_number`, `added_time` |
| `favorite_actress` | 女優收藏、供重建關聯使用的日文姓名及收藏時間 | `favorite_actress_id`, `actress_id`, `jp_name`, `added_time` |
| `love_making` | 性生活記錄，包含時間、評分及備註 | `love_making_id`, `event_time`, `rating`, `comment`, `create_time`, `update_time` |
| `masturbation` | 自慰記錄，包含選填的關聯作品、開始時間、用品、評分及備註 | `masturbation_id`, `work_id`, `serial_number`, `start_time`, `tool_name`, `rating`, `comment`, `create_time`, `update_time` |
| `sexual_arousal` | 晨勃記錄，包含發生時間及備註 | `sexual_arousal_id`, `arousal_time`, `comment`, `create_time`, `update_time` |

應用程式負責維護跨庫關聯。`favorite_work.work_id` 和 `masturbation.work_id` 對應公共資料庫的 `work.work_id`，`favorite_actress.actress_id` 對應 `actress.actress_id`。更換公共資料庫後，應用程式可使用私有資料庫中保存的番號比對 `work.serial_number`，並用日文姓名比對 `actress_name.jp`，以重建關聯。建庫和遷移入口見[資料庫導讀](SCHEMA.md)。

#### 舊資料遷移與備份 { #_4 }

從 1.1.2–1.2.4 升級時，先退出舊程式並備份舊 `<程序目录>/data/`，再將其**整體複製**到準備使用的新資料目錄，確保最終是 `<数据目录>/public/public.db`，不要多套一層 `data/data/`。便攜版複製到上表中的 `DarkEye/data/`；標準模式可先從設定中確認實際目錄，退出程式後再遷移。已有資料目錄應先備份，不要直接混合覆蓋。

舊 `settings.ini` 的路徑配置會在啟動時轉換為新的 `Paths/Version=2` 規則：原來的 `data/` 字首被移除，新相對路徑以資料目錄為根；絕對路徑保持不變。其他舊自定義相對路徑會轉為基於程式目錄的絕對路徑，**這一步只調整配置，不移動外部檔案**，因此從舊目錄搬遷前應檢查自定義路徑。資料庫相容性以具體版本為準，回退程式前也應備份。

移轉前先結束應用程式。SQLite 寫入時可能產生 `.db-wal` 和 `.db-shm`，此時請使用內建備份功能。備份範圍見[備份與還原](#backup-restore)。

便攜版升級時保留 `data/` 和已有 `portable.ini`，只替換程式部分；不要同時執行多個版本訪問同一套資料。更多佈局與升級說明見[雙平臺編譯與打包](cross-platform-packaging.md)。

## 備份與還原 { #backup-restore }

在「設定 → 資料庫」選擇備份範圍：

| 備份類型 | 內容與還原方式 |
| --- | --- |
| 完整備份公用資料庫 | 包含公用資料庫及封面、劇照和人物圖片。完整還原時選取快照的 `meta.json` |
| 精簡備份公用資料庫 | 僅公用資料庫。精簡還原時選取備份的 `.db` |
| 備份私人資料庫 | 僅私人資料庫。還原時選取備份的 `.db` |

搬移全部資料時，請先結束應用程式，再複製整個資料目錄，並另外備份路徑設定所指向的外部資料庫與圖片。執行期間 SQLite 可能有 WAL 等檔案，請使用程式內建的備份功能。更換公用資料庫後，如果收藏等關聯異常，可重建私人與公用資料庫的關聯。

### WebDAV 雲端備份 { #webdav-backup }

在同一個設定頁啟用 WebDAV，填寫 `Profile`、`Base URL` 與 `Remote Root`，儲存憑據後測試連線。可備份後自動上傳，也可上傳最近一次本機備份。可以瀏覽遠端備份，從雲端下載並還原時會覆寫目前的公用資料庫。

帳號與密碼儲存在系統憑據服務。Windows 使用認證管理員，macOS 使用鑰匙圈，可能需授予存取權限。複製資料目錄或換電腦後，若目標系統缺少相應憑據，請重新儲存。

## 資料與隱私（Data & Privacy） { #data-privacy }

- DarkEye 預設在本地執行，不會主動將資料庫內容或封面圖片等資料上傳到開發者控制的伺服器。
- 程式執行產生的日誌、快取等檔案中，可能包含：
  - 訪問的站點 URL
  - 本地檔案路徑
  - 後設資料欄位（如作品標題、演員名等）
- 在共享日誌或截圖前，請自行檢查是否包含個人隱私或敏感資訊。

## 檔案與網路訪問 { #_5 }

- 程式會讀寫以下型別的本地資源：
  - 當前資料目錄下 `public/` 與 `private/` 中的資料檔案與圖片，以及路徑配置指定的外部位置；
  - 配置檔案與快取目錄（如 `settings.ini`、日誌檔案等）。
- 桌面端以 Qt HTTP Server 在本機接收瀏覽器擴充功能的擷取請求，預設監聽 `127.0.0.1:56789`。外部擷取橋接器的預設位址為 `127.0.0.1:56790`。見[擷取 HTTP API](http-api.md)。
