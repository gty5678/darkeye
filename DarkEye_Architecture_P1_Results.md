# DarkEye 架构精修 P1 执行结果

## 版本与范围

2026-12-15 在 Windows 11 教育版 10.0.26300 x64 上执行。本地 `main` 和执行前 `git ls-remote origin refs/heads/main` 均为 `4d5ea5c5e183e19d23094a62eef56257992dd134`。最终测试使用该提交加本工作树改动。仓库原有的三处文档删除和两份未跟踪任务书均予以保留。

| 任务 | 状态 | 实现及验收入口 |
| --- | --- | --- |
| P1-01 作品编辑服务 | 完成 | `libs/services/src/WorkEditingService.cpp`、`libs/ui/pages/AddWorkTabPage3.cpp`、`WorkRepository.cpp`。无窗口用例覆盖新建、更新、改番号、来源优先级、资源写入失败、关联写入失败及通知次数。 |
| P1-02 资源持久化与恢复 | 完成，验证范围见下文 | `WorkCoverStorage.cpp`、`FanartFiles.cpp`、`WorkMaintenanceService.cpp`、`ResourceJournal.cpp`、`DatabaseMaintenanceService.cpp`。已有设置页提供只读检查，受限恢复接口及占用文件补偿经临时库验证。 |
| P1-03 SQLite 连接 | 完成 | `GraphManager.cpp` 的工作项只传数据库路径。在工作线程内以只读方式打开 `SqliteConnection`，全量与补丁读取各使用单一快照，成功后交付。 |
| P1-04 Windows 回归 | 见下方验收结果 | 使用本机 VS 2022 Community 17.14.39、MSVC 14.44.35207、Qt 6.12.0 msvc2022_64、VS 随附 vcpkg 和 x64-windows triplet。 |

## 写入与通知

| 入口 | 事务、文件和结果 |
| --- | --- |
| 新建、修改、改番号、确认采集预览 | 页面收集选择器 ID、编辑前的路径和番号、保留／清空／导入意图，调用 `saveWorkEdit`。服务写入本次封面和剧照，随后通过同一短连接调用 `WorkRepository::insertComplete/updateComplete` 保存作品、关联和来源优先级。更新时在仓储事务中保留当前原图，或核对期望值后替换。数据库拒绝后，服务清理本次新文件；无法清理时返回路径及警告。页面收到提交成功后更新草稿基线、导航和预览。 |
| 改番号涉及私库引用 | `updateComplete` 在公库连接 ATTACH 私库，在同一保存点内修改作品及实际匹配的私库记录，成功后分别按库合并变更。多个 WAL 文件遇断电时仍有跨文件一致性窗口。 |
| 自制封面预览、超分和即时下载 | 袖套编辑器将渲染结果暂存到表单。超分回调和批量超分调用 `saveAlternateCover` 独立提交。已有作品的即时剧照下载、来源对话框的即时写入和自动采集的资料提交／随后下载继续保留各自提交点。后续表单失败时先前成功的阶段仍然有效。 |
| 资源与拓扑通知 | 仓储调用 `DatabaseChanges::record`，最外层真实提交触发变更信号。图线程使用原有 generation 和失败重试规则。封面提交引发资源展示刷新，专门测试核对同路径修改后的图展示信号和拓扑信号计数。文件缓存键包含路径、修改时间和大小；稳定路径替换在提交前推进文件修改时间。 |

## 资源生命周期

- 手工导入的原图优先使用番号名，遇到已有文件则使用新文件名。JPEG 保留源字节，其他图像按现有白底 JPEG 规则转换。表单备用图使用独立名。剧照沿用番号加序号和目录锁，NFO 导入及剧照组件共用服务层文件助手。提交后清理旧剧照及可识别的生成封面时重新查公库封面、备用图和剧照引用。清理失败不会回退已提交的编辑。
- 人物编辑继续经 `ImageDropWidget::persistAsJpeg` 导入，共享 JPEG 写入实现。人物同步和采集下载沿用已有独立目标及失败补偿。封面规范化维护先复制目标，数据库提交后再核查旧文件引用；批次失败时保留原文件。导出文件、临时预览、可再生书脊纹理及图形缓存不参与恢复日志。
- 稳定路径自制封面和全量快照恢复使用数据库旁的 `.darkeye-op-*` 目录。版本 1 的 `operation.json` 在发布替换前用 `QSaveFile` 写入，含操作 ID、数据库路径、准备阶段、逻辑根目录、相对目标以及新旧内容的 SHA-256。第 i 项暂存文件为 `i`，备份为 `i.old`。目录锁用于识别活动操作。正常提交或完整回滚后回收暂存目录，补偿不完整时保留定位信息。
- 设置中的图片一致性检查调用 `inspectLibraryImages`，检查原图、备用图、剧照及历史封面目录回退、两类头像，列出缺失图片、未找到引用的常用图片、备份／暂存候选及待核对的操作目录。检查为只读。自定义图片和无法识别文件由用户决定如何处理。
- `ResourceJournal::inspect(db, roots, true)` 提供显式修复入口。快照恢复只有在目标缺失、数据库仍引用该文件、备份和未安装的暂存文件均能核对、路径合法且能独占操作时，才把备份写入新的临时文件，验摘要后无覆盖地发布。重复执行保留已有文件。稳定路径的同名引用无法独自证明旧字节还是新字节正确，此类遗留记录及备份交由人工核对。界面中的普通检查不触发修复。
- 文件系统与 SQLite 之间没有共同事务。路径检查和 SQLite 写锁缩小并发窗口，其他进程在最后一次核对后直接改变目录或文件仍可能产生竞争。实际覆盖了 Windows 拒绝删除、受控 SQL 拒绝和构造的中断记录，未执行真实断电、强杀、磁盘故障或恶意多进程目录替换试验。macOS 本轮未实测。

