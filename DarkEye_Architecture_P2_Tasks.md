# DarkEye 架构精修任务书 · P2

> 执行对象：Codex（仓库内代码修改、构建与测试）  
> 仓库：https://github.com/gty5678/darkeye  
> 原始审查基准：`main` / `4d5ea5c5e183e19d23094a62eef56257992dd134`  
> 执行基准：P1 任务完成后的最新实际代码；若 P1 尚未合并，先确认其状态，避免冲突。  
> 目标：降低新增页面、跨面板联动、服务扩展和运行时装配的维护成本，不改变现有功能体验。

## 0. 总体执行约定

P2 是针对扩展性的局部精修，不是另一次大规模架构重构。当前 17 个生产模块的边界总体合理，应继续保持。先核对分支、工作树、远程 HEAD、P1 改动及现有测试基线；已有实现满足要求时直接记录证据，不重复实现。

```bash
git status --short --branch
git rev-parse HEAD
git log -5 --oneline
git ls-remote origin refs/heads/main
cmake --list-presets
ctest --list-presets
```

### 全局约束

- 保持 C++20、Qt Widgets、Qt SQL、QRhi、MyADS、现有静态库和依赖方向；不新建无实际必要的 CMake 库，不引入插件框架、DI 容器、全局服务定位器或通用事件总线。
- 保持所有现有路由字符串、实体重定向、命令名称、快捷键、默认布局、命名工作区、`workspace-v2.json` 格式与未保存编辑保护。禁止为了抽象而改变交互行为。
- 保持 `Transaction`、`DatabaseChanges`、`DataChangeNotifier` 的提交语义及 GraphManager 的异步增量、失败恢复能力；不回退 P1 的服务和资源边界。
- 不通过重命名或移动文件掩盖职责耦合。优先提取已有重复模式；不预先实现不存在的功能或复杂通用框架。
- 改造应可增量测试。使用临时库和模拟服务，不写入用户真实库；保留原有断言、原生后端和失败记录，不放宽测试。
- 不覆盖用户未提交改动；除非用户明确要求，不自动提交或推送。

### 执行顺序

| 编号 | 任务 | 优先级 | 依赖 |
| --- | --- | --- | --- |
| P2-01 | 完善页面注册描述 | P2 | 基线 |
| P2-02 | 工作区联动消费者注册机制 | P2 | P2-01，复用注册边界 |
| P2-03 | Services 内部按业务领域归类 | P2 | P1 服务稳定后 |
| P2-04 | 应用级 GraphManager 所有权 | P2 | P2-02 联动稳定后 |

原则上先做 P2-01、P2-02，再完成 P2-04 的生命周期调整；P2-03 属于低风险结构整理，可最后单独实施，以避免大量路径改动干扰前面的行为修改。允许按实际依赖调整顺序，每项单独验收。

## P2-01 · 完善页面注册描述

### 问题与证据

现有 `PageRegistry` 已承担页面工厂、标题、命令目录、路由和实体重定向；`WorkspaceController` 负责导航、页面缓存、历史、布局持久化和具体页面接线。这次重构是正确的，但 `PageRegistry.h` 仍有大量具体页面类型的创建信号，页面增加后可能需要在多个中心类中重复补注册信息和生命周期接线。

重点阅读：

- `apps/desktop/PageRegistry.{h,cpp}`
- `apps/desktop/PageRoutes.h`、`WorkspaceCommands.h`
- `apps/desktop/WorkspaceController.{h,cpp}`、`WorkspaceSelection.{h,cpp}`
- `apps/desktop/MainWindow.cpp`、MyADS 内容创建/关闭/恢复接口
- `tests/integration/MainWindowSmokeTest.cpp`、`DesktopRuntimeTest.cpp`

### 目标

形成一个轻量页面描述机制，让相同路由的标题、创建、命令展示、可恢复性和可选能力尽量集中定义。新增普通页面时，不再重复修改多个无关中心类。复杂业务导航仍由 WorkspaceController 处理。

### 实施要求

1. 盘点静态路由、参数化实体路由、独立/跟随详情、动态筛选页、不可恢复编辑器、侧栏页面及命令入口，记录目前各自的创建、关闭和恢复语义。
2. 基于现有 `m_factories`、`m_routeTitles` 等结构逐步合并重复元数据。可以使用类似下方的轻量描述（示意，实际接口按仓库风格调整）：

```cpp
struct PageDescriptor {
    QString route;
    QString title;
    PageFactory factory;
    bool restorable;
    // Only existing, exercised capabilities should be included.
};
```

   如需要参数化路由，可复用现有解析器或描述匹配规则；不要为此另造通用 URL 路由框架。翻译必须仍能正确提取、切换与显示。
