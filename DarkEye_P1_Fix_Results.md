# DarkEye P1 修复与验证

**结论**　A01 和 A02 的代码、审计和 macOS 回归已落实。最终全量 79/81，窗口目标原样复跑通过。仍可复现的失败是基线已有的统计颜色断言。Windows x64 未验证，跨平台验收仍为部分完成。未修改或放宽历史断言。

## 范围与基线

2026-12-14 至 15，macOS arm64，Qt 6.12.0，Apple Clang 21.0.0，CMake 4.4.5，Ninja，vcpkg arm64-osx，Debug 测试预设。起始分支 `main`，工作树干净。本地 HEAD、远端 main 和任务书审查基准均为 `2e4208dc00cc8442a11dede2a74e4b44b50a3413`。结束时 HEAD 不变，改动保留在工作树，未提交、推送或切分支。未改 Schema、工作区格式、HTTP 协议及默认布局。

### A01 图加载失败恢复

- 新增测试在原代码上复现增量和全量失败后只处理后到 ID、完整节点不一致。旧 generation 失败丢弃的路径原本正确。
- 沿用单任务与 generation。派发时取走当前待办，完成回调保留本批 ID，后台仅持连接参数、ID 和结果。只有读事务成功结束且 generation 仍有效才应用。失败范围休眠，下一次外部请求带上旧范围。全量失败由全量恢复，途中新 ID 继续排队。同步测试夹具成功加载后消耗先前排队的请求，避免连接私有内存库又被空的工作连接加载。
- 选择任务书允许的 **零次自动重试**。持续故障不会反复开库，也没有定时器生命周期问题。代价是安静期间不会自行恢复。已在运行期间抵达的有效请求可以立刻触发下一批。图页沿用加载层和 refreshGraph，初次失败可重试，有图时仅显示顶部提示。点击重试执行全量刷新，会清除临时拓扑编辑。增量恢复保留无关临时编辑。
- 初始未加载时 isInitialized 和 isStale 均为 false。有效请求排队起 isStale 为 true，失败后 lastError 可查。过期任务不改变状态。只有未覆盖范围全部处理完才清除错误和过期状态。graphChanged 仍表达成功应用或交互编辑，展示更新走 presentationChanged。

### A02 通知与资源

- 文件库按规范路径匹配，无法解析时回退绝对路径。在 macOS 用符号链接连接同一文件，修复前另一连接能查到提交但收不到通知。内存连接按连接名隔离。改番号、人物合并、重建关联通过 Transaction 累计 ATTACH 写入，按实际修改的表和物理文件发布。单独公私库写入按各自成功结果通知。
- allResources 和 allWorks 分别覆盖同类精确集合。引用资料中只有系列影响图，女演员姓名对照复用编辑时已有的姓名查询。头像、锁定、非姓名资料无需重建图。作品综合写入仍可能修改笔记、系列或出演，按精确作品失效。已有原图可能同路径替换，非空路径保守失效，移除时只查旧路径。剧照按增删和写入行失效，不为等值覆盖逐字段查库。
- 桌面沿用同轮合并、接收者生命周期和关闭时退订。将原有图订阅接线收进 DataChangeNotifier.connectGraph，生产与无窗口测试使用相同路径。pagesUpdated 只表示同步订阅者本轮已执行。作品列表、DVD、详情、图预览、统计、回收站和时间轴通过已有订阅或来源页面的选择更新刷新。补齐记录管理、标签和引用管理订阅，编辑中避免重载脏行。人物列表按当前排序决定是否重算公私库作品数。
- 封面、头像采用已有 QSaveFile、临时目录及独立文件名。自动采集资料与图片分阶段成功。下载中加锁按既有语义跳过头像，保留已提交资料。手动头像及采集封面冲突时用新名称，SQL 失败仅删除本次文件。备用封面或手动原图还原失败保留备份路径。公库快照恢复沿用分阶段暂存和逆序还原。

## 写入与订阅审计

先检索 apps、libs 的 record、publish、Transaction、原生事务与保存点、SQL 写语句、submitAll/setData、保存/替换/删除文件及恢复入口，再沿调用链核对。排除只读查询、启动建库/迁移、抓取任务队列、导出、设置、知识库和派生缓存。桌面层保留导航、编辑标题、进度和业务重定向。下表用 W 表示 WorksChanged，M 表示 WorkMetadataChanged，R 表示 ResourcesChanged，# 表示作品 ID。

