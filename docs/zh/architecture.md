# DarkEye C++ 架构

## 技术栈

| 类别 | 当前实现 |
| --- | --- |
| 语言与构建 | C++20、CMake 3.25+、Ninja、MSVC 2022、vcpkg manifest |
| GUI | Qt 6.12.0：Widgets、QRhi、Qt SQL |
| 数据 | SQLite 公共库与私有库，基于 Qt SQL 访问 |
| 本地通信 | Qt HttpServer，默认仅监听 `127.0.0.1:56789` |
| 外部采集 | 可选 Collector 进程与 HTTP JSON 客户端，默认端口 56790 |
| 关系图 | 自有图存储/会话、力导向仿真、QRhi 渲染、MSDF 字体图集 |
| 发布 | CMake install、Qt 部署脚本、vcpkg 运行时依赖收集 |

## 分层与依赖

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

`libs/darkeye_ui` 是可复用的设计系统；`libs/ui` 负责 DarkEye 的业务页面。
`libs/graph` 不依赖渲染器，`libs/graph_view` 将图会话适配到 Qt 图形视图，便于单独测试
图数据和渲染逻辑。

## 应用启动

`apps/desktop/main.cpp` 创建 `darkeye::Application`。应用构造和运行流程如下：

1. `settings::Paths` 创建运行所需目录，`settings::ensureDefaults` 补齐默认设置。
2. `DatabaseManager` 打开并初始化公共、私有 SQLite 数据库。
3. `ThemeService` 读取并应用主题；随后创建 `MainWindow`、`LocalApiServer` 和可选的 `ManagedCollector`。
4. 接受首次使用协议后，显示主窗口并预热 `ForceViewRhiWidget` 的图形渲染器。
5. Qt 事件循环启动后，本地 API 监听 `127.0.0.1:56789`；应用按设置启动 Collector、检查更新，以及可选的本地 `llama-server`。

程序退出时会停止本地 API、Collector 和受管理的 `llama-server`，再关闭日志服务。

## 桌面界面与功能入口

`MainWindow` 使用可分屏的工作区管理标签，按需创建页面。Ctrl/Cmd+P 打开命令面板。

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
| 设置 | 主题、视频、快捷键、采集、NFO、翻译、数据库与备份。 |

页面之间通过 Qt 信号传递“打开详情”“编辑”“数据已修改”等事件。主窗口集中处理导航、
历史记录、主题切换及跨页面刷新，页面不直接依赖其他页面的实现。

## 数据、采集与本地 API

```text
浏览器扩展 / 本机工具
          │ HTTP（127.0.0.1:56789）
          ▼
LocalApiServer ── Qt 信号 ──► MainWindow / CrawlerScheduler
                                      │
                                      ▼
                       CollectorClient（可选，127.0.0.1:56790）
                                      │ JSON
                                      ▼
                       CrawlerPersistenceService ──► SQLite 与图片资源
```

`LocalApiServer` 提供本地查重、采集提交和扩展通知。`CrawlerScheduler` 负责排队、暂停、取消及处理执行结果。
`CollectorClient` 按配置调用外部信息补充器，默认使用独立运行的 Mosaic Bridge。Mosaic 源码位于仓库的 `apps/mosaic`，发布打包时独立编译，再将可执行文件装入 DarkEye。
请求参数、响应和端口见[采集 HTTP 接口](http-api.md)。

数据库由 `DatabaseManager` 管理公共和私有连接。领域仓储覆盖作品、人物、统计、引用和私有数据；
数据库模块同时提供事务、架构脚本、快照、维护、CSV 和 WebDAV 备份服务。运行数据路径全部由
`settings::Paths` 解析，标准模式使用系统用户数据目录，便携模式按 `portable.ini` 解析。见[数据目录](security.md)。 参见[数据库导读](SCHEMA.md)。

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

## 关系图

关系图由两层组成：

- `libs/graph`：读取数据、维护图存储、仓储和视图会话，负责全图、中心节点邻域和筛选条件。
- `libs/graph_view`：力导向物理、四叉树、节点/边渲染、图片覆盖和 QRhi 小部件。

`GraphViewWidget` 接收 `GraphManager` 与 `GraphViewSession` 的数据，可展示全图、中心节点邻域、
收藏筛选或测试图。渲染层使用 `msdfgen` 与 FreeType 生成文字图集，并由 Qt 的图形运行时部署所需 DLL。

## 工作区路由与生命周期 { #workspace-routing }

`MainWindow` 使用 MyADS `WorkspaceWidget`。

`MainWindow::ensurePage` 按路由缓存 QPointer；`navigateTo` 将页面放入活动窗格或定位已有内容。
路由形式示例：

| 路由 | 页面 |
| --- | --- |
| home / mutiwork / shelf | 作品展厅、平铺浏览和 DVD 浏览 |
| actress / actor | 女演员和男演员 |
| chart | 统计图表 |
| library_overview / top_actresses / record_heatmap | 库藏概览、最喜欢的女优、个人记录热力图，均可独立打开和停靠 |
| inbox / av | 采集任务和暗黑界知识库 |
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
主窗口立即移除缓存，避免在 deleteLater 执行前重新打开并复用待销毁页面。
移动、分屏、布局恢复不会发出此关闭信号。

持久化恢复使用实体 ID，不保存编辑器未提交的表单。列表筛选状态随打开的页面实例保留；重启恢复布局时，列表重新加载默认筛选。

## 发布边界

CMake Install 部署桌面程序、运行依赖以及 `config/` 和 `avwiki/`，不附带开发数据或生成便携标记。
Windows 下构建后会使用 `windeployqt` 部署开发运行所需的 Qt 文件；`cmake --install` 还会收集
msdfgen、FreeType 等运行时依赖。具体命令和预设见[开发准备](development.md)。