3. 将真正重复的页面能力接线移动至注册边界（选择来源、变更订阅、恢复约束等），尽量减少与具体类型耦合的创建信号。具有独特交互行为的页面允许保留显式信号，不强行使用空泛 `QVariant`、字符串反射或全局广播。
4. `WorkspaceController` 继续管理路由导航策略、已有标签复用、活动窗格、历史、关闭确认、布局恢复与实体重定向。不要把整个控制器变成 Registry，也不要再次机械拆分控制器。
5. 页面移动、分屏不得误判为关闭；实际关闭后立即移除缓存和订阅；`deleteLater()` 前不得复用待销毁页面。独立详情不能随主书架焦点意外变化。不可恢复页继续不可恢复。
6. 为未来 P2-02 的选择消费者预留明确的注册点，但只增加当前使用的能力字段。

### 验收标准

- 所有当前生产路由的创建、标题、命令可见性、恢复规则不变；重复描述有明确归属。
- 至少用一个现有普通页面验证，添加/修改它的静态注册不需要改动不相关控制器逻辑。
- 覆盖参数化路由、旧 ID 重定向、已删除实体、查询失败、非法路由、同路由重复打开、活动窗格新建、关闭后重开。
- 覆盖命名工作区、布局恢复、不可恢复页面、未保存关闭否决、分屏移动和退订。
- 新抽象有实际调用方；如某项无法减少重复且增加复杂度，应保留原实现并在结果说明，而不是硬迁移。

## P2-02 · 工作区联动消费者注册机制

### 问题与证据

`WorkspaceContext` 已通过 `SelectionProvider` 与 `WorkspaceSelection` 抽象来源页面，避免集中进行来源类型判断。最新源码仍直接持有 `m_localGraphPage`、`m_timelinePage`，分别保存来源与更新逻辑。未来分析面板需要随同一业务选择联动时，可能再次产生大量专用成员和判断。

重点阅读：

- `apps/desktop/WorkspaceContext.{h,cpp}`、`WorkspaceSelection.{h,cpp}`
- `apps/desktop/PageRegistry.cpp`、`WorkspaceController.cpp`、`DataChangeNotifier.cpp`
- `libs/ui/pages/ForceDirectPage.cpp`、`libs/ui/components/ActressWorkTimeline` 相关实现
- 作品列表、DVD 书架、人物页面、出身地地图的现有选择适配器
- `tests/integration/MainWindowSmokeTest.cpp`、`DesktopRuntimeTest.cpp`、`GraphPageRenderingTest.cpp`

### 目标

让工作区联动的来源与消费者都通过明确契约注册；关系图和时间轴作为首批真实消费者。保留现有两个通道的独立语义，为雷达图、热力图、地域地图、统计面板等未来消费者提供扩展基础。本任务不新增这些面板的业务功能，也不改变其当前独立性。

### 实施要求

1. 先绘制当前选择流：来源、选择类型、Graph/Timeline 通道、焦点更新、恢复策略、数据变更触发、消费者导航回写。保留 `WorkspaceSelection` 对单对象、过滤集合、显式集合、空集合、无选择及动画期间保留上次选择的区别。
2. 在 desktop/workspace 边界设计轻量消费者注册契约，至少包含接收者生命周期、支持的选择通道/类型、应用选择回调和必要的刷新条件；通过 `QPointer`、QObject 连接上下文或同等机制防止悬空访问。
3. 将现有关系图和时间轴接入该契约。`WorkspaceContext` 负责选择来源、焦点与恢复策略、转发和退订；查询/业务投影及显示适配可保留在各自适配器中。保留图到 DVD 导航的防重入机制，不把业务 SQL 或 Qt Widgets 依赖引入通用 graph、render3d、MyADS。
4. 不能用单个全局选中项替代现有通道规则。继续支持独立来源、切换到消费者时保留最近有效来源、恢复布局时寻找正确来源、显式空集合不扩为全库、动画期间保留语义、独立人物详情不跟随 DVD 焦点。
5. 处理页面关闭/重开、移动/分屏、工作区恢复、异步结果乱序及数据提交后的重新计算。避免因通知和焦点变化同轮到达而无限循环或重复昂贵查询；`pagesUpdated` 只代表同步通知执行，不当作异步完成屏障。
6. 用一个模拟/测试消费者验证新消费者可以注册和解绑，且不需要修改 WorkspaceContext 的具体页面类型分派。不要为了证明通用性额外开发用户未要求的真实图表功能。保持现有单实例路由行为，不顺带引入多实例页面功能。

### 验收标准

