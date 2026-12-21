# DVD 书架 P1 收尾验收

从 `93fbf6f683bcf72d59f7de38ab2f06ca88a472be` 的干净 main 开始。核心实现和回归见 `27f26264d841ec783485579b08dd590a0e184551`，回放退出条件和输入记录见 `bb2860c3469cc2603228dccfc4b326b9ac0a4069`。后续提交仅归档报告和证据。

## 结论

**功能检查通过。** 全部 10 项功能 CTest 返回 0。补充共享源、隐藏切模型后再跑 DVD 子集 4/4，通过 DPR 1 和 1.5 各 79 项 QtTest，无跳过。最后修改只涉及 demo 采样和等待，主工程和独立 demo 重建成功，主工程 smoke 再次通过。六次最终轨迹均退出 0，结束时前台和缓存队列均已排空，解码失败数为 0。

**快速移动有改善，保留桌面 Predict。** 表中仅列冷启动后的第一次前向拖动，提交 P95 仅取冷建来源。每项先列 Spine，再列 Predict。盒·毫秒衡量在各帧间隔里暴露的缺图总量，越低越好。

|轮次|正面缺图峰值|最长连续缺图 ms|累计盒·毫秒|提交 P95 ms|急停补齐 ms|
|---|---|---|---|---|---|
|1|11 / 8|93.14 / 66.36|1974.77 / 1118.38|92.09 / 58.97|15.35 / 0|
|2|7 / 2|102.33 / 30.88|1292.59 / 123.00|96.89 / 42.48|29.69 / 0|
|3|2 / 2|82.49 / 29.90|364.19 / 110.13|45.38 / 32.92|0 / 0|

冷拖动累计缺图和冷建提交 P95 三轮均下降。立即反向阶段的缺图峰值分别为 2、1、2 和 0、0、0。热盘正向和反向拖动两组均未观察到缺图。启动正面占位峰值都是 34，first 驻留占位为 Spine 50/50/50、Predict 50/50/54。最大队列从 164 降为 139。启动冷建 P95 仍超过 2 秒，包含首个可用帧前的初始化，不能据此断言启动加速。

**代价与归因。** 三轮完整 Predict 回放的投机派发分别为 383、362、391，在途转正 34、42、40，完成后复用 0、5、3，累计未用释放 95,165,440、83,904,000、96,289,280 B。第一轮虽没有完成后命中，仍有在途转正。近场排序、预览复用、解码并发及系统调度均影响结果。累计未用字节较高，单机三轮不足以分离各项的因果贡献。热盘已有零缺图，对这类场景未证明额外收益。

**整仓检查仍失败。** 两次单独运行 darkeye_architecture_tests 均返回 8，已核对命中的是基线已有的 apps/desktop/McpTagController.cpp 直接使用 QSqlQuery。该文件及 tests/support/CheckArchitecture.cmake 与起点无差异，未作豁免。

开发中还复现了同步归位后邻盒未恢复、非批量回调误解锁及按墙钟等待拖动导致的测试波动。修复后通过两档复验。受控预取改用固定远端目标和独立回调屏障，真实鼠标移动另由六次回放验证。早期调试回放不纳入表中统计。

## 验收范围

本节列出本机运行的反例和断言。[测试摘录](checks.txt) 包含 QtTest 结果和 CTest 退出码。改动集中于 `libs/dvd_scene/src`、`libs/dvd_scene/include/dvd_scene`、`apps/render3d_demo/dvd_demo.cpp` 和 `tests/dvd_scene/DvdSceneTest.cpp`。

|任务|反例与改动|实测依据|
|---|---|---|
|R1|旧版 Predict 将 A 原路径替换为损坏文件后，材质 source 仍为 A，本机在修复前复现。CoverTextureCache 区分订阅键、描述符代次和后台确认的文件版本，按真实版本、种类和高度合并在途读取。DvdSceneWidget 对未确认的新代次先显示占位，元数据更新可复用有效资源。|revalidateSource 检查主图和备用图损坏、红蓝像素、bandStart、共享纹理和解码数。forecastFailureAndLatePreview 验证预测错误静默、转前台只警告一次、修复后可恢复。|
|R2|远跳建模原先会在 select 前启动普通任务。现在先建立目标实例，再由选择结果提交最终需求。|destinationFirst 使用 1000 个不同文件，单、双线程首项均为 750 Original，优先级 0，批次及令牌有效。375 无派发、无节点。batchScheduling 覆盖工作槽占满时改选。|
|R3|ShelfStreamPlanner 将最近事件时间和聚合锚点分开，反向位移与时间同区间。控件按刷新率合并同方向同范围事件，保留 80 ms 单次静止收缩。|predictionWindows 验证四事件及镜像约 ±100 槽/秒，覆盖 60/120 Hz、暂停和异常输入。realPrefetch 中同槽事件和实际规划数见日志。|
|R4|96,000 B 下 A256 占 64,512 B，原余量无法再接纳 B。现在先回收离开窗口的投机项，保护当前需求及低档键，禁止零预算继续派发。|reverseBudget 连续请求 A、B、B，累计仅两次解码，恰好释放一次 A，B640 转前台可用。预算调零后仅已有的阻塞任务收尾。|
|R5|旧 drag30 使用 scrollToIndex，现标记 jump30。新回放使用鼠标按下、移动、急停、反向、释放惯性、滚轮和远端选中，另保留历史 79、真实末端 239 和控件相机事件。|submittedOnlyAfterBinding 验证隐藏时仅绑定不计提交。分析脚本检查每段 36 次真实事件，以及 DirectDrag、AnimatedTarget 和 Jump 的帧来源。|
|R6|原空负载静置和只读缓存测试无法验证实际材质。静态归位曾留下全宽邻盒，已在同步清空选择和可见 purge 后刷新，隐藏时暂停预测派发。|realPrefetch 先用远目标预约再仅投递缓存回调，确认无远端实例，后续复用。另一笔阻塞预取释放后静置 200 ms，revision、提交和上传字节不变。widgetPreviewAndReturn 检查 256 预览、阻塞 300 ms、640 到达、root 不变、Reduced / Off 归位和 purge。forecastFailureAndLatePreview 验证低档迟到不覆盖。sharedSourceDuringReplacement 检查删除、同 ID 复用、备用源、A→B→A、尺寸往返与隐藏切模型。|

