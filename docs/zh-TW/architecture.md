# DarkEye C++ 架構 { #darkeye-c }

## 技術棧 { #_1 }

| 類別 | 當前實現 |
| --- | --- |
| 語言與構建 | C++20、CMake 3.25+、Ninja、vcpkg manifest；Windows x64 使用 MSVC，macOS arm64 使用 Apple Clang |
| GUI | Qt 6.12.0+：Widgets、Qt SQL、Multimedia；QRhi 使用 Qt Gui 私有 API |
| 資料 | SQLite 公共庫與私有庫，基於 Qt SQL 訪問 |
| 本地通訊 | Qt HttpServer，預設僅監聽 `127.0.0.1:56789` |
| 外部採集 | 獨立 Mosaic Bridge，預設監聽 `127.0.0.1:56790`，透過 SSE 和 HTTP 與瀏覽器擴充功能通訊 |
| 關係圖 | 自有圖儲存/會話、力導向模擬、QRhi 渲染、MSDF 字型圖集 |
| 釋出 | CMake 安裝與 Qt 執行階段部署，`tools/package.py` 產生發行套件與更新套件 |

## 分層與依賴 { #_2 }

圖中箭頭表示主要 CMake 依賴，省略 Qt 與部分共用依賴。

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

`apps/desktop` 提供 `Application`、`MainWindow` 與平台視窗整合，建置為 Windows 的 `Darkeye.exe` 或 macOS 的 `Darkeye.app`。

`libs/ui` 包含業務頁面、MyADS 工作區和導覽元件，`libs/darkeye_ui` 提供佈景主題與共用控制項。知識庫頁面內嵌 `libs/mdedit` 的輕量編輯器，離線說明讀取隨套件部署的 Markdown 文件。完整版 MdEdit 位於 `apps/mdedit`，獨立建置。

`libs/graph_view` 使用 `libs/graph` 的圖形工作階段來算繪關係圖。DVD 瀏覽使用 `libs/dvd_scene`，透過 `libs/render3d` 載入 glTF 模型並算繪書架。`libs/cover_maker` 提供封套編輯、合成與超解析度處理。

`libs/resources` 提供共用 Qt 資源，`libs/gui_utils` 提供影像與媒體工具。`libs/infra` 使用 Qt Core 提供路徑、設定與記錄。

## 應用啟動 { #_3 }

1. `Application` 初始化 Qt 資源與介面語言，解析啟動參數。接著由 `settings::Paths` 準備執行目錄，`settings::ensureDefaults` 補齊預設值，並啟用記錄。
2. `DatabaseManager` 開啟並初始化公共與私人 SQLite 資料庫，接著套用佈景主題。
3. 建立 `DesktopRuntime`、`MainWindow` 和 `LocalApiServer`，連接擷取與介面事件。顯示視窗並預熱 DVD 場景和關係圖的 QRhi 算繪。
4. 進入 Qt 事件迴圈後啟動本機 API，並依設定延後啟動 Collector、`llama-server`、封面超解析度服務和自動更新檢查。

結束時先停止本機 API，暫停排程並保留未完成工作，再停止 Collector 和受管理的 `llama-server`。視窗和執行階段物件會在釋放資料庫連線前銷毀。

## 桌面介面與功能入口 { #_4 }

`MainWindow` 負責視窗、佈景主題、導覽列、快速鍵與對話方塊。Ctrl/Cmd+P 開啟命令面板。

| 入口 | 主要頁面/職責 |
| --- | --- |
| 作品展廳 | 以實體店貨架的方式陳列隨機抽取的作品封面。 |
| 平鋪瀏覽 | `WorkPage`：作品瀏覽、條件檢索、詳情與編輯跳轉。 |
| 女演員、男演員 | 列表、詳情和編輯頁面。 |
| 管理 | 作品錄入、標籤/片商/廠牌/系列管理、批處理、資料彙總、回收站。 |
| 庫藏概覽、最喜歡的女優、個人記錄熱力圖、統計 | 庫藏數量、個人偏好、個人記錄和統計圖表。 |
| 關係圖 | `ForceDirectPage`：作品/人物關聯瀏覽。 |
| DVD 瀏覽、劇照 | 擬物書架、作品詳情和劇照預覽視窗。 |
| 採集任務 | `InboxPage`：採集佇列狀態與處理。 |
| 出生地分布、離線說明 | 女演員出生地地圖與隨附文件 |
| 設定 | 主題、影片、快捷鍵、採集、NFO、翻譯、資料庫與備份。 |

