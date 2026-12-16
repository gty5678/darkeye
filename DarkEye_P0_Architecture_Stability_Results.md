# DarkEye P0 跨平台稳定性回归报告

2026-12-16，main，HEAD 及 git ls-remote origin HEAD 均为 `a687826db7b425d6cb49590ce87a7dd6acb772e8`。本次接续 ResourceJournal.cpp 和 DatabaseBackupServiceTest.cpp 的未提交改动。未提交、推送或触发 CI。

## 验收结论

暂不放行 P1。下表按 CTest 目标计数，失败不含超时和未运行。QtTest 子用例跳过单列，不能据此声称所有 GPU 能力都已覆盖。

| 环境 | 通过 | 失败 | 超时 | 跳过 / 未运行 |
|---|---:|---:|---:|---:|
| [HEAD Windows 2022 Release](https://github.com/gty5678/darkeye/actions/runs/49683384895/job/153038312221) | 59 | 7 | 1 | 0 |
| [HEAD macOS 26 arm64 Release](https://github.com/gty5678/darkeye/actions/runs/49683384895/job/153038311850) | 52 | 15 | 0 | 0 |
| 工作树 Windows Debug 全量 | 66 | 1 | 0 | 0 |
| Windows Debug 单独复跑失败组 | 1 | 0 | 0 | 0 |
| Windows Debug 更新后书架 | 1 | 0 | 0 | 0 |
| Windows Debug 更新后 GPU 首次 | 0 | 1 | 0 | 0 |
| Windows Debug 随后 GPU 连续三轮合计 | 3 | 0 | 0 | 0 |
| Windows Release 与 Debug 共用桌面时 | 66 | 0 | 1 | 0 |
| Windows Release 串行复跑两轮，每轮 | 9 | 0 | 0 | 0 |
| Release 单独串行 serial.xml | 66 | 1 | 0 | 0 |
| Release 更新删除用例后 checked.xml | 66 | 1 | 0 | 0 |
| **最终 Windows Release verified.xml** | **67** | **0** | **0** | **0** |
| 工作树 macOS 及远程两平台 | — | — | — | 未执行 |

## P0-01 建议独立提交资源边界与回归测试

- `libs/database/src/database/ResourceJournal.cpp` 原先检查到卷根。在 Windows 的旧实现上运行新增夹具，合法上游 Junction 下新文件被拒，根目录本身反而通过。现在解析可信根，按原始路径组件从上往下找首个同一目录，以文件系统身份比较处理已有目录的大小写和别名。进入根后禁止链接、Junction、非目录中间节点和 ADS，防止绕出再进入。拒绝空路径、NUL、父级穿越、根自身链接和不可读目录。尚未创建的根要求最近存在的目录可读且非链接，缺失后缀逐段精确相同。仅明确不存在的路径允许后续创建，仍由实际读写决定权限。日志中的相对路径在拼接前检查。
- `libs/services/src/collection/WorkMaintenanceService.cpp` 封面改名的源和目标复用上述检查，去掉不区分大小写的前缀判断。保留原事务、引用检查和失败补偿。可信上游来自配置，本次检查不固定跨调用的目录身份，也无法消除校验后到读写前外部进程替换路径的 TOCTOU 风险。
- 直接调用者还有 WorkCoverStorage（图片导入、人物头像、封面更新和清理）、FanartFiles（剧照目录及命名）、CrawlerPersistenceService（采集封面）、DatabaseMaintenanceService（快照恢复、孤立图片清理）、ResourceJournal::inspect（记录、目标、备份和暂存文件）。图片下载 ImageFetchService、NFO 迁移和 UI 保存通过各自的持久化流程间接涉及这些路径。下载服务本身不直接调用该函数。
- `tests/integration/DatabaseBackupServiceTest.cpp` 覆盖已有及缺失路径、大小写、兄弟目录、越界、根替换、目录链接、悬空链接、回绕和文件链接。新增 macOS 临时目录双向别名及 Unix 无权限用例。Windows 独立复跑 23 通过、0 失败、1 跳过（文件符号链接创建失败），Junction 用例实际执行。macOS /var 是有复现支持的假设，仍需原生验证。

## P0-02 建议按图形调度、书架交互和测试诊断分组提交

- `libs/graph_view/{include/graph_view/ForceViewRhiWidget.h,src/ForceViewRhiWidget.cpp}` 后台 GPU 唯一入口由精确定时器驱动。原实现从录制结束再计 16 ms，可能丢掉准时到达的下一次 tick。移除重复检查，保留普通交互每次一步、初始布局批处理及 QRhi 状态检查。macOS 的隐藏和最小化用例原来分别需要 10400、10450 ms，仍按原 10000 ms 断言验收。
- `libs/ui/components/WorkCard.cpp` 按标签字体度量复核两行宽度，第一行按字素边界回退，第二行重新省略。对应 WorkPageTest 的长中文标题断言。
- `libs/ui/components/DvdShelfView.cpp` 在释放左键时处理最终坐标，避免移动事件合并导致拖动丢失。保留按下位置相对滑块的偏移。
- `tests/{integration/MainWindowSmokeTest.cpp,integration/ShelfPageTest.cpp,dvd_scene/DvdSceneTest.cpp}` 对依赖几何的场景固定每一步需要的逻辑尺寸。macOS Metal Apple Paravirtual device 在 DPR 1.5 将投影用例从 1875×1335 缩到 1023×645 像素，虚拟化用例从 1500×1050 缩到 1025×611。本机也观察到 2400×600 被缩到 1924×600。DvdSceneWidget 根据宽高比与边距判断能否展开，纹理高度取决于投影和 DPR。保留窄窗拒绝展开、几何、纹理及业务断言。
- 检查 PageRegistry::resolve/create 与 WorkspaceController::navigateTo，正数路由解析、实体与删除状态检查、确保书架存在、按策略重置并复核过滤、激活面板、showWork 刷新过滤与定位、写入最近记录依次执行。远程导航已通过定位和过滤断言，失败值为 expandedWorkId 等于 0。未改路由和持久化。预设缺失警告来自 fallsBackWhenWorkspaceRestoreFails(preset-unavailable) 的负向夹具。没有证据把空数据库警告或异步初始化认定为所有失败的共同原因。
- `tests/CMakeLists.txt` 为书架增加 -v1 记录超时前最后进入的函数。`.github/workflows/ci.yml` 补传窗口、光照及 DVD 的 QtTest 文本。原 RunWindowGroup.cmake 按已编译槽分三组，保留 JUnit。未禁用测试、延长超时或增加 GPU 跳过。

## HEAD 远程失败索引

表中省略 darkeye_，行号指改动前 HEAD。两平台架构门禁均通过。[较早基线](https://github.com/gty5678/darkeye/actions/runs/49557646019) 中 macOS DVD DPR 1 在 HEAD 已通过，新增 shelf_page_tests 失败。

| 目标 | 平台 | QtTest 函数及断言行 |
|---|---|---|
| database_backup_tests | Mac | restoresVersionOneSnapshot 315 |
| work_maintenance_tests | Mac | normalizesCoverNamesAndSkipsUnsafeCases 117 |
| crawler_resources_tests | Mac | coverFilesFollowDatabase 109、317 |
| media_component_tests | Mac | imageDropDoesNotRewriteManagedSource 476、imageDropRetainsBrowserTemporaryFileAfterResize 162、imageDropPreservesOriginalJpegBytes 301、fanartFinalizesPendingLocalImages 579 |
| image_fetch_tests | Mac | updatesFanartEntryAfterDownload 423、displayPreviewPublishesDownloadWithoutConfirmation 505 |
| work_page_tests | Mac | importsCoverAndRollsBackOnDatabaseFailure 2392、droppingOriginalAfterSaveDoesNotEnableModifyAction 1884、normalWorkCardTitleFitsTwoLines 2484 |
| shelf_page_tests | 两端 | Mac nativeRenderingAndActions 872。Windows 120 s 超时，旧作业控制台未输出最后槽 |
| person_page_tests | Mac | detailAndEditorCompletePersonRoundTrip 2170、editorPersistsAvatarLock 236 |
| nfo_import_tests | Mac | mdczFanartMigration 348 |
| gpu_simulation_tests | Mac | backgroundGpuSimulation 178 |
| desktop_runtime_tests | Mac | unknownCoverOwnershipSurvivesClear 72、editsWorkWithoutWidgets 98、interruptedRestoreIsReadOnlyUntilRepair 194、failedGraphPatchRecoversOnNextCommit 319 |
| ui_smoke_tests_0 | 两端 | workDetailNavigationResetsFiltersOnlyWhenExcluded 2573、wikiLinksOpenWorksAndPeople 2655 |
| ui_smoke_tests_1 | 两端 | Windows dvdCoverRoutesWheelAndRightDragToScene 5349。Mac batchCoverUpscaleSavesOldestEligibleWork 3797、restoresBrowsingWorkspacePreset 4069 |
| ui_smoke_tests_2 | 两端 | timelineFollowsActressAndFilteredWorks 2855、workspaceChangesRefreshAllShelvesAndGraph 1160。Windows localRelationshipGraphFollowsActiveContent 3092。Mac editsCoverSourcesAndDownloadsOriginalCover 6636、savesAndPreviewsProcessedWorkCover 6905 |
| render3d_lighting_1、1.5 | Windows | 控制台只有目标退出状态，未提供具体行。UI 中有设备丢失警告，不能推断光照失败原因 |
| dvd_scene_dpr_1、1.5 | Windows，Mac 仅 1.5 | Mac focusedCaseClearsBottomOverlay 419、actualShelfSelectionOpenReturnAndVirtualization 1338。Windows 未提供具体行 |

## 本地复验

Windows 11 x64，VS 2022 MSVC 14.44，Ninja，Qt 6.12.0，原生 windows QPA、D3D11 NVIDIA Quadro P600。一般无窗口测试按 CMake 使用 offscreen。工作目录为各自构建树 tests 及渲染子目录。CI 由 native-tools 安装 Qt 与工具链，tools/build.py 按平台选择 Release 测试 preset。以下是在开发者环境中复验的等价入口。

```powershell
cmake --list-presets
ctest --list-presets
cmake --preset windows-msvc-release-tests -B build/p0
cmake --build build/p0 --target darkeye_resources --parallel 1
cmake --build build/p0 --parallel 4
ctest --test-dir build/p0 --output-on-failure --output-junit full.xml
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests --parallel 4
ctest --preset debug-tests --output-on-failure --output-junit debug-full.xml
ctest --preset debug-tests --rerun-failed --output-on-failure --output-junit debug-rerun.xml
$group = 'darkeye_(shelf_page_tests|gpu_simulation_tests|ui_smoke_tests_[0-2]|render3d_lighting_.*|dvd_scene_dpr_.*)$'
foreach ($i in 2..3) {
    ctest --test-dir build/p0 -R $group --output-on-failure --output-junit "repeat$i.xml"
}
ctest --test-dir build/p0 --output-on-failure --output-junit serial.xml
ctest --test-dir build/p0 --output-on-failure --output-junit checked.xml
ctest --test-dir build/p0 --output-on-failure --output-junit verified.xml
```

Release 接续本轮专用 build/p0 构建树，Debug 复用已有构建树。资源编译曾报 C1060，单独串行成功。已安装依赖的重配置使用 -DVCPKG_MANIFEST_INSTALL=OFF，并刷新缓存中过期的 PowerShell、DARKEYE_NODE_EXECUTABLE 绝对路径。首次 Release 的两个 Node 目标未运行，修正后与数据库备份一起重跑 3/3。首轮书架 159、383、1345 行失败，分别涉及拖动终点、宽屏重排和返回后再次展开。

### 复跑证据与剩余风险

- 初轮 Release 64 通过、1 失败、2 未运行。修复后两份 CTest 同时占用桌面，Debug 的 workspaceSearchAndSessionLifecycle 在 6007 行搜索框不可见，Release DVD DPR 1.5 的 interiorDetailsFollowFocusedCase、sparkleFramesLeaveExpandedPresentationClean 和 datasetRefreshKeepsSelectionAndAnimatesLocalChanges 在 192、251、1402 行停在 Idle，最后记录 pendingCoverDataReplacement 后超时。不能从并发运行判定唯一原因。随后桌面测试串行，Debug 窗口组 1/1，Release 两轮各 9/9（repeat2.xml、repeat3.xml）。
- 单独全量 serial.xml 中 deletingExpandedWorkResetsScene(first-work) 在 1195 行未展开。补齐窗口曝光前置条件及选中项、状态、展开能力和帧数诊断。Release 单独启动该数据行 10/10，Debug 书架复跑 1/1。历史导航增加当前作品和完全展开断言，仍需留意偶发的覆盖层不可见。
- checked.xml 中 GpuSimulationTest::instancesMatchCpuRendering 文字图像差异 2.02812，原阈值 1.0。修改 `libs/graph_view/tests/GpuSimulationTest.cpp`，在截图前等 GPU 文字信号并验证两端文字顶点与帧尺寸，移除 300 ms 猜测等待。Release 单独用例 10/10。Debug 单独复验出现一次后续悬停 0.75 差异 1.40016（865 行），尚不能确认为同一根因。
- 最终 Release 全量用时 388.33 s，架构门禁通过。UI 三组 QtTest 24、24、22 通过，光照每档 9 通过，DVD 每档 38 通过，均无跳过。书架 27 通过、2 个可选探针跳过，GPU 53 通过、6 个可选跟踪及基准跳过。另有真实库检查未设置、拖动用例转交独立后端及文件符号链接权限限制。未使用私人库。Debug 架构门禁也通过。
- 日志位于忽略的 build 目录。使用 `ctest --preset debug-tests -R darkeye_gpu_simulation_tests --output-on-failure` 复验 Debug 图形组。远程需在包含改动的版本运行 `python tools/build.py --config Release --test`，特别核对 macOS 原生临时目录、Metal 和 Windows 托管桌面，仍须排查任何重复的超时和像素偏差。未变更生产目标、数据库结构或工作区格式。
