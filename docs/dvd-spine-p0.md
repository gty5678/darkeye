# DVD 独立书脊纹理 P0 验证

基线 `14799fd93a30b14685c93338e0a3e21d9a2c90e4` 与任务书相同。实现提交 `4a8e6d732316f7e4afb42fb219a8c6776de5078d`。Windows 11 x64，VS 2022 MSVC 14.44，CMake 3.31.6，Ninja Release，Qt 6.12.0，vcpkg msdfgen，D3D11 / NVIDIA Quadro P600。

## 变更与实测

|任务|实现与验收|
|---|---|
|P0-01|在 `apps/render3d_demo/dvd_demo.cpp` 和 `libs/dvd_scene` 的 DvdSceneWidget 增加模式、统计和采样。80 个独立文件的 SHA-256 均不同，内容有 F/B、箭头、编号、细线、透明区、奇数尺寸和 EXIF 6。|
|P0-02|CoverTextureCache 和新建的 `src/SpineTexture.{h,cpp}` 复用原按高解码。T0-1 的六档逐列反算误差均小于 0.01 texel，中段像素完全相同。952×640 的区间为 [437,515)，输出 110×640，2,437,120 B 降到 281,600 B。1143×768 输出宽 125。512 至 1468 的各测试档均减少至少 85%。|
|P0-03|在 `libs/ui/components/DvdShelfView.cpp` 指定独立目录并启用 Spine。T0-2 跨实例读盘命中 1 次，源解码 0 次。验证了截断重建、备用路径、旋转、失效、不可创建目录、预算、旧文件保留、小图及高度升降。无损 RGBA 文件带长度与摘要校验，队列排空后后台每批最多移除 32 个旧项。|
|P0-04|DvdSceneResources 标记内置封套。`libs/render3d` 中 Material.h、Renderer.cpp、object.glsl、unlit.frag 和 CMakeLists.txt 传递并映射底色 U。两种 qsb 均编译。T0-3 使用生产模型对比下述 12 对截图。|
|P0-05|DvdCaseFactory 与 DvdSceneWidget 按源版本、当前需求键和在场实例分发，切模型时清空旧交付队列和实例。T0-4 验证大图切小图、选中前后、邻盒、归位中重选、删除重建、外部模型回退及碟面占位和恢复。逐帧检查主盒 root 和旧源。|
|T0-5|保留 geometryCount 4/19、绑定复用、各向异性和原尺寸断言。测试变更位于 `tests/dvd_scene/DvdSceneTest.cpp`、该目录和 `libs/dvd_scene` 的 CMakeLists.txt。|

### 两种模式的同输入回放

使用 1280×720 物理像素。各列按 Legacy / Spine 排列。GPU 为距上一行的 textureUploadBytes 增量，CPU 为累计解码或读盘输出，单位 B。首个样本取首次观察到上传后，双方仍有 54 个待完成项。按格移动到 54 后立即反向回到 24，折返点各有 1 个待完成项。其余样本待队列稳定再抓帧。两组均无解码失败。

|样本|GPU 上传增量|CPU 累计输出|累计源解码|Spine 累计读盘命中|
|---|---:|---:|---:|---:|
|first|1,728,004 / 1,728,004|1,167,360 / 294,912|12 / 12|0|
|initial|127,507,968 / 16,925,184|128,675,328 / 17,220,096|66 / 66|0|
|drag30|90,254,848 / 15,645,184|217,592,320 / 31,330,816|147 / 147|0|
|reverse|84,597,760 / 13,415,936|297,731,072 / 31,330,816|216 / 147|0|
|selected|6,238,208 / 11,112,448|303,969,280 / 42,443,264|217 / 150|0|
|open|0 / 0|303,969,280 / 42,443,264|217 / 150|0|
|returned|2,437,120 / 844,800|306,406,400 / 42,443,264|218 / 150|0|
|0|1,950,720 / 322,560|308,357,120 / 42,765,824|223 / 155|0|
|79|70,747,648 / 11,897,344|377,376,768 / 44,866,048|253 / 157|7|
|24|130,406,400 / 18,846,720|506,055,168 / 53,032,448|310 / 157|36|
|minus|0 / 0|506,055,168 / 53,032,448|310 / 157|36|
|plus|0 / 0|506,055,168 / 53,032,448|310 / 157|36|
|hover|6,238,208 / 11,112,448|512,293,376 / 59,270,656|311 / 158|36|
|warm|129,235,972 / 18,653,188|642,238,464 / 78,632,960|366 / 160|89|