`PageRegistry` 透過 `PageDescriptor` 登記標題、工廠、命令入口及還原限制。實體重新導向由人物和參照儲存庫驗證。

應用程式持有唯一的 `DesktopRuntime`，透過參照傳給 `MainWindow`。測試與 Demo 自行持有執行階段。

`PageRegistry::resolve` 判斷路由格式與還原資格，建立頁面時再核對實體。`CoverSourceDraft` 區分已儲存、手動編輯及待提交的擷取來源。`WorkRepository::Update` 分開表示資源修改和預期舊值。儲存表單後，僅自動清理本次執行記錄了寫入摘要、內容相符且無參照的受管圖片。來源不明時保留檔案並發出警告。

`DesktopRuntime` 持有共用的 `GraphManager`，接收資料庫提交通知。頁面各自管理圖工作階段，圖資料按需載入。`darkeye_services` 依職責分為 `collection`、`capture`、`media`、`graph`、`external`，保留 `crawler`。

`DataChangeNotifier` 合併已儲存的變更。已初始化的頁面按需更新，關係圖保留依作品 ID 增量更新的能力。

## 資料、採集與本地 API { #api }

```text
瀏覽器擴充功能 / 本機工具
  │ HTTP 或由 Mosaic 轉送
  ▼
LocalApiServer (127.0.0.1:56789)
  │ Qt 訊號，經 CaptureCoordinator 加入佇列
  ▼
CrawlerScheduler
  ├─↔ CollectorClient
  │      ↕ HTTP 請求 / JSON 回應
  │    Mosaic Bridge (127.0.0.1:56790)
  │      ↕ SSE 下發工作 / HTTP 回呼
  │    Chrome / Firefox 擴充功能
  │
  └─→ 擷取結果 ─→ CrawlerPersistenceService ─→ SQLite 公共資料庫 + 圖片資源
```

`LocalApiServer` 處理本機查重、擷取提交與擴充功能通知。擷取請求由 `CaptureCoordinator` 交給 `CrawlerScheduler`，再由 `CollectorClient` 呼叫 Mosaic。結果回到佇列，交由 `CrawlerPersistenceService` 儲存。本機查重直接讀取公共資料庫，通知由主視窗處理。

Mosaic 原始碼位於 `apps/mosaic`，發行時由打包指令碼獨立建置。連接埠、請求參數與回應見[擷取 HTTP API](http-api.md)。

