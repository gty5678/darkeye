# Mosaic Bridge

Mosaic 的跨平台 C++17 本地中转服务。使用 Libevent 和 yyjson，默认监听
127.0.0.1:56790。通过 SSE 向 Chrome 和 Firefox 扩展发送命令，接收扩展的 HTTP 回调，将其他
/api/v1/ 请求转发给 DarkEye。

## 构建

DarkEye 的 `tools/package.py` 会在独立构建目录编译 Mosaic，并将可执行文件装入 DarkEye。
Chrome 和 Firefox 扩展随包提供，可以从可执行文件旁的 `extensions` 目录找到。
以下命令用于单独构建 Mosaic 和浏览器扩展。

依赖通过 vcpkg manifest 安装。脚本使用 CMake 3.23+、Ninja 和已完成 bootstrap 的
vcpkg，并把可执行文件以及 `chrome.zip` 和 `firefox.zip` 放到 out/ 下。

**Windows x64**

安装 Visual Studio 或 Build Tools 的「使用 C++ 的桌面开发」工作负载，并装好
CMake 和 Ninja。脚本会从普通终端初始化 x64 MSVC 环境，也会查找 Visual Studio
附带的 CMake、Ninja 和 vcpkg。使用独立的 vcpkg 时，先设置 VCPKG_ROOT。

    .\build-windows.cmd

产物位于 out/windows-x64/mosaic.exe。

**macOS**

准备 Xcode Command Line Tools、CMake、Ninja，并将 VCPKG_ROOT 设置为 vcpkg 根目录。
默认按当前终端的架构构建，指定 arm64 或 x64 可选择目标架构。

    bash ./build-macos.sh
    bash ./build-macos.sh arm64
    bash ./build-macos.sh x64

产物位于 out/macos-arm64/mosaic 或 out/macos-x64/mosaic。

**Linux**

设置 VCPKG_ROOT 后，执行下面三条命令。ARM64 上把 linux-x64 换成 linux-arm64。
产物的系统库兼容范围取决于构建发行版。

    cmake --preset linux-x64
    cmake --build build/linux-x64
    cmake --install build/linux-x64 --prefix out/linux-x64


## VS Code

用 VS Code 打开 DarkEye 仓库根目录。在「运行和调试」中选择 `Mosaic macOS Debug`
或 `Mosaic MSVC Debug`，按 F5 会先独立构建 Mosaic，再启动调试。可在
`apps/mosaic/src/main.cpp` 下断点。Windows 使用 Microsoft C/C++ 扩展和 x64 MSVC，
macOS Apple Silicon 使用 CodeLLDB。

构建需要 CMake、Ninja 和 vcpkg。macOS 会依次使用 `VCPKG_ROOT`、
`~/.local/share/vcpkg` 或 Mosaic 目录下的 `.cache/vcpkg`。
根目录的调试配置默认监听 56790，浏览器扩展可直接连接。用 Shift+F5 停止调试。

与浏览器扩展联调前，如果已有 Mosaic 占用 56790，先停止该进程。
需要临时使用其他端口时，可在 `.vscode/launch.json` 的对应启动项设置
`MOSAIC_BRIDGE_PORT`（macOS 使用 `env`，Windows 使用 `environment`）。


## 运行

执行 mosaic（Windows 上为 mosaic.exe），访问
http://127.0.0.1:56790/api/v1/health 验证启动。

DARKEYE_MAIN_BASE_URL 默认是 http://127.0.0.1:56789，仅接受 HTTP
上游地址。封面接口接收 HTTP 或 HTTPS URL，由浏览器
扩展下载。通过 MOSAIC_BRIDGE_PORT 可以临时指定其他监听端口。已发布的扩展仍使用默认端口 56790。服务可按 Ctrl+C 停止。

服务提供健康检查、导航、影片合并、女优资料、热门榜单、封面和其余
/api/v1/* 的代理。`/docs` 和 `/redoc` 使用 `/openapi.json` 提供的 Mosaic API
定义。修改接口后同步更新 `api/openapi.json`。请求和代理响应的缓冲上限为 42 MiB，可容纳原有的 30 MiB
封面及其 Base64 JSON 封装。

## 联调测试

    python tests/smoke.py out/windows-x64/mosaic.exe

测试需要 Python 3.9+，会使用临时端口启动 Bridge 和模拟 DarkEye 上游。加 --timeouts 可验证 30 秒图片超时。