| 场景 | 预期 |
| --- | --- |
| 作品列表过滤后选中图/时间轴 | 使用正确的已应用筛选集合 |
| DVD 展开、折叠及返回动画 | 邻域/关联人物语义与改造前一致 |
| 人物、地图、独立详情 | 各通道按原规则跟随或保持原来源 |
| 显式空集合、无选择、保留 | 三类语义正确，不意外全库查询 |
| 切换焦点、分屏、恢复布局 | 找到正确来源，保留两个通道独立性 |
| 关闭来源或消费者、立即重开 | 无悬空引用、无已关闭页面回调 |
| 异步结果逆序 | 过时结果不覆盖当前选择 |
| 数据提交及图到 DVD 导航 | 更新范围正确，不发生递归导航 |
| 注册模拟消费者 | 无需增加具体消费者类型分派，且可独立退订 |

不要求所有逻辑抽象为一个通用管线；如果现有 Graph/Timeline 策略存在实质不同，可保留专门的适配策略。目标是阻止中心类随着消费者数量线性膨胀，而不是消除所有业务差异。

## P2-03 · Services 内部按业务领域归类

### 问题与证据

`libs/services` 目前承载采集、同步、图调度、资源、翻译、视频、维护等多种业务能力。部分文件放在 `src/`、`src/services/`、`include/services/`、crawler 相关目录等不同位置，随着业务增加，定位代码与理解归属的成本上升。

重点阅读 `libs/services/CMakeLists.txt`、整个 `libs/services` 文件树、各服务调用点与架构约束脚本，并纳入 P1 新增的服务。先以实际文件为准，不凭任务书虚构目录或类。

### 目标

在同一个 CMake target 内建立更明确的领域目录结构，保持 include、命名、测试和编译配置的一致性。建议分类如下，允许根据实际源码合并过小类别：

```text
libs/services/
    collection/   # 作品查询、编辑、库藏维护
    capture/      # 采集、清洗、同步、入库
    media/        # 封面、资源存储、图片下载、视频管理
    analytics/    # 已存在的分析查询与计算（若确有独立实现）
    graph/        # GraphManager 等应用级图服务
    external/     # 翻译、LLM 与外部服务
```

该结构仅表示业务分类；应结合当前 `include/` 和 `src/` 布局落地，例如分别采用 `include/services/<area>/` 与 `src/<area>/`。不强制每个建议目录都存在，不迁移本来属于 database、graph、bridge 等其他模块的职责。

### 实施要求

1. 生成实际文件归类表，说明跨领域服务的主要所有者；保留已有合理的 crawler 等子域组织，避免重复分类层级。
2. 优先处理归属清楚的文件。使用可追踪的移动操作（如 `git mv`），同步 CMake 源文件列表、include 引用、AUTOMOC/AUTOUIC、测试和 demo 引用。
3. 路径整理与行为修改分离。本项原则上只做移动、include 修正及必要的构建/文档更新，不顺带修改业务算法、接口语义或类名称。
4. 不增加 CMake target，不建立循环依赖，不将 `graph` 的 Qt SQL 独立性破坏。检查 `CheckArchitecture.cmake` 在新路径下仍能拦截旧违规方式，必要时更新覆盖路径并用负例验证。
5. 核对公共头文件路径是否存在明确的外部消费者；如果有，遵循现有兼容政策，避免为不存在的 API 客户端批量添加兼容转发头。不保留长期无用的重复目录。

### 验收标准

- 交付原路径 → 新路径映射，主要服务可按业务职责定位。
- 17 个生产目标和主要 CMake 依赖关系保持不变；无新增空模块、反向依赖或多余抽象。
- 重新配置、完整构建及架构检查通过；可用 demo 和相关服务测试通过。
- 旧路径无残留生产引用，文档及测试路径正确。若某一目录调整不产生实际维护收益，可原样保留并说明理由。

## P2-04 · 应用级 GraphManager 所有权

### 问题与证据

`DesktopRuntime` 当前已经拥有 `DataChangeNotifier` 和 `CaptureCoordinator`，而 `MainWindow.h` 仍持有 `std::unique_ptr<graph::GraphManager> m_graphManager`。GraphManager 的实际职责是应用级派生图数据的加载、缓存、增量更新和失败恢复，不是窗口渲染本身。

重点阅读：

- `apps/desktop/CaptureCoordinator.{h,cpp}`（审查基准中 `DesktopRuntime` 定义位于 `CaptureCoordinator.h`）
- `apps/desktop/Application.{h,cpp}`、`MainWindow.{h,cpp}`
- `apps/desktop/DataChangeNotifier.{h,cpp}`、`PageRegistry`、`WorkspaceController`、`WorkspaceContext`
- `libs/services/include/services/GraphManager.h`、`libs/services/src/GraphManager.cpp`
- `tests/integration/DesktopRuntimeTest.cpp`、`GraphSchemaTest.cpp`、`MainWindowSmokeTest.cpp`

