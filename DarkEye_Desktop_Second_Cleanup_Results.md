# DarkEye 桌面端｜第二轮冗余清理执行结果

- 固定基线：`5ebedfd21f1f8bcb266c4753647e97671975dae9`（执行前后 `git rev-parse HEAD` 均为该值）。
- 起始工作树：`git status --short` 为空；本轮改动全部保留在工作树，未提交、未推送。
- 环境：macOS arm64，Qt 6.12.0，构建目录 `build/macos-arm64-debug-tests`。
- 实施顺序：DE2-01 → DE2-06 → DE2-02 → DE2-05 → DE2-03 → DE2-04。

## 逐项结果

| 任务 | 差异位置 | 行为等价性与差异 | 验证命令与结果 | 未验证 / 备注 |
|---|---|---|---|---|
| DE2-01 | `libs/database/src/database/repositories/StatisticsRepository.cpp`：匿名命名空间新增 `actressWeightsFromWorks()`；`actressHeights`、`actressDebutYears`、`cupDistribution`、`waistHipDistribution` 改用它。`tests/integration/StatisticsRepositoryTest.cpp` 新增 2 个用例。 | 抽出一份关系权重映射，`std::nullopt` 表示关系查询执行/读取失败，空 map 表示合法无关系。保持：scope<0 全量每人 1；scope=0 收藏演员；scope=1 身高按作品累计权重、其余三图每位演员计 1；scope=2 按观看次数加权；原有 favorite 缺失与无效测量过滤不变。**行为差异（单独测试）**：`cupDistribution` 原忽略关系查询 `exec` 失败并静默返回空，现在设置具体 SQL 错误并返回空；另外 helper 对读取后的 `lastError().isValid()` 统一报错。 | `cmake --build build/macos-arm64-debug-tests --target darkeye_integration_tests`；`ctest --test-dir build/macos-arm64-debug-tests -R '^darkeye_statistics_repository_tests$' --output-on-failure`。结果：QtTest `Totals: 15 passed, 0 failed, 0 skipped`。 | 仅临时库；未扩大到其他查询报错语义。 |
| DE2-06 | `libs/ui/components/WorkCompletenessIndicators.h/.cpp`：新增 `WorkCompletenessField` 与 `workCompletenessFields()`，由一份有序 `QT_TRANSLATE_NOOP("Darkeye", ...)` 元数据表生成；`workCompletenessKeys/Labels()` 改为投影。`libs/ui/pages/DataQualityWidget.cpp`：删除 `missingFieldDetail`/`missingFieldFocus`，字段卡、表格委托、缺失条目、提示与焦点全部读取元数据；`scan()` 一次计算 15 位 flags 再投影 13 位摘要。`tests/integration/MainWindowSmokeTest.cpp` 新增 `dataQualityFieldMetadataDrivesHintsAndRoutes`。 | 保留原 key 顺序、中文原串与 `Darkeye` 翻译上下文、编辑焦点 objectName、本地封面 `alternateCover || cover` 规则与备用/目录判定。`cn_title`、`cn_story` 的 `countedInSummary=false`，不计入 13 项总评；其余 13 项计入。InboxPage 调用与公共 API 签名不变。 | `cmake --build build/macos-arm64-debug-tests --target darkeye_integration_tests darkeye_ui_smoke_tests`；`ctest --test-dir build/macos-arm64-debug-tests -R '^darkeye_component_library_tests$'`：通过（QtTest `43 passed, 0 failed, 0 skipped`）。UI smoke：`_0` 26 passed、`_2` 24 passed、`_1` 25 passed / 1 failed（仅既有基线失败 `restoredTabsDeferInitialization`）。新增用例在 `_2` 中通过。 | 未重新生成 `.qm` 翻译文件；未做非中文界面人工验证。 |
| DE2-02 | `libs/ui/pages/StatisticsChartPage.cpp`：新增纯计算 `weightedPercentiles()` 与 `histogramThresholdLines()`；`histogram()` 在原有 NaN/范围过滤后计算一次并缓存 `m_percentiles`；`publishState()` 读取缓存并输出 `histogramThresholdLines` 属性（value + label）；`paintHistogram()` 遍历同一 helper/缓存绘制虚线，删除绘制侧重复排序与插值。`tests/integration/MainWindowSmokeTest.cpp` 扩展原 `histogramShowsPercentileLines`，新增 2 个用例。 | 插值算法、小数原始值（不按整数 bin 取整）、权重累计、P05=P95 单线及标签规则保持一致；KDE、直方图密度、整数 bin 取整逻辑未改。重复 repaint 不再重算；切范围/切指标（含非直方图与切回）使用新数据或清空。 | `cmake --build build/macos-arm64-debug-tests --target darkeye_ui_smoke_tests`；直接运行 3 个相关用例：`Totals: 5 passed, 0 failed, 0 skipped`；全量 UI smoke 分组 `_0` 中 3 个直方图用例均通过。 | 通过属性验证可绘线值/标签；未做像素级截图对比。 |
| DE2-05 | `libs/graph_view/include/graph_view/ForceViewRhiWidget.h`：声明私有 `writeLogicalNeighborMask(int, std::vector<uint8_t>&) const`。`libs/graph_view/src/ForceViewRhiWidget.cpp`：实现统一 BFS（frontier/visited/expandedHubs/深度过滤/mask 写入）；`updateNeighborMaskForHover/Selection` 只保留各自的 dirty、lastIndex、lastMask 语义。`libs/graph_view/tests/GpuSimulationTest.cpp` 新增 3 个用例。 | 两套 mask 与生命周期保持：非法索引时 hover 清当前 mask 并保留旧 lastIndex/lastMask；selection 清当前 mask 并同步清 lastMask、保留 lastSelectedIndex。退场着色、GPU 上传协议未改。 | `ctest --test-dir build/macos-arm64-debug-tests -R '^(darkeye_gpu_simulation_tests|darkeye_graph_page_rendering_tests)$' --output-on-failure`：均通过。`GpuSimulationTest`：`56 passed, 0 failed, 7 skipped`（2 个 Windows-only + 5 个可选 benchmark 跳过）；`GraphPageRenderingTest`：`18 passed, 0 failed, 0 skipped`。 | macOS Metal 后端已覆盖；Windows D3D 未验证。 |
| DE2-03 | `libs/graph_view/include/graph_view/ForceViewRhiWidget.h/.cpp`：新增私有 `resetFeedbackState(int nodeCount)`；`setGraph()` 空图分支、非空重建分支及 `libs/graph_view/src/ForceViewGraphUpdates.cpp` 的 `resetInteractionStateForGraphMutation()` 改为调用它。`GpuSimulationTest.cpp` 新增 `feedbackStateResetsAcrossGraphMutations`。 | 统一归零 hover/selection 当前、上一、退场索引、四个反馈进度、`m_feedbackAnimating`、4 个邻接/选择 mask（按 nodeCount 置零）与 `m_lastDimEdges`/`m_lastHighlightEdges`。保留各调用点的光环清理、鼠标光标/拖拽状态、拖拽 flag 清理、模拟重建、warmup、布局、`rebuildNeighborsFromEdges()` 及调用次序。 | 同上 `darkeye_gpu_simulation_tests`、`darkeye_graph_page_rendering_tests` 均通过；新增用例单独运行通过。 | 同上，Windows D3D 未验证。 |
| DE2-04 | `libs/dvd_scene/include/dvd_scene/DvdFrameScheduler.h`：删 `m_lastSubmissionMs` 及 3 处写入（保留 `m_lastRequestMs`、标记与 fallback）。`libs/graph_view/include/graph_view/ForceViewRhiWidget.h` / `src/ForceViewRhiWidget.cpp`：删 `m_rhiReady` 及 3 处写入（保留 QRhi 资源创建/重试/释放/初始化）。`libs/ui/components/DvdShelfView.h/.cpp`：删 `m_fanartLeft/Top/Width` 及写入（保留 `updateFanartGeometry()` 与控件更新）。`libs/ui/layouts/myads/PaneWidget.cpp`：删 `m_fadeActive` 及 3 处写入（保留动画对象、透明度、重定向、完成处理及动态属性 `fadeActive`）。 | 实施前对跟踪树 `git grep -n -w` 复核，六项均只有声明与写入，无条件编译/宏/测试/其他依赖。删除后再次 grep 全部为 0 处。 | 重点回归：`darkeye_dvd_scene_dpr_1/1.5`（含 `frameSchedulerTracksFeedbackRateAndFallback`）、`darkeye_shelf_page_tests`、`darkeye_myads_tests`、`darkeye_myads_drag_tests`、`darkeye_myads_demo_smoke`、`darkeye_graph_page_rendering_tests`、`darkeye_gpu_simulation_tests`、`darkeye_graph_view_demo_smoke`；最终全量中上述相关目标均通过。 | 聚焦运行 `DvdSceneTest::idleSparkleFreezesInReducedAndOffModes` 曾因帧数时序失败；临时恢复基线 `DvdFrameScheduler.h` 重编后同样失败（316/326 行），确认与本次删除无关的既有基线时序不稳定；全量运行通过。 |

