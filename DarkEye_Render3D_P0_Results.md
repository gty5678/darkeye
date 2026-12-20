# DarkEye Render3D P0 实施结果

> **收尾状态（2026-12-20）：以 [DarkEye_Render3D_P0_Closeout_Results.md](DarkEye_Render3D_P0_Closeout_Results.md) 为准。** 本文件是最初实施记录：其中的 legacy/高预设缺陷、空样本/护栏问题、探针超时与失败路径已由收尾任务修正；Windows/D3D11、GPU 时间和真实驱动显存仍未验证。


> 审查对象/基线：`gty5678/darkeye` 固定基线 `cf03a4b1991f452fb119c85bdbf857022185efce`。本文件记录实际工作区修改、macOS 证据与未验证项，不代表 Windows/D3D11 已实测通过。

## 1. 基线、候选与修改文件

- 工作区起始 `HEAD`：`16556280e9113db62d925bc1bb8d025e5991ba65`（本地 `main`，领先任务书基线 `cf03a4b1` 两个无关 MCP 提交；`git diff cf03a4b1..HEAD` 不含 `libs/render3d`、`libs/dvd_scene`、`libs/ui/components`、`dvd_demo.cpp` 改动，未回退他人代码）。
- 候选：基于 `16556280` 的当前工作区修改（未创建新提交）。候选工作区补丁摘要：`git diff | shasum -a 256` = `3db4beeab2ed25cb850aaef50f648d3aec10af3a99d85bfcdc064ae5df7f14aa`。
- 变更文件：

| 文件 | 内容 |
| --- | --- |
| `libs/render3d/include/render3d/Lighting.h` | `EnvironmentPreset`（legacy/high）、`DebugView`、AO 深度/法线感知上采样开关、旧阴影偏置回退开关 |
| `libs/render3d/src/assets/EnvironmentMap.cpp` | 可复现 CPU 预过滤 preset；legacy 保留 128×64/8 mip/128 样本；high=256×128 顶级/9 mip、自适应 512–1024 样本、32×16×256 irradiance、128×128×512 BRDF、有限值与零权重保护 |
| `libs/render3d/src/renderer/LightingResources.{h,cpp}` | 帧 uniform 扩至 112 float；AO 目标在 legacy 路径保持 RGBA8，opt-in 双边上采样路径使用 RGBA16F 打包 AO/线性深度/八面体法线；估算按实际格式计入 AO 目标 |
| `libs/render3d/src/renderer/Renderer.cpp` | 填入调试/AO/阴影 uniform；记录阴影光空间范围、深度范围、每 texel 世界长度；设备名统计 |
| `libs/render3d/include/render3d/RhiSceneWidget.h`、`src/renderer/RhiSceneWidget.cpp` | 渲染统计新增设备名/阴影拟合诊断；`setLighting` 校验 debug view 枚举 |
| `libs/render3d/shaders/lighting.glsl` | 扩展 Frame uniform；八面体法线编解码共用函数 |
| `libs/render3d/shaders/shadow.frag` | 默认写原始光空间深度；`frame.debug.w` 回退旧双端偏置 |
| `libs/render3d/shaders/ssao.frag` | 半分辨率 AO 输出打包 view depth 与 view normal |
| `libs/render3d/shaders/unlit.frag` | 阴影单端世界/texel 尺度偏置；AO 深度+法线双边 4-tap 上采样（opt-in，旧路径默认不变）；临时诊断视图法线/线性深度/AO/阴影/IBL-only/coat |
| `apps/render3d_demo/{CMakeLists.txt,dvd_demo.cpp}` | 浅/深主题 HDR 资源与切换、`--ibl-preset`、`--debug-view`、`--resolution`、`--visual-probe`、schema v2 benchmark（2s warm-up + 3×10s、p50/p95、元数据/封面哈希、GPU null 原因）、合成封面与防覆盖保护 |
| `apps/render3d_demo/README.md`、`README.md` | 文档与入口说明 |
| `tests/render3d/LightingTest.cpp` | HDR preset 恒定/旋转/极高峰/尺寸测试；阴影接触与旧偏置 A/B；AO 轮廓背景双边上采样 A/B；诊断视图 opt-in/恢复测试 |
| `tests/dvd_scene/DvdSceneTest.cpp` | `idleSparkle...` 在记录静止窗口前等待静默，保留 300/250ms 零提交断言 |
| `tests/integration/MainWindowSmokeTest.cpp` | 展厅 `ShopSceneWidget` smoke 增加正式外观参数断言（IBL/HDR/AO/阴影/曝光旋转/主光强度不变） |
| `tests/integration/ShelfPageTest.cpp` | `scrollPerformanceProbe` 增加显式 `shadow-on` 分支并记录光影开关/阴影 texel；可选正式宿主视觉探针拒绝覆盖并写 manifest |
| `tools/qrhi3d_performance_report.py` | 兼容 legacy 与 schema v2，零 GPU 时间显示、视口/DPR 不同警告、同 schema 护栏对比 |

