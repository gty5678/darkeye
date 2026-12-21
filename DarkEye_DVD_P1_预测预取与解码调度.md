# DarkEye DVD · P1　预测预取与解码调度

> 给 Codex / DeepSeek 的实施任务书 2/3。执行 P1-01 至 P1-05，验收后停在本阶段。输入为已完成 P0 的工作树。缺项先列明并补最小接口，能独立完成的调度与测试继续做。不得把未接入的 P0 算作已通过。

**目标**　快速滚动时优先显示即将进屏的书脊。连续移动、急停、反向和跳转都能追上最新位置。保护选中、悬停、开盒和归位，保持原有视锥、模型数量和动画手感。

**审核基线**　[gty5678/darkeye · main · 14799fd](https://github.com/gty5678/darkeye/commit/14799fd93a30b14685c93338e0a3e21d9a2c90e4)，完整 SHA 为 `14799fd93a30b14685c93338e0a3e21d9a2c90e4`。行号均为实施前基线。先记录当前 HEAD、未提交 P0 差异及实际接口。此处为源码与几何公式审计，未实机测出延迟。下文时间、条数、字节限额均是供测试的建议初值。

## 1　改动前先核对三种范围

| 文件与行号 | 证据和后果 |
|---|---|
| [DvdSceneWidget.cpp L535–602](https://github.com/gty5678/darkeye/blob/14799fd93a30b14685c93338e0a3e21d9a2c90e4/libs/dvd_scene/src/DvdSceneWidget.cpp#L535-L602)、L33–40,734–769 | shelfBounds 会考虑 0.135 深度和 0.03 余量，64/128 是逻辑像素扩边。preload 会创建盒子，retain 还用于限制离场位置。直接扩大 preload 会增加节点和渲染工作，且越过 retain 后多个离屏盒可能被夹在同一位置。 |
| `libs/dvd_scene/src/DvdSceneWidget.cpp:770–846` | 已先选中、悬停再按距中心排序，但仅重排需要改变 key 的 ID。外围请求高 256，转为可见会换到 128 倍数的高度。旧 key 随即失效。 |
| `libs/dvd_scene/src/CoverTextureCache.cpp:52–80,91–106,139–172` | 每加入一个请求就可能启动工作，retainRequests 在整轮之后才裁旧任务。队列按 focused、pixels 大者、先到先得排序。相同 key 只能提升 focused。运行中任务只能在回调丢弃结果。 |
| `libs/dvd_scene/src/DvdSceneWidget.cpp:864–926,999–1053,1113–1123,1449–1477,1623–1659,1733–1755` | 滚轮是目标偏移缓动，拖动是立即偏移，scrollToIndex 也是立即偏移，惯性取释放速度。仅看 dragVelocity 会漏掉滚轮和键盘，仅看 shelfMoving 会漏掉直接拖动。 |
| `libs/dvd_scene/include/dvd_scene/DvdShelfController.h:8–16`、`src/DvdShelfController.cpp:43–57` | spacing=0.0145 世界单位，visibleRange 返回 (start,count)。复用边界裁切，不遍历整个藏品集合。 |
| `libs/dvd_scene/src/DvdSceneWidget.cpp:382–386,699–707,1506–1508` | pendingCovers 会影响渐进采样、刷新快照和测试等待。远端预测工作不能持续占住前台状态。 |

**可复核的几何示例**　默认相机、1280×720 逻辑像素、yaw=pitch=0、中心落在内部整数槽。按基线公式，半宽约为 `(0.22+0.135)×tan(30°)×(1280+2m)/720+0.03`。代入 m=0、64、128，再用 visibleRange 取整得到约 55、59、65 个槽。最后一项是允许保留的范围，并非必然创建 65 盒。书脊正面中心平面宽约 31 个槽。64 像素只给保守边界额外约 2.51 个槽，保守边界本身已包含许多暂时看不到的书脊。**先把最需要的那批图排到前面。** 不以“64 像素除以屏幕速度”推定实际提前量。

## 2　按顺序实施

### P1-01　抽出可单测的需求计算

- [ ] 建议新增 `libs/dvd_scene/src/ShelfStreamPlanner.{h,cpp}` 并登记到 `libs/dvd_scene/CMakeLists.txt`。只接收单调时间、视口、DPR、相机矩阵、偏移、移动来源、目标、条目数、交互状态、上次耗时样本和预算。返回按优先级排序的资源需求，禁止读取文件或修改 Scene。测试可注入时钟。
- [ ] 原样保留 visible/preload/retain、updateHomes、deferredUnload、选中与活动归位例外。额外算“正面书脊在屏范围”和“仅 CPU 预取范围”。先用宽范围缩小候选，再投影正面边界，保留圆角、倾斜、深度微扰和半槽余量。投影失败或接近裁面时保守归入前台，禁止借此删几何或改拾取。
- [ ] 预测区域只产生图片任务。禁止对远端候选调用 factory.create、scene.setMesh 或触发 GPU 上传。预测命中转入近场时复用同一 key。用 P0 的 Spine 类型及高度桶，不要预取整图。优先预测进入时的投影高度。若性能预算不足，先取 256 书脊，再异步升档。升档期间保留已就绪的低档图。
- [ ] 兼容 P0 的边缘全宽条件、备用路径与显式失效。首尾、空位旁或需要侧面的盒优先提供有效书脊预览，然后按需补全。已显示正确整图的焦点盒不得被低档回包覆盖。

### P1-02　预测实际路径并限制放大

- [ ] 给 P0 的 demo 策略参数增加 predict 值，保留 legacy 和 spine 两个对照。实际 UI 和 demo 复用同一个调度器。

- [ ] 给内部偏移入口区分 DirectDrag、AnimatedTarget、Jump、LayoutReset、CameraOnly。不要改变公开 API 行为。鼠标移动使用真实世界位移和单调 dt，折算为槽/秒。同一刷新周期的多个事件合并采样。不要把固定 8 ms 的单事件速度直接视为全场速度。滚轮、键盘和释放惯性利用现有指数轨迹，避免把速度与目标位移重复相加。
- [ ] 以下为可直接实现的初版。时间窗口用上次已完成的“需求创建到首个成功提交可用图”的前台样本，样本分冷建、磁盘、内存命中统计，切勿把 GPU 完成当成 CPU 提交。样本不足时取 120 ms，异常值限幅。横移时正向扩展，反向仅保留基础缓冲。

```text
slot = shelfOffset / spacing
target = shelfTargetOffset / spacing
T = clamp(p95Seconds + frameIntervalSeconds, 0.06, 0.30)
拖动时 delta = filteredSlotsPerSecond * T
缓动时 delta = (target - slot) * (1 - exp(-16 * T))
静止、布局重置或跳转时 delta = 0
lead = min(ceil(abs(delta)) + 2, 24, remainingSlots)
按 delta 符号，从正面可见边缘向前取 lead 格，另一侧保留 2 格
与现有近场重叠的 key 合并，远端任务再按字节上限截断
```

- [ ] 拖动反向时立即改方向，清掉旧的平滑尾巴。dt≤0、长暂停、非有限值、空列表、一项、越界、调整视口、DPR 或模型变化均需安全重置。scrollToIndex、总览拖跳和远端 focusItem 直接请求目的窗口，禁止补整段路程。Home/End 若保留平滑动画，限制每次预测窗口并优先预约终点附近少量图。
- [ ] 改变 yaw/pitch 时用最新投影重排，不引入无依据的全屏预取。`visibleRanges==ranges` 只能跳过几何工作。方向变化、目标变化、焦点切换、预测跨槽和新 DPR 必须可单独重排。静止后收缩预测窗口一次即可，禁止永久定时轮询。
- [ ] 用可注入策略设 CPU 预取额度，建议初值 min(8 MiB, CPU 缓存预算的 1/4)，按实际输出字节与在途估算共同限制，预算为零时只关投机工作。额度属于现有 32 MiB CPU 缓存的一部分。不能将 m_entries 的统计误作总进程内存。压力下先取消远端、再降级远端高度，不逐出唯一前台可用图。

### P1-03　整批重排解码队列

- [ ] 在 `CoverTextureCache.h/.cpp` 增加批量需求接口或 begin/end 批次。先建立完整 wanted 集合，按真实资源 key 去重。取消过时排队项，再更新运行项的订阅者并重排，最后统一 startDecodes。保留单次调用接口，旧单测仍可直接请求。不要在组装一半时填满线程池。
- [ ] 优先级按下表从上到下。相同资源多订阅者取最紧急需求，降级和取消可逆。组内优先缺图、最早入屏时间，再按距离、稳定顺序打破平局。不能按分辨率大者优先。低档已显示的后台升档增加有限等待权重，避免一直饿死。

| 顺位 | 工作 |
|---|---|
| 0 | 当前选中、待开盒的完整封套，归位中仍暴露且缺失的图 |
| 1 | 正面在屏、尚无可用图的书脊和已触发的实际悬停需求 |
| 2 | 前进方向即将入屏的首张图、可见档升级、侧面确实暴露的邻盒 |
| 3 | 其他近场预取，最后才是纯预测项。仅 retain 且已就绪的盒无需重复解码 |

- [ ] 限制投机任务同时占用的工作槽，线程数 ≥2 时至少留一个给紧急需求，单线程时允许空闲预取且下一项必须重排。保留 `m_pool.clear()/waitForDone()` 的析构安全性。可在读盘、解码、缩放和落盘前检查取消，但不强停 QImageReader。已开始的阻塞解码可结束，不允许过期结果占用 ready 队列。
- [ ] 每个任务带资源版本和请求令牌。A→B→A 同 key 可重新订阅未取消任务。若已取消则保证只重新派发一次。回调先按令牌确认所有权再移除 running。过期、异常、零订阅者等路径都需继续泵队列和刷新 pending。清理时不得销毁后台仍访问的对象。
- [ ] `requestImage:55–60` 在调用线程查询 QFileInfo。不得把远端每格的文件检查带入 GUI 热路径。用条目描述符和显式数据版本去重，在后台解析实际路径及签名，更新后重新验证。区分主/备用变化、共享路径、失败缓存与同路径替换。保留原有单次接口的同步 key 约定或提供独立批接口。

### P1-04　按最新需求交付结果

- [ ] `DvdSceneWidget.cpp:205–249,795–861` 维护 key 到订阅 ID 的索引。完成时只对仍有近场需求的 ID 入队，纯预测完成只入 CPU 缓存，不改场景版本、不请求重绘。ready 结果按当前优先级去重。同 key 多个 ID 一次遍历各自订阅者。缓存命中也走相同校验。保持选中项快速应用，P2 接管统一上传额度。
- [ ] 区分前台待用、投机、运行中已作废、等待上屏。`pendingCovers()` 保持既有测试等待实际场景就绪的约定，公开的 pending 总数如保留投机项，需另设前台计数用于 syncInteraction、快照与探针。所有工作完成或取消都应发出一次状态更新。旧代码 obsolete 分支直接 return，不发 textureReady，最后一项作废时也必须允许渐进采样恢复。
- [ ] 监听 `removeCase:605–618`、`purgeCoverCache:724–732`、`setModel:1129–1182`、`setItems:1185–1268`、`show/hide:1512–1540`。撤销订阅时不影响其他同图实例。保留 `DvdInteractionController.cpp:431–472` 对移动槽位和正在归位盒的跟随逻辑，保留 Full / Reduced / Off 与键盘、滚轮、总览行为。

### P1-05　可重复的最小反例与退出条件

在 `tests/dvd_scene/DvdSceneTest.cpp` 和新增纯逻辑测试中用模拟解码器、屏障、可控时钟与提交序列。避免依赖系统恰好跑得慢。

| 测试 | 输入及断言 |
|---|---|
| 方向、单位和上界 | 固定 T=0.12 s，拖动 +100 槽/s 得前向 14 格，-100 时对调。同槽反向也重排。目标差 30 格时按指数式截断到 24 格。边缘不越界，dt=0 无 NaN。 |
| 保持几何虚拟化 | 1000 项，从 6 跳 750，无 375 号需求或节点。预测额外 ID 不创建节点。原 1000×700 测试依旧 <60 个盒、4 个共享几何。 |
| 排队饱和 | 2 个工作线程、先投机再选中，投机不能占满。1 个工作线程阻塞时，释放后的第一项是新选中。模拟同 key 的 focused 从真变假，新焦点不能被旧任务压住。 |
| 过期与共享 | A→B→A、多个 ID 同图、删除其中一个、变更 alternate、DPR 切换、hide 后旧任务结束。有效结果只交付一次，旧图应用次数 0，末项作废后所有队列收敛。 |
| 低档到高档 | 高 256 已就绪，进入视口改为 640，延迟高档 300 ms。期间不回到占位，高清到达只替换一次，后到低档不能覆盖。 |
| 空闲与回归 | 只剩 CPU 预测时不增加场景 revision，不额外驱动动画。无动态闪光且关闭渐进时静置 200 ms，提交数保持不变。打开渐进时允许正常收敛。 |

保留现有 `coverCacheDiscardsObsoleteRequests:1256–1272` 的直接接口契约，另测批量调度。继续运行 L445–657、1476–1640、1949–2208、2338–2587、2615–2662 的帧反馈、快速改选、归位、输入和异步替换回归。报告前台首次可用 P50/P95、过期解码字节、预取命中和浪费、最大队列、首屏占位数量及相同轨迹下的 P0 对照。实机指标留给 P2 统一验收，模拟计时不得冒充实机。

**回退**　策略开关关闭预测和批调度时走 P0 的窄纹理及原有几何窗口。对照模式 Legacy 保持原有全宽路径。不要通过调慢滚动、扩大视锥或取消全尺寸选中图改善数值。

## 执行和交付

在仓库根目录执行。使用已有 Windows x64 MSVC 开发环境或 macOS ARM64 环境，CMake ≥ 3.25、Ninja、Qt 6.12.0（含 GuiPrivate、ShaderTools、Multimedia、Test）和项目依赖 msdfgen。沿用本机 Qt 前缀和工具链参数。图形测试需原生桌面。用新的构建目录，保留用户工作树。

```sh
git status --short
git rev-parse HEAD
cmake -S . -B build/dvd-stream -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON
cmake --build build/dvd-stream --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
ctest --test-dir build/dvd-stream -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir build/dvd-stream --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
git diff --check
```

核对 CTest 确实枚举并执行了 DVD 与渲染器的 DPR 1、1.5 两组。新增独立测试要加入构建目标与过滤器。检查 QtTest 输出中的 SKIP，零测试或跳过不算通过。完整工程入口见 `CMakeLists.txt:9–33`、`cmake/Dependencies.cmake:1–14`、`tests/dvd_scene/CMakeLists.txt:1–38`、`tests/render3d/CMakeLists.txt:1–28`。`tests/support/CheckArchitecture.cmake:14–17,31–43` 检查模块依赖及 include。dvd_scene、render3d 不得引入 services、业务 UI 或数据库依赖。检查 `darkeye_architecture_tests` 已运行。另用独立目录执行 `cmake -S apps/render3d_demo -B build/dvd-standalone -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF` 和 `cmake --build build/dvd-standalone --target darkeye_dvd_scene_demo`，验证 Qt-only 路径。

提交给审核者的执行报告须列出起止 SHA 或未提交 diff、修改路径、每个任务编号的状态与断言、运行命令和退出码、环境及后端、样本与证据路径、剩余风险和回退方式。分开列出亲跑、静态检查、未验证和失败。不得改真实藏品、清空用户缓存、弱化旧断言、自动提交、推送或触发远端 CI。
