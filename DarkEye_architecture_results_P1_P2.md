# DarkEye T1–T4 实施与验收记录

2026-12-14 · main · 3275e936ffae0bd376693c19b8ac31f131e31edd

本地 HEAD、origin/main 和 `git ls-remote origin refs/heads/main` 一致。开始时已有 `apps/desktop/Application.cpp`、`docs/zh/development.md` 的用户修改及未跟踪的任务书，均保留。未变更数据库 Schema、工作区 JSON、默认预设、路由、HTTP 协议或第三方依赖。

## 结果

| 任务 | 状态 | 主要文件 | 证据与边界 |
|---|---|---|---|
| T1 | 完成 | libs/graph、libs/graph_view、libs/database/src/GraphRepository.cpp、libs/services/src/GraphManager.cpp、ForceDirectPage.cpp | 15/15 选测通过。原 SQLite 场景迁入 GraphProjectionTest，增量与重新全量加载逐个比较完整节点和边。覆盖双向引用、改番号、人物名称、换系列、软删和恢复。GraphSchemaTest 另测新建及升级数据库、收藏和图片。 |
| T2 | 完成 | GraphManager、GraphRepository::WorkPatch、WorkspaceController、ForceDirectPage、GraphSchemaTest | 7/7 选测通过。检查 100 次全量合并、双向交错、重复 ID、失败恢复、临时节点、销毁和结果一致性。计时只涵盖测试数据的加载和交付。 |
| T3 | 部分完成，已接入主要路径 | database/DataChangeSet.h、Transaction.cpp、各 Repository、采集与维护服务、DataChangeNotifier、PageRegistry | 首轮 20/20，补测 10/10。覆盖嵌套回滚、重复写、无窗口、跨线程、未知范围合并、投递期间再写入、初始人物及 NFO。下表列出对直接 SQL 和文件写入的限制。 |
| T4 | 完成 | WorkspaceSelection.h/.cpp、WorkspaceContext、PageRegistry、WorkspaceController、WorkPage | 工作区和页面选测 8/8。增加模拟来源、空集合、关闭后通知和真实异步结果逆序交付检查。原生窗口复测见下文。 |

## 依赖和图加载

没有新增或移除 CMake 目标。构建产物 `tests/ModuleGraph.cmake` 覆盖 17 个生产模块。架构测试检查循环、反向 UI 依赖、通用层业务头文件和 SQL、GUI 同步图调用、旧的 UI 发布写法及中心页面分派。构建目录中的负例验证了循环和违规引入 GraphRepository、WorkspaceSelection、QSqlQuery 均会被拒。源码规则只匹配受检写法。下表列出本轮相关的链接，省略未改变的其他依赖。

| 目标 | PUBLIC | PRIVATE |
|---|---|---|
| graph | Qt Core，移除 Qt SQL | 无 |
| graph_view | graph、Qt Widgets | Qt GuiPrivate、msdfgen、可用时 OpenMP |
| database | graph、infra、domain、Qt SQL | Qt CorePrivate、Gui、Network、平台库 |
| services | graph、infra、database、Qt Network | gui_utils、Qt Gui |
| business_ui | services、database 等 | graph、graph_view 等 |
| desktop_ui | graph、services、database、business_ui 等 | graph_view 等 |

`darkeye_graph_tests` 仅链接 graph，`otool -L` 确认 Qt 依赖仅 Core。投影和调度测试并入 `darkeye_graph_schema_tests`，业务渲染测试从 graph_view 目录迁到 tests/integration。关系类型、中心前缀和直接连边阈值由投影配置。视图接收通用邻域、颜色和预览回调。原独立收藏过滤方法在生产代码中没有调用者，收藏 ID 查询保留在业务侧，收藏筛选由现有列表和书架提供。通用组件的 C++ 调用点已随之更新。