| 写入入口 | 介质 | 事务所有者 | 成功与失败边界 | 原 flags 与 ID | 消费者 | 审计结论与处置 | 测试 |
|---|---|---|---|---|---|---|---|
| WorkRepository.insertSerial/insertComplete、快速录入 | 公 | 单句/保存点 | 新增成功，关联失败回滚 | W#、来源 M | 列表、DVD、图、统计 | 来源和作品应在同一提交批次 | work_repository、desktop_runtime |
| updateDetails/updateComplete/supplementDetails、编辑器、手动采集确认 | 公、文件 | 仓储事务/保存点 | 作品和关联一起落地，失败清理暂存 | W#、备用 R# | 详情、时间轴、图、预览 | 混合表单可能改番号、笔记、系列和出演，保守按作品刷新。补资源范围 | work_page、crawler、nfo |
| updateComplete 改番号 | 公及 ATTACH 私 | 保存点 | 仅更新旧番号和 ID 都匹配的私库行 | 只有公 W# | 收藏、记录管理 | 漏私库，按受影响表单独映射身份 | desktop_runtime |
| setDeleted/Many、permanentlyRemoveDeletedMany | 公、文件 | 单句/批事务 | 状态相同跳过，批失败回滚，永久删除提交后清理未引用图片 | W# | 回收站、作品、图 | 保留，文件清理失败需可见 | work_repository、work_page |
| PersonRepository 创建、编辑、删除、出演关系 | 公、文件 | 保存点/事务 | 人物及姓名一起提交 | ActressesChanged/ActorsChanged | 人物、选项、详情、统计、图 | 图只投影女演员，人物列表也依赖作品数量。手动头像存在覆盖风险 | public_repository、person_page、database_operations |
| redirectPerson 合并、重定向 | 公及 ATTACH 私 | 人物事务 | 姓名、关联、收藏迁移同次提交 | 人物、W 全量、公库 ActressFavoritesChanged | 人物、DVD、收藏、图 | 收藏错误归属且无变化也报，男演员无需全图 | person_page、database_operations |
| 标签、别名、分类、颜色及 ReferenceBatchService | 公 | 单句/事务/保存点 | 多行一起成功 | TagsChanged | 标签管理、筛选、详情 | 空命中批量改色不通知 | public_repository、desktop_runtime |
| 片商、前缀、厂牌、系列、重定向、ReferenceJsonService | 公 | 单句/批事务 | JSON 批次提交，失败回滚 | ReferencesChanged | 资料管理、筛选、DVD、图 | 仅系列影响图中心和边 | public_repository、desktop_runtime |
| PrivateRepository 收藏及三类个人记录 | 私 | 单句 | SQL 成功且影响行，重复收藏、空删跳过 | WorkFavoritesChanged、ActressFavoritesChanged、PersonalRecordsChanged | 收藏筛选、详情、统计、热力图 | 保留，独立公私写分别提交 | private_repository、desktop_runtime |
| PersonalRecordManagementWidget | 私 | Qt OnManualSubmit | 允许先成功后失败 | total_changes 差值，PersonalRecordsChanged | 管理表、统计、筛选 | 唯一直接写表模型，补外部刷新并保护未保存行 | personal_record_management |
| CrawlerPersistenceService、CaptureCoordinator | 公、文件 | Immediate，后续图片独立 | 元数据先提交，图片下载后更新 | W#、人物、标签、引用、M、R# | 作品、图、预览 | 文件名冲突及更新失败不能损坏旧图 | crawler_persistence、desktop_runtime |
| NfoImport.writeEntry | 公、文件 | 每条 Immediate | 成功条目独立发布，失败清理新文件，封面警告可伴随元数据成功 | W#、人物、标签、引用 | 同上 | 仓储内合并资源失效，预览无通知 | nfo_import |
| DatabaseManager 初始人物 | 公、头像 | BEGIN IMMEDIATE | 校验、复制、COMMIT 后发布，失败只删本次新增 | 男女演员 | 人物、图 | 直接 SQL，无嵌套仓储 | schema_tests |
| ActressSyncService、手动头像、锁定 | 公、文件 | 资料事务，后续头像单句 | 资料可先成功，头像需更新命中 | ActressesChanged | 人物、图预览 | 头像与锁定无拓扑变化，失败清理新文件 | person_page、crawler |
| BatchTranslationService、VideoLibraryService、批分配片商、封面来源 | 公 | 翻译逐行，其余 Transaction | 翻译逐行，视频和分配提交后，来源新增或改序 | M | 列表、DVD、统计 | 视频改用 Transaction，读失败中止，计数只在提交成功后返回 | llm_translation、video_library、work_maintenance |
| WorkMaintenanceService 封面规范化 | 公、文件 | 批事务 | 冲突跳过，失败逆序改回文件名 | R# | DVD、列表、图预览 | 保留补偿 | work_maintenance |
| WorkCoverStorage、自制封面、批量超分 | 公、文件 | 每张独立事务 | 条件更新、备份、QSaveFile、提交 | R# | 同上 | 保留原文件直至提交，补回滚失败保护 | desktop_runtime、ui_smoke |
| FanartStripWidget、DvdShelfView、作品剧照 | 公、文件 | 单句或作品保存点 | 新文件就绪、条件更新命中；失败删新文件 | R# 或 W# | 详情、DVD | 旧文件仅在无引用时清理 | work_page、shelf_page |
| DatabaseMaintenanceService 本地/WebDAV 恢复 | 公或私 | 独立事务 | 外键检查、提交后发布，备份/VACUUM 无业务写 | W 全量及人物/标签/引用或收藏/记录 | 全部相关页面 | 公库恢复补全部资源 | database_backup、schema_tests |
| rebuildPrivateLinks | 公及 ATTACH 私 | 重建事务 | 补作品和人物，重链，失败回滚 | 全归公库 | 图、人物、收藏、记录 | 拆分身份并修正提交失败清理 | database_operations |