## 全量测试

- 命令：`cmake --build build/macos-arm64-debug-tests`，随后 `ctest --test-dir build/macos-arm64-debug-tests --output-on-failure`。
- 结果：90 项中 89 项通过，1 项失败，0 项跳过。
- 失败项：`darkeye_ui_smoke_tests_1` 中的 `MainWindowSmokeTest::restoredTabsDeferInitialization`（`DataQualityDetails` 行数 0，期望 1，`MainWindowSmokeTest.cpp:6308`）。与上一轮清理结果记录的已知基线失败一致；单独运行同样复现，与本次改动路径无关。
- 重点用例通过数：
  - `darkeye_statistics_repository_tests`：15 passed / 0 failed / 0 skipped
  - `darkeye_component_library_tests`：43 passed / 0 failed / 0 skipped
  - `darkeye_gpu_simulation_tests`：56 passed / 0 failed / 7 skipped（Windows-only 2、可选 benchmark 5）
  - `darkeye_graph_page_rendering_tests`：18 passed / 0 failed / 0 skipped
  - UI smoke：`_0` 26 passed、`_2` 24 passed、`_1` 25 passed / 1 failed（既有基线失败）

## 未验证项与说明

- Windows x64 / MSVC / D3D 未构建、未运行；图谱 GPU 后端仅验证 macOS Metal。
- 未做人工 GUI 点击验证；由 QtTest（offscreen / cocoa）覆盖。
- 未重新生成或校验 `.qm` 译文文件；字段元数据保留原中文串与 `Darkeye` 翻译上下文，依赖既有翻译资源。
- 按要求未创建提交、未推送。