同一 GraphManager 的请求在所属线程排队，每次只启动一个任务。启动时取走已有 ID，全量覆盖该批增量。运行中到达的 ID 留到下一批。新全量请求递增 generation，旧任务结果到达时丢弃。线程池任务只带连接参数和 ID，独立连接使用公共库读事务，退出查询作用域并关闭、释放句柄后移除连接。未假定公私库跨库原子性。QFutureWatcher 随对象销毁，隔离未完成任务。成功时移动整图或应用一批作品补丁，增量保留无关临时编辑，全量清除临时编辑。失败发 loadFailed，保留上一版，处理新请求，无自动重试循环。

同步 `GraphManager::initialize/refresh` 仅供连接私有的内存库和同步基准测试。GUI 初始化、手动刷新和变更路径全部使用调度入口。单节点悬停图片查询、局部视图差量和时间轴按需查询仍在所属线程。图构建完成使用 graphChanged，纯展示使用 presentationChanged。

## 写入入口核对表

原入口分散在 WorkspaceController（页面保存、书架、人物和分类）、MainWindow（对话框、维护、设置）、PageRegistry（记录管理）和 CaptureCoordinator（采集信号）。下表各项均已接入提交通知。仍保留独立事务的初始人物、备份恢复和视频维护在提交成功后显式记录，以保留原有文件清理和部分成功处理。已移除这些对象的直接 publish，测试仍可用 publish 构造输入。保留采集进度、重试、完成、编辑器标题、路由重定向和导航信号。

| 入口 | 事务所有者和成功条件 | 已接入的变更及订阅方 |
|---|---|---|
| 作品新增、编辑、补全 | WorkRepository，插入返回 ID，更新成功且提交，嵌套保存点随外层提交 | WorksChanged 按 ID，列表、书架、详情、统计、图补丁 |
| 删除、恢复、彻底删除 | 单条更新或批量 Transaction 成功，已处于目标状态时不发 | WorksChanged 按去重 ID，同上及回收站 |
| 人物新建、编辑、删除、合并、头像锁定 | PersonRepository 的保存点、事务或有受影响行的更新，合并可附加私库 | ActressesChanged / ActorsChanged，人物页、详情、关联选项、统计。合并另发作品全量和必要的收藏失效 |
| 标签、类型、分类、系列、片商前缀、重定向和 JSON 导入 | ReferenceRepository、ReferenceBatchService、ReferenceJsonService，单条写成功或批量提交 | TagsChanged / ReferencesChanged，过滤器、编辑器、列表、书架、统计。标签只改变选择，可能涉及系列的引用保守全量 |
| 作品及人物收藏 | PrivateRepository 自动提交，已收藏或删除零行不发 | WorkFavoritesChanged / ActressFavoritesChanged，收藏筛选、详情、统计和图展示 |
| 个人记录三种新增及管理页修改 | PrivateRepository，插入成功或模型手动提交前后 SQLite total_changes 增加，保留逐行提交语义 | PersonalRecordsChanged，热力图、统计和私库范围筛选。部分成功时已写入行也会失效 |
| 采集及补全 | CrawlerPersistenceService 的 Immediate 事务，内部仓储变更一起提交，重复相同内容跳过更新 | 实际创建的人物、标签、引用及作品 ID。任务完成信号仍按每次请求发出，采集失败不产生成功批次 |
| 初始人物、NFO | DatabaseManager 校验、复制头像、COMMIT 后通知。NFO 每条 writeEntry 独立事务，预览及失败项不发 | 人物、作品、标签、引用按实际落库范围刷新，NFO 跨线程按已提交条目投递 |
| 原图、备用封面、批量超分、剧照、头像补全 | WorkRepository、WorkCoverStorage、ActressSyncService，文件写入后更新数据库，备用封面在外层提交后发布 | ResourcesChanged 携带作品 ID，书架、列表和预览失效。头像与人物资料分阶段通知，沿用失败清理。头像更新保守按人物刷新 |
| 批量分配、封面规范化、翻译、视频路径、补全来源 | WorkMaintenanceService 事务，BatchTranslationService 成功行，VideoLibraryService 提交，封面来源仅新增或改顺序时通知 | WorkMetadataChanged 或 ResourcesChanged，刷新页面和统计，不重建拓扑 |
| 备份恢复、私库关联重建 | DatabaseMaintenanceService 显式提交后按库类型或已修改表记录 | 对应库的页面、收藏、记录、人物、作品和图，范围未知时全量 |

