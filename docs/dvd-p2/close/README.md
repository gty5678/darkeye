# DVD P2 实现复验

**Windows x64 仍需修复高速冷加载，保留开关。** 桌面书架继续使用 Predict，组件和 demo 的初始值为 Legacy。Resident 关闭。macOS ARM64 Metal 未验证。命令行只控制本次 demo，宿主逐实例调用 setStreamMode，回退顺序为 Resident → Budget → Predict → Spine → Legacy。保留缓存和原图。

本次实测基于干净构建 eeb0053ac6ac4e47fcc61e918d7c0a6e849fa8bd。起点 4688af49。Windows 11 10.0.26300，Qt 6.12.0 MSVC x64 Release，D3D11 Quadro P600（4318/7346，驱动 32.0.15.7602），60 Hz，DPR 1，1280×720，4× MSAA，AO、IBL、阴影开启，完整动作，Qt 表面反馈限帧。只使用 1000 张合成编号图，未访问收藏。冷盘使用新目录，未清系统缓存。暖轮另起进程，逐键检查首轮文件头和摘要，仍可能出现新键或未命中，按混合盘报告。预检可能影响系统文件缓存。Legacy 不读窄书脊盘缓存。

## C1–C4 正确性及计量

1. **C1 超额授权。** 修前普通 5 MiB 加小图实际上传 5,308,416 B，修后仅 65,536 B。Material、DvdSceneWidget 和 Renderer 按当前节点需求、版本、用途、交互和理由放行独占原图。普通超大图报告终态。RhiSceneWidgetTest 覆盖共享原图只上传一次、小图下一批上传及重建后无效授权。主矩阵 23,062 条反馈，59 次单张例外，均匹配当次授权。初版 3dc181c4 独立截图退出 5，窗口 638 上传悬停 0046 后变为焦点 0030。保留 [失败样本](capture.json.zip)。修后按扣款 draw 保存 uploadDemands，最终画面另存 originals。[新截图回放](capture2.json.zip) 退出 0，另有替换选择、删除授权、变造理由及错误 draw 负例。
2. **C2 额度窗口。** 旧过滤器可自行按时间重置，错误回调也能触发交付。现由 RhiSceneWidget 和 Renderer 共用 StreamWindow，成功录制后才启动超时，重试沿用原额度。streamFeedbackIsIdempotent 检查无绘制 200 ms、151 ms 第二次绘制、旧通知和重复关闭。主矩阵累计 90 次录制被替代、49 次无匹配通知，未计作新成功，超时计数为零，结束 pending 为零。Qt 表面信号本身不携带 drawId，窗口测试不能证明平台任意乱序信号的归属。
3. **C3 失败回退。** Renderer 延后逐出，按同节点、同源、版本和布局保留可用材质。旧版先删后建可能回白。streamUpgradeKeepsPreview 读取中心红色像素，三次同版本超限创建只报一次，换版本后不复用旧色，恢复有效尺寸后可重试。streamFailureCommitsEarlierUploads 检查独立上传。截图可辨认焦点封面和碟面 0032。失败注入仅验证采样色，未逐像素验证编号、各辅助通道和全部 UV。
4. **C4 提交时序。** CoverTextureCache、DvdSceneWidget、dvd_demo 分别记录排队、工作线程、盘读、解码、就绪、应用、录制和反馈。bindingsUsed 以 key 串联共享资源，request 是请求键，selectionRequest 区分重复点击。时间点为单调时钟毫秒，ms 为录制，submittedMs 为反馈，renderStartMs 由 CPU 耗时估算。主备源、目标布局、错误版本和迟到应用分别检查。verify.mjs 将隐藏前区间结束，连续滚动跨段保持原归属，未隐藏的重建单列。旧 budget-1-cold 重显 entered 从 0 恢复至 34，lost 0，missing 94，P95 61.7401 ms，全齐 78.4103 ms。旧版两批分别见 [主归档复算](corrected.csv) 和 [补测复算](corrected-ret.csv)，旧字段缺失留空，授权无法追溯。

## C5 性能判断

每轮先按段计算，再取三轮中位数。上传量单位 MiB，60 段指正面陈列和窄书脊基级，全程包含其他上传。每轮帧数、P99、超过 25 / 33.3 / 50 ms 的比例及首次和稳定全齐时间见 [segments.csv](segments.csv)。[各段门槛](limits.csv) 按 Legacy 缺图率 ≥2% 时减半，否则加 0.5 个百分点，零基线只报绝对量。

|模式|冷 60 P95 ms|冷 180 缺图 %|冷反向缺图 %|暖 60 P95 ms|暖 60 上传|暖全程上传|暖盘命中 %|
|---|---:|---:|---:|---:|---:|---:|---:|
|Legacy|16.719|0.989|3.332|16.726|890.375|3592.128|无|
|Spine|16.794|25.150|2.116|16.724|116.451|539.021|99.751|
|Predict|16.836|22.865|0.662|16.741|103.246|565.267|97.583|
|Budget|16.948|7.193|0|16.798|103.531|574.886|98.094|
|Resident|16.970|8.264|0|16.809|103.923|553.036|97.367|

