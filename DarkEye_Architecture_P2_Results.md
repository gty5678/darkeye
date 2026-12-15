# DarkEye 架构精修 P2 执行记录

## 基准和范围

2026-12-15 在 Windows 11 x64、Visual Studio 2022、Qt 6.12.0 MSVC x64 Debug 上执行。用 `git status --short --branch`、`git rev-parse HEAD`、`git log -5 --oneline`、`git ls-remote origin refs/heads/main` 确认本地 main 与远程均为 `4d5ea5c5e183e19d23094a62eef56257992dd134`。P1 仍是工作树变更，按当前文件继续，未还原、暂存、提交或推送。基线取自 [P1 结果](DarkEye_Architecture_P1_Results.md) 和本地 `build/p1-acceptance.log`，未另跑改动前全量。P1 为 65 项中 62 通过，主题、统计失败，窗口冒烟超时。

## 实现和验收依据

| 编号 | 状态 | 入口及验证 |
| --- | --- | --- |
| P2-01 | 完成 | `apps/desktop/PageRegistry.{h,cpp}`、`WorkspaceController.cpp`、`MainWindow.cpp`。普通页 home 的标题、工厂、订阅、导航均在注册处，窗口测试核对目录和恢复限制。 |
| P2-02 | 完成 | `WorkspaceSelection.h`、`WorkspaceContext.{h,cpp}`、`PageRegistry.cpp`。关系图、时间轴和测试观察者使用同一注册接口。架构检查取消对图页面头文件的特例。 |
| P2-03 | 完成 | `libs/services/CMakeLists.txt` 及下表。优先独立构建迁移后的服务，再修改桌面层。未修改服务算法。 |
| P2-04 | 完成 | `apps/desktop/CaptureCoordinator.{h,cpp}` 中的 DesktopRuntime、`MainWindow` 与 `WorkspaceController`。测试见 `tests/integration/DesktopRuntimeTest.cpp` 和 `MainWindowSmokeTest.cpp`。 |

### 路由和关闭

| 入口 | 创建、命令和恢复 |
| --- | --- |
| home、mutiwork、shelf、actress、actor、chart、地图、av、inbox、图、时间轴、个人数据及管理页 | 按原字符串查 PageDescriptor，默认进入页面目录并可恢复。help 单列命令。setting 与独立详情保留特殊命令入口。 |
| actress_detail/switch 与 actress_detail/ID[/唯一后缀] | 切换页另存人物 ID，独立页固定人物。原有重定向、实体加载与失败分支保留。 |
| modify_actress/ID、modify_actor/ID、work_edit/ID | 仅参数化创建，依仓储校验实体，保留标题和异步加载。work_detail、actor_works 仍由控制器导航到书架。 |
| search/编码查询、tag/ID、maker/ID、label/ID、series/ID | 搜索结果或单独的筛选书架按参数重建，继续使用原解析器。 |
| new_work、work_cover/ID | 分别由注册工厂和已有作品编辑器创建。保存及恢复均调用 canRestore 排除。 |
| work_filters 和侧栏 | 复用过滤器并保留 KeepAlive，关闭归还原宿主。普通新标签仍在活动窗格创建，侧栏激活时使用根窗格。 |

命令可见性、标题和工厂由同一份描述读取。删除无人订阅的标签及批量状态创建信号，片商、厂牌共用 referenceRedirected。人物合并、编辑器保存、采集、图编辑等仍需要独特的导航策略，保留专用接线。控制器继续持有缓存、历史、命名布局和关闭否决。MyADS 真正关闭后发出 contentClosed，控制器当场解绑选择、移除路由并取消 changed 订阅，无需等到 deleteLater。分屏移动使用原控件。未改变 workspace-v2.json。

### 选择流

| 来源 | Graph | Timeline |
| --- | --- | --- |
| 作品列表 | 已应用筛选的作品 ID | 已应用筛选的摘要 |
| 主书架、分类书架 | 展开作品或筛选 ID，返回动画期间 Hold | 聚焦作品或筛选摘要 |
| 人物列表、出身地地图 | 人物筛选、显式女演员集合 | 保留之前来源 |
| 女演员详情与女演员编辑器 | 当前人物 | 当前人物 |
| 已有作品编辑器 | 单作品 | 保留之前来源 |