## 2. P0-A 基线、性能与视觉探针

### 2.1 实际环境与固定参数

- 平台：macOS ARM64，Qt 6.12.0，QRhi 后端 **Metal**，设备 **Apple M6**，DPR 2（另有 DPR 1/1.5 探针），4× MSAA。
- 光照/主题：lebombo 亮色默认，环境强度 0.86、旋转 155°、exposure 1.0（demo），HDR 背景/IBL/AO/色调映射开；性能与正式对齐探针使用 `--no-shadows`；阴影开销由 `shadow-on` 单独测量。
- 封面：8 张确定性合成封面（SHA-256 在 benchmark JSON 中）；隐私库资源未用于探针。
- 基线证据（调参前，旧记录器）：`build/render3d-p0/baseline/benchmark.json`（1/10/100/500/1000，旧 0.6s 预热 + 30 步）、`dvd-open.png`、`dvd-closed.png`、`--no-shadows` 版本。
- 候选原始 JSON/报告：
  - `build/render3d-p0/candidate/benchmark-1280x720.json` + `benchmark-report-1280x720.md`
  - `build/render3d-p0/candidate/benchmark-1920x1080.json` + `benchmark-report-1920x1080.md`
  - 运行均为 `--no-shadows --theme light --resolution ... --benchmark ...`，默认 2000 ms warm-up + 3×10000 ms；每 count 3 轮原始数据在 JSON `rounds`。
- GPU 时间/显存：`gpuTimeMs`、`gpuMemoryBytes` 保持 `null` 并附原因（QRhi 公共 API 无跨平台 timestamp；未在本次执行 PIX/Xcode GPU Capture）。**GPU 时间/真实显存未验证**。

### 2.2 候选性能摘要（Apple M6 Metal，4× MSAA，物理像素）

**1280×720，DPR 2，3×10s 合计样本：**

| DVD | 可见 | 帧提交 Hz | P50/P95 CPU 提交 ms | P50/P95 帧间隔 ms | Draw | 纹理/目标估算 MiB |
| ---: | ---: | ---: | --- | --- | ---: | ---: |
| 1 | 1 | 60.44 | 0.03 / 0.06 | 16.67 / 16.95 | 11 | 59.4 |
| 10 | 10 | 48.32* | 0.10 / 0.16 | 16.64 / 17.02 | 83 | 65.3 |
| 100 | 65 | 60.44 | 0.41 / 0.51 | 16.67 / 16.96 | 407 | 69.5 |
| 500 | 62 | 60.44 | 0.40 / 0.50 | 16.67 / 16.96 | 407 | 67.9 |
| 1000 | 61 | 60.44 | 0.40 / 0.51 | 16.67 / 16.97 | 405 | 69.5 |