`DatabaseChanges` 只发送数据库提交信号。按数据库绝对路径区分库藏，内存库按连接名区分。同线程同连接的 Transaction 暂存变更，保存点释放合并至外层，回滚丢弃。自动提交 SQL 在成功后记录。DataChangeNotifier 的线程负责合并，同批 allWorks 清空并覆盖具体 workIds，资源 ID 独立。先取走批次再发 changed 和 pagesUpdated，投递中新到的写入进入下一轮。pagesUpdated 只表示同步订阅者已运行。

边界与遗留项如下。

- 该契约覆盖应用内已接入的写入。手工 SQL、未使用 Transaction 封装的外部嵌套事务、其他进程或只替换文件的操作无法自动感知。新写入必须在实际提交处记录，外部直接改库需重新加载。现有本地 API 采集走同一持久化路径。
- 文件与 SQLite 仍依赖原补偿流程。普通编辑表单和引用更新仍可能在写入相同字段值时保守失效，未为每条 SQL 引入前后整行比对。合并事件不会消除跨事件循环的独立提交。
- 统计面板像素断言、未启用的可选测试和平台限制见验证结果。未更改主题、强制切换原生测试后端或调整原有像素容差。

## 工作区映射

| 来源 | 局部图 | 时间轴 |
|---|---|---|
| 作品列表 | 当前已应用筛选的作品 ID | 对应筛选的作品摘要 |
| 主书架及分类书架 | 展开作品的邻域，否则为筛选集合。返回动画期间保持 | 聚焦作品的关联女优，否则为当前书架作品 |
| 女优列表、男优列表 | 女优集合、男优所关联的作品集合 | 保留前一有效来源 |
| 出身地地图 | 显式选择的女优集合 | 保留前一有效来源 |
| 独立或切换详情、女优编辑 | 单个女优邻域 | 该女优的作品 |
| 作品编辑 | 单个作品邻域 | 保留前一有效来源 |

`WorkspaceContext` 不判断来源页面类型，不解析业务路由。注册点提供按需读取函数。切换到消费者时保留上个来源，恢复时图可寻找同窗格主书架，时间轴可寻找其他窗格的有效来源。关闭即摘除，销毁时清理，空集合不扩为全库。作品异步查询用当前 watcher 和 LazyScrollArea 请求编号拦截过期结果。图到 DVD 的导航保留防重入。具体类型仍用于 PageRegistry 的页面创建和适配、WorkspaceController 的导航及切换详情、MainWindow 的窗口命令，以及两个消费端的显示 API。

## 验证环境和结果

使用 macOS 27.2.1 ARM64、Apple M6、Metal、Qt 6.12.0、Apple Clang 21.0.0、CMake 4.4.5。Debug 预设启用测试和 demo。构建成功，链接器有重复静态库警告。Windows x64 没有可用构建环境，未验证。未修改平台限制或原生测试后端。

| 轮次 | CTest 通过 / 运行 | 说明 |
|---|---|---|
| 修改前 | 31 / 32 | 统计面板色值失败 |
| T1 | 15 / 15 | 含纯图、生产库、图渲染、物理、GPU、合成图 demo。另跑纯图 1 / 1 |
| T2 | 7 / 7 | 含图调度、桌面运行时、启动及窗口冒烟 |
| T3 | 20 / 20 | 另一次补测 9 / 10，修正新增架构检查中的 CMake 引号后同组 10 / 10 |
| T4 | 8 / 8 | 追加测试 3 / 4，失败的两个窗口子用例单独复跑通过，全量轮次中窗口套件通过 |
| 全量 | 79 / 81 | 290.34 秒，CTest 跳过 0。统计面板和 render3d DPR 1 失败 |
| 复查 | 1 / 3 | 最新架构检查通过，统计面板和 render3d DPR 1 仍失败。独立重跑 render3d DPR 1 通过 1 / 1 |
| 最终交叉复查 | 6 / 6 | 72.98 秒。架构、作品页、图 Schema、桌面运行时、窗口冒烟和首次启动全部通过，窗口套件 66/66 |

