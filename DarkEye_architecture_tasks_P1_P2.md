# DarkEye 架构优化实施任务书

## 0. 基线、目标与执行规则

- 仓库：`https://github.com/gty5678/darkeye.git`
- 审查基线：`main` / `3275e936ffae0bd376693c19b8ac31f131e31edd`（2026-12-14，项目版本 1.3.1）。
- 技术栈：C++20、Qt 6.12.0+、CMake、SQLite；现有支持平台为 Windows x64、macOS ARM64。
- 本轮仅处理上次整体架构审查优先级最高的四项任务：Graph 业务解耦、Graph 异步刷新、事务后变更通知、工作区统一选择语义。
- 本文是静态审查后的实施规格，不代表已确认运行时缺陷或已经修改代码。实施前读取当前 HEAD、`git status`、相关源码和现有测试。如果 HEAD 已更新，先核对各项是否已经完成，以最新代码为准，不回退、不重复实现。
- 保持现有产品功能、默认工作区、路由、布局文件、数据库 Schema、外部服务协议及用户数据兼容性。除非有直接证据证明必要，不新增数据库迁移、第三方依赖、线程框架或新的公共 API 协议。
- 优先复用 Qt 信号槽、现有线程池、Repository、Service 和测试基础设施。不要引入通用事件总线、DI 容器、完整 CQRS/DDD 或不必要的接口层。
- 保留现有未提交修改；不要覆盖用户工作。不进行与本任务无关的 UI、格式化或命名重构。
- 任务按顺序实施，每项形成可独立验证的变更。修改相应 CMake、架构约束和测试。测试不能运行时明确记录原因，不得将静态检查冒充测试通过。

| ID | 优先级 | 任务 | 主要目标 |
|---|---|---|---|
| T1 | P1 | 分离通用 Graph 与 DarkEye 业务数据投影 | 消除 Schema 隐性耦合 |
| T2 | P1 | 统一全量及增量 Graph 异步刷新 | 避免主线程阻塞、过期快照覆盖 |
| T3 | P1 | 数据变更通知收敛到业务事务边界 | 保证多个写入入口的数据一致性 |
| T4 | P2 | 建立类型化 Workspace Selection | 降低跨面板组合复杂度 |

推荐顺序：**T1 → T2 → T3 → T4**。T1 确定 Graph 边界，T2 确定刷新契约，T3 接入统一变更，T4 消费稳定的上下文与刷新信号。

---

## T1 · P1：分离通用 Graph 与 DarkEye 业务数据投影

### 1.1 已观察到的问题

`libs/graph/CMakeLists.txt` 的 `darkeye::graph` 仅公开依赖 Qt Core、Qt SQL，表面上属于独立组件；但 `GraphRepository` 直接访问 DarkEye 的 `work`、`actress`、`actress_name`、`series`、`work_actress_relation` 等表，负责软删除过滤、名称选择、系列中心和笔记引用等业务语义。`GraphManager` 还持有数据库连接信息，负责业务图的加载、刷新和图节点图像路径查询。

因此，当前的通用组件检查无法识别这种 Schema 耦合；修改数据库结构可能导致 Graph 模块失效而没有显式模块依赖变化。

### 1.2 主要审查入口

- `libs/graph/CMakeLists.txt`
- `libs/graph/include/graph/GraphRepository.h`
- `libs/graph/src/GraphRepository.cpp`
- `libs/graph/include/graph/GraphManager.h`、`libs/graph/src/GraphManager.cpp`
- `libs/graph/` 内 GraphStore、节点/边、子图计算、GraphViewSession（实际位置以最新 HEAD 为准）
- `libs/graph_view/CMakeLists.txt` 及对 GraphManager、GraphStore 的实际引用
- `libs/database/CMakeLists.txt`、`libs/services/CMakeLists.txt`
- `apps/desktop/MainWindow.cpp`、`PageRegistry.cpp`、`WorkspaceController.cpp`
- `tests/support/Architecture.cmake`、`tests/support/CheckArchitecture.cmake`

### 1.3 目标依赖方向

以下为目标职责示意，名称并非强制重命名；优先保留现有 `darkeye::graph` 目标作为通用核心。

```text
graph_view ────────────────> graph (通用模型/算法)
                                  ^
                                  |
业务图投影/运行时 ─────────────────┘
        |
        └──────────────────> database / 业务 Repository

desktop_ui / business_ui ───> 业务图投影/运行时 + graph_view
```