SelectionProvider 提供独立读取函数。SelectionConsumer 声明单个通道、应用回调和可选就绪、批次刷新条件。WorkspaceContext 按通道保留 QPointer 来源，按需读取一次并分发，回调重入后用修订号终止旧分发。切换到消费者保留来源，图可初始化同窗格的隐藏主书架，时间轴可从其他窗格找当前来源。无选择、显式空集合和 Hold 沿用 WorkspaceSelection.cpp 的不同投影。图到 DVD 导航检查发送页是否仍注册，导航期间暂缓回写。人物关联随对应数据提交重算。pagesUpdated 只表示同步订阅执行完，异步页面在结果生效后再发布。消费者主动 detach 或销毁即解绑。

### 共享图和关停

Application 持有 DesktopRuntime。运行时持有 changes、graph、capture 并只调用一次 observe 和 connectGraph。未传 runtime 的兼容窗口创建自己的运行时，生产窗口直接使用注入实例。页面保留视图及会话。创建运行时不加载全图，QRhi 预热、手动刷新与图调度仍分开。应用先停 API 和采集，关闭外部服务，释放窗口、页面和会话，再释放运行时和数据库。窗口显式先销毁控制器和中央控件，避免兼容路径提前销毁图。

图任务只捕获连接参数、ID 和结果承诺，工作线程使用独立只读连接。运行时释放时 watcher 断开投递，界面线程不等待全局线程池。关停测试分别在队列中、任务已提交到线程池后销毁运行时，等待工作线程结束并核对无回调及连接泄漏。无窗口补丁测试沿用故障注入、下次提交恢复、全图对照和展示通知次数断言。

## Services 归类与依赖

公共头与实现对称分组。collection 管理实体查询、编辑、维护及引用数据交换，capture 负责同步、采集入库，media 负责跨业务的封面、剧照、下载与视频，external 管理外部翻译、模型和更新，graph 调度图任务。采集协议和调度器保留 crawler，采集与图片下载共用的私有头保留 src/PendingReply.h。仓库内调用方均已更新，未发现安装导出或独立外部头文件兼容契约。移动包含 P1 尚未跟踪的文件，以下列出完整路径以便审查。

| 项目 | 修改前 | 修改后 |
| --- | --- | --- |
| 生产模块 | 17 | 17 |
| darkeye_services PUBLIC | graph、infra、database、Qt6::Network | 同左 |
| darkeye_services PRIVATE | gui_utils、Qt6::Gui | 同左 |
| darkeye_graph | 无业务模块和 Qt SQL 依赖 | 同左 |

递归源文件列表和 AUTOMOC 保持不变，更新四个 qt_wrap_cpp 头路径。核对生成的 tests/ModuleGraph.cmake 和 CMake 差异。负例在 build/p2-negative/libs/services/src/media/Invalid.cpp 引用 QWidget，CheckArchitecture.cmake 按预期报 UI include at write boundary，未污染生产源码。