\* 第 10 件档位采样期间宿主后台 Android 模拟器抢占 CPU，帧数 1451/1800；p95 帧间隔仍为 17.02 ms，CPU 提交 p95 0.16 ms。其余档位 1815/1800 帧左右（每轮含 warm-up 外边界）。具体 p50 值见原始 JSON。

**1920×1080，DPR 2：**

| DVD | 帧提交 Hz | P50/P95 CPU 提交 ms | P50/P95 帧间隔 ms | Draw | 纹理/目标估算 MiB |
| ---: | ---: | --- | --- | ---: | ---: |
| 1 | 50.93 | 0.08 / 0.33 | 16.67 / 17.20 | 11 | 127.6 |
| 10 | 55.92 | 0.14 / 0.21 | 16.68 / 17.22 | 83 | 133.4 |
| 100 | 59.51 | 0.51 / 0.68 | 16.68 / 17.43 | 407 | 137.7 |
| 500 | 54.70 | 0.45 / 0.58 | 16.68 / 17.10 | 407 | 137.7 |
| 1000 | 51.33 | 0.44 / 0.54 | 16.66 / 17.07 | 407 | 137.7 |

说明：以上为 CPU 提交/事件节拍及渲染器估算，**不是呈现 FPS/真实显存**；宿主同时运行 Android 模拟器导致部分档位相对 60Hz 有抖动。旧版基线是 legacy schema、旧预热/步数且精确实测视口为新版物理像素的一半/不同（旧 2560×1440 DPR2），因此 **相对同机器基线的 ≤5% p95 退化验收未验证**；报告工具显式给出不可同口径比较警告，需在干净主机用同一 schema 重采 baseline。

### 2.3 合成视觉探针与静止观测

- 命令：`darkeye_dvd_scene_demo --no-shadows --theme light --visual-probe <新目录>`；在 Retina 上通过 `QT_SCALE_FACTOR` 分别得到 DPR 1 / 1.5 / 2，实际物理视口均记录为请求尺寸（1280×720、1920×1080、480×720 窄窗等）。
- 产物（每目录 10 张 PNG + `manifest.json`，含每个场景 SHA-256、Qt/OS/后端/GPU/DPR/MSAA/主题/HDR/旋转/曝光/相机/光照开关/统计/合成封面哈希）：
  - `build/render3d-p0/candidate/probe-dpr1/manifest.json`（DPR 1，1280×720 等）
  - `build/render3d-p0/candidate/probe-dpr1p5/manifest.json`（DPR 1.5，1280×720 物理）
  - `build/render3d-p0/candidate/probe-dpr2/manifest.json`（DPR 2，1280×720 物理）
  - 场景：`shelf-light-1280x720`、`shelf-light-1920x1080`、`shelf-dark-1280x720`、`covers-black-white-checker`（含棋盘/灰阶/彩色小字/黑白合成封面）、`gaps-20-closeup`（20 盒相邻缝隙近景）、`shelf-grazing`、`focused-closed`、`opened`、`return-mid`、`narrow-480x720`。
- 三个 DPR 探针的 2 秒静止观测均 `submittedFramesDelta=0`、`passed=true`（Full 模式但无本地视频 sparkle，无持续提交增长）。注意探针本身不是隐私库截图。
- smoke：`darkeye_dvd_scene_demo --count 1000 --smoke-test`（ctest）通过；`--count 100 --no-shadows --screenshot ... --screenshot-closed ...` 另行验证通过，并拒绝覆盖已存在路径；`darkeye_render3d_demo --smoke-test` 与 `--scene dvd --smoke-test` 通过。

### 2.4 正式宿主探针