## 连接与构建边界

生产源码中唯一的 `QSqlDatabase::addDatabase` 位于 `SqliteConnection.cpp`，没有 `cloneDatabase` 入口。只读连接配置外键和 busy timeout，普通写连接另启 WAL；维护恢复临时调整并还原外键设置，ATTACH 和快照操作复用已有连接。测试夹具可以直接创建连接私有内存库，`SqliteConnection` 也保留 SQLite 的 `:memory:` 特殊名。内存图夹具仍在原连接上同步初始化。真实 WAL 文件测试在写者持有未提交事务时启动图读取，检查只看到已提交节点，提交后重读可见新节点，连接名集合恢复原状。

新增的资源日志归属 `darkeye_database`，作品编辑和剧照文件实现归属 `darkeye_services`。已核对生成的 Ninja 编译单元和库链接边。保留 17 个生产模块，数据库 schema、HTTP 接口、路由、设置键及工作区格式沿用原设计。架构说明同步到简中、繁中、日文和韩文文档。

## Windows 验证

在仓库根目录的 x64 VS Developer PowerShell 可复现主要步骤。

```powershell
$env:Qt6_DIR = 'C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6'
$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'
$env:_CL_ = '/Z7'
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests --parallel 6
ctest --preset debug-tests --output-on-failure
ctest --preset debug-tests -R 'architecture|desktop_runtime|graph|database|crawler|nfo|work_page|person_page|shelf_page|ui_smoke|myads|startup' --output-on-failure
git diff --check
```

本机普通 PowerShell 没有把 CMake 加入 PATH，使用仓库的 `tools/build.py --config Debug --test` 初始化 VS 环境，调用对应的配置和构建预设及构建目录下的 CTest。首次基线用 8 路构建发生 MSVC C1060，降至 2 路仍失败。用进程级 `_CL_=/Z7` 编译通过先前失败的资源和袖套源文件，随后以 6 路完成。基线和最终使用项目默认的测试配置，`DARKEYE_BUILD_DEMOS=OFF`。未改渲染后端和超时。

| 试验 | 实测结果 |
| --- | --- |
| 基线全量 CTest | 65 项，62 通过、3 失败、0 整项目跳过，866.60 秒。失败目标为主题、统计和原生窗口冒烟；冒烟在 240.09 秒超时。 |
| 新增无窗口故障注入 | `DesktopRuntimeTest` 单独运行 17 通过、0 失败、0 跳过（含初始化及清理）。覆盖读取无效图片、外键拒绝、延迟外键在 COMMIT 拒绝同路径覆盖、回滚通知、共享图片、路径越界、NTFS 文件占用、扫描／恢复和 WAL 活跃写者。 |
| NTFS 校验过程中发现的回归 | 首轮独立运行 15 通过、1 失败。识别旧文件时漏掉 `QUuid::Id128` 格式，导致未尝试清理，也没有占用警告。修复生成名识别后用例通过，保留了原警告断言。 |
| 最终全量 CTest | 65 项，62 通过、3 失败、0 整项目跳过，874.34 秒。失败目标与原基线一致，原生窗口冒烟在 240.10 秒超时。架构、作品页、书架、人物页、NFO、采集、图渲染、五万节点图调度、工作区、数据库和启动测试均通过。 |
| 最终重点回归 | 上述正则选中 25 项，24 通过、1 失败、0 整项目跳过，534.16 秒。唯一失败为原生窗口冒烟在 240.12 秒超时。 |
| 原生窗口单独复跑 | 使用相同 Windows 原生后端，单独执行 `workspaceChangesRefreshAllShelvesAndGraph`、`actressDetailOpenModes`、`localRelationshipGraphFollowsActiveContent`。三项均通过，含初始化／清理共 5 通过、0 失败、0 跳过，18.03 秒。完整冒烟套件仍未通过。 |
| 主题、统计单独复跑 | 用各目标本身配置的 offscreen 环境运行并输出 QtTest 文本。主题 19 通过、1 失败，`ThemeServiceTest.cpp:475` 行表头像素实际为 `#ff333333`，期望为 `#fff4f4f4`。统计 7 通过、1 失败，`StatisticsRepositoryTest.cpp:515` 行横向滚动条最大值未大于零。本机统计失败的断言与此前 macOS 报告中的像素断言不同。 |

P1-04 已完成本机 Windows 构建与回归执行。对比两次全量记录，没有新增失败目标。窗口套件在整组时间上限内进入了 `localRelationshipGraphFollowsActiveContent`，该用例在单独复跑时通过，整组未执行完的后续用例没有据此计为通过。书架套件另有两个可选真实库／性能探针跳过，GPU 套件有六个可选性能或异常跟踪探针跳过。CTest 目标级跳过数与 QtTest 内部跳过数分别统计。

本工作树下可核对的日志包括 [基线全量](build/p1-baseline-6.log)、[最终全量](build/p1-acceptance.log)、[重点回归](build/p1-selected.log)、[无窗口用例](build/p1-runtime-final.txt)、[原生窗口单独复跑](build/p1-native-cases.txt)、[主题复跑](build/p1-theme-rerun.txt) 和 [统计复跑](build/p1-statistics-rerun.txt)。这些运行产物位于 Git 忽略的构建目录。
