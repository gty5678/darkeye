# DarkEye 启动体验与 Splash 优化结果

任务书：`DarkEye_Startup_Splash_Optimization.md`（基于 `ff9eea9` / 基线提交 `5aa12075`）。

## 结论

- 取消构造函数中的无条件 `QSplashScreen`：正常热启动不再创建或显示独立 Splash（5/5 次 `splashShown=false`），直接进入上次工作区。
- 启动拆分为事件循环阶段：运行环境、数据库、主题、首次启动弹窗、主窗口构建、主窗口显示；仅首次运行、数据库迁移/新建或启动耗时达到 800ms 阈值时条件式显示 Splash，且状态可实际绘制、不显示虚假进度。
- 图形预热改为事件驱动：等待 DVD 渲染器真实就绪（已提交帧、生成 GPU 资源、非空目标）与 ForceView `firstFrameSubmitted`，由 2000ms 有界超时回退；删除原先固定 10 轮 `processEvents()` + `msleep(16)`。
- 后台服务（本地 API、采集器、Llama、超分、更新检查）延迟到主窗口首次 Expose 后启动，不阻塞首屏。
- 保留“条件式 Splash”而非彻底删除：慢启动/首次初始化/迁移场景仍需可见等待反馈，实测 Splash 可正常绘制并随主窗口显示关闭。

## 提交

- `f33bf6e7` P0：分阶段启动、条件式 Splash、事件驱动图形预热、数据库慢路径回调与启动测试场景。
- `8aedc82e` P1：补充图形预热准备阶段耗时记录，移除未使用的 Splash 辅助方法。
- 本文件为 P2 收尾交付（测试场景、清理检查与实测结论）。

## 主要变更文件

- `apps/desktop/Application.h` / `Application.cpp`
  - `QElapsedTimer` 分阶段计时与 `[startup-timing]` 日志（`applicationConstruct`、`runtimeEnvironment`、`database`、`theme`、`firstLaunchPrompt`、`mainWindowBuild`、`mainWindowVisible`、`firstExpose`、`graphicsPrewarm`、`graphicsPrewarmPrepare`、`summary`）。
  - 延迟创建 `std::unique_ptr<QSplashScreen> m_splash`，所有路径空安全；主窗口 `finish()` 或析构清理。
  - 首次人物资料弹窗关闭 Splash 并暂时禁用 `quitOnLastWindowClosed`，主窗口显示后恢复，避免空白窗口阶段退出。
  - `beginStage(status, predictedSlow)` 仅在预测慢路径或决策耗时 ≥800ms 时显示 Splash；Splash 自身显示耗时不计入后续阈值判断（macOS 首次 `show()` 约 1s）。
  - 图形预热事件化 + `DARKEYE_PREWARM_TIMEOUT_MS` 超时；后台服务由 `MainWindowExposeObserver`（750ms 回退）触发。
  - 测试缝隙：`DARKEYE_STARTUP_TEST_DELAY_MS`、`DARKEYE_STARTUP_SPLASH_THRESHOLD_MS`、`DARKEYE_STARTUP_TEST_STALL_PREWARM`、`DARKEYE_STARTUP_SCENARIO`。
- `libs/database/include/database/DatabaseManager.h` / `DatabaseManager.cpp`
  - `initialize()` 增加可选 `DatabaseStartupInfo`（是否新建/迁移公有/私有库）与 `DatabaseSlowPathCallback`（在新库初始化或迁移前通知应用绘制 Splash）。
- `tests/integration/ApplicationStartupTest.cpp`、`tests/CMakeLists.txt`
  - 不再要求每次启动存在 `startupSplash`；macOS 色彩空间验证迁移到实际主窗口 `QWindow::format().colorSpace()` 与原生标题栏检查。
  - 覆盖 8 个场景：快速启动、慢启动、首次初始化、迁移、数据库失败、图形预热超时、提前关闭、后台服务失败。
- 清理检查：仓库中无独立 Splash 专用图片/资源；`resources/icons/logo.svg` 同时用于 Splash、应用图标与导航，保留共享 Logo 资源。`hideStartupSplash()` 无引用已删除。