## 回归矩阵

| 编号 | 用例与实际检查 |
|---|---|
| G01、G06 | GraphSchemaTest.recovery 初次读表失败，未初始化且无 graphChanged，跨过 1100 ms 仍只有一次失败，修复后主动全量恢复 |
| G02、G03 | recovery(patch) 固定在工作线程读完与回调交付之间加入另一 ID，失败时旧节点和边不变，恢复与新全量逐项一致 |
| G04、G07 | recovery(full) 验证有后到 ID 的全量失败，以及休眠后用单 ID 唤醒的全量恢复；恢复读完再删第三个作品，两次应用的 stale 依次为 true、false |
| G05 | recovery(obsolete failure) 和 scheduledBatches 分别淘汰旧失败和旧成功，校验次数和最终图 |
| G08、G09 | scheduledBatches 派发后销毁，等待线程池退出；5 万作品、100 次全量、重复 ID、临时编辑。GraphPageRenderingTest.retriesFailedRefreshFromBanner 验证顶部提示和重试链接可重新读取全图 |
| G10、D15 | DesktopRuntimeTest.failedGraphPatchRecoversOnNextCommit 经实际 WorkRepository 写入笔记引用、提交、桌面合并及图调度。临时改名关系表使补丁失败，另一作品提交唤醒恢复，比对独立全量节点和非空边。再删除、恢复备份、复核整图 |
| D01、D02、D03 | committedWritesWithoutPages、failedBatchRollsBackEarlierRows 和 MainWindowSmokeTest.workspaceChangesRefreshAllShelvesAndGraph 覆盖成功、无变化、批失败、保存点释放后外层回滚及页面联动 |
| D04、D05 | nestedRollbackAndFailedCommit 内层回滚只发布保留 ID；延迟外键约束使 COMMIT 失败，RAII 回滚后下一笔可提交 |
| D06 | NfoImportTest 检查预览、冲突、成功条目的精确 ID 与拒绝后通知数；手动表格核对部分落地行 |
| D07、D08 | 私有工作线程连接及 UI 接收线程、attachedWritesAndLibraryIsolation、connectionLocalIdentities、symlinkedConnection、DatabaseOperationsTest 验证库身份、改番号、公库成功而独立私库失败、重建与回滚 |
| D09、D10 | independentScopes、coalescesChangesAndDropsClosedSubscribers、changesDuringDeliveryStartAnotherBatch 覆盖两个合并顺序、重复、未知范围、投递中再写和退订 |
| D11 | PersonalRecordManagementWidgetTest.manualSubmitBoundaries 验证无修改、首行失败、首行落地但次行失败、修正重提。窗口测试核对外部新增与草稿保护 |
| D12 | CrawlerPersistenceTest.coverFilesFollowDatabase 覆盖下载失败、同名文件、SQL 拒绝；PersonPageTest.editorPersistsAvatarLock 注入头像更新失败；备用封面在替换后用延迟外键触发提交失败，核对旧像素和通知数 |
| D13 | 打开的 DVD 分类页两次使用同一备用封面路径，核对场景路径、缓存字节增长、展示信号以及无 graphChanged。桌面运行时测试同时核对红蓝像素和 isStale |
| D14 | 无窗口采集、NFO、初始人物、库维护与恢复、关联重建、视频路径回滚和重复同步、下载中锁定头像均以隔离夹具验证 |