- `ShelfPageTest::scrollPerformanceProbe` 在 macOS/Metal 1000 件生产材质/HDR 上通过，结果 `build/render3d-p0/candidate/shelf-perf.json`。`shadow-on` 分支已显式开启 `lighting.shadows=true`，不改变 production/full 的 `shadows=false`；本轮约 44.5 提交 Hz、p95 CPU 0.75 ms，纹理估算较 `no-shadows` 多约 32 MiB（R32F 阴影图按统一估算口径），确认可单独测量阴影开销。
- `ShelfPageTest::themeChangesUseThemedEnvironmentBackground` 通过；`MainWindowSmokeTest::homeAdaptsRandomRowsToHeight`（展厅 `ShopSceneWidget` 4× MSAA/封面上传/行布局）通过，并断言展厅默认光照（IBL/HDR/tonemap 开、AO/阴影关、旋转 155、主光 1.8）未变。
- 可选真实库视觉探针 `existingShelfVisualProbe` 已扩展为拒绝覆盖 + manifest 输出；本轮未在真实隐私库上运行（未把真实库截图作为测试产物）。

## 3. P0-B HDR、高光与色彩

- 新增 `EnvironmentPreset::high()`（可复现 preset，非默认）：
  - specular 顶级 256×128、共 9 mip；roughness 按实际级数 `level/(levels-1)` 计算；顶级保留直接采样以保窄高光；其余级用 GGX 积分并做输入 texel 固体角/角度滤波（避免漏采尖峰/走样），权重不足回退法线采样并清零非有限值。
  - 非顶级自适应样本：前两级小 roughness mip 用 1024，其余 512；irradiance 32×16×256；BRDF 128×128×512。
  - legacy 路径逐行为保持 128×64/8 mip/128 样本、64×64 BRDF、128 样本，未改变 RGBE 解码、线性工作流、预乘 alpha、背景/主题机制。
- 测试 `environmentPresetIntegrityRotationAndExtremePeak` 通过：恒等 HDR 各 mip 恒定、级数与尺寸正确、经度 180° 旋转后 irradiance/specular 对应平移一致、单 texel 极高峰在所有 mip 有限且不超 65504、所有像素非 NaN/负值/超界。该测试在 Apple M6 Release 约 1.4 s 内完成（high + 小 preset 旋转/峰值用例）。
- 暗色主题（fireplace HDR）A/B：同一场景/相机/封面/开关，`--ibl-preset legacy` 对比 `high`：
  - open 1280×720：平均绝对差 1.1266/255，最大差 51.67，变化像素 731499；最大通道值 legacy 248 → high 253（均未到 255 过曝）。
  - closed：平均绝对差 1.0159，最大差 38.0，变化像素 565605；最大通道 240 → 244。
  - 证据 PNG：`build/render3d-p0/candidate/dark-{legacy,high}-{open,closed}.png`。
- 决策：**默认继续 legacy**；`high` 通过 `--ibl-preset high` opt-in，避免无人工视觉确认前改变两主题正式外观，也避免首次开书架/切主题同步多耗时。后续若设为正式默认，应加源内容 hash+算法版本磁盘/后台缓存（当前默认路径无同步阻塞回退）。
- 两主题 `environmentIntensity/exposure/主光` 保持旧值（未强行使暗色等于亮色），未引入 bloom/景深/运动模糊；`coat.w diffuseFill` 未删除，留待 P1 AO 漫反射分离后再评。**主题色彩的高光/文字人工 A/B 与最终数值校准未验证**，仅提供固定机位探针 PNG 供审查。

## 4. P0-C 采样/深度基础

### 4.1 阴影偏置一致性

- `shadow.frag` 默认写原始光空间深度；`unlit.frag` 只做单端接收偏置，按 `shadowWorldTexel / shadowDepthRange` 缩放并随 N·L 增大。旧双端常量偏置保留 `LightingSettings::legacyShadowBias=true` 回退开关（默认 false，生产阴影仍默认 false）。
- `RenderStatistics` 与 benchmark/探针记录 `shadowWorldTexel`、`shadowLightWidth/Height`、`shadowDepthRange`；全加载范围拟合仍存在（PCSS 留 P1），但偏置不再与场景尺度脱钩。
- 测试 `shadowBiasUsesTexelFootprintAndKeepsContact` 通过：薄盒 0.03m/厚盒 0.18m 同光源接触点仍投影；A/B 同场景同机位中，新偏置相对 legacy 局部阴影更完整（像素级诊断：correctedDarker=2709、legacyDarker=76、maxDiff=26），并验证关闭阴影后诊断归零。
- 生产书架 `shadows=false` 未改动；`--no-shadows` 探针保持关闭；展厅默认阴影保持 false。