## 证据与口径

- [回放归档](replays.zip) 含六个目录的 trace.json、samples.json 和 worst.png。trace 保存输入、逐帧槽位、实际提交序号、正面有效数、空源、失败、驻留数、缺图 ID 和提交样本。worstFrame 对应拖动中首次出现峰值的提交，截图来自桌面显示面，合成器可能存在一帧延迟。
- [分阶段统计](phases.csv) 按阶段和来源给出样本数、CPU 绑定及 frameSubmitted 延迟的 P50/P95，单位 ms，空值表示无样本。origin 0/1/2 分别为冷建、磁盘、内存。先热身后再次载入的 warm 轨迹仍可能混合多种来源。冷启动与输入阶段分开统计。需求、转前台、绑定和高清时刻为控件单调时钟。低档可先满足可用，提交时再次检查当前实例与源，frameSubmitted 不代表 GPU 完成。
- [累计调度计数](flow.csv) 中 candidates 包含与近场重叠和终点预约，issued 统计投机派发，promoted 表示运行中转正，prefetchHits 为完成后复用，previews 统计缓存预览使用。未用释放按已回收字节累计，可高于瞬时预算。快照中的旧累计混合百分位仅供跟踪，跨模式比较采用 phases.csv。
- [正面占位曲线](visible.svg) 横轴为阶段内实际时间，纵轴为提交时缺图的有效正面盒数。boxMs 为每帧缺图数乘距下次提交的间隔之和，longestMs 按同一 ID 连续缺图统计，按阶段切分。stopFillMs 从停手到第一个无占位提交，停手时已齐则为 0。

## 运行与复核

Windows 11 x64、VS 2022 MSVC、CMake 3.31.6、Ninja Release、Qt 6.12.0、vcpkg msdfgen，D3D11 / NVIDIA Quadro P600。测试设置 QT_ENABLE_HIGHDPI_SCALING=0，避免桌面 200% 再乘 Qt 测试倍率。实际 DPR 从 QRhi 表面日志核对。回放为 1280×720、DPR 1、同一默认动效和 240 个独立文件路径，80 种测试图案循环三组。每轮独立 demo 临时缓存，顺序为 Spine/Predict、Predict/Spine、Spine/Predict。没有使用真实藏品。

本机构建目录为 `build/dvd-p1-close-705b3e63c2de4bd5822b21c8855b6119`。以下命令使用任务书中的 b、stand、run 目录变量。Qt bin 和前缀已设置，配置和构建均退出 0。开关、线程上限、几何范围、移动速度及分辨率保持原有策略。渲染器和业务依赖边界经静态 diff 检查，未修改 MCP、架构规则或 P2。

```powershell
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build $b --parallel 10 --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
cmake -S apps/render3d_demo -B $stand -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build $stand --parallel 6 --target darkeye_dvd_scene_demo
$env:QT_ENABLE_HIGHDPI_SCALING=0
ctest --test-dir $b -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir $b --output-on-failure -R "^darkeye_(dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
ctest --test-dir $b --output-on-failure -R "^darkeye_architecture_tests$"
git diff --check 93fbf6f6 HEAD
```

夹具由 streamingFixture 生成。对 0..239 取 i % 80 的源文件，保留扩展名复制为 covers/copy-i，stableId 为 dvd-i，displayOrder 为 i。每次运行使用新路径。

```powershell
$env:QT_SCALE_FACTOR=1
& "$stand/darkeye_dvd_scene_demo.exe" --items "$run/fixture/items-240.json" --dvd-stream-mode $mode --dvd-stream-report "$run/drained/$round-$mode"
# 解压归档后也可直接将解压目录传给分析脚本
node docs/dvd-p1-close/summarize.mjs "$run/drained"
```

## 限制与回退

本机实测覆盖两个独立 DPR 进程。单控件往返使用等效物理高度变化并派发 DevicePixelRatioChange，未跨两块不同缩放的物理屏幕拖窗。未验证其他平台、真实用户藏品或 GPU 完成时间。同长度、同时间戳且无通知的外部替换仍需显式失效，跨进程失效持久化仍属 P0。可将 DvdShelfView 的 StreamMode 切回 Spine，demo 使用 --dvd-stream-mode spine，legacy 保留原全宽路径。
