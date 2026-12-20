# DarkEye Render3D P0 收尾验收结果

> 任务书输入：`/Users/yin/Downloads/DarkEye_Render3D_P0_双路验收与收尾任务书.md`。审查目标 SHA 为 `941e1b28a22c114a477e1da56374ff183edf2754`，直接父提交为 `16556280e9113db62d925bc1bb8d025e5991ba65`。本次收尾在 `941e1b28` 之上实现，代码提交为 `81e77455`（P0/P1/P2 实现与测试）与 `bcc75b66`（仅加固正式宿主门禁超时/窗口可见性）；基线性能夹具编译自父提交 `16556280`（clean），候选性能夹具与探针编译自 clean 提交，具体 SHA 见每个 manifest/JSON。**Windows MSVC/D3D11、真实 GPU 时间、驱动显存、正式宿主旧二进制基线仍未验证，下文不把它们写成通过。**

## 1. 结论摘要

| 收尾项 | 状态 | 关键结果 |
| --- | --- | --- |
| P0-01 静止探针独立硬超时/失败重试/主题传播 | 已实现并验证（macOS Metal） | `ProbeIdleGuard` 总截止不重置、安静窗口可重置；100 ms 持续帧负控在绝对截止超时；无帧正常进入 2 s 零增量；失败写独立 `failure.json` 非零退出；暗色 HDR 注入失败不产生成功暗色 manifest；全新目录重试通过且失败目录字节不变 |
| P0-02 护栏同口径校验与构建身份 | 已实现并验证（Python + macOS Metal） | schema v2 校验元数据/场景/封面/采集参数与样本；混合设备/MSAA/开关负控不产生护栏；同配置正控计算 `-20.0%`；空样本/重复计数/不相交/缺字段/零提交均拒绝；build SHA 在 build 时生成，提交后增量构建自动从 dirty 更新为 clean |
| P0-03 同口径基线、正式宿主视觉门禁 | 部分完成（macOS Metal） | 同一 `fixed_fixture.cpp` 分别编译父/候选，两个物理尺寸 2s+3×10s 均有效；帧间隔 p95 变化 ≤2.4%，但本机后台 Android 模拟器占用约 744% CPU，p95 CPU 提交波动不能签收 ≤5%；正式宿主两尺寸/浅深主题/状态/ShopSceneWidget 合成图、ROI、manifest 与 3 模式 3×10s 轨迹数据已发布；旧正式宿主二进制基线、Windows D3D11 未验证 |
| P1-01 双边 SSAO 法线折叠/空背景/深度容差 | 已实现并验证（macOS Metal） | 八面体零分量取正、背景 clear 契约 `(1,0,0,0)`、硬最大深度容差、无合法 tap 返回中性 AO、透射在双边路径中性；90°/6 mm 缝/无几何背景/薄透射前后沿 ROI 断言通过；AO 仍默认关闭，legacy RGBA8 目标保持 |
| P1-02 high IBL 顶层热点相位与切主题成本 | 已实现并验证（CPU 测试） | 顶层下采样加入覆盖输入 footprint 的 5×5 受控滤波；1 像素相位移动两相位峰值均 >0 且比值 <4；经度首尾环绕均 >0；两套合成亮/暗主题旋转位移一致；legacy 未改；high 仍 opt-in，未给正式书架加同步 high 路径 |
| P2-01 legacy 合约与 coat.w 补光对照 | 已实现并记录 | legacy BRDF 恢复原始单精度累加/无钳制路径，点亮 `Lighting.h` 合约；AO 目标按开关选 RGBA8/RGBA16F，估算按实际字节数（1080p 仅 AO 格式差约 1.98 MiB），旧统计漏计 AO 已注明；补光固定球/灰卡/小字亮暗 A/B 图与数值已发布，结论为阴影面轻微提亮、暗色更明显，未改材料默认值 |

## 2. P0-01：探针硬超时与失败路径

### 实现