- Budget 混合暖盘 60 缺图中位数为零，P95 低于 18.399 ms，上传较 Legacy 降 88.37%，较 Predict 多 0.285 MiB。三次急停稳定全齐均低于 16 ms，无复发。高速冷盘比 Predict 少 15.672 个百分点，仍超过 1.489% 上限，启动、定位和多次跳转也未达标。Resident 反向重复上传冷盘 94.800 → 89.160，暖盘 106.417 → 100.699，仅降 5.9% 和 5.4%，未达 20%。
- 历史 predict-2-cold 高速缺 1289/3493，无法追溯逐键阶段。本次同名轮缺 44.129%，1680 盒次中 1536 在 ready 队列，144 在解码或等待工作线程。Predict 三轮合计 2592/3089 在 ready。旧交付每次至多四张，受定时器调度影响。Budget 三轮 724/856 在解码或等待工作线程，132 在 ready。最差第二轮 9.199%，已绘制键的排队中位 80.42 ms，读图生成约 27.44 ms，命中盘读约 1.95 ms。此处按实际绑定的唯一键取样，未包含离屏前未完成的请求。未预热全库。
- Budget 常速冷盘慢间隔分别 7/293、16/283、9/290。第二轮 P95 33.263 ms，慢帧无渲染侧 deferred。慢帧最近输入至刷新标记、标记至估算绘制、CPU、录制至反馈中位分别为 1.05、0.49、1.52、29.95 ms。普通间隔录制至反馈为 13.43 ms。差异主要出现在录制后，尚不能归因于 GPU 或定时器。没有原生 GPU 时间。缺图按已反馈帧分类，未反馈绘制另计替代和超时，无法逐盒确定物理呈现时刻。详见 [逐轮诊断](diagnostics.csv)，含预测命中和反向取消。

- [书架配置](shelf.csv) 通过 --stream-shelf 调用 DvdShelfView 共用的初始化函数，CPU 缓存 32 MiB，未运行完整业务窗口。Predict / Budget 高速冷盘缺图 14.203% / 10.342%，常速冷盘 P95 16.787 / 17.037 ms，暖轮 16.741 / 16.784 ms。三轮冷盘 Budget 共 34 个慢间隔，Predict 为 3 个。两种入口分别汇总，未混算。

## C6 发布证据

[执行记录](checks.txt) 保留起始失败、前一构建和最终构建。最终整组第一次退出 8，DVD DPR 1 的 idleSparkleFreezesInReducedAndOffModes 和 modifiedScrollEndResumesProgressive 分别多提交 2 帧和 1 帧。未改断言，同一二进制完整重跑 11/11，QtTest 零跳过。间歇性额外提交原因未确定，不能宣称静止帧问题已排除。旧 benchmark 首次多段无提交，退出 3，单独重跑三轮退出 0。保留 legacy2-regression.json 和 legacy3-regression.json，工作区路径替换为 <repo>。首轮截图异常和复验见 C1。[独立截图](screens/) 覆盖 20 个状态，高速截图可见占位，未计入矩阵。

[五模式 30 轮](matrix2.zip) 与 [书架配对 12 轮](shelf2.zip) 各带同名前缀的输入顺序、逐轮退出码和覆盖记录。五模式 540 行，书架 216 行。verify.test.mjs 覆盖缺段、缺轮、设备混入、同路径错误版本、非法授权、隐藏前未完成等，退出 0。medians.txt 和 shelf-medians.txt 依次记录模式、盘、60 P95、60 缺图率、60 业务 MiB、180 和反向缺图率、反向业务 MiB、冷区命中、盘命中率、首次急停全齐 ms、全程上传 MiB、反向重复 MiB、60 书脊 MiB。

在 MSVC 2022 x64 开发终端设置 Qt 6.12.0 路径及 vcpkg。此次自动安装依赖下载失败，使用本地已有二进制缓存还原 msdfgen 及依赖至 build/p2deps，关闭自动安装。以下为等价复跑命令，使用空目录。归档复算时只需解压对应 ZIP 至 matrix2、shelf2 并运行最后五行。

~~~powershell
$b='build/dvd-p2-close'
$s='build/dvd-p2-close-standalone'
cmake -S . -B $b -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON -DVCPKG_MANIFEST_INSTALL=OFF "-DVCPKG_INSTALLED_DIR=$pwd/build/p2deps" "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build $b --parallel 10 --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui darkeye_render3d_demo
$filter='^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))'
ctest --test-dir $b -N -R $filter
ctest --test-dir $b --no-tests=error --output-on-failure -R $filter
cmake -S apps/render3d_demo -B $s -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build $s --target darkeye_dvd_scene_demo
$demo="$b/darkeye_dvd_scene_demo.exe"
& $demo --benchmark $b/legacy3-regression.json --dvd-stream-mode legacy --benchmark-rounds 3
node docs/dvd-p2/run.mjs $demo $b/fixture $b/matrix2
node docs/dvd-p2/run.mjs $demo $b/fixture $b/shelf2 predict,budget --shelf
& $demo --items $b/fixture/items.json --resolution 1280x720 --dvd-stream-mode budget --stream-cache $b/capture2-cache --stream-benchmark $b/capture2.json --stream-captures $b/screens2
node --max-old-space-size=8192 docs/dvd-p2/verify.test.mjs $b/matrix2
node docs/dvd-p2/summarize.mjs $b/matrix2 > $b/segments.csv
node docs/dvd-p2/summarize.mjs $b/shelf2 predict,budget > $b/shelf.csv
node docs/dvd-p2/close/diagnose.mjs $b/matrix2
node docs/dvd-p2/close/compare.mjs $b/segments.csv
~~~

## C7 冷区

旧版同步清空后总量仍包含冷区，缩小正预算要等下次 prepare。Renderer 和 RhiSceneWidget 统一清理和统计时点，沿 QRhi 所属线程处理主动压力通知。streamColdRetention 回归冷命中、缩限、清空、隐藏重建、换场景和普通纹理隔离。保留同毫秒顺序及 8 MiB、64 张、750 ms 上限。仅测试主动通知与隐藏释放，真实系统压力、物理设备丢失均未验证。
