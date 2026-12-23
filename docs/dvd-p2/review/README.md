# DVD 书架 P2 复评实测

**高速冷加载仍未通过。** 保留桌面 Predict，Budget 继续试验，Resident 关闭。合并交付缩短了可见项等待，仍有超过一半的高速提交帧缺图。256 档拖动预览消除了本轮高速缺图，但画质和恢复时间不符合启用条件。四个实验都只在启用采集时生效。

2026-12-23，起点 `b47fd7797aeeffff514248d4a1f51d705d783e5c`，采样构建 `2ee8a9bd94917d80ce17da2e259ba2a5ff487c6e`，测试补强 `3d21beb92e0b039c0356b6dcb15a3ea4d1ad4736`。后者增加迟到反馈用例，并把故障注入限定在测试构建。采样程序和补强后的测试均使用干净构建。

## R1 首次扣款后失败

每次进入 draw 时登记窗口序号和本次尝试 ID。同一次 prepare 内的纹理回退、灯光降级沿用已扣额度。终态失败才按两者校验并清账，发出一次 drawFailed，取消该次 GUI 等待，保留已提交的资源更新。安排一次无输入重绘，持续失败保留渲染错误，避免无限自旋。没有 draw 的普通 close 和超时仍不释放额度。

- `streamFeedbackIsIdempotent` 覆盖无绘制 200 ms、错误目标、重复失败、旧窗口、超时和覆盖录制。`budgetedFirstDebitFailure` 禁用更新后加载 12 张合成图，首个 draw 扣款后失败，无输入恢复，失败计数为 1，失败 draw 未成功关闭，pending 为零。
- `lateFeedbackAfterFailedDebit` 用两次隐藏抓帧跨过 QRhi 重建，向新窗口注入旧反馈，断言仍未关闭，再注入当前反馈，断言只关闭新 draw 一次。第一次测试假设两次抓帧共用设备，实际生成两个 QRhi，上传数为 2。修正为每代一次。同设备的 `streamFailureCommitsEarlierUploads` 仍要求总计一次。隐藏释放和重显继续用 `budgetedWarmJumpAndRestore` 验证。
- Qt 的 frameSubmitted 没有序号。放弃窗口后保守忽略一次可能迟到的反馈，若误弃新窗口的唯一反馈，由 150 ms 看门狗结束等待。这能处理本轮反例，无法识别任意数量或任意顺序的无标记反馈。物理设备丢失未测。

## R2 Windows 采样

Windows 11、Qt 6.12.0、MSVC x64 Release、D3D11 Quadro P600、60 Hz、1280×720、4× MSAA、32 MiB CPU 缓存、AO、IBL 和阴影开启。沿用上轮 1000 张合成图和轨迹。每组按三轮冷暖配对独立启动，冷轮使用新应用缓存目录，暖轮复用该轮目录，未清系统缓存。各轮命中覆盖见包内 coverage.ndjson，暖盘允许混合命中。每轮按 Predict、Budget、Legacy 顺序交替回放。实验另分组依次运行，与同轮书架 Legacy 对照，可能受不同时段负载影响。未测真实收藏、完整业务窗口和 Metal。

下表取三轮中位数，分子分母为三轮合计。中央按编号距槽位 ≤4，慢间隔按 >25 ms。缺图率按缺图盒次除以可见盒次。所有时间单位为 ms。

| 书架冷盘 | 180 缺图率 | 任意缺图帧 | 中央缺图帧 | 180 P95 | 60 慢间隔 | jump30 缺图率 | 重显首帧至全齐 |
|---|---:|---:|---:|---:|---:|---:|---:|
| Legacy | 1.215% | 119/363 | 0/363 | 17.047 | 0/900 | 29.779% | 0 |
| Predict | 16.143% | 255/326 | 58/326 | 33.076 | 3/895 | 9.191% | 153.006 |
| Budget | 3.799% | 208/323 | 49/323 | 33.841 | 21/879 | 20.956% | 69.346 |
| Predict 合并交付 | 4.588% | 196/340 | 0/340 | 32.977 | 1/899 | 7.143% | 69.581 |
| Budget 256 预览 | 0% | 0/352 | 0/352 | 17.045 | 20/880 | 20.956% | 71.875 |
| Budget 延迟升级 | 2.783% | 162/337 | 0/337 | 32.749 | 26/873 | 20.956% | 71.823 |
| Budget 异步写盘 | 4.167% | 184/343 | 0/343 | 31.375 | 42/857 | 20.956% | 71.938 |

