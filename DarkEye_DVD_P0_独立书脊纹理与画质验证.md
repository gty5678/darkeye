# DarkEye DVD · P0　独立书脊纹理与画质验证

> 给 Codex / DeepSeek 的实施任务书 1/3。先读本文件，完成 P0-01 至 P0-05 和对应测试，停在本阶段验收。后续阶段负责调度和 GPU 预算。本文件不代表已经实施。

**目标**　密集陈列时，每个普通盒只上传一张以书脊为主的窄纹理。保留原始封套 UV、文字像素密度、薄膜、封边、闪光及四个共享几何单元。悬停、抽出、翻面、开盒和归位期间使用正确的完整封套。热盘命中时不解码原图。

**只读审计基线**　[gty5678/darkeye · main · 14799fd](https://github.com/gty5678/darkeye/commit/14799fd93a30b14685c93338e0a3e21d9a2c90e4)，完整 SHA 为 `14799fd93a30b14685c93338e0a3e21d9a2c90e4`。下文行号均指该版本。执行前用当前 HEAD 核实函数和断言，保留之后的修复，记录差异。审核已逐项读取相关源码并解析内置 GLB 和测试 GLB，做过尺寸与映射数值校验。Linux 审核环境未运行 Qt 桌面、GPU 或 QtTest，同 SHA 的 push 查询未返回工作流记录。

## 1　先确认真正的工作量

| 经核实的代码位置 | 现状及改动理由 |
|---|---|
| `libs/dvd_scene/src/DvdSceneWidget.cpp:710–721,734–846` | 普通盒按书脊投影物理高度向上取整到 128 的倍数，外围高度 256。选中、悬停和活动的细节归位盒走原图。每个 ID 目前只有一对 key 和 height。 |
| [CoverTextureCache.cpp L46–69](https://github.com/gty5678/darkeye/blob/14799fd93a30b14685c93338e0a3e21d9a2c90e4/libs/dvd_scene/src/CoverTextureCache.cpp#L46-L69) 及 L109–173 | `requestShelf` 只置 byHeight。解码整个宽度，处理 EXIF 后转 RGBA8888，标记 preserveSourceResolution。现有备用文件存在时优先读取备用。 |
| `libs/services/src/media/SpineThumbnail.cpp:15–59`、`libs/ui/components/DvdShelfView.cpp:258–329` | 总览先将整图缩入 128×128，按 114/2184 居中裁切，写入 dvd-spines-v1。标准图约 7×86，该路径没有与 3D 相同的自动旋转操作。总览先读主图，3D 选图顺序不同。 |
| `libs/dvd_scene/src/DvdSceneResources.cpp:29–85`、`DvdCaseFactory.cpp:45–69,126–171` | 加载器按四个外观材质逐一匹配。DVD_Shelf 的 spineCoverPrimitives 包含整个封套。setDetailed 从第一个封套部件取图，setCover 还会改碟面。直接换窄图会污染正背面和碟面。 |
| `libs/render3d/src/renderer/RhiSceneWidget.cpp:527–539,571`、`Renderer.cpp:354–365,413–430,467–507,773–803` | prepare 先准备全部活动项，draw 随后才剔除。扩大 draw 视锥不能让解码提前。封套已在后台转 RGBA，且脱离普通缩放预算，不能把通用缩放分支当成已实测热点。 |

### GLB 二进制核查结果

从 `libs/dvd/` 下两个文件读取 JSON/BIN，按 primitive.material 找 pic，再按 accessor、bufferView 偏移和步长读取 TEXCOORD_0 与 indices。未从说明文档猜测 UV。`libs/render3d/src/assets/GltfLoader.cpp:382–413` 直接复制 UV。

| 文件与节点 | pic 顶点 / 三角形 | U 范围（约） |
|---|---:|---:|
| dvd-shelf.glb · DVD_Shelf | 33 / 19 | 0.002853–0.999068 |
| dvd-detailed.glb · back | 9 / 5 | 0.002853–0.476635 |
| dvd-detailed.glb · spine | 16 / 10 | 0.476635–0.525286 |
| dvd-detailed.glb · front | 8 / 4 | 0.525286–0.999068 |

书架版 trans / pic / Heat weld / Clear sleeve 分别为 1245 / 19 / 64 / 26 个三角形。细节版前后面与书脊的边界有浮点误差。标准印刷书脊区间约为 [0.47390, 0.52610]，和几何分界略有差异。`libs/cover_maker/include/cover_maker/SleeveDocument.h:6–15` 可自定义三段，`libs/dvd_scene/include/dvd_scene/DvdItemViewModel.h:5–13` 没有传入分段数据。因此本阶段以“相同原始 UV 采到相同原图位置”为准，不推断任意图的排版，不修改封套编辑器或用户文件。

## 2　按顺序实施

### P0-01　先加基线、回退和测试夹具

- [ ] 在 `libs/dvd_scene/include/dvd_scene/DvdSceneWidget.h` 与实现中加入可注入的内部策略 Legacy / Spine。给 demo 加 `--dvd-stream-mode legacy|spine`，应在首次生成数据前设置，或明确清空本次测试的临时状态后开始计量。不要添加面向普通用户的设置。旧路径保留到 P2 对比结束。
- [ ] `tests/dvd_scene/DvdSceneTest.cpp` 增加非对称测试图。背面红色带 B、正面蓝色带 F、顶部箭头、中间高对比细线和不同编号，包含奇数尺寸、旋转 90° 的 JPEG 和透明 PNG。至少 80 个不同路径、内容不同的文件。用 `loadDvdModel(loader)` 验证生产模型。L55–60 的 `model()` 是另一份测试 GLB，实查没有 DVD_Shelf，仅用于兼容回退。
- [ ] 增加只读统计快照，区分请求种类、源图解码次数、磁盘命中、输出尺寸、CPU 输出字节、占位和失败。关联现有 `RenderStatistics::textureUploadBytes` 的起止差。先在 Legacy 记录初始、拖过 30 格、立即反向、直接选中、归位五个样本。记录首帧、稳定帧和热缓存差别。

### P0-02　新增独立的窄纹理请求

- [ ] 在 `libs/dvd_scene/include/dvd_scene/CoverTextureCache.h`、`libs/dvd_scene/src/CoverTextureCache.cpp` 增加 `requestSpine` 和显式请求种类。保留 request、requestShelf、requestOriginal 的原签名及语义。新增纯 CPU 文件可命名 `src/SpineTexture.cpp` 和 `src/SpineTexture.h`，登记到 `libs/dvd_scene/CMakeLists.txt`。不从 dvd_scene 链接 services、settings 或 UI。
- [ ] 复用备用路径选择、自动旋转、32768 输入维度检查、小图不放大、错误与生命周期逻辑。先按旧 requestShelf 得到同一目标高度的正向 RGBA 图，以下 W、H 取**实际解码及缩放后**的尺寸。冷建允许一次完整解码，生成后释放整图中间副本。不得长期给每个书脊保留整图。
- [ ] 推荐单张窄图有三个连续区段。中段原样逐列复制，两侧各压缩到 16 列，给侧看、盒间隙和异步升级期间提供真实底色。避免硬裁后把书脊文字拖成长条。16 列是初始画质参数，调整要同步改映射、版本、测试。全宽回退条件包括小图无收益、任一段无效、布局不受支持以及非内置资产。

```text
x0 = floor(46 * W / 100)        x1 = ceil(54 * W / 100)
C  = x1 - x0                    P  = C + 32
若 x0 < 16 或 W - x1 < 16 或 P >= W，则使用普通整图
窄图 = [缩小的左段 16 列] [原图 x0 到 x1-1 的 C 列] [缩小的右段 16 列]
a = x0 / float(W)               b = x1 / float(W)       s = 16 / float(P)
u < a       时 u' = s * u / a
a <= u <= b 时 u' = s + (u-a) * (1-2*s) / (b-a)
u > b       时 u' = 1-s + (u-b) * s / (1-b)
v' = v
```

这里的 46%–54% 是内置模型书脊和折边的保护范围。它保留原文图位置，对自定义宽度不重新居中。两侧只作临时或遮挡区预览。首尾盒、孤立盒、抽出后空位两侧、正背面明显露出的盒子应按曝光需要加载正常全宽图，普通邻盒只需显示高度档。使用已有姿态、邻接和空位状态做保守判定，禁止全架退回原图。侧向测试有明显糊带时先扩保护区或修正升级判定。

### P0-03　让缓存命中真正跳过源图解码

- [ ] 由 `libs/ui/components/DvdShelfView.cpp:415–440,655–660` 在 setItems 前注入应用缓存根下的独立目录，例如 `dvd-spines-3d-v1`。demo / QtTest 使用显式临时目录，未提供时允许纯内存。保留现有 2D 文件、API 和导入行为。不要复制总览的全库迁移循环。
- [ ] 为内存键和磁盘键使用同一份序列化描述，含实际选中文件的绝对路径、mtime 毫秒、大小、种类、目标高度、旋转策略、布局版本。使用稳定散列作文件名。缓存头需校验版本、源签名、W/H、x0/x1、P、实际图像尺寸及长度上限。先验证再分配。后台读取无损 PNG 或等价格式，命中只读缓存和必要的源元数据，禁止 reader.read 原图。保持 TextureData.source 指向选中的源文件。
- [ ] 过期、损坏、空文件重建一次，使用 QSaveFile 原子提交。写前复核源版本，读写失败仍返回已生成的有效内存窄图。相同 key 在同一缓存实例合并在途任务。设置可调磁盘限额，建议先 256 MiB，后台分批清理本版本目录中最久未用项，不在 GUI 或逐帧扫目录。禁止清理其他命名空间。显式换图若可能同大小同时间，提供定向失效或内容版本。不要承诺仅凭 mtime 能检出这类替换。

### P0-04　只映射底色采样

- [ ] 在 `libs/render3d/include/render3d/Material.h` 添加默认关闭的水平采样布局描述，布局与纹理作为不可分割的结果交付。建议以纹理元数据保存 a、b，材质明确选择是否启用。仅为经过内置加载路径确认的 opaque cover 开启。可在 `DvdSceneResources.cpp` 写入显式能力标识，避免只凭材质名称误判外部模型。
- [ ] `libs/render3d/src/renderer/Renderer.cpp:22,1037–1039` 的对象块有 96 个 float。`libs/render3d/shaders/object.glsl:16` 的末两槽当前预留，可用 uniform[94,95] 传 a、b，零值关闭。保持原有各向异性 xy、sparkle.w 碟面比例、布局大小和绑定槽位。P 由 textureSize 取得，窄图不得被二次缩放。
- [ ] `libs/render3d/shaders/unlit.frag:384–415` 在 sampleBaseColor 内、早返回与计算导数之前做映射。用连续分段函数，避免在片元分歧分支中求导。窄图 U 使用 ClampToEdge，V 与基线一致。保留 mip、sRGB、8 tap 和原始 UV 上的 sparkle、皱褶、法线、折射及碟面平铺。`shadow.frag:12`、`depthnormal.frag:13` 按原 UV 取 alpha，因此 Mask/Blend 走原图。编译普通与 LOCAL_PROBE 两种 qsb，核对 `libs/render3d/CMakeLists.txt:36–48` 的依赖。

### P0-05　模型切换和延迟回包

- [ ] 在 `DvdSceneWidget.cpp:205–249,734–862` 将“期望资源”和“当前已显示资源”分开，记录 stableId、模型代次、源版本、期望 key、已显示类型与映射。不能用 height 相同跳过种类变化。更新数据、切模型、删除、purge、hide/show 和 DPR 改变时重算。过期结果不得覆盖较新源或降级已选中的完整图。
- [ ] `DvdCaseFactory.cpp:45–70,126–171` 改为传递纹理与采样布局。setDetailed 不再盲目地把第一个部件的贴图传给所有部件。完整图未到时可在内置细节 cover 上继续使用带正确映射的窄图，两侧为预览。disc-cover 只接收完整图或原有正常比例占位图。整图到达同一帧切换纹理和布局。保持根节点、铰链、primitiveIds、拾取及材质其他字段。归位动作完成后再降级。不要等待 I/O 才开始动画。
- [ ] 保留 hover/selected/returning 的原图优先级。空路径、损坏图遵循旧占位与告警。同源升级失败可保留有效窄图并报告，不能永久 pending。新源不得复用旧源对应的画面。共享 key 的多个实例逐个核验需求。

## 3　退出条件

在 P0 新增参数已接入后，用同一份至少 80 个不同路径的 items.json，分别执行 `./build/dvd-stream/darkeye_dvd_scene_demo --items items.json --dvd-stream-mode legacy` 和 `./build/dvd-stream/darkeye_dvd_scene_demo --items items.json --dvd-stream-mode spine`。Windows 加 .exe 后缀。数据格式见 `apps/render3d_demo/DvdJsonLoader.cpp:21–49`，最小结构为 `{"items":[{"stableId":"dvd-0","coverPath":"covers/0.png","displayOrder":0}]}`。路径相对 JSON 所在目录。逐步复现 P0-01 的五个样本，记录两个模式实际运行值。

| 编号 | 必跑验证及通过条件 |
|---|---|
| T0-1 | 建议在 DvdSceneTest 加数据驱动测试。标准图目标高 640、W=952 时必须得到 x0=437、x1=515、P=110，整图 2,437,120 B，窄图 281,600 B。高 768、W=1143 时 P=125。按每列中心反算误差 <0.01 texel，中段 CPU 像素逐列一致。 |
| T0-2 | 冷建后销毁缓存实例再重开，同一目标热盘命中，源图解码计数增量为 0。截断缓存、切换 alternate、换图、只读目录、旧 v1 并存、升降 DPR 和旋转图均有断言。 |
| T0-3 | 实际内置模型正视、yaw ±15°、pitch ±10°、两端、邻盒空位、悬停和开盒截图。对照 Legacy，书脊中心对齐误差 ≤1 物理像素，不能反字、串图、横向拉伸、错误闪光或碟面变窄。焦点图就绪后原尺寸、平铺和材质参数完全恢复。 |
| T0-4 | 注入 A 慢 B 快、先选中再回包、归位时重选、删后重建同 ID。逐帧核验资源类型与根 ID。相同目标高度 512–1468 的标准普通盒基级输出减少至少 85%，单列排除焦点和边缘升级样本并同时报告全场总量。 |
| T0-5 | 保留 `DvdSceneTest.cpp:144–194,925–1046,1144–1321,2092–2208,2520–2587` 的旧断言。普通场景 geometryCount=4，开盒测试保持 19。`RhiSceneWidgetTest.cpp:491–583,860–901` 仍验证绑定复用、各向异性与受保护原尺寸。 |

审核时对 256、512、640、768、1024、1468 六档做过公式抽样，每档 10,001 个 U 值均单调，内置细节书脊所有顶点均在中段。上表为**设计验收值**，实际解码器取整以真实 W 为准。渲染滤波、帧率和完整程序的节省量仍待测。任一画质硬条件失败，保留 Legacy 默认并修复，不以缩小整屏渲染分辨率通过。

## 执行和交付

在仓库根目录执行。使用已有 Windows x64 MSVC 开发环境或 macOS ARM64 环境，CMake ≥ 3.25、Ninja、Qt 6.12.0（含 GuiPrivate、ShaderTools、Multimedia、Test）和项目依赖 msdfgen。沿用本机 Qt 前缀和工具链参数。图形测试需原生桌面。用新的构建目录，保留用户工作树。

```sh
git status --short
git rev-parse HEAD
cmake -S . -B build/dvd-stream -G Ninja -DCMAKE_BUILD_TYPE=Release -DDARKEYE_BUILD_TESTS=ON -DDARKEYE_BUILD_DEMOS=ON
cmake --build build/dvd-stream --target darkeye_dvd_scene_tests darkeye_render3d_tests darkeye_dvd_scene_demo darkeye_dvd_json_loader_tests darkeye_business_ui
ctest --test-dir build/dvd-stream -N -R "^darkeye_(architecture_tests$|dvd_|render3d_)"
ctest --test-dir build/dvd-stream --output-on-failure -R "^darkeye_(architecture_tests$|dvd_scene_dpr_|dvd_scene_demo_smoke$|dvd_json_loader_tests$|render3d_(scene$|gltf$|dpr_|lighting_))"
git diff --check
```

核对 CTest 确实枚举并执行了 DVD 与渲染器的 DPR 1、1.5 两组。新增独立测试要加入构建目标与过滤器。检查 QtTest 输出中的 SKIP，零测试或跳过不算通过。完整工程入口见 `CMakeLists.txt:9–33`、`cmake/Dependencies.cmake:1–14`、`tests/dvd_scene/CMakeLists.txt:1–38`、`tests/render3d/CMakeLists.txt:1–28`。`tests/support/CheckArchitecture.cmake:14–17,31–43` 检查模块依赖及 include。dvd_scene、render3d 不得引入 services、业务 UI 或数据库依赖。检查 `darkeye_architecture_tests` 已运行。另用独立目录执行 `cmake -S apps/render3d_demo -B build/dvd-standalone -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF` 和 `cmake --build build/dvd-standalone --target darkeye_dvd_scene_demo`，验证 Qt-only 路径。

提交给审核者的执行报告须列出起止 SHA 或未提交 diff、修改路径、每个任务编号的状态与断言、运行命令和退出码、环境及后端、样本与证据路径、剩余风险和回退方式。分开列出亲跑、静态检查、未验证和失败。不得改真实藏品、清空用户缓存、弱化旧断言、自动提交、推送或触发远端 CI。