- 新增 `apps/render3d_demo/ProbeIdleGuard.h`：构造时固定总截止与安静窗口；`observe(nowMs, frames)` 只在帧计数变化时重置安静起点，总截止始终从首次观察起算，超时返回 `TimedOut`、`framesDelta`、`quietElapsedMs` 与原因 `scene_never_idle_before_absolute_deadline`。测试使用可控时钟与帧节拍，不等待真实 60 秒。
- `dvd_demo.cpp` visual probe：使用 `ProbeIdleGuard(600, 60000)`；窗口创建/首帧/几何为空、封面加载超时、渲染错误、主题加载失败、idle 超时、静态 2 秒非零增量分别记录不同 reason；失败调用 `writeProbeFailure` 写新目录的 `failure.json`（`schemaVersion`、`status=failed`、`passed=false`、`reason`、`detail`、`context`、`runMetadata`），不写 `manifest.json`，不复用既有目录，停止统计/基准定时器并以 2 退出。
- `reloadEnvironment()`/`applyTheme()`/`setThemeDark()`/`setIblPreset()` 校验实际 `environmentSource()`、主题名、环境名、preset，并返回布尔值向上传播；探针在浅→暗→浅切换与每个场景元数据中再次校验 theme/environment，不匹配即失败，不产生错误标注的成功条目。
- 发现并修正探针自身污染：`m_view->setEnabled(false)` 使焦点落到侧栏 `QSpinBox`，光标闪烁使父窗口每约 500 ms 重绘并触发 QRhi 子控件提交帧；探针启动时清除焦点并把所有子控件设为 `NoFocus`，静止场景不再产生 UI 引起的帧提交。
- 暗色 HDR 注入：测试通过环境变量 `DARKEYE_DVD_DEMO_DARK_HDR` 指向不存在文件，验证不改变内嵌产品资源、只在测试注入失败。

### 验证与工件

- `DvdSceneTest::visualProbeIdleGuardUsesIndependentDeadline`：无帧在 600 ms 安静窗口成功且增量为 0；每 100 ms 一帧在绝对 60 s 截止 `TimedOut`、`framesDelta=600`；500 ms 后停帧在 1.1 s 安静成功；超时后新 guard 重试成功。
- `DvdSceneTest::visualProbeFailsCleanlyWhenDarkHdrCannotLoad`：注入暗 HDR 失败以非零码退出，目录只有 `failure.json` 无 `manifest.json`，`reason=theme_load_failed`、`expectedTheme=dark`，runMetadata 仍为 light/lebombo；DPR1 下随后在全新目录重试成功、`manifest.passed=true`、`themeVerification` 含 light/dark/light 三项 verified，原失败目录文件字节不变且不出现 manifest。
- 真实探针成功工件：`docs/render3d-p0/demo-probe/manifest.json`（clean `bcc75b66`，10 个场景，2 秒 `submittedFramesDelta=0`，浅/暗主题验证通过；idle pre-quiet 997 ms）。失败工件：`docs/render3d-p0/demo-probe-failure/failure.json`（clean `bcc75b66`，`theme_load_failed`，只有两张浅色截图与 failure 记录，无成功 manifest/暗色条目）。
- 说明：若宿主后台窗口被系统延迟绘制，可能在安静窗口后补交残余帧；探针现在会按 `idle_observation_nonzero` 非零失败而不是伪成功，工件运行使用 `caffeinate` 保持显示活动。

## 3. P0-02：护栏同口径与证据链

### 实现

- `tools/qrhi3d_performance_report.py` 重写校验：
  - schema v2 必需顶层字段/构建子字段/每行/每 round 字段检查；缺少或非法字段逐条列出；
  - 契约比较覆盖 OS、kernel、架构、Qt、实际 backend/deviceName/deviceId/vendorId/deviceType/driverVersion、视口/DPR/MSAA、主题/预设、场景/数据集摘要/封面列表、warmup/roundMs/rounds、灯光与 AO/阴影/IBL/双边/legacy 阴影等全部开关；默认只把 `build.*`（构建身份）作为预声明实验变量，`--allow-diff` 才能追加其他路径；
  - 混合后端/MSAA/设备/采样/开关时不输出护栏；输出明确列出每个不一致字段；缺少数据渲染 `—（缺失）`，不写成 0；
  - 空 measurements、重复计数、计数集合不相交、零/过少提交、样本计数为 0、round 与总计帧不一致、帧率与 duration 不一致、非有限/非正 p95 均阻断护栏；
  - 旧 schema 仍并列展示，不伪算 v2 护栏；报告头显示真实构建 SHA、dirty、补丁摘要与缺失原因。