| 原路径 | 新路径 |
| --- | --- |
| `libs/services/include/services/WorkQueryService.h` | `libs/services/include/services/collection/WorkQueryService.h` |
| `libs/services/src/WorkQueryService.cpp` | `libs/services/src/collection/WorkQueryService.cpp` |
| `libs/services/include/services/WorkEditingService.h` | `libs/services/include/services/collection/WorkEditingService.h` |
| `libs/services/src/WorkEditingService.cpp` | `libs/services/src/collection/WorkEditingService.cpp` |
| `libs/services/include/services/WorkMaintenanceService.h` | `libs/services/include/services/collection/WorkMaintenanceService.h` |
| `libs/services/src/services/WorkMaintenanceService.cpp` | `libs/services/src/collection/WorkMaintenanceService.cpp` |
| `libs/services/include/services/PersonQueryService.h` | `libs/services/include/services/collection/PersonQueryService.h` |
| `libs/services/src/PersonQueryService.cpp` | `libs/services/src/collection/PersonQueryService.cpp` |
| `libs/services/include/services/ReferenceBatchService.h` | `libs/services/include/services/collection/ReferenceBatchService.h` |
| `libs/services/src/services/ReferenceBatchService.cpp` | `libs/services/src/collection/ReferenceBatchService.cpp` |
| `libs/services/include/services/ReferenceJsonService.h` | `libs/services/include/services/collection/ReferenceJsonService.h` |
| `libs/services/src/services/ReferenceJsonService.cpp` | `libs/services/src/collection/ReferenceJsonService.cpp` |
| `libs/services/include/services/WorkCoverStorage.h` | `libs/services/include/services/media/WorkCoverStorage.h` |
| `libs/services/src/WorkCoverStorage.cpp` | `libs/services/src/media/WorkCoverStorage.cpp` |
| `libs/services/include/services/SpineThumbnail.h` | `libs/services/include/services/media/SpineThumbnail.h` |
| `libs/services/src/SpineThumbnail.cpp` | `libs/services/src/media/SpineThumbnail.cpp` |
| `libs/services/include/services/FanartFiles.h` | `libs/services/include/services/media/FanartFiles.h` |
| `libs/services/src/FanartFiles.cpp` | `libs/services/src/media/FanartFiles.cpp` |
| `libs/services/include/services/ImageFetchService.h` | `libs/services/include/services/media/ImageFetchService.h` |
| `libs/services/src/services/ImageFetchService.cpp` | `libs/services/src/media/ImageFetchService.cpp` |
| `libs/services/include/services/VideoLibraryService.h` | `libs/services/include/services/media/VideoLibraryService.h` |
| `libs/services/src/services/VideoLibraryService.cpp` | `libs/services/src/media/VideoLibraryService.cpp` |
| `libs/services/include/services/GraphManager.h` | `libs/services/include/services/graph/GraphManager.h` |
| `libs/services/src/GraphManager.cpp` | `libs/services/src/graph/GraphManager.cpp` |
| `libs/services/include/services/LlamaRuntime.h` | `libs/services/include/services/external/LlamaRuntime.h` |
| `libs/services/src/services/LlamaRuntime.cpp` | `libs/services/src/external/LlamaRuntime.cpp` |
| `libs/services/include/services/LlmTranslationService.h` | `libs/services/include/services/external/LlmTranslationService.h` |
| `libs/services/src/services/LlmTranslationService.cpp` | `libs/services/src/external/LlmTranslationService.cpp` |
| `libs/services/include/services/BatchTranslationService.h` | `libs/services/include/services/external/BatchTranslationService.h` |
| `libs/services/src/services/BatchTranslationService.cpp` | `libs/services/src/external/BatchTranslationService.cpp` |
| `libs/services/include/services/UpdateService.h` | `libs/services/include/services/external/UpdateService.h` |
| `libs/services/src/services/UpdateService.cpp` | `libs/services/src/external/UpdateService.cpp` |
| `libs/services/include/services/CrawlerPersistenceService.h` | `libs/services/include/services/capture/CrawlerPersistenceService.h` |
| `libs/services/src/services/CrawlerPersistenceService.cpp` | `libs/services/src/capture/CrawlerPersistenceService.cpp` |
| `libs/services/include/services/ActressSyncService.h` | `libs/services/include/services/capture/ActressSyncService.h` |
| `libs/services/src/services/ActressSyncService.cpp` | `libs/services/src/capture/ActressSyncService.cpp` |
| `libs/services/include/services/TopActressSyncService.h` | `libs/services/include/services/capture/TopActressSyncService.h` |
| `libs/services/src/services/TopActressSyncService.cpp` | `libs/services/src/capture/TopActressSyncService.cpp` |

## Windows 构建与回归

从 VS Community 2022 的 Launch-VsDevShell.ps1 初始化 amd64，使用 VS 自带 CMake、vcpkg 及 Ninja。沿用 P1 的进程级 /Z7。以下按实际阶段列出命令，日志在 Git 忽略的 build 目录。

```powershell
$env:Qt6_DIR = 'C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6'
$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'
$env:_CL_ = '/Z7'
cmake --list-presets
ctest --list-presets
ctest --preset debug-tests -N
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests -R 'architecture|desktop_runtime|services|graph_schema' --output-on-failure
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests -R 'desktop_runtime|architecture' --output-on-failure
cmake --preset windows-msvc-debug-tests -DDARKEYE_BUILD_DEMOS=ON
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests -R 'demo|component_gallery|desktop_runtime|architecture' --output-on-failure
ctest --preset debug-tests -R 'render3d_dvd_smoke|dvd_json_loader' --output-on-failure
cmake --preset windows-msvc-debug-tests -DDARKEYE_BUILD_DEMOS=OFF
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests --output-on-failure -j 4
ctest --preset debug-tests -R 'architecture|desktop_runtime|shelf_page|myads' --output-on-failure
git diff --check
```