### 1.4 实施要求

- 盘点 graph 内的通用能力和业务能力，检查 graph_view 公开头文件、demo、测试对业务类型的依赖，不只看 CMake。
- 将图存储、通用节点/边、通用子图及关系计算保留在 graph。凡是依赖 DarkEye 表结构、作品/人物 ID 编码规则、收藏、封面路径、笔记引用语法或系列语义的逻辑，按实际用途划归业务投影侧；不要把业务规则迁入渲染器。
- 将 `GraphRepository` 及业务性 GraphManager 职责移出通用 graph。可优先在现有 database/services 中落位：SQL 投影归 database 或专用业务投影实现，运行时编排归 services；必要时增加一个窄职责目标，但不要为改目录而拆库。可沿用类名，避免大面积 API 变动。
- 若直接将 SQL 投影放入 database，会使 database 依赖通用 graph；应确保 graph 不反向依赖 database，且不会产生环。若采用独立业务投影目标，同样保持单向依赖。
- `graph_view` 应只消费通用图数据/会话以及通用展示输入。若现有视图直接查询收藏或图片文件，改由业务侧提供映射/回调或通用展示数据；不要以 `void*`、字符串服务定位器等方式隐藏业务耦合。
- 若无其他合理的通用 SQL 用例，移除 graph 的 Qt SQL 依赖；保留 Qt Core 等必要依赖。CMake 明确声明实际直接依赖，区分 PUBLIC/PRIVATE。
- 保留全量与增量图构建的既有业务语义：作品、人物、系列、引用、软删除/恢复、收藏、图片解析，以及运行时临时图编辑行为。不要借此改变图的节点/边 ID、渲染外观或关系定义。
- 同步更新架构检查：禁止通用 graph/graph_view 直接包含业务 Repository、业务投影头文件或直接访问 DarkEye SQL。将业务投影目标加入架构依赖检查（如新增目标），不要通过扩大豁免范围让检查通过。

### 1.5 验收标准

- [ ] 通用 graph 可在没有 DarkEye 数据库、SQLite Schema 和业务 Service 的情况下编译并运行纯图测试；`graph_view` demo 可使用合成图数据。
- [ ] 生产模块依赖无循环；graph/graph_view 不依赖业务投影层；通用 graph 不再包含 DarkEye 表查询。
- [ ] 用现有 SQLite fixture 对比重构前后的全量图节点/边集合和增量更新结果，包含软删除、恢复、系列变化、笔记引用及人物名称；排序不重要时按集合比较。
- [ ] 收藏标记、节点图片、局部图与既有交互保持一致。
- [ ] 更新相应架构测试与 Graph 测试；相关 CMake 配置、编译及 CTest 可验证。

**本项不负责** 改写力导向算法、渲染架构或关系图视觉设计；异步刷新统一由 T2 完成。

---

## T2 · P1：统一全量及增量 Graph 异步刷新

### 2.1 已观察到的问题

在基线 `apps/desktop/WorkspaceController.cpp` 约 130–142 行，`pagesUpdated` 回调根据 `DataChangeSet::fullGraph()` 同步调用 `GraphManager::refresh()` 或 `initialize()`；只有明确 work ID 的更新使用 `scheduleRefreshWork()`。

`libs/graph/src/GraphManager.cpp` 约 99–112 行，`refresh()` 同步调用 `m_repository.load(m_store, ...)`。大库藏、多次采集或批量修改可能使 GUI 线程承担全量 SQL 和图构造。已有 `scheduleInitialize()`、增量队列、generation 字段可复用。风险来自静态调用路径，尚未通过实际帧时间测量确认严重程度。

### 2.2 主要审查入口

- `GraphManager.h/.cpp`（T1 后可能已移入业务投影模块）
- `GraphRepository` / 业务图加载实现
- `apps/desktop/WorkspaceController.cpp`：`DataChangeNotifier::pagesUpdated` 连接
- `apps/desktop/DataChangeNotifier.h/.cpp`
- `apps/desktop/CaptureCoordinator.cpp`
- `MainWindow.cpp` 与 ForceDirectPage 的初始加载、手动刷新、销毁路径
- 图相关单元/集成测试、启动测试及工作区测试

### 2.3 目标行为

```text
变更/初始化请求（owner thread）
  → 合并待处理全量请求和 work IDs
  → 后台线程：独立数据库连接、计算图快照
  → owner thread：验证 generation / 生命周期
  → 应用有效快照、发出必要信号
  → 处理计算期间新增的请求
```

