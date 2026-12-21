# DarkEye DVD · P2　上传预算与跨平台验收

> 给 Codex / DeepSeek 的实施任务书 3/3。完成 P2-01 至 P2-05，产出可审查的代码、测试、基准 JSON、截图和结论。仅在实测支持时打开优化默认值。不得将本文件中的拟定阈值写成既有性能。

**输入**　P0 已交付内置书架窄图、布局映射、独立磁盘缓存、完整图回退。P1 已将前台与 CPU 预取分开，能重排、取消和去重。先验证实际接口、P0/P1 报告与工作树。若缺少某项，继续做不依赖它的基准或单测并明确列出阻塞。

**只读审计基线**　[gty5678/darkeye · main · 14799fd](https://github.com/gty5678/darkeye/commit/14799fd93a30b14685c93338e0a3e21d9a2c90e4)，完整 SHA 为 `14799fd93a30b14685c93338e0a3e21d9a2c90e4`。以下行号属于该版本。已核对源码、内置资产和测试入口，尚无 Windows / macOS 运行证据。工作树有后续修改时按函数定位，禁止回滚无关更改。

## 1　必须覆盖的三条路径

| 路径 | 代码证据 | 风险 |
|---|---|---|
| 异步完成 | `libs/dvd_scene/src/DvdSceneWidget.cpp:205–249,831–846` | 16 ms 单次定时器每批最多应用 4 个有效结果，选中项可直接应用。不是按实际提交帧计量，每张的字节数差异巨大。 |
| 内存命中、首次创建、模型切换 | `DvdSceneWidget.cpp:802–828,847–860`、`DvdCaseFactory.cpp:126–171` | create/setCover/setDetailed 可直接带入已解码图，未经过上述定时器。仅改 maxCoversPerBatch 限不住热缓存跳转。 |
| GPU 准备和重建 | [Renderer.cpp L413–507](https://github.com/gty5678/darkeye/blob/14799fd93a30b14685c93338e0a3e21d9a2c90e4/libs/render3d/src/renderer/Renderer.cpp#L413-L507)、L530–618、`RhiSceneWidget.cpp:280–295,502–571,607–624` | 整个活动集先清理再上传，随后用 m_textures.at 构造主、反向、opaque 和辅助绑定。长隐藏释放 GPU 后 CPU 场景仍在。跳过上传却保留新材质可能查表失败或采样旧纹理。 |

`libs/ui/components/DvdShelfView.cpp:435–440` 的 32 MiB 只限制 CPU 缓存。`CoverTextureCache.cpp:150–198` 的 m_live 为弱引用，场景、ready、GPU 记录仍可持有强引用。`Renderer.h:53–60,99` 的默认纹理预算也是 32 MiB，但 `Renderer.cpp:354–387` 排除了 preserveSourceResolution 的图。已有封套在后台转 RGBA8888，通常无需二次缩放。不要把两个预算相加解释为实际总占用。

## 2　实施步骤

### P2-01　先建可重复的对照测试

- [ ] 复用 `apps/render3d_demo/dvd_demo.cpp:587–604,867–941,986–1076,1177–1205,1620–1635,1743–1759,1849–1862` 的环境记录、分位数、超时和退出码。旧 benchmark 默认 8 张 512×320 图片循环供 1000 盒使用，并且中心 ±7 格循环。保留旧报告 schema、参数和原轨迹。另建 streaming benchmark，不允许用旧轨迹证明高速冷加载通过。
- [ ] 建议在 demo 目录新增 `DvdStreamBenchmark.{h,cpp}`，登记到 `apps/render3d_demo/CMakeLists.txt`。新增下表参数。输入项沿用 `DvdJsonLoader.cpp:13–54` 的 JSON 根 items、stableId、coverPath、displayOrder。不要假设 loader 已支持 alternateCoverPath，备用图测试直接构造 DvdItemViewModel。

| 新参数 | 要求 |
|---|---|
| `--stream-generate DIR` | 在新目录生成 1000 张不同内容、不同路径的 2184×1468 测试封套及 items.json 后退出。使用固定随机种子、可核验的书脊编号、颜色与细线，JPEG/PNG 混合，逐张生成释放。生成不计入测量。 |
| `--stream-benchmark FILE` | 写带版本字段的 JSON。已存在则拒绝覆盖。记录分段指标与原始采样，空采样、输入不符、超时、窗口不可用或渲染失败时非零退出并写原因。 |
| `--dvd-stream-mode legacy\|spine\|predict\|budget\|resident` | 扩展 P0 参数。依次为原始全宽、仅窄图、再开 P1、再开分帧、再开短驻留。实现为同一管线的功能开关，保留完整回退。 |
| `--stream-cache DIR` | 只读写显式指定的临时测试目录。冷轮用全新空目录，热盘轮新进程复用已填充目录。避免 demo 构造器的自动 setSampleCount 提前解码测试数据。 |

- [ ] 每轮固定相同渲染分辨率、DPR、MSAA、光照、动作等级、帧率限制和项目顺序。起止记录真实 shelfOffset、目标位移、进入槽数与时间。使用单调时间定义路径，不能每帧固定步进让慢版本自动降低速度。连续拖动走 P1 DirectDrag 的实际入口，不能用 Jump 模拟。另跑真实滚轮、Shift 加速和键盘事件。
- [ ] 至少覆盖 ① 初始首屏和静置 ② 从 80 号向前 60 槽/s 持续 5 s，接 180 槽/s 持续 2 s，立即反向 180 槽/s 持续 2 s 并急停 ③ 6→750→30 跳转 ④ 连续改选、开盒、归位中反向 ⑤ 同进程回看 ⑥ 隐藏超过 1 秒后重显。每段单独计时，清楚区分冷源首读、新进程热盘、同进程热 CPU、短时 GPU 命中。热盘轮先验证所需 key 是否已预热，若被磁盘限额淘汰应记录混合命中率，不可冒称全热。冷轮不要求清除系统文件缓存。

### P2-02　统一按帧接收纹理

- [ ] 在 `libs/dvd_scene/src/DvdSceneWidget.cpp` 建立统一交付入口，覆盖异步、同步命中、新建盒、焦点和降档。新盒先有可绘制占位，已有盒先保留同源有效图。每次提交之前重新确认 ID、模型代次、资源版本、布局、当前交互状态和 P1 优先级。禁止将需要新资源却尚未获准的指针提前写到任何活跃材质。
- [ ] 以唯一纹理计量，多个订阅者只收一次上传额度，另计应用订阅者的 CPU 时间。已在本 QRhi 代次以正确尺寸驻留的纹理不占上传字节。建议供渲染侧提供只读驻留快照或查询，未确认时按未驻留保守估算。纯 CPU 预测不进 GPU 队列。
- [ ] 每次提交窗口的初始额度为 4 MiB 基级数据、8 张新增图、1.5 ms CPU 交付软目标。静止时可试 8 MiB。计时不能替代字节和张数限制。每张按实际 RGBA 步长 × 高度估算，另计 mip 成本。前台缺图和选中图优先，允许在剩余额度内选更小任务，加入等待上限避免大图永久饥饿。
- [ ] 超过单帧额度的单张必需原图可单独占用一个空批次，记 oversizeCount 和超额字节。同批不得再塞其他新图。实际 QRhi 上限或创建失败要保留有效画面、报告错误并终止该次重试。不可静默缩小选中图，不要重新解码相同失败 key 形成循环。
- [ ] 接入 `DvdSceneWidget.cpp:199–203,286–308,864–947` 和 `include/dvd_scene/DvdFrameScheduler.h:33–91`。首次就绪主动请求一帧，之后每次实际提交最多发放一份新额度。避免 timer 与 frameSubmitted 双重发放。在无动画、工作刚到、丢失反馈、窗口最小化、失败或队列被清空时都能退出等待。必须处理 onFrameSubmitted 的无动画早退。不得从 render 回调中同步改 Scene 或递归 update。
- [ ] 单独处理设备重建。可在 releaseResources 发出失效通知，并在下一次取 renderItems 之前使本场景重新进入有预算的恢复流程。若渲染器内做降级，则构造一致的 effectiveItems，令 desiredSizes、binding key、uniform、透明和辅助通道使用同一实际纹理和 UV。不能在 Renderer 上传循环中单独 continue。记录未受控重建量，单列基础白图、占位、材质常驻资源和真正 DVD 业务纹理。不得把整架恢复都算作首张超额例外。
- [ ] 保证失败路径仍提交已成功的 resourceUpdate，引用销毁顺序正确，所有 QRhi 操作留在 QRhi 所属线程。`RhiSceneWidget.cpp:539–571` 在可选光照失败时可能再次 prepare，同一帧不得重置预算两次。等待交付和首次显示未完成时保留前台 pending。取消、失败或末帧完成后恢复渐进收敛与空闲停帧。

### P2-03　按证据决定是否保留离屏 GPU 书脊

- [ ] 先跑 budget 对照，测同一 key 短时反向重新上传次数。若已有 CPU 缓存和窄图令收益极小，默认关闭额外驻留，仍提供可测开关和对照结论。只对显式标记的 DVD 窄图开放，引擎普通纹理、完整原图、白图和 HDR 目标不参与。严禁通过增加 scene 节点保留 GPU 资源。
- [ ] `libs/render3d/src/renderer/Renderer.h/.cpp` 保持活动集合和冷驻留集合分离。建议额外冷区初值 8 MiB、最多 64 张、闲置 750 ms，按含 mip 的 textureCost 记账。命中后移回活动，超限按最久未用逐出。TTL 在下一次资源边界检查，空闲不为到期而持续渲染。内存压力、显式 purge、换场景、隐藏释放、换 QRhi 或 release 时清空。正在使用的纹理不可被常规 LRU 淘汰。
- [ ] 缓存命中要验证源签名、布局、尺寸、采样状态及 QRhi 代次。保留现有 TextureData 身份或通过安全映射复用。仅裸地址、路径相同不能证明内容相同。若源对象重建则不得复用旧指针的 binding。出活动集先解除 m_bindings、m_opaqueBindings、m_reverseBindings、m_auxBindings 引用，再释放 sampler/texture。优先保留纹理，无需长期持有全部 SRB。
- [ ] Renderer::Texture.source 持有 CPU 强引用。统计 CPU 缓存、队列、场景及冷驻留的唯一图像字节，避免多份 shared_ptr 重复计费。限制额外 CPU 持有量，弱缓存不得让 purge 后旧版本自动复活。普通 renderer 的 textureCount 和 sourceTextureBytes 旧语义保持，新增冷区细分与总量，不要把同一驻留同时加两遍。不要修改 preserveSourceResolution 现有约定。
- [ ] 在 `tests/render3d/RhiSceneWidgetTest.cpp` 补 A→B→A、超 TTL、逐出、预算降为零、强制失败、隐藏重显、同路径新内容、场景置换及普通模型隔离。容量足且同代时第二次 A 新增上传应为 0。被淘汰后只上传一次。旧测试 L349–420、491–583、817–902、1096 以后保持，尤其是缩小场景后 textureCount=2 和受保护图超过普通预算仍保留原尺寸。

### P2-04　建立能区分“图没到”和“帧率低”的验收指标

测量点覆盖 GUI 请求、排队、后台读盘 / 解码、ready 等待、场景应用、prepare 记录和实际 frameSubmitted。按 frameId 和资源代次冻结每次成功 draw 的状态，回调不能读取已被后续输入更新的 scene 代替提交快照。时间采用同一单调时基。一次提交只能作为画面送出代理，不宣称屏幕已显示或 GPU 已执行完毕。

| 指标 | 口径 |
|---|---|
| 正面缺图率 | 逐提交帧累计正面可见且应有有效源的占位盒次 / 对应总盒次。用实际投影与相同判据，不能拿 cases.size、visibleItems 或 pendingCovers 作分母。预测项不计。坏源、无源、低档预览、错图分别列。 |
| 首次可用和清晰恢复 | 每次入屏到第一帧正确书脊的时间，预取已完成记 0。另计达到目标档、点击到完整图、急停到最后一张正确图。离屏前未完成单列漏失率，不得只报告成功样本。 |
| 每帧开销 | 帧提交间隔 P50/P95/P99、>33.3 ms 和 >50 ms 帧比例、CPU 提交时间、解码时间、ready 等待、去重上传字节、mip、绑定创建、几何上传、管线代次。`textureUploadBytes` 是累计基级计数，按差值统计，不能替代显存。 |
| 缓存与队列 | 冷盘 / 热盘、内存和 GPU 命中，取消、迟到丢弃、迟到误应用、已解码未使用字节、队列峰值、活动和冷区纹理估算。单列普通、书脊、完整封套与其他渲染目标。 |

建议把 CPU 交付耗时与 `RhiSceneWidget::cpuFrameMs` 分开。计时段不抓帧、不持续刷日志，截图另跑同一轨迹。报告不含真实收藏路径。用 `tests/dvd_scene/DvdSceneTest.cpp` 注入延迟、模拟帧与计数器，断言多次定时器唤醒不能在同一帧消费多批，缓存命中跳转也受控。保留 `progressiveHonorsMotionAndVisibility`、`modifiedScrollEndResumesProgressive`、`frameSchedulerTracksFeedbackRateAndFallback`、`pendingCoverDataReplacement` 及 `RhiSceneWidgetTest::sameSizeCoverInterruptsHistory`。

### P2-05　发布门槛与回退

**硬性正确性**　错图、晚回包覆盖、重复额度、无效绑定、未授权越额、可预期的无限 pending 或无限重绘均为 0。窄图只有书架与受控过渡使用，选中稳定后恢复原图，碟面比例正确。冷区始终满足字节和张数上限。关掉额外驻留后普通场景语义不变。使用不同 ID 颜色和编号核对正视、两端、开盒、侧视、空槽、急停、反向、隐藏恢复。不能用压低渲染分辨率、移除 AO / 薄膜、限制滑动速度来取得通过。

**建议性能门槛**　同设备、同区段、同分辨率和同数据，每模式至少 3 轮，保留全部结果，比较各轮 P95 的中位数。分别记录 Windows x64 实际 D3D 后端和 macOS ARM64 Metal，记录驱动、刷新率、DPR、版本和是否为硬件设备。软件后端不代替实机。

- 标准用例以物理 1280×720、4×MSAA、热盘 60 槽/s 匀速段为主，首屏单列。建议正面缺图率 ≤1%，P95 帧间隔相对 Legacy 不恶化超过 10%。标准长滚动区段普通陈列上传字节相对 Legacy 降低 ≥70%，同时报告含边缘、焦点、首次加载的总量。
- 冷盘和 180 槽/s 压力段分开对照。基线缺图率 ≥2% 时目标至少减半，否则不得比基线多 0.5 个百分点。建议热盘急停后 250 ms 内正面无占位。基线为零时报告绝对值，不算除零比例。若不达标，按排队、冷解码、交付、帧提交分别归因。
- resident 对 budget 的反向回看重新上传字节至少再减少 20%，且前台缺图与帧时间无明显退化，才建议默认启用。若 budget 已无重复上传，关闭额外驻留。真实设备结果不足时保留可切换模式并标明未验证，不强行给出全平台结论。

回退次序为 resident → budget → predict → spine → legacy。每步能独立关闭。保留缓存格式隔离，不删除用户图片。若冷盘慢而热盘好，报告首次生成路径耗时，优先按需预热，不自动执行全库迁移。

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

### 新基准的执行示例

下列 stream 参数由 P2 新增。路径以仓库根目录为起点，Ninja 单配置，Windows 在可执行文件后加 `.exe`。使用新的 run 目录，避免覆盖既有结果。完整矩阵按同样方式替换模式、轮次与冷缓存目录。可将矩阵封装成脚本并验证 JSON 必填字段和退出码。

```sh
cmake -E make_directory build/dvd-stream/run01
./build/dvd-stream/darkeye_dvd_scene_demo --stream-generate build/dvd-stream/run01/fixture
./build/dvd-stream/darkeye_dvd_scene_demo --items build/dvd-stream/run01/fixture/items.json --resolution 1280x720 --dvd-stream-mode legacy --stream-cache build/dvd-stream/run01/cache-legacy --stream-benchmark build/dvd-stream/run01/legacy.json
./build/dvd-stream/darkeye_dvd_scene_demo --items build/dvd-stream/run01/fixture/items.json --resolution 1280x720 --dvd-stream-mode budget --stream-cache build/dvd-stream/run01/cache-budget --stream-benchmark build/dvd-stream/run01/budget-cold.json
./build/dvd-stream/darkeye_dvd_scene_demo --items build/dvd-stream/run01/fixture/items.json --resolution 1280x720 --dvd-stream-mode budget --stream-cache build/dvd-stream/run01/cache-budget --stream-benchmark build/dvd-stream/run01/budget-warm.json
./build/dvd-stream/darkeye_dvd_scene_demo --benchmark build/dvd-stream/run01/legacy-regression.json --dvd-stream-mode legacy --benchmark-rounds 3
```

最终交付一个逐模式对照表，以及分平台“可默认启用 / 保留开关 / 需修复 / 未验证”结论。附截图路径、失败复现和剩余风险。某平台未跑时只对已跑的平台下结论。
