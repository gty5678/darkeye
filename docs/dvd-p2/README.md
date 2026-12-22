# DVD P2 上传预算与跨平台验收

从干净的 `bfdf2f8696b021aba7980137a8a3aea300cbad61` 开始。架构修复为 `bbfc2a45`，实现和测试为 `f881829f348c4093220f1a7abf3fbc3f04026e1a`。下表使用此实现的干净构建，后续 `00b097f7` 修复同毫秒冷区逐出顺序，单独复测 resident。

## 发布决定

**桌面书架默认 Predict，独立组件和 demo 默认 Legacy。Windows x64 保留开关，macOS ARM64 Metal 未验证。** 见[收尾复验](close/README.md)。下文表格为历史记录。demo 命令行仅影响本次运行，以 `--dvd-stream-mode resident|budget|predict|spine|legacy` 逐级回退。宿主使用 `DvdSceneWidget::setStreamMode`，无需删除缓存或迁移图片。

以下是三轮分段指标各自的中位数。P95 为毫秒，业务和总上传为 MiB。常速列为 60 槽／秒，压力和反向均为 180 槽／秒。总上传含首次加载、边缘、焦点、白图、占位和恢复。cold 是新目录，warm 是新进程复用目录。

| 模式 | 盘 | 窄图盘命中率 | 常速 P95 | 常速缺图 | 常速业务 | 压力缺图 | 反向缺图 | 全程总上传 |
|---|---|---:|---:|---:|---:|---:|---:|---:|
| legacy | cold | — | 16.72 | 0% | 884.98 | 1.446% | 3.719% | 3579.49 |
| legacy | warm | — | 16.72 | 0% | 891.96 | 1.434% | 1.896% | 3582.12 |
| spine | cold | 37.12% | 16.79 | 0% | 115.24 | 11.663% | 0.909% | 562.10 |
| spine | warm | 99.88% | 16.75 | 0% | 116.55 | 0.583% | 0.593% | 552.26 |
| predict | cold | 65.43% | 16.77 | 0% | 98.84 | 8.604% | 0.101% | 560.83 |
| predict | warm | 99.49% | 16.75 | 0% | 103.08 | 0% | 0% | 571.72 |
| budget | cold | 63.02% | 33.10 | 0% | 98.10 | 0.322% | 0% | 545.48 |
| budget | warm | 99.27% | 16.90 | 0% | 103.72 | 0% | 0% | 577.94 |
| resident | cold | 62.18% | 33.20 | 0% | 98.19 | 1.723% | 0% | 531.81 |
| resident | warm | 99.30% | 33.26 | 0% | 103.65 | 0% | 0% | 559.93 |

- budget 的 warm 常速基级业务上传较 legacy 减少 88.4%，P95 增加 1.1%。三轮 P95 分别为 16.83、33.29、16.90 ms。冷盘 P95 明显上升，不能按中位数宣布普遍改善。第二轮 warm 渲染 CPU 峰值 1.76 ms 以内，间隔仍会跨过一次刷新。需要进一步区分事件调度、合成等待和 GPU 执行时间。
- resident 的反向同键重传在 warm 从 106.17 降到 100.82 MiB，降低 5.0%，cold 从 94.53 降到 89.28 MiB，降低 5.6%。相应冷区命中中位数为 19 和 22，未达到再降 20% 的门槛。
- 30 个进程共 23,051 条提交快照。90 次改选均记录到对应原图，最长 50.02 ms。各轮急停后首次无缺图提交最长 32.11 ms。未记录路径错配、超出单张例外规则或冷区超限。冷区最高 8,385,808 字节、47 张。budget 与 resident 各有 30 次单张超额，原图为 12,824,448 字节。

**逐出修复后补测**　[六轮 JSON](retention.zip) 和 [分段 CSV](retention.csv) 单列。resident 在 cold、warm 反向同键重传分别为 88.95、101.11 MiB，与原 budget 对比降低 5.9%、4.8%。常速 P95 为 33.26、33.27 ms，压力段缺图率为 1.272%、0%。结论不变。