## 实测环境与方法

- 机器：macOS arm64（Qt 日志报告 GPU 设备 `Apple M6`，Metal，RHI 初始化正常）。
- 构建：`macos-arm64-debug-tests`，Debug（CMake 配置含测试，无优化编译）。
- 数据库规模：临时数据目录；现有安装场景公有库含 1 条作品记录、私有库为空；迁移场景为 legacy v2 公有库、迁移前自动备份。
- 场景：`darkeye_startup_tests` 以 `--data-dir` 临时目录运行，`QTemporaryDir` 每次全新；快速启动重复 5 次、慢启动重复 3 次（`DARKEYE_STARTUP_TEST_DELAY_MS=1100` 模拟数据库慢路径）。耗时来自 `[startup-timing]` `summary` 行，均为 `QElapsedTimer` 进程内计时（从 `Application` 构造前开始，不含 OS 进程加载与 Qt 动态库加载）。

### 快速热启动（5 次，ms）

| 次数 | construct | runtimeEnv | database | theme | mainWindowBuild | mainWindowVisible | firstExpose/interactive | prewarm | splash |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | 83 | 0 | 1 | 1 | 154 | 565 | 572 | 296 | false |
| 2 | 71 | 0 | 1 | 1 | 153 | 546 | 564 | 301 | false |
| 3 | 72 | 0 | 1 | 1 | 152 | 552 | 620 | 356 | false |
| 4 | 64 | 0 | 1 | 1 | 150 | 538 | 550 | 301 | false |
| 5 | 65 | 0 | 1 | 1 | 154 | 554 | 624 | 377 | false |
| 中位数 | 71 | 0 | 1 | 1 | 153 | 552 | 572 | 301 | - |
| P95 | 83 | 0 | 1 | 1 | 154 | 565 | 624 | 377 | - |

### 慢启动（3 次，ms；注入 1100ms 同步延迟）

| 次数 | interactive | splashShown | splashShowMs |
|---|---:|---|---:|
| 1 | 2731 | true | 1020.3 |
| 2 | 2724 | true | 1021.2 |
| 3 | 2747 | true | 1022.3 |
| 中位数 | 2731 | true | 1021.2 |

慢启动 Splash 在数据库阻塞前绘制，测试验证 `grab()` 非空、消息非空且与主窗口互斥。

### 优化前后对比（macOS arm64 Debug）

以下为优化前基线（同一机器、同一基线代码，来自旧实现日志时间戳区间）与本次实测：

| 指标 | 优化前（5aa12075） | 优化后（本次） |
|---|---|---|
| 正常启动 Splash | 构造时无条件创建并显示，macOS 首次 `show()` 约 1s | 不创建、不显示（5/5）；`splashShown=false` |
| 启动到首个启动日志 | 进程启动到 `Darkeye C++ starting` 约 1250–1285ms（含 Splash 显示） | 构造到该日志 `constructMs` 中位数 71ms（无 Splash；不含进程/Qt 库加载） |
| 数据库阶段 | 3–5ms（日志区间） | 1ms（`QElapsedTimer`） |
| 主窗口构建 | 主窗口加载到预热约 95–125ms（日志区间） | `mainWindowBuild` 中位数 153ms（独立计时，含页面与控制器构建） |
| 图形预热 | 固定 10 轮 `processEvents()`+`msleep(16)`，约 780–920ms 后进入“主窗口已显示，后台初始化继续进行” | 事件驱动预热，`firstExpose/interactive` 中位数 572ms，预热在首帧后异步完成（中位数 301ms），无固定休眠 |
| 首个可见/可交互 | 启动日志后再经约 780–920ms 固定等待；且 Splash 先于主窗口约 1s | 主窗口首帧 `firstExpose` 中位数 572ms（进程内）；Splash 0 次 |

说明：优化前数据由日志时间戳区间估算，优化后由 `QElapsedTimer` 阶段计时，计时边界不能直接相减；但“无条件 Splash 约 1s 显示阻塞”和“固定 10×16ms + `processEvents` 预热循环”均已消除，且正常启动首帧/可交互中位数约 572ms（Debug）。