- 初始稳定时 GPU 累计 129,235,972 / 18,653,188 B，下降 85.57%。选中和悬停时两侧邻盒一起升为全宽，这两个步骤的增量高于 Legacy。
- 全流程 GPU 累计 651,342,856 / 120,503,816 B，下降 81.50%。CPU 全场输出下降 87.76%。仅计实际打包的普通图，等价整图 427,475,968 B，窄图 50,753,536 B，下降 88.13%，已排除全宽升级。统计含重复请求产生的实际输出，不能据此推算峰值显存或帧率。
- warm 在同进程清空陈列和 CPU 缓存后重载。Spine 新增 53 次磁盘命中，另有 2 次源解码。跨实例的纯窄图零解码结论来自独立 QtTest。
- 对正视、回拖、选中、开盒、归位、索引 0/79/24、偏航和俯仰组合 ±15°/±10°、悬停、热载共 12 对 PNG，取 y=[160,550)，x 从 80 到 1200 每隔 40 像素取 36 像素宽，在 ±3 物理像素内比较 RGB 平均绝对误差。所有窗口最佳水平位移均为 0。全帧平均绝对误差 0.70 至 2.38（8 位通道）。抽查侧视编号、箭头和开盒碟面，未见反字或拉长。

## 复现与退出码

在 MSVC x64 环境将 Qt bin 加入 PATH 并设置 CMAKE_PREFIX_PATH，主构建另传本机 vcpkg 工具链。以下路径相对仓库根目录。采样目录需为新目录。原始记录留在本机 build 下，未提交图片、缓存或用户数据。

```powershell
cmake -S . -B build/dvd-stream -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON "-DCMAKE_TOOLCHAIN_FILE=$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
cmake --build build/dvd-stream --parallel 10 --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
cmake -S apps/render3d_demo -B build/dvd-standalone -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/dvd-standalone --target darkeye_dvd_scene_demo
$env:DARKEYE_STREAM_FIXTURE="$pwd/build/dvd-fixture-exif"
build/dvd-stream/darkeye_dvd_scene_tests.exe streamingFixture spineCacheRoundTrip
Remove-Item Env:DARKEYE_STREAM_FIXTURE
foreach ($mode in 'legacy','spine') {
    build/dvd-stream/darkeye_dvd_scene_demo.exe --items build/dvd-fixture-exif/items.json --dvd-stream-mode $mode --dvd-stream-report build/dvd-exif-$mode
}
ctest --test-dir build/dvd-stream -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir build/dvd-stream --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
git diff --check 14799fd 4a8e6d73
```

- 两套配置和构建、夹具、两个 demo、枚举和 diff 检查均为 0。枚举 13 项，过滤执行 11 项。样本、截图和计数见 `build/dvd-fixture-exif/items.json`、`build/dvd-exif-{legacy,spine}/{*.png,samples.json}`。
- 首轮默认窗口过窄，开盒采样退出 5。固定采样视口后两模式均退出 0。DVD 初跑超出 90 秒，考虑到原有子进程分别有 45 秒和 60 秒时限，总时限调到 240 秒，未改子进程时限。单跑 `ctest --test-dir build/dvd-stream --output-on-failure -R "^darkeye_dvd_"` 为 0。
- 最终 CTest 退出 8，10/11 通过。DVD 的 DPR 1、1.5 各 63 项通过，渲染器场景和 glTF 各 10 项通过，DPR 两档各 26 项、光照两档各 28 项通过，QtTest 文本均为 0 跳过。JSON 和 demo 冒烟通过。唯一失败为架构检查。
- 架构检查记录在 `build/dvd-complete.log`。用 git archive 导出基线源码并复跑 CheckArchitecture.cmake 同样退出 1（`build/dvd-baseline.log`）。既有 `apps/desktop/McpTagController.cpp` 的 QSqlQuery 违反直接 SQL 限制。未修改该模块或检查规则。

## 静态检查、限制与回退

- 确认新增代码未引入 dvd_scene / render3d 对业务模块的依赖。着色器使用原对象块 94/95，未改 normals、sparkle、薄膜和遮罩路径。模型切换通过清空实例、待交付结果及重算需求隔离代次，内容键一致的后台工作可复用。
- 大图与小图并发使用实际解码器，未用人为延迟强制所有完成顺序。高度切换和两个独立 DPR 进程已覆盖，未实际跨屏拖动。不可写场景用文件占据目录路径模拟，未更改系统 ACL。未测 macOS、其他 GPU 或对动态闪光逐帧做像素差分。
- 同大小同时间戳替换需显式调用 `invalidateCover(path)`，修订标识仅在当前缓存实例有效。冷建仍会解码全图。磁盘限额为批量清理的软上限。
- demo 使用 `--dvd-stream-mode legacy` 回退。业务端可将 DvdShelfView 初始化中的 StreamMode 改成 Legacy，原二维缓存不受影响。