## 可复现命令

在仓库根目录执行。临时输出位于被忽略的构建目录，未纳入交付。重复构建合并列示。

```bash
git status --short --branch
git rev-parse HEAD
git log -5 --oneline
git ls-remote origin refs/heads/main
cmake --list-presets
cmake --build --list-presets
ctest --list-presets
export VCPKG_ROOT=$HOME/.local/share/vcpkg
p=macos-arm64-debug-tests
b=build/$p
cmake --preset $p -DQt6_DIR=$HOME/Qt/6.12.0/macos/lib/cmake/Qt6
cmake --build --preset $p --parallel 8
ctest --preset $p -N
re='architecture|graph|desktop_runtime|repository|maintenance|crawler|nfo|personal_record|video_library|database_operations|database_backup|ui_smoke|startup'
ctest --preset $p --output-on-failure -R "$re"
cmake --build --preset $p --parallel 8 --target darkeye_graph_schema_tests
$b/tests/darkeye_graph_schema_tests recovery
ctest --preset $p --output-on-failure -R 'architecture|graph_(schema|page|tests)'
ctest --preset $p --output-on-failure -R 'database_operations|crawler_persistence'
ctest --preset $p --output-on-failure -R crawler_resources
ctest --preset $p --output-on-failure -R "$re|person_page|work_page|shelf_page|schema_tests"
ctest --preset $p --output-on-failure -R 'desktop_runtime|graph_schema'
ctest --preset $p --output-on-failure -R 'architecture|collector_client|video_library|nfo_import|graph_schema|graph_page_rendering|desktop_runtime'
ctest --preset $p --output-on-failure
git diff --check
```

## 修改文件

同名的 .h 和 .cpp 用 .{h,cpp} 合并表示。

| 目录 | 文件 |
|---|---|
| apps/desktop | DataChangeNotifier.{h,cpp}、PageRegistry.cpp、WorkspaceContext.cpp、WorkspaceController.cpp |
| libs/database/include/database | DataChangeSet.h、Transaction.h |
| libs/database/src/database | Transaction.cpp、DatabaseMaintenanceService.cpp、repositories 下 PersonRepository.cpp、PrivateRepository.cpp、ReferenceRepository.cpp、WorkRepository.cpp |
| libs/services | include/services/GraphManager.h、src/GraphManager.cpp、src/WorkCoverStorage.cpp、src/services 下 ActressSyncService.cpp、CrawlerPersistenceService.cpp、ReferenceJsonService.cpp、VideoLibraryService.cpp |
| libs/ui/components | ImageDropWidget.{h,cpp} |
| libs/ui/pages | ForceDirectPage.cpp、AddWorkTabPage3.{h,cpp}、LabelManagementWidget.{h,cpp}、MakerManagementWidget.{h,cpp}、PersonEditorPage.cpp、PersonPage.{h,cpp}、PersonalRecordManagementWidget.cpp、WorkBatchStateWidget.{h,cpp} |
| tests/integration | CollectorClientTest.cpp、CrawlerPersistenceTest.cpp、DatabaseBackupServiceTest.cpp、DatabaseOperationsTest.cpp、DesktopRuntimeTest.cpp、GraphPageRenderingTest.cpp、GraphSchemaTest.cpp、MainWindowSmokeTest.cpp、NfoImportTest.cpp、PersonPageTest.cpp、PersonalRecordManagementWidgetTest.cpp、VideoLibraryServiceTest.cpp |
| 文档 | docs/zh/architecture.md、DarkEye_P1_Fix_Results.md |

## 实测记录

按 CTest 目标计数，QtTest 内部跳过另列。测试在临时目录和独立连接上运行，网络场景使用项目现有本地模拟服务。