各轮有重叠，复跑单列。全量 QtTest 日志有 19 条 SKIP，涉及系统钥匙串和 WebDAV 2 条、Windows 凭据和图形诊断 3 条、拖动后端分组 2 条、可选真实库和书架探测 3 条、缺少测试字体 2 条、可选 GPU 基准 5 条、外部 SRkit 2 条。两条拖动测试在指定的 drag 套件中通过。

- `StatisticsRepositoryTest::rendersPersonalDataPanels` 在 StatisticsRepositoryTest.cpp 第 482 行取到 `#ff3c3c3c`，预期 `#ffffffff`。基线、全量及复查一致。未改动面板绘制或放宽断言。统计仓储其余用例通过。
- `RhiSceneWidgetTest::hideReparentRecreateAndPipelineChanges` 首轮在第 894 行等不到新控件提交帧，复查在第 888 行等不到窗口暴露。随后同一后端独立用例通过，整组 6.19 秒通过。DPR 1.5 首轮通过。此目标链接 render3d、Qt 和系统库，未改动相关代码。基线选测不含该用例，不能判定为基线故障，仍存在原生窗口时序风险。
- T4 追加轮次中 `exposesAllPrimaryNavigationPages` 截图实际 720×874、预期 720×1134，`savesAndPreviewsProcessedWorkCover` 清除备用封面菜单检查失败。当时未改代码，Cocoa 单独复跑 4/4（含初始化、清理），全量轮次 MainWindowSmokeTest 66/66。日志有 QRhiWidget 初始化警告，原因未确定。已通过的联动场景包括工作区恢复、活动内容和地图选择、人物与筛选时间轴、后台提交后刷新已打开的页面、全部书架和关系图。
- 全量后的交叉复查 5/6。窗口套件 63/66，前述截图和封面菜单选择再次失败，另有一次 `nativeCommandShortcuts` 未收到触发信号。单独重跑三个场景仍复现截图差异。检查发现原测试在激活窗口前测量尺寸，但激活会处理排队的刷新和布局。现先激活再测量，并校验人物 ID。封面菜单操作前也先激活窗口，把计时器回调的生命周期限制到此次菜单操作。保留原截图尺寸、菜单动作、快捷键断言及超时，未修改产品交互。这三个场景连续独立运行三轮均为 5/5（含初始化和清理）。仍无法排除原生焦点事件波动。
- 调整后的首轮交叉复查 5/6。上面三个场景均通过，窗口套件共 65/66。另一处 `editsCoverSourcesAndDownloadsOriginalCover` 测试在编辑窗口刚显示时就调用右键菜单，未能打开来源对话框。已在测试内等待窗口显示并激活后再发菜单事件，保留原对话框可见性和实际下载校验。

修改测试同步顺序后，重建并复测受影响的套件，没有重复整轮 81 项。工作树的 `git diff --check` 和新增文件的空白检查均通过。最终核对远端 main 和本地 HEAD 一致。

### 图性能观测

- 优化前的本地微测用 50,000 节点和 49,999 条链式边。5 次浅拷贝的整微秒读数均为 0，复制后删除一个节点触发写时分离，总计每次 3,534–4,461 微秒。增量路径据此改为传递作品补丁。大批量仍需逐 ID 读取入链和系列，主线程应用补丁与视图差量仍有成本。
- `GraphSchemaTest::scheduledBatches` 在临时 SQLite 公库插入 50,000 部作品，无关联边。连续排入 100 个全量请求，计时从请求开始至首次 graphChanged。T2 轮 68 毫秒、1 毫秒间隔的主线程定时器触发 61 次，全量轮 70 毫秒、62 次。未测真实稠密图的帧率、端到端渲染耗时或所有大批量写入情形。

### 执行命令和日志

