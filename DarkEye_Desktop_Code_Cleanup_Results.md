# DarkEye｜桌面端代码精简与冗余清理结果

执行基线：`2d43bb79`（审核基线 `5aa12075` 之后的启动优化提交，按符号重新核对）
执行平台：macOS arm64（Apple Silicon），Qt 6.12.0，`macos-arm64-debug-tests` 预设
范围：仅 Qt/C++ 桌面端；浏览器扩展、Mosaic、打包配置、schema、图 CPU/GPU 后端均未改动。

## 提交

| 顺序 | 提交 | 任务 |
|---|---|---|
| 1 | `37315073` | P0 DE-01 NFO 测试迁移到 `preflight → applyEntry`，删除旧包装 |
| 2 | `30f06b57` | P0 DE-02 删除无调用的 `hasCoverReference`、`cancelAll` |
| 3 | `ddc8c311` | P1 DE-05 复用 `querySql::execute` 处理等价 SQL 错误 |
| 4 | `1570f6ba` | P1 DE-06 汇总页复用 `ModelSearchBar` |
| 5 | `a56cb8ee` | P2 DE-07 归并图谱顶点缓冲扩容 |
| 6 | `690b9fa1` | P2 DE-08 移除 `CalloutTooltip` 颜色覆盖状态 |

## 验收表

| 任务 | 删除 / 保留 | 重复维护点变化 | 受影响用户操作 | 对照用例 | 结果 |
|---|---|---|---|---|---|
| DE-01 | 删除 `nfo::importNfo` 声明、定义和 `legacy` 标志；删除 `writeEntry` 包装（实现并入 `applyEntry`）、`sourceFanartFiles` 与成功后删源图分支。保留 `createdFanartFiles` 回滚、事务、失效预检防护、预览、旧 NFO 读取。 | 9 处测试调用改为测试内 `importEntryAsDesktop`（仅串联 `preflight → applyEntry`，结果区分 `PreflightFailed / NotActionable / WriteFailed / Imported`）；MDCZ 剧照迁移不再承担删源图副作用。 | 设置页 NFO 导入路径不变；不再存在仅旧测试入口触发的删源行为。 | `darkeye_nfo_import_tests`：导出再导入、别称/人物归类、FillMissing/Merge、Preview、重复番号、过期计划与回滚；`mdczFanartMigration` 在真实入口断言成功/失败时源图字节不变、目标图与远端 URL 顺序不变。 | 通过 |
| DE-02 | 删除 `WorkRepository::hasCoverReference`、`ImageFetchService::cancelAll`。保留在用 `referencesImageFile`、`cancel(requestId)` 及下载取消/回调。 | 去掉两个仅有声明与定义的窄接口。 | 无用户可见操作变化。 | `darkeye_work_maintenance_tests`、`darkeye_image_fetch_tests`；全仓 `git grep` 无剩余引用。 | 通过 |
| DE-05 | 21 处等价 `!query.exec()` 错误处理替换为 `querySql::execute`：Work 9、Reference 9、Person 1、Private 1、Statistics 1。保留 `qWarning` 诊断分支（Work 3）与无错误指针的静默 `exists`（Reference/Person 各 1）、`query.next()`、受影响行数判断和事务。 | 消除 21 段重复的 `exec → lastError().text() → 返回原值` 结构，未新增通用 DAO。 | 无行为变化；错误文案与返回值保持一致。 | `darkeye_work_repository_tests`（新增 `queryFailuresPreserveEmptyResultsAndErrors` 覆盖合法空结果、缺表失败、有/无错误指针）、`darkeye_private_repository_tests`、`darkeye_public_repository_tests`、`darkeye_statistics_repository_tests`、`darkeye_work_maintenance_tests`、`darkeye_work_page_tests`。 | 通过 |
| DE-06 | 步骤 A：`ModelSearchBar` 增加两个可选行为（命中列滚动、无匹配沿用“无搜索结果”），汇总页删除自建输入框/计数/上下按钮/逐行匹配/键盘过滤与导航逻辑。步骤 B：厂牌页、片商页**暂缓**，避免为编辑保留选择、切表、表外 `detail`、延迟重算堆叠配置开关。 | 汇总页与个人记录、批量状态页共用查找条；保留代理模型行号、命中列滚动、原无结果文案、可访问名称与按钮语义。 | 汇总页搜索、排序、切换三种汇总类型、刷新；片商/厂牌页行为不变。 | `MainWindowSmokeTest::summarySearchKeyboardNavigation`、`summarySearchModesAndSorting`（新增：三种模式、空词/无结果、排序命中、刷新后命中行）、`makerManagementSearchMatchesPythonBehavior`；`darkeye_personal_record_management_tests`、`darkeye_work_page_tests`。 | 通过（步骤 B 延期） |
| DE-07 | 抽取文件内 `ensureDynamicVertexBuffer`；普通与文字缓冲仍各自持有缓冲对象、容量与日志来源，保留最小 4096/1.5 倍扩容、失败归零和析构时序。 | 两段扩容逻辑合并为一处。 | 图谱绘制（无行为变化）。 | `darkeye_graph_page_rendering_tests`、`darkeye_graph_tests`、`darkeye_graph_schema_tests`、`darkeye_graph_view_physics_tests`、`darkeye_graph_view_demo_smoke`（macOS Metal）。 | macOS 通过；Windows D3D 未验证 |
| DE-08 | 删除 `CalloutTooltip::setTokens/clearTokens`、`m_overrideTokens` 及读取分支；保留构造函数、`showFor`、主题服务、默认主题与组件库示例。 | 去掉不可达的主题覆盖状态。 | 悬停提示框主题跟随 ThemeService。 | `darkeye_component_library_tests`、`darkeye_component_gallery_smoke`。 | 通过 |