### 2.4 实施要求

- 为业务图运行时提供统一的调度入口（例如 `requestFullRefresh()`、`requestWorkRefresh(id)`；优先复用现有 API）。所有生产 GUI 路径，包括初始化、手动刷新和变更通知，不再同步执行全量 SQL/图构建。同步 API 若需保留给测试或明确的非 UI 场景，应记录用途并避免新增 UI 调用。
- 同一 Graph 实例原则上只运行一个构建任务，合并待处理请求。全量请求覆盖其启动前已纳入的增量请求；运行期间到达的请求必须保留并在有效快照后继续处理。不要因为全量刷新而丢掉晚到的 work ID。
- 使用现有 generation 或单调递增的 revision，区分请求、计算与应用阶段。禁止旧增量覆盖新全量、旧初始化覆盖新快照，或任务完成顺序反转造成数据回退。明确失败、被丢弃结果和继续调度的处理方式。
- 后台线程只操作独立数据库连接及私有结果对象，不跨线程共享 GUI 所在线程的 `QSqlDatabase`/`QSqlQuery`、可变 GraphStore 或 QWidget。连接在所属线程创建、使用、销毁；移除连接前释放查询和句柄。确保 worker 读取一致快照；若涉及公共/私有两个数据库，不宣称二者天然具有跨库原子性。
- 主线程以移动或适当交换方式应用快照；不要每次单作品更新都无条件复制巨型图。现有增量实现若存在完整快照复制，先测量并记录；只在必要时优化。
- 区分持久化拓扑与仅运行时的图编辑，保留当前临时节点/边的生命周期语义。若业务全量刷新按现有定义会清除临时编辑，应保留且测试，不擅自改为持久化。
- 失败时保留最后一个有效图，不发布半成品；通过现有 `loadFailed` 或等价信号反馈，允许后续请求继续执行，避免无限自动重试。
- 安全处理窗口关闭/GraphManager 销毁、工作区切换及应用退出：worker 不再访问已销毁对象；销毁前取消或安全隔离任务，确保任务不会在数据库/应用生命周期结束后提交结果。复用现有 Qt 生命周期机制，不依赖固定 sleep。
- 与 `pagesUpdated` 的关系：其表示同步页面通知阶段结束，不等价于异步查询已完成；图快照完成通过自己的信号发布。若页面选择由异步查询产生，应在实际结果就绪时更新。

### 2.5 验收标准

- [ ] 生产 GUI 变更路径不再调用同步全量刷新；初始化与手动刷新同样走异步入口。
- [ ] 全量请求风暴能够合并，不出现无界任务堆积；连续增量 work ID 去重且不丢失有效更新。
- [ ] 使用可控延迟、barrier 或注入测试 loader 验证：增量运行时到达全量请求、全量运行时到达增量请求、多次全量请求、失败后恢复、销毁时仍有任务等情形。不要用脆弱的固定等待作为唯一同步手段。
- [ ] 最终图与同一稳定数据库状态下重新全量构建的结果一致，且过期结果不覆盖更新结果。
- [ ] 对较大 fixture 的构建进行主线程响应性验证（事件循环心跳或等效方法）；记录数据量、环境和实际耗时。若没有代表性硬件，仅报告测试结果，不声称达到未测量的帧率。
- [ ] 关系图交互、加载状态和错误反馈不回归。

---

## T3 · P1：数据变更通知收敛到业务事务边界

### 3.1 已观察到的问题

当前 `DataChangeNotifier` 已提供类型化 flags、work IDs 和事件循环批处理，并通过 `changed()`、`pagesUpdated()` 分两阶段通知。但写入后的发布责任仍分布在 `WorkspaceController`、`MainWindow`、`PageRegistry`、`CaptureCoordinator` 等上层对象中。

当一个写入入口未连接相应信号、错误路径仍发出成功事件，或后台操作绕过页面协调逻辑时，就可能出现数据已变更但视图未失效的情况。目前这是结构性风险，不应直接认定所有现有写入路径都存在漏通知。

### 3.2 主要审查入口