### 4.2 SSAO 最近深度/跨轮廓与深度/法线感知上采样

- `ssao.frag` 仍为半分辨率确定性 24 点半球核，无时间噪声/无空闲重绘；AO 目标格式升级为 RGBA16F，打包标量 AO、线性 view depth、八面体 view normal（未增加额外 pass）。
- `unlit.frag` 新增 4-tap 双边上采样 helper：按深度差与法线一致性对半分辨率 texel 加权，背景/轮廓对侧权重被抑制，无有效权重时回退最近 texel。通过 `LightingSettings::aoDepthAwareUpsampling`（默认 **false**）opt-in；legacy 线性采样路径与结果默认不变，可 A/B 回退。
- 测试 `aoDepthAwareUpsamplingPreservesSilhouetteBackground` 通过：平面 AO 两种路径均保持近白（≥252）；V 形 90° 窄缝内保持暗部；轮廓外侧亮背景的 legacy 渗暗/前景渗亮均降低（诊断像素最大正向改善 44、最大反向修正 29，共 >16 像素变化；正式断言要求正/负向变化均 ≥2 且平面/暗缝语义保持）。透明/透射材质继续被辅助深度/AO pass 排除，Blend 阈值 .99/.5 未改。
- 4× MSAA 正式书架/展厅未降为 1×；滚动时拒绝动态降像素的 `updateMotionResolution` 规则未改；`RhiSceneWidget` GPU 资源释放/重建生命周期未引入每帧新建 pipeline/纹理/统计面板驱动 idle。
- 资源预算：legacy AO 目标保持半分辨率 RGBA8；opt-in 双边上采样目标为半分辨率 RGBA16F，1080p 仅 AO 目标格式差约 1.98 MiB（旧统计漏计整张 AO），修复后按实际格式估算，不能把前后估算差当驱动实测新增显存；不改变 32/64 MiB 源纹理/cover cache 预算语义。
- 更细的 6mm 缝/薄透明片专项几何像素阈值与 PCSS 未单独实现；**PCSS 留 P1，6mm 缝/透明片专项数值未验证**（现有透射 pytest/测试继续覆盖排除约定）。

## 5. 验证结果与命令

macOS Release 构建：`build/macos-arm64-release-tests`（Qt 6.12.0，Ninja，`DARKEYE_BUILD_DEMOS=ON`）。

- `cmake --build build/macos-arm64-release-tests --target darkeye_dvd_scene_demo darkeye_render3d_demo darkeye_render3d_tests darkeye_dvd_scene_tests darkeye_integration_tests darkeye_ui_smoke_tests`：通过。
- `darkeye_render3d_tests LightingTest`（默认 DPR2）：13 passed；DPR3 子集（新 4 项）passed。
- `ctest -R 'darkeye_(render3d|dvd_scene)'`：
  - 最终候选记录：`render3d_scene`、`render3d_gltf`、`render3d_lighting_1`、`render3d_dpr_1`、`render3d_lighting_1.5`、`render3d_dpr_1.5`、`render3d_demo_smoke`、`render3d_dvd_smoke`、`dvd_json_loader_tests`、`dvd_scene_demo_smoke` 通过；
  - `dvd_scene_dpr_1` 通过；`dvd_scene_dpr_1.5` 最终复跑通过（39.70 s）。宿主同时运行 Android 模拟器且真实光标悬停在测试窗口上时，既有 `DvdSceneTest` 时间敏感断言（`hoverDeadline...`/`narrowPane...`/`offscreenCover...`）曾间歇失败；本轮只给 `idleSparkle...` 增加进入静止窗口前等待（未改产品逻辑），把光标移出窗口/CPU 负载回落后完整套件通过。
  - demo smoke 曾因子系统负载超过原 2.2s 捕获时点而失败，已把自动回放等待窗口调为捕获 3.5s/返回检查 5.5s/超时 18s；之后 `ctest -R 'darkeye_(dvd_scene_dpr_1.5|dvd_scene_demo_smoke)$'` 中 demo smoke 通过（6.5s），单独重跑 `darkeye_dvd_scene_demo_smoke` 通过（7.5s）。