| 阶段 | 结果与处理 |
|---|---|
| 配置、构建和测试发现 | 成功。macOS arm64 Debug 测试预设有 81 个 CTest 目标 |
| 修改前基线 | 35 项中通过 34、失败 1、跳过 0。StatisticsRepositoryTest.rendersPersonalDataPanels 的像素为 #ff3c3c3c，期望 #ffffffff |
| A01 先测后修 | 新增 recovery 的 patch、full 在旧代码上失败，obsolete failure 通过。首轮架构和图选测 3/4，内存库同步初始化后又排队启动异步加载，失败提示未隐藏。同步快照覆盖排队请求后复测 4/4 |
| A02 先测后修 | rebuildsLinksIdempotently 只收到一个库的提交。coverFilesFollowDatabase(preserve-existing) 拒绝 SQL 后旧文件无法打开。symlinkedConnection 从别名写入后收到 0 批而应为 1 批。均在修复后通过 |
| 扩展选测 | 40 项中通过 39、失败 1、跳过 0，仅基线颜色断言失败。后续新增的头像补偿、私库隔离和事务用例随最终全量运行 |
| 第一轮全量 | 79 通过、2 失败、0 跳过。除基线外，下载期间锁头像被误报错误。恢复锁定时跳过图片的语义，未放松断言，增加提交计数检查 |
| 最终重点复测 | 架构、采集客户端、视频路径、NFO、图页、图调度和桌面运行时全部通过，7/7。另用 otool -L 检查 darkeye_graph_tests，Qt 框架依赖只有 Qt Core |
| 最终全量 | 81 项，79 通过、2 失败、0 跳过，282.80 秒。统计面板像素与基线完全相同。另一项是 MainWindowSmokeTest.actressDetailOpenModes 在分屏后按 Ctrl+O 时搜索框未显示，位置为 MainWindowSmokeTest.cpp 第 6094 行。该目标内新增的书架、图和记录联动检查通过 |
| 原生窗口复现 | 该用例在基线、扩展选测及第一轮全量中通过。最终全量失败后未改动源码，使用相同 Cocoa 环境连续单跑 3 次均通过。随后整个 darkeye_ui_smoke_tests 原样复跑 1/1 通过，内部 66 通过、0 失败、0 跳过。原因未确定，保留原快捷键断言与超时 |

最终全量的 QtTest 日志还有 19 条 SKIP 记录，按原因分为钥匙串未启用及 Windows 凭据 3、另行执行的 MyADS 拖动 2、真实数据和可选书架探针 3、缺少测试字体 2、Windows GPU 工具和可选性能基准 7、外部超分服务未配置 2。CTest 没有跳过整个目标。未读取用户真实库。

原生窗口复查命令如下。

```bash
(
  cd "$b/tests"
  export QT_QPA_PLATFORM=cocoa QT_QPA_PLATFORM_PLUGIN_PATH=$HOME/Qt/6.12.0/macos/plugins/platforms
  export TEMP=$PWD/native-ui-runtime TMP=$PWD/native-ui-runtime
  for n in 1 2 3; do ./darkeye_ui_smoke_tests actressDetailOpenModes; done
)
ctest --preset $p --output-on-failure -R '^darkeye_ui_smoke_tests$'
```

## 剩余风险和未验证项

- 当前机器没有 Windows x64/MSVC 环境。后续在 Windows 运行仓库的 windows-msvc-debug-tests 配置和 debug-tests 构建、测试预设，尤其复核文件占用、大小写和附加库路径。未修改平台限制。
- 基线统计颜色断言保留。可单跑 `ctest --preset macos-arm64-debug-tests -R statistics_repository --output-on-failure`，检查 StatisticsRepositoryTest.cpp 第 482 行的卡片像素、主题和缩放，另案处理。原生窗口仍有部分 QRhi 初始化警告，使用空连接的展示夹具也可见空 SQL 驱动警告。未将通过的渲染用例解读为跨平台渲染验收。
- 文件与 SQLite、WAL 下的多个数据库均不保证进程崩溃时跨介质原子性。中途退出可能留下新文件、旧文件或临时备份。若补偿异常，按提示保留备份，核查库中路径、文件内容和关联后再恢复或清理。自动采集或手动头像遇同名文件不覆盖旧版本，成功后可能保留未引用旧文件。部分历史清理路径仍是尽力删除，未模拟断电、磁盘故障或多进程同时替换文件。
- 文件缓存仍依赖路径、修改时间和大小。同路径同时间戳同大小的外部替换没有独立版本号。已验证应用内路径相同而尺寸不同的实际替换。应用外裸 SQL、外部文件操作、绕过 Transaction 的调用方外层事务不受此通知机制覆盖。
- 手动记录模型沿用 SQLite 连接内 total_changes 差值，仅适用于当前逐行提交模式与现有表结构，不能从该值推断任意触发器的业务含义。数据变更发生时有未提交编辑的页面优先保护草稿，保存、撤销或重新打开时核对最新数据。图失败若没有后续有效请求，需点击重试。