## 证据和口径

- [原始 JSON](runs.zip) 保存五种模式各三组配对运行。每组用新目录启动 cold，在另一进程中复用该目录启动 warm。未清系统文件缓存。以整轮读取窄图时的命中数除以命中加未命中数报告实际命中率。未在起跑前逐 key 验证覆盖情况，因此 warm 一律按混合盘处理。Legacy 不使用窄图磁盘缓存。
- [分段 CSV](segments.csv) 每轮 18 段，包括初始、定位、3 段真实中键拖动、急停、3 次跳转、滚轮、Shift 滚轮、键盘、改选、开盒、归位反向、回看、隐藏和恢复。中键释放避免惯性，按单调时间及实测单位像素位移校正。隐藏段无画面。分段帧间隔排除跨段空档。提交仅作为送出代理，不能证明实际显示或 GPU 完成时间。
- 用投影判断进入正面的有源盒，每帧按稳定 ID 计算缺图盒次。入屏时已就绪记 0，离开时未就绪计 lost。错图检查比较资源路径，不能发现同路径同名但像素错误的全部情况。点击耗时按选择请求到对应原图首次提交，未达标的请求计 fullMisses。stopMs 为急停后首个无缺图提交。预览计数仅覆盖应为全宽时仍用书脊的情形。
- 上传统计是基级增量。mips 为额外层的估算。activeBytes、coldBytes 与 targets 分开。cpuImageBytes 对 CPU 缓存、交付队列、场景和 GPU 持有的封套按 QImage cacheKey 去重，不包括后台解码临时内存。queueMs、decodeMs 和 workerMs 是并行工作累计时长，不能直接相加解释为墙钟延迟。readyMaxMs 为该批最久等待，cpu 为渲染 CPU 耗时。重复上传按同代已上传的解析资源版本、布局和档位统计，限 budget 和 resident，跟踪集合到 8192 个键后清空。
- [独立截图总览](screens/overview.png) 每行从左至右依次为首屏、高速、反向。左端、右端、无源槽。改选、开盒、侧视。急停、重显、跳转。原图在 [screens](screens)。高速段边缘可见占位。封面、碟面编号均为 0032。截图运行启用 `--stream-captures`，排除于计时矩阵之外。

## 代码与断言

| 编号 | 位置和验证 |
|---|---|
| P2-01 | `apps/render3d_demo/{CMakeLists.txt,StreamFixture.h,dvd_demo.cpp}`。独立版本 1 JSON，既有 benchmark 参数和轨迹保留。固定种子 8128，1000 个 2184×1468 不同 SHA-256，JPEG、PNG 各半。 |
| P2-02 | `libs/dvd_scene/{include/dvd_scene,src}` 下 DvdSceneWidget、CoverTextureCache。同步、预览和异步进入同一交付队列，按当前订阅及版本检查，等待 250 ms 提升优先级。4 MiB、8 张、CPU 软目标 1.5 ms，独占大图单计。渲染端另查实际驻留，重建时整份材质列表统一替换。失去反馈时仅对已绘制批次使用 150 ms 回退。`tests/dvd_scene/DvdSceneTest.cpp` 暂停绘制 200 ms 验证只放行一批，并检查热跳转和隐藏重显。 |
| P2-03 | `libs/render3d/include/render3d/{Material,RhiSceneWidget}.h` 和 `libs/render3d/src/renderer/{Renderer.h,Renderer.cpp,RhiSceneWidget.cpp}`。显式标记、不可变对象强引用、同代同尺寸，冷区 8 MiB、64 张、750 ms。解绑后驻留，资源边界检查到期。`tests/render3d/RhiSceneWidgetTest.cpp` 覆盖 A→B→A、同路径不同对象、超时、容量逐出、归零、普通纹理隔离、换场景、隐藏及超设备上限失败。 |
| P2-04 | drawRecorded 冻结场景，frameSubmitted 送出快照。仅记录成功绘制对应的反馈，无新绘制的反馈可能形成帧号间隙。已知缺口包括逐请求全链路时间线、所有预览档位的清晰恢复及独立的迟到误应用计数。 |
| P2-05 | 仅本机实测。未验证 macOS、显存压力事件或物理 GPU 丢失。隐藏释放验证了资源代次变更。超限纹理回退到可绘制的白色材质，错误通过信号报告，失败对象失效前不重试。 |