資料庫由 `DatabaseManager` 管理公共和私有連線。領域倉儲覆蓋作品、人物、統計、引用和私有資料；
資料庫模組同時提供事務、架構指令碼、快照、維護、CSV 和 WebDAV 備份服務。執行資料路徑全部由
`settings::Paths` 解析，標準模式使用系統使用者資料目錄，可攜模式按 `portable.ini` 解析。 詳見[目錄與資料](development.md#runtime-data)。

### 資料訪問模型 { #_5 }

C++ 版業務程式碼採用 **Qt SQL + Repository + 服務層 + 短交易**。

- **Repository** 封裝作品、人物、引用、私有資料等領域的查詢與寫入；頁面和對話方塊優先呼叫其
  領域介面，不新增面向業務的裸 SQL 或通用資料庫輔助函式。
- **服務層** 組織採集持久化、同步、批處理和維護等用例；當一個用例跨多個 Repository 時，服務層
  必須定義整個操作的成功、失敗和一致性邊界。
- **事務** 應儘量短，並覆蓋一個原子業務寫入。`Transaction` 在未提交時自動回滾；跨 Repository
  的原子操作應共享同一連線和同一事務，而不是依賴各 Repository 分別提交。
- **直接 Qt SQL** 僅用於資料庫基礎設施（建庫/遷移、備份、恢復、維護）、封裝 Repository 的內部，
  或確有必要的只讀 Qt Model。新增 UI 業務程式碼不應直接構造 `QSqlQuery`。
- **執行緒與連線**：`QSqlDatabase` 連線不得跨執行緒使用。後臺任務自行建立、使用並銷燬其執行緒私有的
  `SqliteConnection`；主執行緒連線不交給工作執行緒。SQLite 的 WAL、外來鍵約束和 busy timeout 由
  `SqliteConnection` 統一配置。

SQLite 在同一物理資料庫上仍只允許一個寫者。若執行指標確認存在寫入爭用，可增加按物理資料庫劃分、
僅序列化寫入的區域性協調器；讀取保持併發且使用執行緒私有連線。不得以全域性 FIFO 佇列序列化所有資料庫
任務，也不得把佇列當作事務一致性的替代品。

`ReferenceBatchService` 在同一筆交易中儲存分類和片商前綴的批次編輯，提交成功後才通知其他頁面。`DataQualityRepository` 負責資料品質查詢。

### 作品編輯與圖片復原

作品編輯頁透過 `saveWorkEdit` 儲存封面、劇照、關聯和封面來源。服務先寫入新檔案，再透過作品儲存庫提交資料。舊檔案清理失敗時，已提交的資料仍然有效。

公共快照還原和自製封面儲存會在公共資料庫旁的 `.darkeye-op-*` 目錄記錄作業。設定中的圖片一致性檢查以唯讀方式列出缺少的圖片、未找到參照的檔案及待核對的作業。關係圖背景執行緒透過 `SqliteConnection` 開啟唯讀連線。

## 關係圖 { #_6 }

關係圖由兩層組成：

- `libs/graph`：讀取資料、維護圖儲存、倉儲和檢視會話，負責全圖、中心節點鄰域和篩選條件。
- `libs/graph_view`：力導向物理、四叉樹、節點/邊渲染、圖片覆蓋和 QRhi 小部件。

`GraphViewWidget` 接收 `GraphManager` 與 `GraphViewSession` 的資料，可展示全圖、中心節點鄰域、
收藏篩選或測試圖。渲染層使用 `msdfgen` 與 FreeType 生成文字圖集，並由 Qt 的圖形執行時部署所需 DLL。

## 工作區路由與生命週期 { #workspace-routing }

`MainWindow` 使用 MyADS `WorkspaceWidget`。

`PageRegistry` 註冊 `SelectionProvider` 和 `SelectionConsumer`，關閉分頁時立即取消訂閱，移動分頁時保留。 `WorkspaceContext` 追蹤關係圖與時間軸各自的選取來源。DVD 焦點只改變跟隨切換的人物詳情，獨立詳情頁保留自己的選取。

`WorkspaceController` 依內容 ID 快取 `QPointer`，管理導覽歷程、預設與具名工作區和延遲儲存。已有分頁直接啟用，新分頁在使用中的窗格開啟，側欄啟用時則改用根窗格。
路由形式示例：

| 路由 | 頁面 |
| --- | --- |
| home / mutiwork / shelf | 作品展廳、平鋪瀏覽和 DVD 瀏覽 |
| actress / actor | 女演員和男演員 |
| chart | 統計圖表 |
| library_overview / top_actresses / record_heatmap | 庫藏概覽、最喜歡的女優、個人記錄熱力圖，均可獨立開啟和停靠 |
| inbox / av | 採集任務和暗黑界知識庫 |
| actress_birthplace / help | 出生地分布、離線說明 |
| actress_detail/ID | 獨立女優詳情 |
| actor_works/ID | 在 DVD 瀏覽篩選男優的作品 |
| work_detail/ID / work_edit/ID | 在 3D 書架定位作品 / 獨立作品編輯 |
| modify_actress/ID / modify_actor/ID | 獨立人物編輯 |
| local_graph | 隨焦點和篩選更新的動態關係圖 |
| timeline / work_filters | 作品時間軸和作品過濾器 |
| tag/ID | 標籤作品檢視 |
| maker/ID / label/ID / series/ID / director/ENCODED_NAME | 在 DVD 瀏覽篩選作品 |
| search/ENCODED_QUERY | 完整搜尋結果，支援繼續載入 |
| manage_* | 拆分後的管理功能 |

PaneWidget::contentClosed 只在實際關閉成功後發出，經 WorkspaceWidget 轉發。
控制器立即移除快取並取消資料訂閱，避免在 `deleteLater()` 執行前重用待銷毀的頁面。
移動和分割窗格會保留頁面。還原佈局時，只有新佈局移除的內容才會收到關閉通知。

持久化恢復使用實體 ID，不儲存編輯器未提交的表單。列表篩選狀態隨開啟的頁面例項保留；重啟恢復佈局時，列表重新載入預設篩選。

工作區佈局與可還原的分頁描述儲存在使用者資料目錄的 `workspace-v2.json`。

## 釋出邊界 { #_7 }

CMake Install 部署桌面程式、Qt 及執行階段依賴，並安裝 `config/`、知識庫種子 `avwiki/` 和離線文件 `docs/`。發行流程安排標準安裝佈局與便攜標記，開發資料留在使用者資料目錄。

`tools/package.py` 依安裝佈局產生 Windows x64 的 7z / EXE、macOS arm64 的 ZIP / DMG，以及各平台的自動更新套件與 `latest.json`。Mosaic 獨立建置後與主程式一併部署。見[開發、建置與發布](development.md#packaging-options)。