## P0 复验与补充修复

从 `855d1d42d443fdd4990af3ffdaa4fbbf69b27fff` 到 `a7295e8949dc45c63c64d742ea73c4816ba36dc1`。原实现与上文报告已在起点提交中。本节记录新目录复验结果，以上一节为历史记录。

- P0-03 在 `libs/dvd_scene/src/SpineTexture.cpp` 修复一轮冷建超限超过 32 项后没有后续请求时停止清理的问题。后台按时间排序一次，每处理 32 项让出线程，继续到预算内或遍历结束。只处理完整 v1 哈希文件名，跳过检查时已刷新时间的项。删除失败或并发写入仍可能暂时超限。
- P0-03 和 P0-05 在 `tests/dvd_scene/DvdSceneTest.cpp` 增加两项断言。`spineDiskBudgetAcrossBatches` 验证清理 40 个旧文件、保留同前缀的无关文件和有效内存窄图。`spineLateDelivery` 在 Qt 分发首个缓存回调前暂停，替换同 ID 的源并选中，待 B 的 953×641 全图到达再放行 A，核对最终纹理指针不变。原逐帧和模型切换测试保留。
- P0-01、02、04 复跑了 80 个不同 SHA-256 文件、逐列像素与映射、双模式采样、普通与探针着色器构建。Windows 11 x64，MSVC 19.44，Qt 6.12.0，D3D11。新样本沿用上表单位与列顺序。

|样本|GPU 上传增量 B|CPU 累计输出 B|累计源解码|Spine 累计读盘命中|
|---|---:|---:|---:|---:|
|first|1728004 / 1728004|20664320 / 294912|20 / 12|0|
|initial|127507968 / 16925184|128675328 / 17220096|66 / 66|0|
|drag30|89864704 / 15645184|217592320 / 31330816|147 / 147|0|
|reverse|84987904 / 13415936|297731072 / 31330816|216 / 147|0|
|selected|6238208 / 11112448|303969280 / 42443264|217 / 150|0|
|open|0 / 0|303969280 / 42443264|217 / 150|0|
|returned|2437120 / 844800|306406400 / 42443264|218 / 150|0|
|0|1950720 / 322560|308357120 / 42765824|223 / 155|0|
|79|70747648 / 11897344|377376768 / 44866048|253 / 157|7|
|24|130406400 / 18846720|506055168 / 53032448|310 / 157|36|
|minus|0 / 0|506055168 / 53032448|310 / 157|36|
|plus|0 / 0|506055168 / 53032448|310 / 157|36|
|hover|6238208 / 11112448|512293376 / 59270656|311 / 158|36|
|warm|129235972 / 18653188|642238464 / 78632960|366 / 160|89|

普通盒打包输出减少 88.13%，全场累计 GPU 上传减少 81.50%，CPU 输出减少 87.76%。两模式均无解码失败。12 对截图沿用上文窗口与搜索范围，开盒最大绝对位移 1 物理像素，其他 11 对为 0，RGB 平均绝对误差 0.713 至 2.381。目检开盒碟面可见完整 B 24 和 F 24。未做动态闪光逐帧比对、实际跨屏拖动或其他平台验证。回退方式同上。

### 执行与证据

复用上文命令，将目录前缀按下表替换。构建、枚举、夹具、双模式 demo 与 `git diff --check` 均退出 0。独立构建使用 6 路并行。另跑 `build/dvd-review/darkeye_dvd_scene_tests.exe spineDiskBudgetAcrossBatches spineLateDelivery spineCacheRoundTrip -o build/retest.txt,txt` 退出 0。

|原目录|复验目录|
|---|---|
|build/dvd-stream|build/dvd-review|
|build/dvd-standalone|build/dvd-review-alone|
|build/dvd-fixture-exif|build/dvd-review-fixture|
|build/dvd-exif-$mode|build/dvd-review-$mode|

CTest 枚举 13 项，过滤执行 11 项，10 项通过，退出 8。DVD 两档各 65 项，渲染器 DPR 各 26 项、光照各 28 项、场景和 glTF 各 10 项，以上 QtTest 全部零跳过。JSON 与 demo 冒烟通过。唯一失败仍为架构检查，静态核对 `git diff 14799fd HEAD -- apps/desktop/McpTagController.cpp` 为空，未修改桌面 SQL 或检查规则。日志见 `build/review-tests.txt`、`build/dvd-review/tests/{dvd_scene,render3d}/*.txt`。两组回放目录含 samples.json 和 PNG，窗口对比见 `build/review-images.txt`。本地证据未加入版本库。