- `dvd_demo.cpp`：schema v2 增加 sample 计数与 `null` 百分位、每 round/总计 `valid`/`invalidReasons`，空/少帧/零提交写 `passed=false` 并非零退出；增加 `build`（build 时生成）、设备 ID/类型、`gpuFeatureStatus` 来源与不可得原因（GPU 时间/驱动显存保持 null，驱动版本 null+原因）。`--legacy-shadow-bias` 与 `--ao-depth-aware-upsampling` 为独立显式 A/B 开关，`--debug-view ao` 只切诊断视图；实际值写入 lighting JSON。
- `cmake/GenerateBuildIdentity.cmake` + `apps/render3d_demo/BuildIdentity.{h,cpp}` 与 `darkeye_integration_tests` 均改为构建时在生成源中写入 `git rev-parse HEAD`、tracked dirty 状态与补丁摘要；文件内容不变才不重写，避免换提交后增量编译保留旧 SHA。实测提交 `81e77455` 后构建身份从 `941e1b28 dirty` 自动变为 `81e77455 clean`，提交 `bcc75b66` 后变为 `bcc75b66 clean`。
- `ShelfPageTest::scrollPerformanceProbe` 的 `backend` 改为实际 `canvas->statistics().backend`，补充 deviceName/deviceType/deviceId/vendorId、Qt/OS/GPU 不可得原因；`production/full` 保持 `shadows=false`，仅 `shadow-on` 变体显式开启阴影。

### 验证

- `python3 -m unittest tools/test_qrhi3d_performance_report.py -v`：8 项通过——混合后端/MSAA/采样/开关负控不给护栏；同配置正控计算 `-20.0%`；空 measurements 不崩溃且不护栏；重复计数/不相交计数拒绝；缺字段/零提交拒绝；null 百分位显示缺失；legacy schema 并列展示；CLI 写报告。
- macOS 真机固定夹具双方均通过 schema v2 校验并生成护栏报告：`docs/render3d-p0/fixed-fixture/report-1280x720.md`、`report-1920x1080.md`（详见 P0-03）。
- 本机复核时 `qemu-system-aarch64-headless`（Android 模拟器）占用约 744% CPU、load average ≈15；因此虽然同口径护栏正确生成，p95 CPU 提交受调度噪声影响在 1280×720 出现 `+55.5% ⚠`、1920×1080 出现 `-66.8%`，基线自身同场景三轮 p95 CPU 也有约 3 倍波动；**不能在当前受污染主机上签收“p95 CPU ≤5% 无退化”**。帧间隔 p95 两尺寸变化 `-2.4% / -1.8%`，满足 ≤5%；安全回滚默认不受影响。

## 4. P0-03：同口径基线与正式宿主门禁

### 4.1 跨提交固定采集夹具

- 新增 `apps/render3d_demo/fixed_fixture.cpp`，只用父提交与候选共有的 `DvdSceneWidget` 公共 API，不设候选 legacy 开关充当旧实现；同一源文件分别对父 `16556280`（独立外层构建，worktree clean）和候选编译；构建身份由 `GenerateBuildIdentity.cmake` 写入真实 SHA/clean 状态。夹具输出完整 schema v2：合成 8 封面摘要、固定相机/pose、光照（正式书架默认：shadows=false、AO/IBL/HDR/tone map 开、exposure 0.95、environmentIntensity 0.86、rotation 155、主光 2.8）、4× MSAA、DPR、样本/round 数据、GPU null 原因；`deviceId/vendorId/deviceType/driverVersion/gpuTimeMs/gpuMemoryBytes` 在共享公共 API 无法获取时保留 null 并附原因；`deviceName` 通过宿主平台查询（macOS `system_profiler`）。脚本固定检查封面列表/数据集摘要/采集参数一致。
- 运行参数：两种物理尺寸 `1280×720`、`1920×1080`，DPR 2，MSAA 4，warm-up 2000 ms，3 轮 × 10000 ms，100 件合成封面，固定相机往返滚动，macOS 26/27 ARM64 Metal Apple M6 Qt 6.12.0。
- 工件：`docs/render3d-p0/fixed-fixture/{baseline,candidate}-{1280x720,1920x1080}.json` 与 `report-*.md`。旧提交 `16556280` clean，候选 `81e77455` clean（后续 `bcc75b66` 仅改集成测试超时，不涉及夹具/渲染库）。
- 数据摘要：