### 其他场景实测（1 次通过，其余由 ctest 反复验证）

| 场景 | 结果 |
|---|---|
| 首次初始化 `first_init` | 公有库新建 `created=true`（41.7ms），首次运行 Splash 可见，首次人物弹窗出现时 Splash 已关闭，弹窗关闭后不重复显示 Splash，场景 `firstLaunch` |
| 迁移 `migration` | legacy v2 库迁移 `migrated=true`，迁移前备份文件生成（`public-pre-migration-*.db`），Splash 可见并可绘制，场景 `migration` |
| 数据库失败 `db_failure` | 错误弹窗出现且无 Splash/无主窗口，退出码非 0，无残留可见 Splash |
| 预热超时 `prewarm_timeout` | 不连接就绪信号，1ms 超时触发 `prewarmTimedOut=true`，`graphicsPrewarm` 控件被销毁 |
| 提前关闭 `early_close` | 主窗口显示后立即关闭/退出，未显示 Splash，析构清理预热线安全 |
| 后台服务失败 `background_failure` | 占用 56789 端口，日志记录 `Local HTTP API did not start`，首屏与窗口尺寸正常，不出现 Splash |

## 关键设计取舍

- **Splash 保留为条件式，而非彻底删除**：快速热启动实测 5/5 不显示；但慢启动（注入 1100ms）与首次初始化/迁移需要反馈，且使用共享 Logo 无需额外资源。若后续确定所有慢路径都能用内嵌占位且不需要启动前反馈，可再删除条件式 Splash。
- **macOS 首次 Splash 显示成本**：实测无论是否 `WA_TranslucentBackground`，首次 `QSplashScreen::show()` 约 1s；因此仅在预测慢/已超阈值时显示，并用 `decisionStartupElapsedMs()` 剔除 Splash 自身显示耗时，避免弹窗后再次触发 Splash。
- **MainWindow 构建路径审查**：页面通过 `PageRegistry::create()` 与 `WorkspaceController::ensurePage()` 按已恢复布局按需创建，非当前工作区页面本身已延迟；`mainWindowBuild` 中位数 153ms（Debug），无需再拆分为额外加载框架。
- **图形预热位置评估**：`graphicsPrewarmPrepare` 构造约 45ms，渲染在窗口显示后由事件循环驱动；将其整体后移到首帧之后可能改变 QRhiWidget 原生表面生命周期且收益有限，故保持“显示前挂入控件树、显示后事件驱动渲染”的方式。
- **后台服务**：在主窗口首次 Expose（750ms 回退）后通过事件队列启动，保留原有采集器/Llama/超分/更新延迟策略；不引入线程迁移，QRhi 控件仍在 GUI 线程。

## 测试结果

`ctest --test-dir build/macos-arm64-debug-tests -R darkeye_startup --output-on-failure`：8/8 通过（首次启动、慢反馈、首次初始化、迁移、数据库失败、预热超时、提前关闭、后台服务失败）。相关数据库/模式测试 `ctest -R "darkeye_(database|schema)"`：7/7 通过。

## 未验证平台与风险

- 未在 Windows 上实际运行回归；`Q_OS_WIN` 路径（原生标题栏颜色/图标引擎、Windows 标题栏测试分支）仅保持原逻辑编译级兼容，需在 Windows 构建后执行同一 `darkeye_startup_tests` 套件确认。
- 未在 Linux 验证；`QElapsedTimer`/`QTimer` 逻辑平台无关，但 macOS 特有的 `QSplashScreen::show()` 约 1s 行为在其他平台可能不同。
- 测试中的窗口尺寸断言允许 ±4px 容差（macOS 可用区域在 `resize` 与检查间可能变化 1–2px）；如后续布局策略调整需同步检查。
- 首次启动/迁移仍可能出现约 1s 的 Splash 首次显示成本（macOS 平台行为）；常规热启动无 Splash、无固定等待。
- 本次未验证真实大规模数据库（百万级作品/人物）下的迁移与启动耗时；测试数据库为小型临时库。
