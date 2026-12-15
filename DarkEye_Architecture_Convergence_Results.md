# DarkEye 架构收束执行记录

## 范围与重现

2026-12-15，Windows x64，VS 2022 Community 17.14.37、MSVC 14.44、Qt 6.12.0 msvc2022_64、VS 自带 CMake、Ninja 和 vcpkg。开工时 main、远程 main 与最终 HEAD 均为 `8e6de2309b6598fa0ccd6ebf5686cd0046d31ae1`。在 `codex/architecture-convergence` 工作树实施。没有暂存、提交、推送或发布。

最初保留 .gitignore、docs/zh/architecture-refactoring.md、WorkTagSelector.cpp、StatisticsChartPage.cpp、StatisticsRepositoryTest.cpp、WorkPageTest.cpp、ThemeServiceTest.cpp 的本地修改。工作期间还观察到另一批组件、渲染和测试改动，包含 MainWindow、MyADS、ShelfPageTest 等共享文件中的不同区段。全量结果反映构建时的混合工作树。不能把这些并行改动或其效果全部算在本任务名下。提交时按区段检查。

```powershell
git status -sb
git switch -c codex/architecture-convergence
git rev-parse HEAD
git log -5 --oneline
git ls-remote origin refs/heads/main
& 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/Tools/Launch-VsDevShell.ps1' -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'
$env:Qt6_DIR = 'C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6'
$env:PATH = "C:/Qt/6.12.0/msvc2022_64/bin;$env:PATH"
$env:_CL_ = '/Z7'
cmake --list-presets
ctest --list-presets
cmake --preset windows-msvc-debug-tests -U DARKEYE_NODE_EXECUTABLE
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests -N
ctest --preset debug-tests -j 4 --output-on-failure
cmake --preset windows-msvc-debug-tests -DDARKEYE_BUILD_DEMOS=ON
cmake --build --preset debug-tests --parallel 6
cmake --preset windows-msvc-debug-tests -DDARKEYE_BUILD_DEMOS=OFF
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests -j 2 --output-on-failure
cmake --preset windows-msvc-release
cmake --build --preset release --parallel 4
git diff --check
```

首次普通构建报 C1902，后续在原生开发环境使用进程级 /Z7。基线未清 Node 缓存，复跑时才使用上面的 -U。构建中间发现测试程序被占用（LNK1168），一次改用 build/ac-local.cmake 临时指定工作区测试输出名，最终已用 `-U CMAKE_PROJECT_INCLUDE` 恢复标准目标。遇到 Ninja 日志重整冲突后重新生成成功。

## 任务与证据