| 尺寸 | 旧 p95 CPU 提交 | 新 p95 CPU 提交 | 变化 | 旧/新 p95 帧间隔 | 变化 | 有效样本 |
| --- | ---: | ---: | ---: | --- | ---: | --- |
| 1280×720 | 2.061 ms | 3.205 ms | +55.5% ⚠ | 21.153 / 20.637 ms | -2.4% | 旧 1603 / 新 1631 帧，3 轮均 >500 帧 |
| 1920×1080 | 2.746 ms | 0.910 ms | -66.8% | 20.669 / 20.305 ms | -1.8% | 旧 1648 / 新 1656 帧，3 轮均 >540 帧 |

- 结论：帧间隔 p95 与事件步二者 ≤5%；CPU p95 差异方向在两个尺寸互相矛盾，结合主机 744% Android 模拟器负载，只能标记为**配对环境噪声下不可签收**，需在干净主机重跑同夹具；GPU 时间/真实显存未采集。

### 4.2 正式宿主 `DvdShelfView` + `ShopSceneWidget` 合成探针

- 新增可选 `ShelfPageTest::formalHostVisualGate`（`DARKEYE_RENDER3D_GATE_OUTPUT=<新目录>`），用确定性生成的 12 张合成封面和 60 件合成作品，不读取私人库。两种物理尺寸 1280×720 / 1920×1080（DPR 2、MSAA 4，widget 逻辑尺寸按 DPR 换算），正式书架默认 `shadows=false`、`AO/IBL/HDR` 开、exposure 0.95 实测断言；展厅 `ShopSceneWidget` 断言 `shadows=false`、AO 关、4× MSAA、environmentRotation 155、keyLight 1.8。
- 状态捕获使用显式 `MotionLevel::Off` 让状态立即收敛（不靠固定 sleep 作为同姿态判断）：`shelf-light`（index 15 固定槽位）、`focused-closed`、`opened`（`isFullyExpanded()`）、`returned`（`Idle`）、浅→暗主题 `shelf-dark`，以及 `ShopSceneWidget` 合成封面网格。每张图记录 SHA-256、宽度/高度、环境源、pose、全图/中心/左右/下三分 ROI 的 mean/min/max 亮度到 `manifest.json`。同 pose LOD 回归仍由现有 `DvdSceneTest::closedExteriorMatchesAtSamePose` 覆盖（同 Transform、shelf/detail 两 LOD 图差阈值断言）。
- 轨迹采样对 `scroll`、`pull`、`open` 分开：warm-up 2000 ms + 3 轮 × 10000 ms，Full 运动；滚动在固定中心小幅往返，抽拉/开合循环完成聚焦/开合/返回并记录每手势时长与帧提交/CPU/帧间隔样本；空/少帧/超时标 invalid。clean `bcc75b66` 实际运行通过，6 项测量全 `valid=true`：

| 尺寸/模式 | 帧数 | 提交 Hz | p95 CPU ms | p95 帧间隔 ms | 手势数 |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1280×720 scroll | 1509 | 50.29 | 0.748 | 25.158 | 0 |
| 1280×720 pull | 1657 | 51.58 | 0.491 | 25.993 | 36 |
| 1280×720 open | 1561 | 50.87 | 0.933 | 26.233 | 18 |
| 1920×1080 scroll | 1501 | 50.00 | 2.034 | 26.563 | 0 |
| 1920×1080 pull | 1634 | 50.86 | 2.909 | 25.366 | 36 |
| 1920×1080 open | 1522 | 49.40 | 4.365 | 26.688 | 18 |

- 工件：`docs/render3d-p0/formal-host/`（12 张 PNG + `manifest.json`，clean `bcc75b66`，总约 6.7 MB）。**限制**：没有为父提交 `16556280` 构建正式 `DvdShelfView/ShopSceneWidget` 旧二进制门禁（依赖完整 UI/DB 构建），因此正式宿主只发布了候选 clean 合成图/ROI/轨迹；旧/新正式宿主 ≤5% 对比仍未验证。GPU 时间/驱动显存均为 null+原因；未运行 PIX/Xcode GPU Capture。

### 4.3 两类局部画质改善证据