**按轮验收。** Legacy 冷盘 180 缺图 ≥2% 时要求减半，否则最多增加 0.5 个百分点。书架三轮上限为 1.302%、1.715%、1.910%，标准 demo 为 1.910%、1.066%、1.521%。标准 demo 冷盘 Legacy、Predict、Budget 中位数为 1.410%、9.483%、3.442%。两套默认对照中的 Predict、Budget 每轮都超线。两套暖盘常速均逐轮满足缺图 ≤1%、P95 ≤同轮 Legacy ×1.10、上传减少 ≥70% 和急停稳定全齐 ≤250 ms。书架暖盘 Predict、Budget 缺图均为 0，P95 为 16.735、16.758，上传减少 88.604%、88.511%。标准暖盘首轮 Budget P95 为 33.333，同轮 Legacy 也达 33.298，达相对门槛仍有慢帧。

**前台交付。** 合并实验在下一次已有绘制前按最新需求和移动方向重排，保留焦点优先、每批四张、版本检查和静止时的定时器。可见缺图项的批次最老等待 P95 从 110.969 降至 19.477，ready 阶段缺图从 1771/1892 降至 82/469。反向缺图中位数从 0.564% 降至 0。此时 387/469 仍在 decoding，需继续检查生成排队。

**生成与写盘。** Budget 第二轮冷盘高速缺图 23.701%，包含三轮全部 49 个中央缺图帧。该轮 894 个缺图盒次中 840 个处于 decoding。缺失键排队、读图、裁窄、写盘、投递等待 P95 分别为 172.501、36.323、8.919、75.602、27.184。各阶段分位数不能相加。256 实验在拖动时按单一尺寸请求窄图，停止后恢复目标，焦点保留原图。三轮冷盘直到可见项全部使用稳定目标才分别耗时 282.579、299.459、299.846，另有两轮暖盘常速 P95 超线。延迟升级只保留已有可用图，冷盘仍超线。异步写盘限制在一个并行写入，忙时回退同步，慢间隔增多。相同解析版本、布局和尺寸继续共用进行中的解码，预览和最终尺寸可分两次生成。

**计量边界。** [逐轮数据](rounds.csv) 中 stop 为首次持续无缺图，targetStop 还要求使用急停末帧的请求键且已达目标。feedback95 为录制结束到 Qt 反馈，nextRender95 为反馈至下次估算的渲染开始。两者不能证明 GPU 阻塞或屏幕显示时刻。decodeTrace 按 key 记录首次预测、首次需求、入队、结果和异步写盘，holes 保留未完成的键，bindingsUsed.request 可反查应用。predictedHit 只统计高速缺失键首次需求时已命中内存的数量。未完成的项不填零耗时。按入屏阶段计的离屏未齐数见 lost180。

## R3 证据完整性

校验前排、缺失与绑定 ID 各自唯一，后两者互斥且并集等于前排。按提交时间重算间隔、P50/P95/P99、慢帧数，按帧累加业务及全部上传、冷命中。末帧录制 pending 与反馈后状态分开。超额原图按扣款快照核实，窗口内改选不误报。v3 添加运行 UUID、轮次、冷热、实验名和输入摘要，汇总和单测共用组校验。旧 v2 无法追溯运行 UUID 和冷热来源，仍校验重复时间轨迹、数量和设备一致性。

负例包括重复绑定、重复或重叠 ID、错误分位数和上传量、pending 123、同份数据重复六次、重复轮次或 UUID、错误输入摘要、改选后删除授权、错误版本和缺段。旧 matrix2、shelf2 的 540 和 216 行汇总逐字节一致。新 60 轮共 1080 个分段，六个 ZIP 解压后按文件比对 SHA-256。原始 JSON、输入清单、覆盖率和退出状态均在对应包内。

