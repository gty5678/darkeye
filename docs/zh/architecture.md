# DarkEye C++ 架构

## 技术栈

| 类别 | 当前实现 |
| --- | --- |
| 语言与构建 | C++20、CMake 3.25+、Ninja、vcpkg manifest；Windows x64 使用 MSVC，macOS arm64 使用 Apple Clang |
| GUI | Qt 6.12.0+：Widgets、Qt SQL、Multimedia；QRhi 使用 Qt Gui 私有 API |
| 数据 | SQLite 公共库与私有库，基于 Qt SQL 访问 |
| 本地通信 | Qt HttpServer，默认仅监听 `127.0.0.1:56789` |
| 外部采集 | 独立 Mosaic Bridge，默认监听 `127.0.0.1:56790`，通过 SSE 和 HTTP 与浏览器扩展通信 |
| 关系图 | 自有图存储/会话、力导向仿真、QRhi 渲染、MSDF 字体图集 |
| 发布 | CMake 安装与 Qt 运行库部署，`tools/package.py` 生成分发包和更新包 |

## 分层与依赖

图中箭头表示主要 CMake 依赖，省略 Qt 和部分公共依赖。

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
  └─→ libs/services ─┬─→ database ─→ domain, infra, graph
                    └─→ graph
```

`apps/desktop` 提供 `Application`、`MainWindow` 和平台窗口集成，构建为 Windows 的 `Darkeye.exe` 或 macOS 的 `Darkeye.app`。

`libs/ui` 承载业务页面、MyADS 工作区和导航组件，`libs/darkeye_ui` 提供主题与通用控件。知识库页面嵌入 `libs/mdedit` 的轻量编辑器，离线帮助读取随包部署的 Markdown 文档。完整版 MdEdit 位于 `apps/mdedit`，独立构建。

`libs/graph_view` 消费 `libs/graph` 的图会话并渲染关系图。DVD 浏览使用 `libs/dvd_scene`，经 `libs/render3d` 加载 glTF 模型并渲染书架。封套编辑、合成与超分由 `libs/cover_maker` 提供。

`libs/resources` 提供共享 Qt 资源，`libs/gui_utils` 提供图像与媒体工具。`libs/infra` 基于 Qt Core 提供路径、设置与日志。

## 应用启动

1. `Application` 初始化 Qt 资源与界面语言，解析启动参数。随后由 `settings::Paths` 准备运行目录，`settings::ensureDefaults` 补齐默认值，并初始化日志。
2. `DatabaseManager` 打开并初始化公共和私有 SQLite 数据库，随后应用主题。
3. 创建 `DesktopRuntime`、`MainWindow` 和 `LocalApiServer`，连接采集与界面事件。显示窗口并预热 DVD 场景及关系图的 QRhi 渲染。
4. 进入 Qt 事件循环后启动本地 API，并按设置延后启动 Collector、`llama-server`、封面超分服务和自动更新检查。

退出时先停止本地 API，暂停调度并保留未完成任务，再停止 Collector 和受管理的 `llama-server`。窗口和运行时在数据库连接释放前销毁。

## 桌面界面与功能入口

`MainWindow` 负责窗口、主题、导航栏、快捷键和对话框。Ctrl/Cmd+P 打开命令面板。

| 入口 | 主要页面/职责 |
| --- | --- |
| 作品展厅 | 以实体店货架的方式陈列随机抽取的作品封面。 |
| 平铺浏览 | `WorkPage`：作品浏览、条件检索、详情与编辑跳转。 |
| 女演员、男演员 | 列表、详情和编辑页面。 |
| 管理 | 作品录入、标签/片商/厂牌/系列管理、批处理、资料汇总、回收站。 |
| 库藏概览、最喜欢的女优、个人记录热力图、统计 | 库藏数量、个人偏好、个人记录和统计图表。 |
| 关系图 | `ForceDirectPage`：作品/人物关联浏览。 |
| DVD 浏览、剧照 | 拟物书架、作品详情和剧照预览弹窗。 |
| 采集任务 | `InboxPage`：采集队列状态与处理。 |
| 出身地分布、离线帮助 | 女演员出身地地图和随包文档 |
| 设置 | 主题、视频、快捷键、采集、NFO、翻译、数据库与备份。 |

`PageRegistry` 用 `PageDescriptor` 集中登记标题、工厂、命令面板入口和恢复限制。普通页面只需在工厂旁注册。实体路由仍由人物和引用仓储验证。新建作品与封面编辑器不写入布局。实际关闭时，`WorkspaceController` 立即移除缓存、选择注册和变更订阅，分屏移动保留原页面。

应用持有唯一的 `DesktopRuntime`，通过引用传给 `MainWindow`。测试和 Demo 显式持有运行时。

`PageRegistry::resolve` 判断路由格式和恢复资格，创建页面时再核对实体。作品编辑页用 `CoverSourceDraft` 区分已保存、手动编辑和待提交的采集来源。`WorkRepository::Update` 将资源修改与预期旧值分开。表单保存后，只有本次进程记录了写入摘要、内容仍匹配且无引用的受管图片才可自动清理。重启或记录淘汰后，来源不明的文件保留并告警。

`DesktopRuntime` 持有库藏共享的 `GraphManager`，负责监听数据库提交并连接图更新。窗口把该实例传给页面，页面拥有各自的图会话。图数据按需加载，与 QRhi 预热分开。退出时先停止采集，再依次释放页面、运行时和数据库连接。

`darkeye_services` 的公共头在 `include/services/<领域>`，实现位于 `src/<领域>`。`collection` 管理查询、编辑和维护，`capture` 管理同步和入库，`media` 管理图片和视频，`graph` 调度图更新，`external` 负责翻译、模型和软件更新。采集客户端和队列仍归 `crawler`。

`DataChangeNotifier` 在事件循环中合并已落地的修改。已初始化的页面按需刷新，关系图保留单个作品 ID 的增量更新。

## 数据、采集与本地 API

```text
浏览器扩展 / 本机工具
  │ HTTP 或经 Mosaic 转发
  ▼
