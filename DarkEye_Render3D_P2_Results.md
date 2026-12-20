# Render3D P2 验收记录

**实验功能，正式 DVD 书架和展厅保持关闭。** 代码版本 `e10f675c`，对照工具和宿主测试修正到 `86e62eda`。测试平台为 Apple M6、macOS 27.2.1 arm64、Metal、Qt 6.12.0 Release，启用 DARKEYE_BUILD_DEMOS 和 DARKEYE_BUILD_TESTS。Windows D3D11 未实测。未触发远端 CI。

## 使用和边界

- 通过 `LightingSettings::probe` 发布不可变的单个世界空间 AABB 和预烘焙 EnvironmentMap。清空指针回退。宿主负责为新的房间、灯光、主题或背板重新烘焙并发布新快照，不能原地修改共享资产。仅静态房间，无实时场景捕获，无自反射、透明物体捕获、局部漫反射 GI 或后台任务。
- 使用现有 GGX 等距柱状预过滤和线性 RGBA16F 上传。本次采用 128×64 起始、8 级、87,384 字节。单独编译探针 shader，默认布局不增加采样器。相机和表面都在盒内时，反射射线与盒壁相交，再从探针中心指向交点。按距离平滑混合全局和局部镜面项，保留基础层和清漆粗糙度。无有效资源或在盒外使用全局 IBL。局部图案固定在世界坐标系。AABB 不能恢复真实物体遮挡。
- `RhiSceneWidget::setProgressiveEnabled(true)` 开启收敛，宿主用 `setInteractionActive` 抢占。DVD 接入原运动、悬停、封面和全分辨率恢复状态。保留 MSAA。静止 180 ms 后按提交反馈及有限补偿调度，每次最多推进一个 Halton(2,3) 样本，最多 8 次，750 ms 后禁止再启动。物理像素投影抖动只用于绘制，CPU 视锥留出边界，拾取和标签保持稳定。
- 最后一层透射 resolve 后双缓冲累积预乘线性 RGBA，再执行原显示变换。1080p 历史估算 33,177,600 字节（31.64 MiB），4K 超过 32 MiB 时不分配历史。原始封面、渲染器纹理估算和设备分配分别计数。场景 revision、相机、光照、目标和可见性等改变时丢弃历史。场景变更仍需宿主按原约定请求重绘。

## 画质与收敛

[斜边原图](docs/render3d-p2/edges/baseline.png) · [累积图](docs/render3d-p2/edges/refined.png) · [参考图](docs/render3d-p2/edges/reference.png) · [误差](docs/render3d-p2/edges.json)

固定白色四边形倾斜 21°，480×320、4× MSAA。参考图 1920×1280、4× MSAA，逆 sRGB 后每 4×4 像素求均值。ROI 为参考红通道在 (0.02, 0.99) 的 604 个像素。线性 RGB RMSE 从 0.09459 降至 0.06696，降低 29.2%。同后端重新收敛结果逐像素一致。两秒空闲检查允许系统原生 expose 后重新开始观察，要求连续两秒提交数不变。

[展厅基线](docs/render3d-p2/shop/shop-1920x1080.png) · [展厅探针](docs/render3d-p2/shop/shop-probe-1920x1080.png)

离线按盒壁射线交点生成左右红蓝墙、正 Z 棋盘墙。展厅以 Y=1 为中心放置同尺寸代理盒，实际模型的材质和光源保持不变。1280×720、1920×1080 全图 RGB 平均绝对码值差分别为 0.889 和 1.616，关闭探针后逐像素恢复。初次错误地把相机置于盒外，差异为零，已修正测试并要求产生可观察的变化。此对照只能证明反射路径生效，无法证明合成房间比原环境更符合展厅。另有镜面平面测试验证射线两侧、无效盒、相机越界及资源切换。

## 实机数据

