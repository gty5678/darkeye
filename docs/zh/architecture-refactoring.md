# 桌面架构重构验收记录

2026-12-14 在 Windows 11 x64、MSVC 2022、Qt 6.12.0 上验证。开始时本地 main 和远程 HEAD 均为 `a4ec40e073ce32713eb7d593cae0febabb0467c2`。分支为 `codex/desktop-architecture`，代码和测试截至 `561b06a97cc9e155fe0b1532bb9c2e2d110d02f9`。后续文档提交可用 `git log -1 -- docs/zh/architecture-refactoring.md` 查找。

## 分阶段变更

| 阶段 | 提交 | 变更与验证 |
| --- | --- | --- |
| 0 基线 | `f9a4e6c` | 主窗口测试按 `7d775bce` 已引入的活动窗格规则指定或核对目标窗格。新增重定向链、旧 ID 重新存在、关闭重开及延迟销毁断言。原有未保存关闭否决、恢复和联动测试保留。 |
| 1 页面 | `a399772` | `PageRegistry` 负责工厂、命令目录和实体解析。人物与引用仓储区分不存在与查询失败。主窗口及两组 MyADS 测试通过。 |
| 2 工作区 | `9cc2ed8` | `WorkspaceController` 管理导航、页面缓存、历史和布局。首次回归发现筛选器关闭后父控件错误，改为返回原父控件后复测通过。 |
| 3 数据更新 | `db4c939` | `DataChangeNotifier` 合并 ID 和失效范围。页面创建时订阅，关闭即解绑。运行时测试验证重入、去重、全量优先和退订，主窗口回归通过。 |
| 4 面板 | `85bb969` | `WorkspaceContext` 跟踪动态关系图和时间轴的来源，隔离独立详情页。工作区和主窗口回归通过。 |
| 5 采集 | `9f6ea0b` | `DesktopRuntime` 持有通知器与 `CaptureCoordinator`。自动入库、封面重试、冲突审查、人物补全独立于窗口。手动导航由 `CollectorNavigationClient` 发起。相关 11 个套件通过。 |
| 6 数据访问 | `909bc29` | `DataQualityRepository` 流式扫描。`ReferenceBatchService` 统一片商、前缀、厂牌和系列保存。临时库带有初始记录，回滚测试以写前数量和具体记录核对。数据库及相关回归无新增失败。 |
| 7 构建 | `18111eb` | 新增目标依赖和源码边界检查。开启演示目标后发现图渲染测试依赖传递头文件，补齐直接依赖。全量构建成功。 |
| 8 条件项 | 跳过 | 没有独立复用图引擎、频繁变更图查询或重写布局的需求。未发现足以支持拆分统计页、MyADS 或 WorkRepository 的独立变更，也未证明旧接口可安全删除。 |
| 9 验收 | `561b06a` 和本文 | 补充入库失败不通知、旧任务待审查和暂停队列跨重启恢复测试，同步简中、繁中、日文、韩文架构及开发文档。 |

## 职责与兼容性

按非空文件中的物理行统计，`MainWindow.cpp` 由 2,888 行降至 1,122 行。当前工作区控制器 961 行，注册表 588 行，面板上下文 246 行，采集协调器 127 行，通知器 34 行。保留静态库和 MyADS 的通用布局职责，工作区持久化与页面恢复共用控制器。

- 保留路由、URL 编码、`workspace-v2.json`、命名工作区、设置键、Schema 和 HTTP 协议。新建作品和封面编辑器继续不参与布局恢复。布局保存仍延迟 250 毫秒。
- 提交成功后才发布相应数据修改。作品 ID 可增量更新关系图，人物、标签、引用、收藏或全量失效触发全图更新。个人记录仅刷新相关统计面板。
- 采集元数据提交和封面下载是独立步骤。封面失败不撤销已提交的元数据，保留原任务检查点和重试机制。文件操作与多个 SQLite 文件之间没有新增跨资源事务。
- 桌面目标显式声明 database、dvd_scene 和 graph_view，resources 改为实现依赖。业务 UI 的 graph_view 改为实现依赖。MyADS 仍只链接通用 UI 和 Qt Widgets。检查覆盖清单中的 17 个模块，临时注入的循环、反向 UI 依赖和 MyADS 到服务层的依赖均被拦截。
- 直接 SQL 入口检查仅覆盖业务 UI 和桌面目录。资料汇总保留绑定语言参数的只读资源查询，个人记录保留 Qt 表模型提交。静态检查无法证明所有运行时调用和事务都正确。

## 复现

在已设置 Qt 和 vcpkg 的 x64 开发者 PowerShell 中运行。基线在基准提交上关闭演示目标，验收时开启。

```powershell
cmake --preset windows-msvc-release-tests -DDARKEYE_BUILD_DEMOS=ON --graphviz=build/refactored.dot
cmake --build --preset release-tests --parallel 10
ctest --preset release-tests -j 4
ctest --preset release-tests -R "architecture_tests|desktop_runtime_tests|ui_smoke|myads|startup_first_launch"
```

| 范围 | 结果 |
| --- | --- |
| 基准，关闭演示 | 59/63 通过。失败涉及主题、书架、统计仓储和主窗口。 |
| 重构后，开启演示 | 78/80 通过。主窗口 QtTest 65 项通过，书架失败未复现。graph_view、render3d、cover_maker、component_gallery、MyADS 等演示目标构建成功。 |
| 补充运行时测试后 | QtTest 报告 7 项通过，含初始化与清理。恢复原演示开关后重新构建，架构和运行时两个 CTest 套件均通过。 |

剩余两项在基准和最终代码上均能单独复现。没有修改对应控件或放宽断言。

- `ThemeServiceTest::tableChamfersShowParentBackground` 在 `tests/unit/ThemeServiceTest.cpp:475` 采样到行标题像素 `#ff333333`，期望 `#fff4f4f4`。（2026-12-15 已将该用例的像素采样改为样式表声明、表与表头视口非不透明及倒角效果的结构断言，不再依赖环境字体与渲染像素。）
- `StatisticsRepositoryTest::rendersPersonalDataPanels` 在 `tests/integration/StatisticsRepositoryTest.cpp:515` 期望窄窗口出现横向滚动范围。当前统计卡片使用纵向布局。

未跳过整个 CTest 套件。QtTest 明示跳过的可选项目包括书架的两项真实数据探测和 GPU 的六项跟踪、性能基准。测试使用临时数据库和本地模拟采集器，未验证生产数据、真实浏览器扩展端到端链路或 macOS。未合并或推送。