LocalApiServer (127.0.0.1:56789)
  │ Qt 信号，经 CaptureCoordinator 入队
  ▼
CrawlerScheduler
  ├─↔ CollectorClient
  │      ↕ HTTP 请求 / JSON 响应
  │    Mosaic Bridge (127.0.0.1:56790)
  │      ↕ SSE 下发任务 / HTTP 回调
  │    Chrome / Firefox 扩展
  │
  └─→ 采集结果 ─→ CrawlerPersistenceService ─→ SQLite 公共库 + 图片资源
```

`LocalApiServer` 处理本地查重、采集提交和扩展通知。采集提交经 `CaptureCoordinator` 进入 `CrawlerScheduler`，由 `CollectorClient` 请求 Mosaic。查询结果返回队列，由 `CrawlerPersistenceService` 保存。本地查重直接访问公共库，通知由主窗口处理。

Mosaic 源码位于 `apps/mosaic`，发布时由打包脚本独立构建。监听端口、请求参数和响应见[采集 HTTP 接口](http-api.md)。

数据库由 `DatabaseManager` 管理公共和私有连接。领域仓储覆盖作品、人物、统计、引用和私有数据；
数据库模块同时提供事务、架构脚本、快照、维护、CSV 和 WebDAV 备份服务。运行数据路径全部由
`settings::Paths` 解析，标准模式使用系统用户数据目录，便携模式按 `portable.ini` 解析。详见[运行模式与数据目录](development.md#runtime-data)。

### 数据访问模型

C++ 版的业务代码采用 **Qt SQL + Repository + 服务层 + 短事务**。

- **Repository** 封装作品、人物、引用、私有数据等领域的查询与写入；页面和对话框优先调用其
  领域接口，不新增面向业务的裸 SQL 或通用数据库辅助函数。
- **服务层** 组织采集持久化、同步、批处理和维护等用例；当一个用例跨多个 Repository 时，服务层
  必须定义整个操作的成功、失败和一致性边界。
- **事务** 应尽量短，并覆盖一个原子业务写入。`Transaction` 在未提交时自动回滚；跨 Repository
  的原子操作应共享同一连接和同一事务，而不是依赖各 Repository 分别提交。
- **直接 Qt SQL** 仅用于数据库基础设施（建库/迁移、备份、恢复、维护）、封装 Repository 的内部，
  或确有必要的只读 Qt Model。新增 UI 业务代码不应直接构造 `QSqlQuery`。
- **线程与连接**：`QSqlDatabase` 连接不得跨线程使用。后台任务自行创建、使用并销毁其线程私有的
  `SqliteConnection`；主线程连接不交给工作线程。SQLite 的 WAL、外键约束和 busy timeout 由
  `SqliteConnection` 统一配置。

SQLite 在同一物理数据库上仍只允许一个写者。若运行指标确认存在写入争用，可增加按物理数据库划分、
仅串行化写入的局部协调器；读取保持并发且使用线程私有连接。不得以全局 FIFO 队列串行化所有数据库
任务，也不得把队列当作事务一致性的替代品。

`ReferenceBatchService` 在同一连接和短事务内删除、创建或更新分类与片商前缀。提交失败时回滚。仓储调用 `DatabaseChanges::record` 记录变更。多步写入用同一连接的 `Transaction` 包围，保存点成功时将变更交给外层事务，最外层提交成功才发送信号。单条自动提交语句在写入成功后记录。
`DataQualityRepository` 使用前向查询扫描资料，页面检查本地图片并显示问题。`SummaryQueryWidget` 使用只读资源查询绑定语言参数，`PersonalRecordManagementWidget` 保留 Qt 表模型的手动提交机制。

### 提交、资源与页面失效

- 普通连接和后台连接按数据库文件的规范路径匹配，连接私有的内存库按连接名隔离。改番号、人物合并和私库关联重建在公库连接上执行 ATTACH。对私库有实际影响时，`Transaction::recordAttached` 按附加文件单独累计变更，保存点随外层提交或丢弃。独立的公私库写入分别报告成功。
- `DataChangeSet` 分别合并作品和资源。无 ID 的作品或资源变更设置 `allWorks` 或 `allResources`，只覆盖同类 ID。系列变化同时标记 `ReferencesChanged` 和 `SeriesChanged`。片商、厂牌、男演员、标签和纯作品元数据不触发全图重建。女演员的新增、删除、合并及中日文姓名变更影响图，单独修改头像或锁定状态用 `ActressMetadataChanged`。混合表单写入可能保守刷新。
- 桌面按页面依赖订阅。作品编辑器按资源范围重读未修改的图片，书架刷新数据时重新检查封面版本。个人记录表保留逐行手动提交，按同一 SQLite 连接提交前后的 `total_changes()` 差值识别部分写入。外部变化不覆盖已修改的行，保存或撤销后重读。关闭页面时解除订阅。
- 自动采集先提交资料，再下载到独立文件。首选封面名已占用时使用新文件名，更新数据库失败则清理本次下载。备用封面先在事务中校验和更新路径，再备份旧图、写入并原子替换，提交失败尝试还原。公共快照先暂存资源并备份旧文件，恢复数据库失败时逆序还原。公库恢复成功使全部作品和资源失效。SQLite 事务不能消除文件替换与提交间的崩溃窗口。

### 作品编辑与图片恢复

作品编辑页将原封面、备用封面和剧照的修改意图交给 `saveWorkEdit`。服务先导入新文件，再调用 `WorkRepository::insertComplete` 或 `updateComplete` 提交作品、关联和封面来源。相同番号的目标文件已存在时使用独立文件名。已提交的编辑可以附带旧文件清理警告。

公共快照还原和自制封面保存会在公共数据库旁的 `.darkeye-op-*` 目录保留操作期间需要的暂存文件及 `operation.json`。设置中的图片一致性检查只读列出缺失文件、未找到引用的图片和待核对操作。遇到中断时保留内容不明确的备份。关系图工作线程使用 `SqliteConnection` 的只读连接。

## 关系图

- `libs/graph` 仅依赖 Qt Core，维护图存储、逻辑邻域、筛选和视图差量。定向边、成员边、中心节点和小集合展开阈值由调用者配置。
- `libs/database` 中的 `GraphRepository` 将公共库的作品、人物、系列和笔记引用投影为图，提供私库收藏和节点图片查询。
- `libs/services` 中的 `GraphManager` 合并请求，用线程池和独立连接在读事务中生成全量图或作品补丁。每个实例同时只运行一个任务。新全量请求使旧结果失效，运行期间新增的作品 ID 留到下一批。读事务成功结束后才应用整图或整批补丁。增量保留无关临时编辑，全量清除临时编辑。
- 当前 generation 失败时保留旧图和失败范围，发出 `loadFailed`。失败本身不触发重试，下一次有效请求合并失败 ID，失败的全量请求仍按全量恢复。运行中已到达的新请求也能触发恢复。过时任务的结果和错误均丢弃。
- `isInitialized()` 表示已有成功图，`isStale()` 表示有已知刷新尚未完成，包含排队、加载和失败等待。最后一个待处理批次成功后清除 `lastError()`。图页显示失败提示，可点击重试发起全量刷新。
- `libs/graph_view` 的 `GraphViewWidget` 读取图存储并维护视图会话。`ForceDirectPage` 提供关系样式、预览图片和刷新连接。物理模拟、四叉树和 QRhi 渲染留在视图层。渲染层使用 `msdfgen` 与 FreeType 生成文字图集，并由 Qt 的图形运行时部署所需 DLL。

`DataChangeNotifier` 按公库和私库文件识别同一库藏的写入，在所属线程合并事件。`changed` 通知页面，`pagesUpdated` 表示本轮同步订阅者已执行。`pagesUpdated` 不等待异步查询或绘制完成。桌面通过 `connectGraph` 将合并后的变化交给图调度器。成功应用的图变更由 `graphChanged` 发布，收藏和图片可以通过 `presentationChanged` 单独刷新显示。异步列表只在当前请求的结果就绪后通知选择变化。

## 工作区路由与生命周期 { #workspace-routing }

`MainWindow` 使用 MyADS `WorkspaceWidget`。

`PageRegistry` 创建页面时注册 `SelectionProvider` 和 `SelectionConsumer`。消费者指定通道、应用回调、刷新条件及可选的就绪检查。`pagesUpdated` 表示同步订阅已执行，异步页面在结果生效后再发布选择。`WorkspaceContext` 分别跟踪关系图和时间轴的来源，按需读取 `WorkspaceSelection`。单个实体、筛选集合、显式集合、无选择和返回动画期间保留上次选择有独立语义。DVD 聚焦只改变跟随切换的人物详情，独立详情页保留自己的选择。

`WorkspaceController` 按内容 ID 缓存 `QPointer`，管理导航历史、系统预设、命名工作区和延迟保存。已有标签直接激活，新标签在活动窗格打开，活动窗格为侧栏时使用根窗格。
路由形式示例：

| 路由 | 页面 |
| --- | --- |
| home / mutiwork / shelf | 作品展厅、平铺浏览和 DVD 浏览 |
| actress / actor | 女演员和男演员 |
| chart | 统计图表 |
| library_overview / top_actresses / record_heatmap | 库藏概览、最喜欢的女优、个人记录热力图，均可独立打开和停靠 |
| inbox / av | 采集任务和暗黑界知识库 |
| actress_birthplace / help | 出身地分布、离线帮助 |
| actress_detail/ID | 独立女优详情 |
| actor_works/ID | 在 DVD 浏览筛选男优的作品 |
| work_detail/ID / work_edit/ID | 在 3D 书架定位作品 / 独立作品编辑 |
| modify_actress/ID / modify_actor/ID | 独立人物编辑 |
| local_graph | 随焦点和筛选更新的动态关系图 |
| timeline / work_filters | 作品时间轴和作品过滤器 |
| tag/ID | 标签作品视图 |
| maker/ID / label/ID / series/ID / director/ENCODED_NAME | 在 DVD 浏览筛选作品 |
| search/ENCODED_QUERY | 完整搜索结果，支持继续加载 |
| manage_* | 拆分后的管理功能 |

PaneWidget::contentClosed 只在实际关闭成功后发出，经 WorkspaceWidget 转发。
控制器立即移除该内容的缓存和数据订阅，避免在 `deleteLater()` 执行前复用待销毁的页面。
移动和分屏保留页面。恢复布局时，只有从新布局中移除的内容才会收到关闭通知。

持久化恢复使用实体 ID，不保存编辑器未提交的表单。列表筛选状态随打开的页面实例保留；重启恢复布局时，列表重新加载默认筛选。

工作区布局与可恢复的标签描述保存在用户数据目录的 `workspace-v2.json`。

## 发布边界

CMake Install 部署桌面程序、Qt 和其他运行依赖，并安装 `config/`、知识库种子 `avwiki/` 和离线文档 `docs/`。打包时以此布局为基础，便携包另带 `portable.ini`。开发数据留在用户数据目录。

`tools/package.py` 基于安装布局生成 Windows x64 的 7z / EXE、macOS arm64 的 ZIP / DMG，以及各平台的自动更新包和 `latest.json`。Mosaic 独立构建后随主程序部署。见[开发、构建与发布](development.md#packaging-options)。
