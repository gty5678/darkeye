# Render3D P1 实现与本机验证

从 `9a9f1bb6` 的工作区继续开发。实现提交 `3bf1b5daff66e3f06fafd42f37ccdcf7f909b442`，截图回放与光谱测试修订 `40184cfa6bba16c22ed09678a85e216cec832f03`。后者没有修改渲染算法。

**发布选择**　正式书架继续用原条灯、SSAO 和关闭的方向阴影。展厅保留原外观，加载后清除新导入的 coat，维持原 AO 与阴影设置。演示程序默认仍有 PCF。以下功能可独立启用，未升级为默认档。

| DVD demo 参数 | 实现和限制 |
|---|---|
| `--ltc` | 用一个单面矩形替换条灯，沿用位置、尺寸和 2.6 初始辐亮度。镜面、漫反射和 coat 分别积分。64×128 RGBA16F 合并表占 64 KiB，复用表面片元绑定 9，背景有独立绑定。LUT 创建失败退回原条灯。 |
| `--pcss` | 只过滤方向主光，正交深度换算，默认 12 次遮挡搜索、24 次过滤。保持 2048²，R32F 加深度约 32 MiB。保留离屏投影者。未实现面积灯阴影或书架接收分组。`--no-shadows` 可关闭。 |
| `--gtao` | 4 个切片，每侧 4 步，双边滤波，按深度和法线重建。DVD 半径 6 mm。间接镜面使用经验遮蔽近似。1080p 下相对 RGBA8 SSAO 增加约 5.93 MiB 颜色附件。资源准备失败回退 SSAO。 |
| `--disc-optics` | 只替换 disc/rainbow，薄膜干涉与径向衍射分开计算。保留印刷面、透明边缘及外壳双 LOD。 |

glTF clearcoat、iridescence、anisotropy 支持可选标量。扩展纹理会警告并忽略，三者作为 required 均拒绝。无厚度图使用上限，近似薄膜和衍射仅作镜面调色。各向异性分布用于主光，退化 UV 退回各向同性，IBL 和 LTC 未做各向异性卷积。离线 [LTC 生成器](tools/ltc_fit/ltc_fit.cpp) 根据 Heitz 等人的 GGX LTC 思路自行拟合，随项目 GPL 发布，无外部表数据。

## 复现与证据

macOS 27.2.1、Apple M6、Metal、Qt 6.12.0、arm64 Release。基准和正式宿主来自干净的 `3bf1b5da`，demo PNG 来自干净的 `40184cfa`。旧回放按时间截图，曾误采聚焦前的画面，现等待聚焦、封面加载、展开与返回。旧报告 note 中固定写的 3 轮有误，原始 JSON 保留不改，以 benchmarkConfig 和实际 rounds 数组为准，生成器已修正。首轮开发期间组合组有一次 100 项零帧，已弃用。以下六组重测均通过采样有效性检查。

在构建目录运行以下命令，分别省略全部、只保留一个或保留全部效果开关。每次使用新的输出名。

```sh
./darkeye_dvd_scene_demo --count 100 --resolution 1920x1080 --ltc --pcss --gtao --disc-optics --screenshot combined-open.png --screenshot-closed combined-closed.png
./darkeye_dvd_scene_demo --resolution 1920x1080 --ltc --pcss --gtao --disc-optics --benchmark combined.json --benchmark-warmup-ms 600 --benchmark-round-ms 2000 --benchmark-rounds 1
ctest -R 'render3d|dvd_scene|dvd_json|shelf_page' --output-on-failure
```

[六组 PNG 和原始 JSON](docs/render3d-p1/demo/) 使用浅色主题、模型原材质、DPR 2、4×MSAA、8 张合成封面、固定相机索引滚动。相机距离 0.22 m，垂直视角 60°，目标 (0, 0.095, 0)。下表为帧提交间隔 P95，单位 ms。每档预热 600 ms、测量 1 轮 2 秒。Legacy 为同一二进制关闭四项开关，包含共享的阴影投影稳定性改动。

| 组别 | 1 | 10 | 100 | 500 | 1000 |
|---|---:|---:|---:|---:|---:|
| Legacy |16.84|16.95|17.71|18.08|18.39|
| LTC |16.81|16.82|17.50|17.60|17.67|
| PCSS |16.91|16.98|17.34|18.13|19.36|
| GTAO |16.85|16.81|17.78|18.41|17.44|
| Disc optics |16.89|16.89|17.75|17.76|18.04|
| 全开 |17.04|17.25|17.37|17.26|17.76|

[正式宿主](docs/render3d-p1/host/manifest.json) 使用合成数据与产品默认参数，1280×720、1920×1080 下 12 张截图，涵盖浅暗书架、抽出、开盒、返回和展厅。六组 Full 动效轨迹均有效，静态截图用 Off。另跑 [1000 项滚动](docs/render3d-p1/scroll.json)，96 张不同合成封面，生产配置 2560×1600、4×MSAA，P95 CPU 提交 3.11 ms、帧间隔 32.67 ms。

## 回归和边界

初轮 13 个 CTest 目标全部通过。随后重测两个光照目标及 1000 项 demo smoke 均通过。正式宿主与滚动探针单独开启验证。未提供既有书架测试数据库，跳过 existingShelfVisualProbe。[光照测试摘录](docs/render3d-p1/lighting.txt) 中 1 和 1.5 是 Qt 缩放因子，Retina 实际 DPR 为 2 和 3。

- LTC 用 96×96 面积积分，灰球和金属球、3 粗糙度、3 距离。两个缩放档的相对误差中位数 0.88% 和 0.84%，P95 为 8.14% 和 8.01%。极暗点另测绝对误差，过亮饱和点不计入相对误差。
- PCSS 遮挡间距 0.08、0.22、0.40 m，中心扫描线左半段的部分遮蔽像素分别为 11、30、107，另一档 18、44、160。验证增长趋势，未标定物理半影宽度。
- GTAO 用 8192 条确定性余弦半球射线对照高 2 mm 的半平面。距边缘 2 mm 时参考 0.901、SSAO 0.956、GTAO 0.888，6 和 12 mm 处均为 1。半分辨率仍可能漏掉细几何。
- 验证高光旋转 90°、光谱随光向变色和静止帧一致、印刷 UV、换封面、双 LOD 及透明材质。开盒正视图展示印刷面，无法单独证明盘底效果。

未测 Windows D3D11、实际 DPR 1 和 1.5 全矩阵、全分辨率 AO 对照、完整翻盘逐帧检查、GPU 时间与驱动显存。短轮帧间隔不能证明 GPU 增量预算或性能收益，保留 opt-in。