### 目标

由 DesktopRuntime 持有应用级 GraphManager，窗口和页面通过明确依赖访问共享实例。图数据与窗口生命周期解耦，图视图仍属于页面。不强制实现 headless CLI、多窗口或新的 HTTP 接口。

### 实施要求

1. 梳理 GraphManager 创建、初始化、通知连接、手动刷新、页面引用、销毁及测试夹具构造流程。核实 GraphManager 只应拥有一个生产实例/库藏上下文，避免迁移后运行时和窗口分别创建实例。
2. 将生产 GraphManager 所有权移动至 `DesktopRuntime`。若 runtime 目前与 CaptureCoordinator 共用头文件，允许在现有 desktop target 内拆出独立 `DesktopRuntime.{h,cpp}`（仅当有助于明确装配、头文件依赖与生命周期）。不新建库。
3. 由 runtime 负责连接 `DataChangeNotifier::connectGraph`，确保提交变化在无窗口状态也能更新图模型且只连接一次。窗口及 Registry 通过构造注入或明确访问器获取非拥有引用；不引入全局单例或 service locator。
4. 保持原有启动时序：图数据初始化和 QRhi 图形预热是不同职责。不要仅因所有权迁移而强制启动时立即加载全图或初始化图形上下文；现有惰性加载和手动刷新行为应保持。无窗口场景需要图数据时可显式触发加载。
5. 处理 `MainWindow` 当前允许可选 runtime 的测试/兼容构造方式：统一所有权路径，必要时为夹具构建显式 runtime。若保留窗口私有 fallback runtime，明确它不是第二个生产图实例，并确保销毁顺序正确。
6. 保证退出时先阻断新采集任务和必要的通知，再销毁页面及其图会话、runtime 和数据库连接；沿用异步工作只持连接参数/结果、watcher 隔离交付的设计。若后台任务尚未结束，明确安全释放与等待策略，不能让后台访问已释放 Qt 对象或数据库连接。
7. 保持 GraphManager 的 `isInitialized`、`isStale`、`lastError`、generation、失败范围恢复和 `presentationChanged` / `graphChanged` 区分，不改变图编辑临时状态的既有语义。

### 验收标准

- 生产 GraphManager 的所有权位于 runtime，窗口及页面使用同一实例；通知接线无重复。
- 使用不创建 MainWindow 的 runtime 测试：显式初始化图、写入作品、等待已提交通知、检查图补丁及失败恢复。
- 覆盖窗口创建/销毁、重复打开图页、页面关闭后重开、任务排队中退出和异步完成时销毁，确认无悬空访问、重复通知及异常连接释放。
- 图和 DVD 的原生渲染预热、图页手动刷新、工作区联动及启动退出行为无新增回归。
- 不添加未被本轮使用的多窗口管理器、headless API 或新进程。

## 5. 统一测试与最终交付

按实际存在的 CMake/CTest 预设执行。候选测试范围如下，需根据 `ctest -N` 与当前仓库测试名核对：

```bash
ctest --preset <supported-test-preset> --output-on-failure -R 'architecture|desktop_runtime|ui_smoke|myads|graph|work_page|person_page|shelf_page|startup'
ctest --preset <supported-test-preset> --output-on-failure
git diff --check
```

除功能回归外，检查依赖图、所有权路径、页面注册与关闭路径，确认未增加架构复杂度。至少在实际可用的受支持平台构建和测试；没有 Windows 或 macOS 环境时如实标记未验证，不以模拟或旧结果替代。若 P1 已留下失败基线，应保持原始记录并区分新增失败。

完成后新增 `DarkEye_Architecture_P2_Results.md`，包括：

- 四项任务逐项完成状态（完成 / 部分完成 / 阻塞 / 已满足）及关键代码位置。
- 页面描述与注册契约、消费者/来源的流向、GraphManager 所有权和销毁顺序。
- Services 文件迁移清单及 CMake target 依赖前后对照。
- 各阶段实际构建/测试命令、运行平台、总数、失败及跳过项；注明复跑和未验证风险。
- 是否保留某些专用实现、原因与折中；新增抽象必须有真实使用场景。
- 更新 `docs/zh/architecture.md` 等受影响架构文档，必要时同步其他语言版本。

### 停止条件

四项任务达到验收目标后停止。保持现有产品功能、默认布局和架构模块数；不额外增加统计面板、改造 DVD 场景、全面重写 MyADS、扩展本地 HTTP API 或引入 AI 操作层。发现其他问题仅记录，不扩大本轮范围。