## 复现

Windows 11 x64、VS 2022、Ninja Release、CMake 3.31.6、Qt 6.12.0、vcpkg msdfgen。D3D11，NVIDIA Quadro P600，驱动 32.0.15.7602（Win32_VideoController），QRhi deviceType 返回 unknown。60 Hz、DPR 1、物理 1280×720、4× MSAA、完整动作，启用 AO、IBL、阴影。使用 VS x64 开发环境，将 Qt bin、CMAKE_PREFIX_PATH、QT_PLUGIN_PATH 设为本机 Qt 路径。GUI 测试要求可见桌面。

```powershell
cmake -S . -B build/dvd-p2-run/main -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/dvd-p2-run/main --parallel 10 --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
cmake --build build/dvd-p2-run/main --target darkeye_mcp_tag_merge_tests darkeye_render3d_demo
ctest --test-dir build/dvd-p2-run/main -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir build/dvd-p2-run/main --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
ctest --test-dir build/dvd-p2-run/main -R "^darkeye_(architecture_tests|mcp_tag_merge_tests)$"
cmake -S apps/render3d_demo -B build/dvd-p2-run/standalone -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/dvd-p2-run/standalone --target darkeye_dvd_scene_demo
git diff --check
$demo="build/dvd-p2-run/main/darkeye_dvd_scene_demo.exe"
node docs/dvd-p2/run.mjs $demo build/new-fixture build/new-run
node docs/dvd-p2/summarize.mjs build/new-run > build/new-segments.csv
& $demo --items build/new-fixture/items.json --stream-cache build/capture-cache --dvd-stream-mode resident --stream-benchmark build/capture.json --stream-captures build/screens
```

### 亲跑与问题复现

- 主工程配置和五个指定目标、独立构建、枚举、标签测试目标和 diff 检查均为 0。[检查记录](checks.txt) 含 13 项枚举及过滤执行结果。过滤的 11 项中，最后一次整组 CTest 返回 8，10 项通过，DPR 1 的 streamColdRetention 失败。快速 A→B→A→C→B 触发同毫秒逐出次序不稳定，旧 B 偶尔留在冷区。修复后四次单测及架构和两组渲染 DPR 重跑均为 0。DVD 两档各 80 项、渲染两档各 28 项、光照两档各 28 项均无跳过。未在修复后再跑一遍整组。
- 早期回放中重显时一次反馈累计 16 张，已改为跨 draw 保留额度。早期测试在禁止绘制 200 ms 时可看到超过 8 张新图，修复了旧反馈看门狗误放行下一批。普通纹理隔离测试最初把仍有效的 B 也计为普通图，已改为检查普通纹理自身。原有测试断言保留。
- 架构测试初始返回 8，定位到已有 `apps/desktop/McpTagController.cpp` 的 SQL。独立提交将只读备份核对和版本读取移至 `libs/database` 下的 TagMergeService.h/.cpp。合并测试首次缺 QSQLITE，显式设置 QT_PLUGIN_PATH 后与架构测试一同通过。
- 初次隐藏窗口启动返回 5，无提交样本。可见桌面串行运行，矩阵 30 次与补测 6 次均返回 0。初版试跑数据仅用于排查，不混入正式对照。实际批跑使用本机 PowerShell 循环，附带的 Node 复现脚本做了语法检查，汇总脚本实跑。输入由同一 StreamFixture.h 生成，独立 demo 再跑 `--stream-generate` 返回 0，1000 个摘要完全一致。已有目录、已有报告均返回 3，缺失 items 返回 2 并写入错误 JSON。
- 旧 `--benchmark` 使用 legacy、3 轮、预热和每轮测量各 500 ms，返回 0，仅用于回归。