| 组 | 原始样本 | 分段 |
|---|---|---|
| 标准 | [main3.zip](main3.zip) | [main3.csv](main3.csv) |
| 书架 | [shelf3.zip](shelf3.zip) | [shelf3.csv](shelf3.csv) |
| 合并交付 | [combine.zip](combine.zip) | [combine.csv](combine.csv) |
| 256 预览 | [preview.zip](preview.zip) | [preview.csv](preview.csv) |
| 延迟升级 | [defer.zip](defer.zip) | [defer.csv](defer.csv) |
| 异步写盘 | [async.zip](async.zip) | [async.csv](async.csv) |

## R4 空闲绘制与整组回归

设置 `DARKEYE_TRACE_FRAMES=1`，在同一可见桌面按 DPR 1 和 1.5 分别循环三次运行 `idleSparkleFreezesInReducedAndOffModes` 和 `modifiedScrollEndResumesProgressive`。[原始跟踪](idle-traces.zip) 的 quiet 为修改前，fixed 为修改后，时间从渲染时钟启动起算。跟踪记录应用 update 的调用位置、paint、render、采样时钟、tick、资源回调、交付和 Qt 反馈。

- quiet-1-1 在 3917 ms 反馈后，4810 ms 收到 paint，多一帧，中间没有应用 update、tick、渐进采样或资源回调。具体系统触发源未确认。
- quiet-1.5-3 在静止段高度从 750 依次变到 749、747、743，触发表面刷新和重复反馈，累计多 10 帧。两例均出现在闪光测试。滚轮结束测试这次未单独复现失败。
- 两个用例改用固定尺寸、无边框、不主动激活的可见窗口。保留等待时长、采样数和提交帧数相等断言。修改后 12 次用例执行全部通过。未对渲染器屏蔽系统绘制请求。

[测试与失败记录](checks.txt) 保留了前两次整组的 9/11 和 10/11。第一次渲染 DPR 1.5 超时，lostPaintReturnsToLegacy 帧计数 129 对 6，DVD DPR 1 的 realPrefetch 为 13 对 12。第二次 DVD DPR 1 的 openCaseClosesToTheClickedSide 未进入 Focused。部分测试期间有并发编译或其他测试窗口，不能据此判定唯一原因。最后在 3d21beb9 独立执行，11/11 通过，两个 DPR 各通过 82 项 DVD 和 33 项渲染控件测试。C1 授权、C3 失败保图、C7 冷区均做回归。业务 UI、主工程 demo 和独立 demo 构建成功。无 macOS ARM64 设备，Metal 和真实系统内存压力未验证。

## 复跑

按 [上轮构建说明](../close/README.md) 使用新目录。此次 MSVC 直接编译大资源数组报 C1060，降低并发至 1–2，并在本地构建目录对 resources 和 dvd_lighting_assets 采用 Qt rcc 的两阶段编译。离线复算时将各 ZIP 解压到同名目录。重新采样时使用空输出目录。

~~~powershell
$demo='build/review/darkeye_dvd_scene_demo.exe'
$root='build/new-review'
New-Item -ItemType Directory $root
node docs/dvd-p2/run.mjs $demo $root/fixture $root/shelf3 predict,budget,legacy --shelf
node docs/dvd-p2/run.mjs $demo $root/fixture $root/main3 predict,budget,legacy
foreach ($arm in 'combine','preview','defer','async') {
    $env:DARKEYE_STREAM_EXPERIMENT=$arm
    $mode=if ($arm -eq 'combine') {'predict'} else {'budget'}
    node docs/dvd-p2/run.mjs $demo $root/fixture $root/$arm $mode --shelf
}
Remove-Item Env:DARKEYE_STREAM_EXPERIMENT
node docs/dvd-p2/verify.test.mjs $root/shelf3
node docs/dvd-p2/verify.test.mjs $root/main3
node docs/dvd-p2/summarize.mjs $root/shelf3 legacy,predict,budget
node docs/dvd-p2/review/check.mjs $root
~~~