- `apps/desktop/DataChangeNotifier.h/.cpp`
- `apps/desktop/WorkspaceController.cpp`、`MainWindow.cpp`、`PageRegistry.cpp`
- `apps/desktop/CaptureCoordinator.cpp`、`DesktopRuntime`（基线位于 `CaptureCoordinator.h`）
- `libs/services/` 内 CrawlerPersistenceService、WorkMaintenanceService、作品/人物编辑、导入、收藏、记录、资源维护相关 Service
- `libs/database/` 内 Repository、事务实现、批量写入与人物/引用合并逻辑
- `apps/desktop/PeopleSeedDownload.cpp` 及 `DatabaseManager::importPeopleSeed`
- 现有采集持久化、工作区联动和事务回滚测试

### 3.3 目标契约

```text
UI / 采集 / 导入 / 其他调用者
  → 业务写入用例（事务边界）
  → Repository / SQLite COMMIT
  → 产生类型化 ChangeSet
  → owner thread 统一通知及合并
  → 页面失效/刷新 + T2 Graph 调度
```

### 3.4 实施要求

- 先列出实际写入入口清单，标记事务所有者、成功/失败返回、变更类型和现有通知路径。至少覆盖作品新增/编辑/删除/恢复，人物新增/编辑/合并，标签及引用关系，作品/人物收藏，个人记录，采集补全，初始人物导入，NFO 等导入，封面/资源变更及批量维护；以实际存在的功能为准。
- 将共享的业务变更值类型（可沿用 `DataChangeSet`、`WorkspaceChanges`）放到可被应用服务和桌面协调层共同使用的位置；业务层不得为了发通知而依赖 `desktop_ui` 或 Widgets。可继续使用现有 QObject notifier 做 owner-thread 批处理，不需要通用事件总线。
- 让业务写入用例在完整事务提交成功后产生 ChangeSet。可用明确的操作结果或 Service 信号/注入窄职责通知回调，选择与现有代码最吻合的方式；不要为每个 Repository CRUD 机械创建一个 Service。现有独立 SQL 事务若无法一次迁移，先收敛关键写入路径，并明确遗留清单，不得将部分迁移声称为全面完成。
- 区分真正的数据提交、无实际变更的幂等操作、回滚/失败、部分成功和提交后的资源下载/替换。失败或回滚不得发布成功变更；部分成功只能报告已提交部分。数据库与文件系统操作不具有天然原子性，应遵循现有补偿、清理或重试语义，资源变化在资源达到有效状态后另行通知。
- 变更集合优先携带准确的受影响 ID；无法可靠确定范围时显式标记全量，禁止将未知范围误当作空集合。可按需要区分作品拓扑、人物、标签、引用、收藏、记录、资源等语义；不进行无必要的精细事件分类。
- 保留当前两阶段通知和同事件循环合并的行为。明确 `allWorks` 对 `workIds` 的覆盖规则及合并期间新事件处理。业务事件从 worker 通过 queued connection 或等效线程安全方式投递；不得直接跨线程修改 notifier 的 `m_pending`。
- UI 仅处理展示、导航、错误提示，不再成为已迁移事务的唯一数据通知责任方。移除相应旧 publish 路径，避免双发、重复刷新；保留独立导航/选择事件，因为它们不是数据库变更。
- 对接 T2：仅在实际影响拓扑、节点或显示数据时请求相应的图更新。区分全量拓扑重建与收藏/图片等纯展示失效，前提是现有 Graph 实现能够安全区分；无法判断时采用正确的保守刷新范围。
- 不要求检测其他独立进程直接修改 SQLite 的所有情况；如果当前应用已有外部写入机制，需要单独明确其通知或重新加载契约。本任务不引入 SQLite trigger/outbox 或跨进程消息系统。

### 3.5 验收标准

- [ ] 输出写入入口迁移清单，标记每个入口的事务边界、ChangeSet、订阅方及是否完成；注明无法在本轮迁移的入口及理由。
- [ ] 重点业务写入在无 MainWindow、无页面对象情况下执行，也能产生正确变更结果或通知。
- [ ] 覆盖提交成功、回滚、幂等重复写入、批量合并、未知范围覆盖具体 ID、工作线程投递和重复通知防护测试。
- [ ] 采集、编辑、导入、收藏等关键路径的数据库状态与已打开的列表、书架、关系图及统计缓存一致；异步刷新允许合理延迟，但不允许遗漏最终状态。
- [ ] 不为未提交或回滚事务触发成功刷新；无 UI 的任务与 UI 任务遵循同一业务变更契约。
- [ ] 现有采集重试、任务恢复、用户错误提示及导航行为不回归；架构测试确认 services 不依赖 desktop_ui/business_ui。

---