| 编号 | 状态 | 路径、判定及验证 |
|---|---|---|
| AC-00 | 完成 | 比较 build/ac-before.cmake 与 build/windows-msvc-debug-tests/tests/ModuleGraph.cmake。检查目标、生产调用、测试、Qt 信号、资源路径和 Demo，基线见下表。 |
| AC-01 | 完成 | apps/desktop/PageRegistry.{h,cpp} 与 WorkspaceController.cpp 共享 resolve。未知路由、错误 ID 和非法后缀拒绝。canRestore 判断结构，创建时验证实体，旧 ID 仍可重定向。创建分类页和激活主书架后筛选分开。WorkspaceWidget.cpp 依据已有 current_content_id 区分被过滤的标签和主动留空的窗格。MainWindowSmokeTest 覆盖恢复、人物模式、分屏、关闭否决及重开。 |
| AC-02 | 完成 | database/repositories/WorkRepository.{h,cpp} 删除 15 参数入口，WorkEditingService 与 CrawlerPersistenceService 传 Update。可选资源缺省保留、空值清空、有值替换，备用封面同时携带预期值。保留事务、失败回滚和私库通知。WorkRepositoryTest、WorkPageTest、DesktopRuntimeTest、CrawlerPersistenceTest 验证。 |
| AC-03 | 部分完成 | services/src/media/ManagedImages_p.h、WorkCoverStorage.cpp、FanartFiles.cpp 与上述两个服务共用路径、摘要、引用检查及清理。保留 ResourceJournal 已有只读扫描和显式修复。DesktopRuntimeTest 涵盖未知 UUID、共享、锁定、失败补偿及恢复，窗口测试保留嵌套文件删除断言。未在本机穷举各平台链接和所有文件系统故障。 |
| AC-04 | 部分完成 | tests/CMakeLists.txt、support/RunWindowGroup.cmake 按 -functions 返回的真实 Qt 槽分三组，含条件编译和数据行，保持串行、每组 240 秒。输出文本及 JUnit。ShelfPageTest 先验证标题确实位于可见封面。DvdShelfView.cpp 的 CoverTitle 直接处理左键合盒，拖动达到阈值时把按下事件交还场景，不改变右键等路径。CI 对 PR 和 main push 使用原生 Windows 和 macOS Release 全测。提取 .github/actions/native-tools 复用发布准备，保留打包、签名、触发与发布步骤。三个 YAML 已解析，未触发远程作业。 |
| AC-05 | 完成 | ui/pages/CoverSourceDraft.h、AddWorkTabPage3.{h,cpp}、AddWorkCoverSources.cpp 集中来源基线、表单值、待合并采集和优先来源。无窗口用例验证手动移除、合并、去重和切换。图片控件脏状态、异步请求编号及窗口关闭否决继续归页面，持久化归 saveWorkEdit。 |
| AC-06 | 完成 | Application.cpp 持有运行时，MainWindow.{h,cpp} 要求非空引用。迁移 MainWindowSmokeTest 和 tests/demos/ui_snapshot/main.cpp。关停仍由 Application 先停 API 和采集，再释放窗口、运行时、数据库。 |
| AC-07 | 完成 | 单一 services 库。FanartFiles、ImageFetchService 与 WorkCoverStorage 共用 JPEG 白底合成，剧照和封面复用流复制与错误检查。内部工具不从 include 导出。 |
| AC-08 | 完成 | 下表列出删除和保留依据。没有批量删除 Qt 槽、资源、迁移或设置。 |
| AC-09 | 部分完成 | tests/support/Architecture.cmake 增加直接 Qt Widgets 链接检查，CheckArchitecture.cmake 拦截传递 UI 依赖和 Database → Services。四语 docs/*/architecture.md 已更新。macOS、托管 CI 仍需原生验证。 |

## 清理和保留依据

| 原入口或候选 | 处理与依据 |
|---|---|
| PageRegistry::resolveWorkspaceRoute、控制器的 isRecentEntityRoute 和重复切分 | 改用 ResolvedRoute、redirectedId 和 isRecentEntity，普通页沿用 PageDescriptor。原先缺失键会读到默认可恢复值。窗口测试验证拒绝及兼容。 |
| MainWindow 内部 new DesktopRuntime | 生产已注入，测试与快照 Demo 显式创建。无双重创建路径。 |
| WorkRepository::updateComplete 长重载 | 已迁移两处生产及测试调用。insertComplete 新建、supplementDetails 补充、updateDetails 仅字段写入，提交点不同，继续共享内部字段写入。 |
| generatedCover UUID 正则及采集失败直接 remove | 删除名称推断与无条件清理，改用私有 media::cleanImage。未知 UUID 仍保留，现进程生成且未共享的嵌套封面可删除。 |
| AddWorkTabPage3 旧命名和重复清空 | 当前注册工厂仍创建该类。改用来源草稿，不改对象名、持久化键或工作区格式。 |
| DataChangeNotifier::publish、创建信号 | publish 仍用于 DesktopRuntimeTest 合批和重入测试，生产写入仍由事务提交触发。页面创建信号接入控制器、选择通道及导航，保留。 |
| SummaryQueryWidget | QSqlQueryModel 接收绑定语言的只读资源查询，保留已有单文件例外。移动它需要暴露活动 SQL 查询或改变分页模型，未新增写入口。 |
| 设置、图和构建 | 最近记录、重定向、具名布局生命周期不同。业务 SQLite addDatabase 仅见 SqliteConnection.cpp。已有门禁检查同步图加载、选择分派及 SQL。未证明可删除的 CMake 链接、平台资源、翻译、着色器、旧布局、HTTP、平面页和 DVD 入口均保留。 |

删除或替换了长写入、隐藏构造、独立字符串重定向入口、最近记录黑名单和 UUID 归属判断五条旧路径。新增公开值类型 PageRegistry::ResolvedRoute 和 WorkRepository::Update，不增加生产库。17 个生产目标、39 条去重内部直接依赖边，生成文件前后一致。向副本追加 `list(APPEND deps_darkeye_database darkeye_ui)` 后执行 `cmake -DGRAPH=... -DROOT=... -P tests/support/CheckArchitecture.cmake`，按预期报 Reverse write boundary dependency，真实图通过。

| 服务目录 | 改前直接引用其他服务分类 | 改后 |
|---|---|---|
| capture | crawler、external、media | 相同，复用媒体清理 |
| collection | media | 相同 |
| graph、media、external、crawler | 未发现跨分类直接包含 | 相同 |

按 include 和 src 中的服务头路径核对。graph 不依赖采集，媒体不依赖页面。公开链接 graph、infra、database、Qt Network 和私有 gui_utils、Qt Gui 未改变。核心 cpp 行数（HEAD → 验收工作树，含并行修改）为 MainWindow 1104 → 1104，PageRegistry 682 → 727，WorkspaceController 932 → 922，WorkRepository 1646 → 1639，AddWorkTabPage3 2326 → 2302，WorkEditingService 142 → 117。

## 资源行为矩阵

| 类别 | 写入 / 引用 | 清理和恢复 |
|---|---|---|
| 用户原图、历史封面、头像 | 选取后导入，头像仍走人物保存流程 | 不凭后缀或 UUID 删除。未知来源保留并提示，头像继续由现有人物和维护入口核验。 |
| 表单导入、剧照、超分 | 临时写入后发布，稳定路径替换检查共享并准备 ResourceJournal | 进程内最多 2048 个路径摘要，清理时校验根、链接、内容和库内引用。在 SQLite 写锁下核对后删除。记录淘汰、重启、内容变化时保守保留。 |
| 下载 | 自动采集使用独立文件、独立更新，表单预览另存草稿 | 采集失败复用安全清理，数据库无法打开时保留并报告。 |
| 缓存、临时文件 | 缩略图可重建，暂存由临时文件对象和现有日志管理 | 不作为用户原图清理。普通检查只读，显式修复只处理符合日志校验的缺失文件。 |

SQLite 与文件系统没有共同事务。摘要无法排除外部进程在校验后替换同一路径的竞态，也不证明跨库归属。未改 schema 或引入第二套持久化日志。若要求跨重启自动回收，需另行决定是否保存持久化来源证据。

## 回归轨迹

以下为 CTest 目标计数。日志位于本机忽略的 build/ 下。每轮均执行完整列表，单独复跑另列。

| 日志 | 通过 / 总数 | 失败、超时和未运行 |
|---|---|---|
| ac-base.log | 61 / 65，499.20 秒 | WorkPage 失败，窗口 240.10 秒超时。Node 路径过期，crawler_merge 与 crawler_browser_recovery 未运行。主题 1.63 秒、统计 2.76 秒、书架 56.02 秒通过。 |
| ac-final.log | 65 / 67，477.36 秒 | 书架点击未合盒、人物页失败。无超时或未运行。 |
| ac-accept.log | 63 / 67，471.73 秒 | 采集刷新、书架、窗口 0 和 2 失败。无超时或未运行。 |

- 先前工作树中的主题与统计修改随基线一起验证，没有在干净 HEAD 单独回退复现。作品页单跑 84.97 秒通过，人物页单跑 38 个 QtTest 结果通过（含初始化和清理）。首次失败缺少用例输出，未断言具体根因。本次为两者补充独立文本日志。
- 原窗口单组在 openWorkEditorKeepsMergedAssociations 开始后超时，之前已记录 savesAndPreviewsProcessedWorkCover 失败。按编译出的槽列表分组后，首轮计时显示 exposesAllPrimaryNavigationPages 39.821 秒、navigationBarOpensPages 13.218 秒。原生 D3D11 日志记录了 QRhi 初始化与释放。没有证据将超时归结为某个 GPU 死锁。分组暴露的旧窗格、窗口子对象查找均已修复，ac-final 三组分别用时 94.22、42.68、40.30 秒。
- ac-accept 中设置背景色和屏外头像断言来自并行修改，该批修改随后又调整了颜色属性初始化和头像来源检查。未回退这些区段。采集刷新失败在 ac-refresh.txt 复现为下载开始信号 0 次而预期 1 次。已将通知恢复到目的路径校验之前，仍拒绝无效写入。
- 书架两次失败都在点击标题后的即时合盒检查。即使检查标题可见并处于前封面内也复现，排除了单靠延时解决的方案。标题点击不再依赖下方网格命中。原有合盒、隐藏、关闭动画与重开断言保留。用 `darkeye_integration_tests.exe ShelfPageTest nativeRenderingAndActions -v1` 连续三次通过，详见 windows-msvc-debug-tests/tests/ac-shelf-{1,2,3}.txt。
- Debug Demo ON 和 OFF 均构建，包含 darkeye_ui_snapshot。Windows Release 无测试构建成功（ac-release3.log）。未执行 macOS ARM64、Release 全测、托管原生 GPU 或实际发布任务。托管 runner 的 GPU 能力待 CI 验证。

## 最终验收

`build/ac-result.log` 记录 Windows Debug 的 67/67 个 CTest 目标通过，0 失败、0 超时、0 未运行，471.04 秒。原 65 个目标中的窗口组改为三个串行组，因此共 67 个。三个窗口组分别为 86.84、41.85、39.17 秒。书架 54.95 秒，采集刷新 7.96 秒。Debug Demo 构建见 ac-demo4.log，关闭 Demo 后的构建见 ac-b9.log。最终依赖图与基线 SHA-256 相同，git diff --check 通过。

QtTest 独立日志中，三个窗口组分别通过 24、24、22 个结果，含各组初始化与清理。人物页 38 通过，作品页 39 通过、1 个真实库探针跳过，书架 27 通过、2 个现有书架和性能探针跳过。未指定真实数据目录或主动开启探针。此处为指定文件的 QtTest 结果，不推算为全仓用例总数。日志在 build/windows-msvc-debug-tests/tests 下。全量期间 ApplicationStartupTest.cpp 有并行修改，随后确认启动目标已是最新，并复跑架构和首次启动，2/2 通过，见 build/ac-startup.log。

## 建议提交划分

按 AC-01 路由和恢复、AC-02 写入请求、AC-03/07 媒体与采集补偿、AC-05 编辑草稿、AC-06 运行时注入、AC-04 书架及 CI、AC-08/09 架构门禁和文档拆分。测试随对应生产变更提交。共享文件只选相关区段。