DVD 演示程序使用同一干净构建 `86e62eda`，四组分别为 [legacy](docs/render3d-p2/legacy.json)、[单探针](docs/render3d-p2/probe.json)、[单累积](docs/render3d-p2/progressive.json)、[组合](docs/render3d-p2/both.json)。JSON 将本机代码路径替换为 `<source>`。四组串行运行，每组按 1、10、100、500、1000 项分别预热 800 ms，再滚动两轮，每轮 1200 ms。浅色、1920×1080、DPR 2、4× MSAA、8 张循环合成封面。GPU 列取每轮至少 20 个且覆盖提交数至少 95% 的 Metal 完成回调，合并两轮后按最近秩取 P95。下表为整条命令缓冲的毫秒数，无法隔离单个 pass。驱动版本及通用 GPU 字段保留 null。

|模式|1|10|100|500|1000|
|---|---:|---:|---:|---:|---:|
|基线|1.92|7.00|12.39|11.82|12.56|
|探针|1.97|6.77|12.50|12.82|13.20|
|渐进|1.83|6.42|13.69|13.76|13.46|
|组合|2.13|7.13|12.72|12.33|12.86|

[全部计数、CPU 和帧间隔 P95](docs/render3d-p2/benchmark.csv) 中，500 项探针的 GPU P95 增加 1.00 ms，超出 0.5 ms 目标。1000 项组合的 CPU 提交 P95 从 3.13 ms 增至 4.48 ms，超过 5% 目标。滚动期间渐进路径不会主动安排收敛，但其整帧 P95 仍有超过 0.2 ms 差值的档位。短轮次存在系统噪声，无法把差值全部归因到 shader。独立静态混合 pass 的 1 ms 预算尚未验证。正式宿主 [96 张不同封面轮换、1000 项滚动](docs/render3d-p2/scroll.json) 维持产品默认设置，2560×1600 下 production 的 CPU 提交和帧间隔 P95 分别为 2.08 和 29.36 ms。

### 固定姿态

[闭盒基线](docs/render3d-p2/legacy-light-1920x1080-2x-10-closed.png) · [单探针](docs/render3d-p2/probe-light-1920x1080-2x-10-closed.png) · [单累积](docs/render3d-p2/progressive-light-1920x1080-2x-10-closed.png) · [组合](docs/render3d-p2/both-light-1920x1080-2x-10-closed.png)

10 项浅色闭盒、1920×1080、DPR 2，印刷标题矩形 x=[1180,1510)、y=[405,650)。逆 sRGB 后用 Rec.709 亮度标准差除以平均亮度，基线、探针、渐进、组合的对比度为 0.47085、0.47610、0.46986、0.47505。单累积降幅 0.21%。[串行抽样](docs/render3d-p2/captures.csv) 的 8 样本收敛耗时为 265–294 ms，计时从稳定帧录制结束开始，未计入交互后的分辨率恢复窗口。4K 全部走预算回退。动态场景跨进程截图的码值差还包含姿态和动画时序影响，不能直接解释为画质提升。

## 回归与复现

运行 `ctest --test-dir build/macos-arm64-release-tests -C Release -R 'darkeye_(render3d|dvd_scene|shelf_page)' --output-on-failure`。共 12 个目标。初轮发现两种缩放下原生窗口迟发 expose，以及鼠标进入测试窗口时动画未停稳。调整为连续两秒无提交并检查仅有 8 个样本，悬停测试清除原生进入事件并等待调度器空闲后再触发。后续全套执行时，通用 DVD demo 有一次固定时刻截图未得到几何画面，DVD scale 1 在最后的视觉探针处达到 90 秒超时。两者用 `--rerun-failed` 重跑通过（0.88 秒和 56.04 秒）。未放宽原 CTest 超时或取消用例。scale 1 和 1.5 在 Retina 上对应实际 DPR 2 和 3。

ShelfPageTest 常规运行 27 项通过、3 项可选探针跳过。三个可选探针另行启用通过。formalHostVisualGate 以合成封面覆盖正式书架、展厅与开关恢复。scrollPerformanceProbe 使用独立封面集。existingShelfVisualProbe 从本地 SQLite 只读连接备份到临时目录，验证已有封面、内存替换及返回重开，未写原库，未保留私人截图。