## T4 · P2：建立类型化 Workspace Selection

### 4.1 已观察到的问题

`apps/desktop/WorkspaceContext.cpp` 通过多个 `qobject_cast`、路由字符串和具体页面方法解析 `WorkPage`、`ShelfPage`、`PersonPage`、`PersonDetailPage`、`PersonEditorPage`、`ActressBirthplacePage` 等来源，再更新关系图和时间轴。

现有代码有实际意义：需要保持活动来源、独立详情页、书架返回过程、图到 DVD 跳转及布局恢复等行为。但随着工作区面板增加，中心协调器会不断认识更多具体页面类型，形成组合复杂度。

### 4.2 主要审查入口

- `apps/desktop/WorkspaceContext.h/.cpp`
- `apps/desktop/WorkspaceController.h/.cpp`
- `apps/desktop/PageRegistry.h/.cpp`、`PageRoutes.h`
- `libs/ui/pages/WorkPage.*`、`ShelfPage.*`、`PersonPage.*`、`PersonDetailPage.*`、`PersonEditorPage.*`、`ActressBirthplacePage.*`、`ForceDirectPage.*`
- `libs/ui/components/ActressWorkTimeline.*`
- `libs/ui/layouts/myads/` 工作区、活动 pane、内容生命周期实现
- 现有活动 pane 导航、实体重定向、延迟销毁和工作区恢复测试

### 4.3 目标结构

```text
书架 / 作品列表 / 人物页面 / 地图
  → 类型化选择来源（selection provider / adapter）
  → WorkspaceContext（来源优先级、跟随策略、生命周期）
  → 关系图适配器 / 时间轴适配器 / 未来统计面板
```

以下仅为数据契约示意，实际类型以现有 domain 为准，不要求逐字复制：

```cpp
// Scope 与实体种类分开，避免将空集合误解为全部。
enum class SelectionScope { None, Single, ExplicitSet, FilteredSet };

struct WorkspaceSelection {
    EntityKind kind;                 // Work / Actor / Actress 等实际实体种类
    SelectionScope scope;
    QList<qint64> entityIds;
    // 按需增加明确的 focused/expanded entity、filter snapshot 或 revision。
};
```

### 4.4 实施要求

- 先梳理每种来源对局部关系图和时间轴的当前行为。区分筛选结果集合、单个焦点实体、展开的 DVD、人物类别与无选择；同一个来源对不同消费者可能提供不同选择语义，不要强行只保留单一 ID。
- 在不改变既有行为的前提下定义最小、类型化的选择契约。优先复用 `PersonKind`、`WorkSearch` 等现有类型；需要异步过滤结果时用 revision 或明确的 ready/invalid 状态。区分空结果、无来源和全量/筛选集合，避免全库误加载。
- 采用轻量选择 provider 或页面适配器。可以由 `PageRegistry` 在页面创建时注册 provider，或在业务页面暴露共用契约；不强制所有页面继承新基类。将具体页面适配集中在注册边界，不让 `WorkspaceContext` 新增一串针对页面类型的判断。
- `WorkspaceContext` 保持对活动 pane、来源有效性、跟随策略和跨面板导航的协调；消费者只依赖类型化选择数据和必要查询服务。关系图仍可使用适当的节点 ID 转换，但放在业务图适配器中。不要让通用 docking、render3d 或 graph_view 感知 DarkEye 业务选择类型。
- 保留独立详情页与跟随面板之间的区别、书架筛选与展开/收起、局部图到 DVD 的跳转、返回书架、切换人物、路由重定向、布局恢复后的来源恢复。特别处理 actor 来源到关联作品集合的现有映射、单作品到关联人物时间轴的现有映射。
- 保留局部图和时间轴各自的来源策略；活动面板是消费者时，不应无故覆盖上一有效来源。没有有效来源时明确清空、保留或恢复，行为以现有 UX 为准。若一次性统一选择会改变既有行为，应使用独立 channel 或语义化上下文，而不是强制统一成全局单选。
- 使用 QObject 生命周期、QPointer 和必要断开连接处理页面关闭、延迟销毁、布局重建；禁止已销毁页面继续影响当前选择。避免导航 → 选择 → 导航的递归反馈，保留既有防重入机制或等价策略。
- 不要因每次焦点变化复制整个库藏数据；选择优先传 ID 或稳定查询描述，按需物化。数据刷新和选择变化应独立，实际异步结果就绪后再发布对应版本的选择，避免旧查询覆盖新选择。
- 不修改现有工作区 JSON、预设名称、侧边栏入口、图形视觉或交互设计。本任务是联动协议重构，不是产品功能扩展。

