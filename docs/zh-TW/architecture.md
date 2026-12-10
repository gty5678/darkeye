# DarkEye C++ 架構 { #darkeye-c }

## 技術棧 { #_1 }

| 類別 | 當前實現 |
| --- | --- |
| 語言與構建 | C++20、CMake 3.25+、Ninja、MSVC 2022、vcpkg manifest |
| GUI | Qt 6.12.0：Widgets、QRhi、Qt SQL |
| 資料 | SQLite 公共庫與私有庫，基於 Qt SQL 訪問 |
| 本地通訊 | Qt HttpServer，預設僅監聽 `127.0.0.1:56789` |
| 外部採集 | 可選 Collector 程序與 HTTP JSON 客戶端，預設埠 56790 |
| 關係圖 | 自有圖儲存/會話、力導向模擬、QRhi 渲染、MSDF 字型圖集 |
| 釋出 | CMake install、Qt 部署指令碼、vcpkg 執行時依賴收集 |

## 分層與依賴 { #_2 }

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

`libs/darkeye_ui` 是可複用的設計系統；`libs/ui` 負責 DarkEye 的業務頁面。
`libs/graph` 不依賴渲染器，`libs/graph_view` 將圖會話適配到 Qt 圖形檢視，便於單獨測試
圖資料和渲染邏輯。

## 應用啟動 { #_3 }

`apps/desktop/main.cpp` 建立 `darkeye::Application`。應用構造和執行流程如下：

1. `settings::Paths` 建立執行所需目錄，`settings::ensureDefaults` 補齊預設設定。
2. `DatabaseManager` 開啟並初始化公共、私有 SQLite 資料庫。
3. `ThemeService` 讀取並應用主題；隨後建立 `MainWindow`、`LocalApiServer` 和可選的 `ManagedCollector`。
4. 接受首次使用協議後，顯示主視窗並預熱 `ForceViewRhiWidget` 的圖形渲染器。
5. Qt 事件迴圈啟動後，本地 API 監聽 `127.0.0.1:56789`；應用按設定啟動 Collector、檢查更新，以及可選的本地 `llama-server`。

程式退出時會停止本地 API、Collector 和受管理的 `llama-server`，再關閉日誌服務。

## 桌面介面與功能入口 { #_4 }

`MainWindow` 使用可分屏的工作區管理標籤，按需建立頁面。Ctrl/Cmd+P 開啟命令面板。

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
| 設定 | 主題、影片、快捷鍵、採集、NFO、翻譯、資料庫與備份。 |

頁面之間透過 Qt 訊號傳遞“開啟詳情”“編輯”“資料已修改”等事件。主視窗集中處理導航、
歷史記錄、主題切換及跨頁面重新整理，頁面不直接依賴其他頁面的實現。

## 資料、採集與本地 API { #api }

```text
浏览器扩展 / 本机工具
          │ HTTP（127.0.0.1:56789）
          ▼
LocalApiServer ── Qt 信号 ──► MainWindow / CrawlerScheduler
                                      │
                                      ▼
                       CollectorClient（選用，127.0.0.1:56790）
                                      │ JSON
                                      ▼
                       CrawlerPersistenceService ──► SQLite 与图片资源
```

`LocalApiServer` 提供本地查重、採集提交和擴充套件通知。`CrawlerScheduler` 負責排隊、暫停、取消及處理執行結果。
`CollectorClient` 依設定呼叫外部資訊補充器，預設使用獨立執行的 Mosaic Bridge。Mosaic 原始碼位於 `apps/mosaic`，發行時會獨立編譯，再將執行檔納入 DarkEye 套件。
請求引數、響應和埠見[採集 HTTP 介面](http-api.md)。

資料庫由 `DatabaseManager` 管理公共和私有連線。領域倉儲覆蓋作品、人物、統計、引用和私有資料；
資料庫模組同時提供事務、架構指令碼、快照、維護、CSV 和 WebDAV 備份服務。執行資料路徑全部由
`settings::Paths` 解析，標準模式使用系統使用者資料目錄，可攜模式按 `portable.ini` 解析。見[資料目錄](security.md)。 見[資料庫導覽](SCHEMA.md)。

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

## 關係圖 { #_6 }

關係圖由兩層組成：

- `libs/graph`：讀取資料、維護圖儲存、倉儲和檢視會話，負責全圖、中心節點鄰域和篩選條件。
- `libs/graph_view`：力導向物理、四叉樹、節點/邊渲染、圖片覆蓋和 QRhi 小部件。

`GraphViewWidget` 接收 `GraphManager` 與 `GraphViewSession` 的資料，可展示全圖、中心節點鄰域、
收藏篩選或測試圖。渲染層使用 `msdfgen` 與 FreeType 生成文字圖集，並由 Qt 的圖形執行時部署所需 DLL。

## 工作區路由與生命週期 { #workspace-routing }

`MainWindow` 使用 MyADS `WorkspaceWidget`。

`MainWindow::ensurePage` 按路由快取 QPointer；`navigateTo` 將頁面放入活動窗格或定位已有內容。
路由形式示例：

| 路由 | 頁面 |
| --- | --- |
| home / mutiwork / shelf | 作品展廳、平鋪瀏覽和 DVD 瀏覽 |
| actress / actor | 女演員和男演員 |
| chart | 統計圖表 |
| library_overview / top_actresses / record_heatmap | 庫藏概覽、最喜歡的女優、個人記錄熱力圖，均可獨立開啟和停靠 |
| inbox / av | 採集任務和暗黑界知識庫 |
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
主視窗立即移除快取，避免在 deleteLater 執行前重新開啟並複用待銷燬頁面。
移動、分屏、佈局恢復不會發出此關閉訊號。

持久化恢復使用實體 ID，不儲存編輯器未提交的表單。列表篩選狀態隨開啟的頁面例項保留；重啟恢復佈局時，列表重新載入預設篩選。

## 釋出邊界 { #_7 }

CMake Install 部署桌面程式、執行依賴以及 `config/` 和 `avwiki/`，不附帶開發資料或生成便攜標記。
Windows 下構建後會使用 `windeployqt` 部署開發執行所需的 Qt 檔案；`cmake --install` 還會收集
msdfgen、FreeType 等執行時依賴。具體命令和預設見[開發準備](development.md)。