- 工件目录 `docs/render3d-p0/visual-roi/`：同一测试 ROI 的 legacy/candidate 成对图和数值 JSON（1080p 类主视图，实际 1280×960/1600×1200 渲染目标）。
  - 阴影 texel 偏置：`shadow-legacy.png` vs `shadow-corrected.png`，`correctedDarkerPixels=2709`、`legacyDarkerPixels=76`、`maxChannelDelta=26`；薄/厚接触断言通过，遮挡物水平移动后投影跟随由既有 `aoAndDirectionalCastShadow` 覆盖；legacy 双端常量偏置仍作回退开关。
  - AO 双边上采样（opt-in，默认关闭）：`ao-legacy.png` vs `ao-bilateral.png` + `ao-diff-x4.png`，`changedPixels=2310`、`maxPositiveDelta=44`（降低背景渗暗）、`maxNegativeDelta=29`（前景边缘修正），平面亮度 legacy/bilateral 均 255、V 缝 bilateral 188 保持暗；无跨轮廓漏光。透明/透射辅助 pass 排除与 `.99/.5` cutoff 保持。

## 5. P1-01：双边 SSAO 修正

- `lighting.glsl`：新增 `octahedralSignNotZero`，编码/解码两处 `(1-abs(n.yx))*octahedralSignNotZero(n.xy)`，修复 `sign(0)=0` 导致 `(0,0,-1)→(1,0,0)` 与 `(0,1,-1)` 折叠；CPU 对应公式单测覆盖 ±X/±Y/±Z、零分量与斜向法线 round-trip，`(0,0,-1)` 还原负 Z，中性 `(0,0)` 解码 `(0,0,1)`。
- `ssao.frag`：无几何背景输出 `vec4(1.0,0.0,0.0,0.0)`（R=1 AO、G=0 无几何、BA=中性法线编码）。
- `unlit.frag`：双边上采样增加 `maximumTolerance=4×tolerance` 硬拒绝（仅降权重会被归一化抵消）；tap.g≤0 或超硬容差权重为 0；无合法深度+法线 tap 返回中性 1.0，不再回退最近半分辨率 texel；双边模式下透射/transmissive 表面 AO 中性 1.0，不采样背景打包 AO。
- `LightingResources`：AO 目标仅在 `aoDepthAwareUpsampling=true` 用 RGBA16F，legacy 恢复 RGBA8；切换开关会重建目标；AO 仍默认关闭，4× MSAA 与滚动策略未改。
- 新测试 `aoBilateralRejectsEmptyBackgroundAndThinTransmissiveEdges`（90° V 缝、无几何背景、薄透射片中心/前后沿四点 ROI 中性亮度 ≥220 经 tone map）、`aoBilateralKeepsSixMillimeterGapDark`（真实 6 mm 凹槽，凹槽内 6 mm 缝相对平面前面暗且平面 ≥235）、`octahedralRoundTripKeepsZeroAxes`；Metal 上 DPR 1/1.5/2 通过（`LightingTest` 全 18 项通过）。D3D11 仅静态对齐，未实跑。

## 6. P1-02：high IBL 顶层热点相位

- `EnvironmentMap.cpp`：非 legacy 预设顶层 mip 在输出像素多于输入时不滤波（保持窄高光放大），在下采样时（如 high 256×128 对真实 1024×512）用 `sampleFootprintFiltered`：5×5 切平面网格覆盖输出 texel footprint（半径 `max(输出半 texel 角, 0.5×输入 texel 角)`，网格间隔约一个输入 texel），权重均匀、和为 1，旋转对称且沿用 `sample()` 经度环绕；恒定输入各级不变。
- 新测试 `highPresetHotspotPhaseWrapAndThemeRotation`：256×128 输入单像素热点在 `(128,64)` 与 `(129,65)` 两相位顶层峰值均 >0 且比值 <4（不再一相位为 0）；热点在 `x=0` 与 `x=255` 经度首尾两侧均 >0 且比值 <4（无水平接缝消失）；合成亮/暖与暗/冷两套主题做半经度旋转后 irradiance/specular 半宽平移一致（容差 1.5/3.0）、所有输出有限非黑；损坏 HDR 加载失败后仍保留原可用 environmentSource 并继续渲染。
- 现有 `environmentPresetIntegrityRotationAndExtremePeak` 继续验证 high 9 mip/256×128/BRDF 128²、恒定输入各 mip 恒定、超亮源 ≤65504 有限、小 preset 旋转与峰值 >1000。high 仍为显式 `--ibl-preset high` opt-in；正式书架仍 legacy，未新增同步 high 计算路径或缓存（本轮不把 high 设为默认，无需为正式切主题引入同步成本）；两主题亮度未强行拉平。

