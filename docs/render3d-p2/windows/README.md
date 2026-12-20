# Render3D P2 Windows 收尾记录

**局部反射和静态渐进继续默认关闭。** 本机为 Windows 11 x64、MSVC 2022、Qt 6.12.0 Release、D3D11、NVIDIA RTX PRO 2000 Blackwell。驱动 596.72 来自本机 nvidia-smi，QRhi 原始记录的驱动字段保留 null。原生 DPR 为 2.5，矩阵按 1、1.5、2 除以 2.5 设置 Qt 缩放，并核对报告值。CTest 名称中的 1 和 1.5 是倍率，在本机对应实际 2.5 和 3.75。

## 完整矩阵

[600 个姿态](full/captures.csv)均实读 PNG、计算差异和 SHA-256。覆盖四模式、明暗、三个 DPR、720×1080 闭盒及 1920×1080、3840×2160 开闭盒、1/10/100/500/1000 条目。保留 [364 个原始 JSON](full/reports.zip)、12 张代表图、[20 行基准](full/benchmark.csv)及[汇总结论](full/summary.json)。完整图像留在 build/full-win，约 462 MB。该矩阵沿用循环封面，唯一封面单独执行 smoke 和五种数量基准。

180 个预算内的渐进姿态全部 8 样本。耗时中位数 261 ms、最近秩 P95 271 ms、最大 282 ms，未超过 450 ms 或 750 ms。计时从静止窗口开始，未包含此前运动分辨率恢复。120 个超预算姿态全部保留 4× MSAA、0 history 和 0 样本。其余 300 个未开启渐进。100 项 progressive 的 CPU P95 从 0.6052 增至 0.6435 ms（+6.33%），500 项 both 相对 probe 从 0.6180 增至 0.6524 ms（+5.57%）。

## 测试结果

3cbf1d34 的 [指定 CTest](ctest.txt) 首次合跑 11/12，DVD 倍率 1.5 的两项空闲检查在其他演示窗口运行期间各多一帧。未修改断言，等采集结束后单独重跑该组 57 项通过。更早的开发轮有两个基础 demo 在首次提交前读图失败，现等待实际提交并保留 10 秒超时。Shelf 首次缺 QSQLITE，设置 QT_PLUGIN_PATH 后通过。正式 Shelf 共 27 项通过、3 项可选跳过。两组光照各 28 项、渲染窗口各 26 项、DVD 各 57 项通过。定向输出节选见 [滚轮](scroll-test.txt)、[丢绘制和反馈](widget-test.txt)、[两种展厅布局之一](final-host-1.txt)及[另一布局](final-host-2.txt)。

渐进超时统一退回 legacy，不保留 4 样本降级。1、3 样本处禁绘、恢复后与基准完全相同，检查连续 2 秒空闲。丢反馈通过屏蔽 Qt 信号单独覆盖。滚轮使用合成 Qt 事件。正式展厅使用合成背板与封面。

## 修订和覆盖

- 干净检出 164f6174fd6c8efe0619705c86a6ed9a86c84f1a 生成 DVD 数据、斜边图和默认宿主记录。3cbf1d34e17c19881c65b41faad83cffb520fcf3 修订了验收工具、基础 demo 的采集时机和测试，未改渲染库或 DVD demo。两次检出均独立于工作区的旋转性能实验。
- [循环封面](repeated/summary.json)和[唯一封面](unique/summary.json)各含 20 行交互基准、28 个姿态、全部原始报告和 12 张代表图。每个 captures.csv 索引本次实际读取的 28 个 PNG，未入库的图留在本地。仅将本机绝对源码目录替换为 &lt;source&gt;。唯一封面用 [1000 个 SHA-256](unique/coverage.json) 核对每个条目数量对应的前缀。覆盖率指输入内容，不表示同时驻留 GPU。demo 的通用 note 仍描述默认八张封面，唯一数据以实际 covers 和 scene.coverCount 为准。
- smoke 中两组各有 10 个姿态收敛到 8，循环组 254–268 ms，唯一组 257–281 ms。每组 4 个启用渐进的 4K 姿态均为 budget、4× MSAA、0 样本和 0 history。跨进程重新采图存在像素差，未将预算回退声明为逐像素相同。循环组最初的窄窗 legacy 封面哈希不匹配，按原参数重新采集后配对成功。唯一组首次 both 基准的 1 项首轮仅收到一帧，整组另起目录重跑。
- [斜边 604 像素](edges.json)的线性 RMSE 从 0.094585 降至 0.066910，改善 29.26%。[移动镜面球](ball.txt)在三个位置的墙面交点最大绝对误差 0.018383，容差 0.05。测试固定视线与球心重合，通过线性红色梯度读出交点。
- [默认 Shelf/Shop](host/manifest.json)采用合成内容。开启探针后，[DPR 1](host-dpr1/manifest.json) 的 720p 相机 Z 为 0.858，1080p 五行布局为 1.394。后者超出盒前壁 Z=1，初版测试错误要求图像变化。现在按实际眼点断言盒外与全局逐像素相同、盒内有变化，[DPR 2](host-dpr2/manifest.json) 两种尺寸均在盒内。两组都验证关闭后还原、调整行数后旧探针撤销。两个目录只保留展厅图及完整索引。合成房间无法证明真实展厅烘焙的视觉收益。

## 预算和限制

交互 CPU 提交 P95 按 progressive 对 legacy、both 对 probe 比较。[循环组](repeated/benchmark.csv)的 progressive 在 10、100、500 项超过 5%，[唯一组](unique/benchmark.csv)的 progressive 在 1000 项、both 在 1、10 项超过 5%。短轮次中部分时段与本机其他测试或构建重叠，结果仅用于发现超标，不能归因于单个 pass。GPU 探针主图 0.5 ms、交互增量 0.2 ms、静态混合 1 ms 均未验证。没有将 CPU 或整命令缓冲时间当作这些指标。

未在同 SHA 的 macOS ARM64 Metal、实体触控板、真实展厅静态烘焙和旧库保存重开上验证。未访问用户馆藏或触发远端 CI。现有 Metal 存档只用于工具回归。原有全仓测试还出现无关的 SQL 分层检查和启动程序缺 DLL 等失败，本文只报告目标套件。