| 阶段 | 结果 |
| --- | --- |
| 路径迁移 | 配置、完整构建成功。[架构、图模式和运行时](build/p2-service.log) 3/3 通过。 |
| 桌面改造 | 构建成功。[架构及无窗口运行时](build/p2-runtime.log) 2/2 通过。[首轮原生窗口](build/p2-native.txt) 4 个业务用例及初始化、清理共 6/6 通过。 |
| 启用 Demo | 共注册 80 项。构建成功。[首批](build/p2-demo.log) 15/15、[补测](build/p2-demo-extra.log) 2/2 通过，覆盖全部 15 个新增目标及架构、运行时。 |
| 关闭 Demo 后[全量](build/p2-full.log) | 65 项中 61 通过，3 个断言失败目标，1 个超时，目标级跳过 0，611.07 秒。作品、人物、图渲染、图模式、启动及 MyADS 通过。WorkPageTest 包含 olderSelectionDeliveredLast。 |
| [串行重点复跑](build/p2-selected.log) | 5/5 通过，74.85 秒，含架构、MyADS、拖动、书架和无窗口运行时。 |

### 失败、复跑和限制

- [主题](build/p2-theme.txt) 和 [统计](build/p2-statistics.txt) 按原 offscreen 环境分别执行 `darkeye_widgets_tests.exe ThemeServiceTest` 和 `darkeye_integration_tests.exe StatisticsRepositoryTest`。前者 19 通过 1 失败，ThemeServiceTest.cpp 第 475 行表头像素实际 #ff333333、期望 #fff4f4f4。后者 7 通过 1 失败，StatisticsRepositoryTest.cpp 第 515 行横向滚动范围未大于零。均与 P1 相同。
- [书架首次记录](build/p2-shelf-first.txt) 26 通过、1 失败、2 跳过。ShelfPageTest.cpp 第 672 行点击标题后仍处于展开状态，P1 全量没有这一失败。串行复跑整组 27 通过、0 失败、2 跳过。原因未确定，保留偶发失败风险。书架两个真实库及性能探针、GPU 六个可选探针未运行，MyADS 原生套件跳过的两个拖动场景由专用拖动目标执行。
- [原生窗口整组](build/p2-smoke-full.txt) 在 workspaceSearchAndSessionLifecycle 期间达到 240.10 秒上限，此前 43 条 PASS，未报断言失败。保留 CTest 原超时、Windows 原生平台和 QRhi 后端。与 P1 相同，整组未通过。
- 全量启动后在原生窗口目标运行前用 `cmake --build --preset debug-tests --parallel 4 --target darkeye_ui_smoke_tests` 加入立即重开测试。后续仅补充和修正测试，使用六路构建后直接分组运行 `darkeye_ui_smoke_tests.exe <用例名列表> -v1 -o <日志>,txt`。各组名称和断言见下列 QtTest 日志，计数含初始化和清理。分组运行不能代替整组时限验收。
- [窗口联动与布局分组](build/p2-native-final.txt) 10 通过、1 失败。新增重开用例最初在图页隐藏时读取了旧渲染快照。`libs/graph_view/src/GraphViewWidget.cpp` 在隐藏期间合并更新。测试改为先确认筛选为空，重新显示图页，再检查可见性和节点为空，保留原图的空集合断言。最终[验证](build/p2-verified.txt) 5/5 通过，覆盖注册目录、已删除作品、旧 ID 重定向、临时移除表造成的查询失败、模拟消费者解绑、图页移动和立即重开、注入运行时的共享图更新。
- [其余原生窗口用例](build/p2-native-rest.txt) 18 通过、1 失败，0 跳过。[封面用例单独复跑](build/p2-cover.txt) 含初始化清理 2 通过、1 失败。`savesAndPreviewsProcessedWorkCover` 要求保存后删除 `nested/original-upscale.jpg`。当前 `WorkEditingService.cpp` 仅将符合 UUID 命名的旧封面纳入清理，还限制嵌套路径。P1 整组在到达此项前已超时，不能从旧记录判断其基线。按 P2 范围保留文件保护和原断言，未扩展删除策略。该分组失败不计作全量 CTest 的第五个失败目标。
- 四项完成状态指代码实施及专项验证。全量仍有以上失败，未验证 macOS、Release 和可选性能探针。未修改测试超时或渲染后端。`git diff --check` 通过。架构说明同步至 docs 下 zh、zh-TW、ja 和 ko 的 architecture.md。