在仓库根目录运行以下命令。图像分析需要 Pillow 与 NumPy。运行目录须新建，非 Retina 机器按实际原生 DPR 调整 `--native-dpr`。完整矩阵需采集和汇总两条命令都加 `--full`。另建输出目录，采集时加 `--unique` 可测 1000 张独立合成封面。汇总时指定实际构建的完整提交号。参见 [Windows 收尾记录](docs/render3d-p2/windows/README.md)。

```sh
b=build/macos-arm64-release-tests
python3 tools/render3d_p2.py build/p2-repeat --demo "$b/darkeye_dvd_scene_demo" --native-dpr 2
mkdir -p build/p2-repeat-edges
DARKEYE_P2_EDGES="$PWD/build/p2-repeat-edges" "$b/tests/render3d/darkeye_render3d_tests" RhiSceneWidgetTest progressiveStopsAndResets
python3 tools/render3d_p2_metrics.py build/p2-repeat build/p2-repeat-edges build/p2-repeat-results --commit "$(git rev-parse HEAD)"
DARKEYE_SHOP_PROBE_HDR="$PWD/build/p2-repeat/room.hdr" DARKEYE_RENDER3D_GATE_OUTPUT="$PWD/build/p2-repeat-shop" DARKEYE_GATE_WARMUP_MS=250 DARKEYE_GATE_ROUND_MS=500 DARKEYE_GATE_ROUNDS=1 "$b/tests/darkeye_integration_tests" ShelfPageTest formalHostVisualGate
```

## 矩阵和最终判定

[完整 600 张图的 SHA-256、状态和差异](docs/render3d-p2/matrix.csv) 覆盖 4 模式 × 2 主题 × 3 个实际 DPR（1、1.5、2）× 5 个数量 × 3 种物理尺寸，共 360 组。720×1080 下宿主禁止开盒，只保留闭盒，1920×1080 和 3840×2160 同时记录开合。完整 PNG 和逐场景 JSON 在本机 `build/p2/verified/`，约 432 MiB，仓库仅纳入代表图、串行抽样 JSON、基准和汇总。合成房间源图由脚本生成。未把真实书架内容打包。

为缩短截图时间，串行抽样以外的配置最多同时打开三个演示窗口。首轮有 [52 个未完成姿态](docs/render3d-p2/initial-incomplete.csv)，部分窗口在两次抓图间未收到新提交。原始记录在 `build/p2/full/`。将涉及的 37 组单窗口完整重跑，复测结果在 `build/p2/single/`。最终 300 个请求渐进的姿态中，120 个 4K 姿态触发预算回退，余下 180 个均达到 8 样本，耗时中位数 276.5 ms、P95 312 ms、最长 543 ms。3 个姿态超出 450 ms 建议目标。该组含多窗口及复测结果，不用于评估独立 pass 开销。两个探针模式的 300 个姿态均分配了探针。镜面贴图完全离线生成，运行时捕获次数为零。

补充测试覆盖第 3 个样本改变相机或替换同尺寸纹理、光照重置、预算和分配失败回退、镜像变换、最高粗糙度 mip、边界半权重、透明线性混合与 4× MSAA 三层透射。最终两组 RhiSceneWidgetTest 各 24 项通过，DVD 两组各 56 项通过，LightingTest 两组各 27 项通过。

**未验证项** 包括 Windows MSVC/D3D11、实机 OpenGL ES、逐 pass GPU 时间、精确驱动内存、真实移动遮挡物重捕和高光球对离线几何反射的误差。GLSL 300 es 和 330 随 QSB 构建通过。建议下一步先在 D3D11 复跑，再用 GPU 帧分析工具隔离探针和静态混合成本，评估实际展厅烘焙内容及交互预算后再决定是否启用。