主要命令按轮次列出，重复构建合并展示。各次构建及测试输出保存在本地 `build/macos-arm64-debug-tests/arch-check/`，含 `base.tests`、`t1.tests` 至 `t4.tests`、`t3final.tests`、`t4initial.tests`、`native.retry`、`all.tests`、`all.detail`、`retest.tests`、`metal.case`、`metal.tests`、`copy.cpp`、`copy.log`、`final.tests`、`native.final`、`activation-*.log`、`stable.tests` 、`verified.tests` 和 `verified.detail`。构建目录未纳入版本控制。

```bash
git status --short --branch
git rev-parse HEAD origin/main
git ls-remote origin refs/heads/main
cmake --list-presets
cmake --build --list-presets
ctest --list-presets
export VCPKG_ROOT=$HOME/.local/share/vcpkg
p=macos-arm64-debug-tests
b=build/$p
cmake --preset $p -DQt6_DIR=$HOME/Qt/6.12.0/macos/lib/cmake/Qt6
cmake --build --preset $p --parallel 8
ctest --test-dir $b -N
ctest --preset $p --output-on-failure -R 'architecture|graph|myads|repository|maintenance|crawler|desktop_runtime|ui_smoke|startup'
ctest --preset $p --output-on-failure -R 'architecture|graph|gpu_simulation'
otool -L $b/tests/darkeye_graph_tests
ctest --preset $p --output-on-failure -R 'architecture|graph_(page|schema|tests)|desktop_runtime|ui_smoke|startup'
ctest --preset $p --output-on-failure -R 'architecture|work_repository|public_repository|private_repository|desktop_runtime|crawler|work_maintenance|nfo|personal_record|video_library|database_operations|ui_smoke|graph_schema'
ctest --preset $p --output-on-failure -R 'architecture|schema_tests|database_(operations|backup)|nfo|crawler_persistence|desktop_runtime|work_repository'
ctest --preset $p --output-on-failure -R 'architecture|work_page|shelf_page|person_page|desktop_runtime|myads'
ctest --preset $p --output-on-failure -R 'architecture|work_page|ui_smoke|startup'
(
  cd "$b/tests"
  export QT_QPA_PLATFORM=cocoa QT_QPA_PLATFORM_PLUGIN_PATH=$HOME/Qt/6.12.0/macos/plugins/platforms
  export TEMP=$PWD/native-ui-runtime TMP=$PWD/native-ui-runtime
  ./darkeye_ui_smoke_tests exposesAllPrimaryNavigationPages savesAndPreviewsProcessedWorkCover
)
ctest --preset $p --output-on-failure
cmake -DGRAPH="$PWD/$b/tests/ModuleGraph.cmake" -DROOT="$PWD" -P tests/support/CheckArchitecture.cmake
ctest --preset $p --output-on-failure -R '^(darkeye_architecture_tests|darkeye_render3d_dpr_1|darkeye_statistics_repository_tests)$'
(
  cd "$b/tests/render3d"
  QT_SCALE_FACTOR=1 QT_QPA_PLATFORM_PLUGIN_PATH=$HOME/Qt/6.12.0/macos/plugins/platforms ./darkeye_render3d_tests RhiSceneWidgetTest hideReparentRecreateAndPipelineChanges
)
ctest --preset $p --output-on-failure -R '^darkeye_render3d_dpr_1$'
ctest --preset $p --output-on-failure -R 'architecture|work_page|ui_smoke|startup|graph_schema|desktop_runtime'
cmake --build --preset $p --parallel 8
for n in 1 2 3
do
  (
    cd "$b/tests"
    export QT_QPA_PLATFORM=cocoa QT_QPA_PLATFORM_PLUGIN_PATH=$HOME/Qt/6.12.0/macos/plugins/platforms
    export TEMP=$PWD/native-ui-runtime TMP=$PWD/native-ui-runtime
    ./darkeye_ui_smoke_tests exposesAllPrimaryNavigationPages nativeCommandShortcuts savesAndPreviewsProcessedWorkCover
  )
done
ctest --preset $p --output-on-failure -R 'architecture|work_page|ui_smoke|startup|graph_schema|desktop_runtime'
cmake --build --preset $p --parallel 8
ctest --preset $p --output-on-failure -R 'architecture|work_page|ui_smoke|startup|graph_schema|desktop_runtime'
git diff --check
```
