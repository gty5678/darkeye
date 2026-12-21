# DVD 预测预取与解码调度 P1

起始版本 `18c7c13b259f54475a6a8e24c7aad6d79dba9d97`，工作树干净。代码和测试提交 `7121f5509df89302f9f061c68e9d0a115ed1d769`。现有 P0 提供 requestSpine、requestShelf、requestOriginal、磁盘缓存、显式失效和 supportsSpine。沿用原来的 visible、preload、retain 和归位逻辑。

## 实现和断言

|任务|改动和验证|
|---|---|
|P1-01 已接入|在 `libs/dvd_scene/CMakeLists.txt` 登记 `src/ShelfStreamPlanner.{h,cpp}`。纯计算处理投影、窗口及优先级，控件组装需求，缓存排序。1000 项从 6 跳到 750，中间第 375 项的唯一封套没有被请求。1000×700 下少于 60 盒，4 个共享几何。|
|P1-02 已接入|在 `libs/dvd_scene/include/dvd_scene/DvdSceneWidget.h`、`src/DvdSceneWidget.cpp`、`libs/ui/components/DvdShelfView.cpp` 和 `apps/render3d_demo/dvd_demo.cpp` 接入 Predict。120 ms 下正反 100 槽/秒分别领先 14 格，30 格目标差截到 24 格。验证边界、同槽反向和零 dt。预算为零时没有排入投机任务。|
|P1-03 已接入|在 `libs/dvd_scene/include/dvd_scene/CoverTextureCache.h` 和 `src/CoverTextureCache.cpp` 增加批次、版本和令牌。以信号量阻塞真实解码，验证单线程先取新焦点、双线程留出紧急槽、共享需求去重及 A→B→A 只交付一次。保留单次接口及原过期请求测试。|
|P1-04 已接入|按当前 key 查订阅者，预测完成不发 textureReady。测试 256 预览保持 300 ms，640 到达只交付一次，清空后的旧结果无交付，备用路径及显式失效换 key。两种窄纹理策略都运行快速换图、选中、归位及模型替换测试。|
|P1-05 部分验收|在 `tests/dvd_scene/DvdSceneTest.cpp` 增加逻辑、并发、预览、跳转和静置测试。关闭渐进且无闪光时 200 ms 内 revision 和提交数不变。两档 DPR 均通过。架构检查失败，实机对照未观察到远端预取命中。|

## 本机执行

Windows 11 x64、VS 2022 vcvars64、CMake 3.31.6、Ninja、Qt 6.12.0 msvc2022_64、vcpkg msdfgen、D3D11、NVIDIA Quadro P600。使用全新构建目录。在仓库根目录设置 CMAKE_PREFIX_PATH 为 C:\Qt\6.12.0\msvc2022_64 并将其 bin 加入 PATH。

以下命令中两次配置、两次构建、枚举、diff 检查均返回 0。两次运行 CTest 均返回 8，唯一失败项均为架构检查。第二次覆盖最终 DVD 改动。完整首轮 10/11，复跑 5/6。

```bat
cmake -S . -B build/dvd-p1-new -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON "-DCMAKE_TOOLCHAIN_FILE=%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake"
cmake --build build/dvd-p1-new --parallel 10 --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
ctest --test-dir build/dvd-p1-new -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir build/dvd-p1-new --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
ctest --test-dir build/dvd-p1-new --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_scene$)"
cmake -S apps/render3d_demo -B build/dvd-p1-new-alone -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/dvd-p1-new-alone --parallel 6 --target darkeye_dvd_scene_demo
git diff --check 18c7c13b HEAD
```

本地证据在 `build/` 的 p1-runbuild.log、p1-runstandalone.log、stream-final-list.txt、stream-new-tests.txt、stream-final-tests.txt 和 p1-run-target.txt。检查 `dvd-p1-new/tests/{dvd_scene,render3d}/*.txt`，DVD 两档各 71 通过，渲染器 DPR 两档各 26、lighting 各 28、scene 和 gltf 各 10 通过，均无 SKIP。首次开发时跳转用例未等待窗口显示，修正后双档通过。

## 同轨迹对照

使用本地 P0 合成图 80 张循环复制三组，每个条目有独立文件路径。使用独立 demo 执行以下两条命令，退出码均为 0。

```bat
build\dvd-p1-new-alone\darkeye_dvd_scene_demo.exe --items build/p1-synthetic-240/items.json --dvd-stream-mode spine --dvd-stream-report build/p1-240-spine
build\dvd-p1-new-alone\darkeye_dvd_scene_demo.exe --items build/p1-synthetic-240/items.json --dvd-stream-mode predict --dvd-stream-report build/p1-240-predict
```

[逐阶段记录](dvd-stream-p1.csv) 摘自上述两个输出目录中的 samples.json。两次回放都包含逐格跳转、反向、远目标缓动 90 ms 后反向、选中、开盒、归位及暖缓存重载。每个来源最多保留 256 条，按 ID 从缺图需求到首次可用图提交，含事件循环和启动等待，不代表 GPU 完成。first 为首次观察到上传时的驻留占位盒数，-1 表示尚无样本。表中延迟和累计量取 warm，首屏就绪后两组占位均为 0。

|模式|冷建/磁盘/内存样本|P50/P95 ms|过期 B|预取命中|未用预取释放 B|最大排队|first 占位|
|---|---|---|---:|---:|---:|---:|---:|
|spine|95/126/144|61.75 / 2593.15|10681344|0|0|164|54|
|predict|101/76/194|0.01 / 2148.60|10655232|0|844800|139|54|

两次运行均无解码失败。内存命中占比不同，单次数据不能证明预测收益。受控低档测试验证了预取命中路径。缓存统计不涵盖整个进程。

## 失败、静态检查和剩余风险

- 架构测试通过依赖图和复用模块 include 检查后，在 `tests/support/CheckArchitecture.cmake:64` 报告 `apps/desktop/McpTagController.cpp` 直接使用 QSqlQuery。相对起始提交这两个文件均无差异，未放宽规则。
- 静态检查确认远端只调用图片需求接口，未扩大视锥、创建远端场景节点或修改交互控制器。批内按路径对、显式版本、类型和高度合并。不同路径对若最终解析到同一个文件，仍可能重复解码。setItems 会重新验证整批描述符。
- 未单独模拟运行中切换屏幕 DPR 与隐藏窗口同时发生，也未完成跨平台和 GPU 上传预算验收。阻塞读取可以完成，过期结果会丢弃。远端预算按输出估算和缓存实际字节控制，无法约束图像解码器的瞬时内存。
- 回退时将 DvdShelfView 的 StreamMode 改回 Spine。demo 使用 --dvd-stream-mode spine 关闭预测和批调度，legacy 使用原全宽路径。