## 完整测试与已知基线失败

- 命令：`cmake --build --preset macos-arm64-debug-tests`，随后 `ctest --preset macos-arm64-debug-tests --output-on-failure`。
- 结果：90 项中 88 项通过，2 项失败：
  - `darkeye_ui_smoke_tests_1`：`MainWindowSmokeTest::restoredTabsDeferInitialization` 的 `DataQualityDetails` 行数超时。已在 `2d43bb79`（本次改动之前，临时还原变更后重编）复现同样失败，属于已知基线失败。
  - `darkeye_ui_smoke_tests_2`：`MainWindowSmokeTest::savesAndPreviewsProcessedWorkCover` 在整套运行时失败，单独重跑通过，为时序/环境相关的基线不稳定用例，与本次改动路径无关。
- 受影响重点用例均为通过：`darkeye_nfo_import_tests`、`darkeye_work_maintenance_tests`、`darkeye_image_fetch_tests`、`darkeye_work_repository_tests`、`darkeye_private_repository_tests`、`darkeye_public_repository_tests`、`darkeye_statistics_repository_tests`、`darkeye_work_page_tests`、`darkeye_personal_record_management_tests`、`darkeye_component_library_tests`、`darkeye_component_gallery_smoke`、`darkeye_graph_page_rendering_tests`、`darkeye_graph_tests`、`darkeye_graph_view_physics_tests`、`darkeye_graph_view_demo_smoke`，以及 `MainWindowSmokeTest` 的搜索相关三个用例。

## 未覆盖范围

- Windows x64 / MSVC / D3D：无法在本机运行原生构建与图谱后端测试；DE-07 合并的是与平台无关的 QRhi 缓冲扩容辅助函数，但仍需在 Windows 侧按任务书复验（若严格执行原生后端双平台门槛，可回退提交 `a56cb8ee`）。
- 设置页空库手工点击预检/导入未做人工 GUI 操作；由 `NfoImportTest` 覆盖同一 `preflight → applyEntry` 代码路径。
- DE-06 步骤 B 的厂牌页、片商页未迁移，现有行为与测试保持不变。
