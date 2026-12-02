# 封套制作器 Demo

```sh
cmake --preset macos-arm64-debug -DDARKEYE_BUILD_DEMOS=ON
cmake --build build/macos-arm64-debug --target darkeye_cover_maker_demo
./build/macos-arm64-debug/darkeye_cover_maker_demo
```

Windows 可用对应的预设启用 `DARKEYE_BUILD_DEMOS`，再构建同名目标并运行对应 `.exe`。

## 快速制作

1. 把图片文件拖到画布，或点击右侧栏顶部的图片图标导入；图片按原始像素尺寸放入，可拖动、用角点等比缩放或直接裁剪。角点放大以原始像素为上限，滚轮缩放画布视图。
2. 点击文字图标后直接输入，Enter 完成，Shift+Enter 换行；双击画布上的文字继续编辑。
3. 右侧直接调整字体、字号、加粗、旋转、颜色、横排 / 竖排和字间距。
4. 点击右侧的“导出 PNG…”保存完整封套，参考线和选择框不会导出。

默认空白画布 **2184×1468**，封底、书脊和封面宽度分别为 **1035 / 114 / 1035** 像素。尺寸统一通过右侧“画布设置…”弹窗调整，确认生效，取消不改变构图；参考线与区域名默认开启，可整体关闭。

常用操作默认直接显示。右侧“更多”默认折叠，包含完整图层列表、显隐、锁定、复制、排序、详细对齐、加粗、旋转和文字效果。吸附自动工作，拖动时按 Alt 暂停。没有快速布局或预置素材。

撤销 / 重做支持按钮和系统快捷键；一次拖动、裁剪确认或批量导图作为一步历史，取消裁剪不留历史。裁剪模式 Enter 完成、Esc 取消，保留原图。

Demo 无条目侧栏、草稿列表、自动保存，也不显示“应用”。编辑内容仅在本次运行内保留；条目宿主仍可使用库的 `applyRequested` 接口。

视觉检查：`darkeye_cover_maker_demo --snapshot /absolute/path/preview.png`。
测试：`ctest --test-dir build/macos-arm64-debug -R '^darkeye_cover_maker_tests$' --output-on-failure`。

右侧栏的“吸附”开关默认开启，可随时关闭。按住 Alt 可临时暂停吸附。

横排文字属性提供“左右字间距”：0 为字体原始间距，正数拉开、负数收紧，单位为导出像素。横排与竖排间距独立保存，切换排列后保留设置。字形绘制、选框、居中、吸附和导出共用调整后的字体度量。

文字旋转为常用属性中的角度输入框，支持 -360° 至 360° 的任意角度（两位小数），正数顺时针、负数逆时针，输入实时更新，并支持撤销 / 重做。

## 超分服务

选中图片后，点击属性栏的“2× 增强”或“3× 增强”发起对应倍率的超分。处理中可继续编辑，也可在右侧栏顶部取消。增强图会替换原图层中的图片并保留当前布局和裁剪，替换可撤销。

启动独立示例前可用 `DARKEYE_SR_URL` 和 `DARKEYE_SR_TOKEN` 设置请求地址与令牌，默认地址为 `http://127.0.0.1:8443/v1/upscale`。使用自建 CA 时通过 `DARKEYE_SR_CA_FILE` 配置信任。

独立 Python 服务位于同级 `SRkit` 项目，使用 uv / FastAPI / Real-ESRGAN ncnn Vulkan / PyInstaller；编辑器不携带模型或 CUDA 依赖。图片将上传到配置的服务，返回 PNG 后替换原图。