## 7. P2-01：legacy 合约与 coat fill 对照

- `Lighting.h` 文档改为明确合约：legacy 保留原始 128×64/128 样本 specular、32×16 irradiance 与 **原始单精度 BRDF 累加/无有限值钳制**（`EnvironmentMap.cpp` 对 `legacy` 分支恢复 `float a,b` 累加和原输出，非 legacy 才走 double+clamp），因此 legacy CPU 数值合约恢复为父实现的单精度路径；GPU 上传仍按既有 QRhi 转 RGBA16F，不在文档中承诺绕过 GPU 格式。现有 legacy 尺寸/BRDF 输出测试保留，本次未新增跨提交摘要回归测试（父提交无同路径测试夹具），因此合约以源码分支与原公式为准。
- AO 目标格式回退：legacy `RGBA8`、双边上采样 `RGBA16F`；1080p 半分辨率仅 AO 目标格式差 `960×540×4 B ≈ 1.98 MiB`。资源估算按实际 texel 字节（RGBA16F=8 B、RGBA8=4 B；normalDepth RGBA16F=8 B）计入 `textureBytes`，并修正旧统计漏计整张 AO 的说明；这些是估算非驱动实测显存。
- 补光对照工件 `docs/render3d-p0/coat-fill/`：固定合成参考球（32×16 网格）、灰卡、小字卡，clearcoat 0.6/roughness 0.2，仅 `coat.w diffuseFill` 在 0 与 0.35 之间切换；亮/暗两套合成主题 `legacy` 环境与固定光照、AO/曝光不变，成对 PNG：`{light,dark}-fill-{off,on}.png` 与 `coat-fill-ab.json`。结果：亮主题 145507 像素正向变化，平均 +2.99 luma，最大 +7；暗主题 234018 像素变化，平均 +8.81，最大 +23；补光只加在受光不足的 diffuse 段，不改高光，暗色阴影面提升更明显，凹处不会过曝。原始 GLB 材质/diffuseFill 数据未删除或改默认。

## 8. 测试与工件索引

- Python：`python3 -m unittest tools/test_qrhi3d_performance_report.py -v` → 8 passed；`python3 -m py_compile tools/qrhi3d_performance_report.py` 通过。
- `darkeye_render3d_tests LightingTest`：macOS Metal Release 18 项通过（含新增 5 项）；DPR 1/1.5 ctest 通过。
- `darkeye_dvd_scene_tests`：新增 `visualProbeIdleGuardUsesIndependentDeadline`、`visualProbeFailsCleanlyWhenDarkHdrCannotLoad` 在 DPR1/DPR2 通过；全套 DPR1.5 在本机高负载下出现既有时间敏感 `hoverDeadlinePreemptedByContinuousMotion` 失败一次（原实施记录已记录该套件在光标/负载下间歇性时序失败，本次未改产品交互逻辑）；DPR1 复跑通过。
- `darkeye_dvd_scene_demo_smoke` 通过；`darkeye_dvd_scene_demo --visual-probe` 成功/失败工件见上。
- 正式宿主门禁：`DARKEYE_RENDER3D_GATE_OUTPUT=<dir> darkeye_integration_tests ShelfPageTest formalHostVisualGate`（clean `bcc75b66`，默认 2s+3×10s）通过，工件 `docs/render3d-p0/formal-host/`。
- 固定夹具：`docs/render3d-p0/fixed-fixture/`（父 `16556280` clean / 候选 `81e77455` clean；两份报告均可复核 schema v2 护栏）。
- 画质 ROI / 补光：`docs/render3d-p0/visual-roi/`、`docs/render3d-p0/coat-fill/`。
- 未验证项：Windows MSVC/D3D11 构建与原生运行、两台目标平台同参数工件、正式宿主旧二进制基线对比、真实 GPU timestamp/PIX/Xcode GPU Capture、真实驱动显存、干净主机 CPU p95 ≤5% 复判、极端悬空/离地阴影新旧对照（现有薄/厚接触与移动投影已跑）。未使用真实私人藏品/图片作为测试工件。