### 4.5 验收标准

- [ ] `WorkspaceContext` 对具体业务页面的类型判断显著减少；增加一个模拟选择来源时，无需修改中心联动逻辑即可驱动适配消费者。
- [ ] 既有书架、作品列表、人物列表/详情、地图与局部图、时间轴联动行为保持一致。
- [ ] 验证多个 pane 切换、活动 pane 为消费者、独立详情保持选择、来源关闭/延迟销毁、布局恢复、返回书架、图到 DVD 跳转、筛选为空、人物重定向及异步筛选结果顺序反转。
- [ ] 不出现递归导航、悬空指针、关闭页面后继续发布、过期选择覆盖或无选择时错误显示全库。
- [ ] 通用 docking、render3d、graph_view 的业务独立性和已有架构检查保持通过。

---

## 5. 统一验证与交付要求

### 5.1 实施步骤

1. 检查远程基线与本地 HEAD，读取 `CMakePresets.json`、现有开发说明、相关 CI 配置及测试注册。记录当前工作树状态、可用平台和 Qt 工具链。
2. 修改前运行能够执行的现有架构测试、图测试、工作区测试和关键数据事务测试，保存基线结果。基线失败须先记录，不能算作本次引入或直接忽略。
3. 按 T1、T2、T3、T4 逐项实现，逐项编译和回归。新增测试优先接入现有测试 suite，不为每个小场景新增独立可执行程序。
4. 运行全部可用 CTest；重点覆盖架构、Graph/GraphView、数据库、Service、采集持久化及恢复、桌面 runtime、工作区与启动。验证 Windows x64、macOS ARM64 的实际可用程度；没有平台环境时报告未验证，不声称跨平台通过。
5. 检查 `git diff --check`、依赖图、直接 include 和测试变更，确保没有无关重构、用户数据兼容破坏或重复事件路径。

### 5.2 命令示例（以实际 preset 为准）

```bash
git status --short
git rev-parse HEAD
cmake --list-presets
cmake --build --list-presets
ctest --list-presets

# 从实际项目选择启用了 DARKEYE_BUILD_TESTS 的 preset；不要照抄占位符。
cmake --preset <test-configure-preset>
cmake --build --preset <test-build-preset>
ctest --test-dir <build-dir> -N
ctest --test-dir <build-dir> --output-on-failure -R darkeye_architecture_tests
ctest --test-dir <build-dir> --output-on-failure

git diff --check
```

若多配置生成器需要 `-C Debug` 或 `-C Release`，与构建配置保持一致。原生窗口/QRhi 测试可能要求真实桌面会话，不得强行将其全部改为 offscreen 以绕过失败。仓库基线 CMake 明确限制 Windows/macOS；Linux 环境中无法原生构建属于验证限制，不应擅自解除平台限制。

### 5.3 最终交付报告

按任务逐项汇报：

| 任务 | 状态 | 关键改动文件 | 测试/证据 | 遗留风险 |
|---|---|---|---|---|
| T1 | 完成 / 部分 / 未完成 |  |  |  |
| T2 | 完成 / 部分 / 未完成 |  |  |  |
| T3 | 完成 / 部分 / 未完成 |  |  |  |
| T4 | 完成 / 部分 / 未完成 |  |  |  |

另附：

- 修改后的实际 CMake 依赖关系及新增/移除目标；没有新增目标也要说明。
- Graph 刷新调度与版本语义；数据变更写入入口迁移清单；工作区选择来源与消费者映射。
- 实际执行的命令、测试通过/失败/跳过数量和原因，性能测试的环境与数据量。
- 仍存在的同步 Graph 刷新调用、直接 UI publish 路径或具体页面类型判断，以及保留理由（如有）。
- 任何偏离本文的实现决定及依据，未验证的平台和已知风险。

## 6. 非目标与停止条件

完成上述四项并通过相应验证即可停止。本轮不处理 MainWindow/WorkspaceController 的进一步机械拆分、统一全部外部服务生命周期、全面清除 UI 的 QSqlDatabase、业务 UI 分库、3D/力导向图渲染升级或新增功能。

优先保证：**可验证的单向依赖、正确的最终数据状态、非阻塞图刷新、可扩展的工作区联动**。代码行数、类数量和模块数量不是本轮验收指标。