- `ctest -R '^darkeye_shelf_page_tests$'`：通过（42.13 s，覆盖 `themeChangesUseThemedEnvironmentBackground`、`nativeRenderingAndActions` 等）；`ShelfPageTest::scrollPerformanceProbe`：passed，输出 `build/render3d-p0/candidate/shelf-perf.json`。
- `MainWindowSmokeTest::homeAdaptsRandomRowsToHeight`：passed（展厅 smoke）。
- `tools/qrhi3d_performance_report.py`：`python3 -m py_compile` 通过；生成 `benchmark-report-1280x720.md` 与 `benchmark-report-1920x1080.md` 通过（报告含旧/新视口不同警告）。
- 未执行远端 CI；未改 DB/业务/封面内容。

## 6. 通过/未验证汇总与剩余问题

| 项目 | 状态 | 说明 |
| --- | --- | --- |
| 合成基准/视觉探针/原始 JSON+manifest | 通过（macOS Metal） | 固定物理视口与 DPR1/1.5/2、场景/哈希/元数据齐备；旧 baseline schema 不同 |
| 相对同机基线 p95 退化 ≤5% | 未验证 | 旧记录器/视口不一致+宿主后台负载；需同一 v2 schema 重采基线 |
| GPU 时间/真实显存 | 未验证 | QRhi 无公共 timestamp；未跑 PIX/Xcode GPU Capture；保留 null 与原因 |
| Windows MSVC/D3D11 实际构建与 GPU 测试 | 未验证 | 当前环境仅 macOS ARM64/Metal；未用静态编译替代 |
| HDR high preset 一致性/旋转/峰值 | 通过（测试） | 默认仍 legacy；high 需 opt-in；未经人工视觉最终验收 |
| 两主题曝光/主光数值校准 | 保留旧值 | 探针已产出，人工 A/B 接受前不改正式外观；暗色/亮色未强行等亮 |
| 阴影偏置修正与 legacy 回退 | 通过（测试/像素 A/B） | 仅修投影偏置一致性，未做 PCSS；“全加载范围 texel footprint 可变”仍记录为诊断 |
| SSAO 深度/法线双边上采样 | 通过（默认关闭 opt-in） | 无额外 pass；默认 legacy 可回退；6mm 缝/薄透明片专项数值未单独验收 |
| 正式书架/展厅默认外观 | 保持 | production shadows=false、exposure/环境强度/主光/展厅 1.8 等未改；仅新增诊断/opt-in能力 |
| 既有测试套件最终稳定复跑 | 通过（macOS） | `render3d` 6/6、`dvd_scene` dpr1/dpr1.5、demo/json smoke、ShelfPageTest 全量、展厅 smoke 在最终代码上通过；高负载/光标悬停时既有时间敏感断言曾间歇失败，干净条件复跑通过 |
| 真实隐私库视觉探针 | 未运行 | 按任务避免把真实库隐私资源作为测试截图；已提供拒绝覆盖/manifest 扩展 |

剩余问题：需要在干净的 Windows D3D11 与 macOS Metal 主机上各做一次同 schema 基线/候选基准、PIX/Xcode GPU Capture、两主题人工视觉评审与正式宿主可选探针；若确认 high HDR 或 AO 双边上采样值得默认开启，再按 preset/开关切换并补 CPU 缓存或后台计算。
