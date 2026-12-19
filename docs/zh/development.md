# 开发、构建与发布

Darkeye 使用 C++20、Qt、CMake、Ninja 和 vcpkg manifest 模式。按平台准备开发环境，完成构建与测试后，再生成分发包和更新包。

## 支持范围 { #supported-platforms }

正式支持 Windows x64 和 macOS ARM64；不提供 Linux 构建、安装包或自动更新。

- Qt **6.12.0 或更新的 Qt 6**；C++20、CMake 3.25+、Ninja、Python 3.9+。
- Windows x64：MSVC 2022；便携 `.7z` 和 Inno Setup `.exe`。
- macOS **arm64**：Xcode 16+，macOS 14.4+；便携 `.zip` 和安装 `.dmg`。不生成 Intel 版本。

Qt 的最低运行系统随实际使用的 Qt kit 确定。使用更新版本时需重新核对其系统要求。
本项目使用 Qt 私有 API，因此每个发布包必须携带构建时对应的 Qt 运行库，不可混装其他 Qt 版本。

参考：[Qt 支持平台](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake 部署](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## Windows x64 开发环境 { #windows-x64 }

### 安装 Git、VS Code 和 uv { #windows-tools }

在 PowerShell 中执行以下命令。有已安装的工具时，可跳过对应命令。
也可以使用官方安装说明。[Git for Windows](https://git-scm.com/install/windows)、[VS Code](https://code.visualstudio.com/docs/setup/windows)、[uv](https://docs.astral.sh/uv/getting-started/installation/)

```powershell
winget install --id Git.Git --exact --source winget
winget install --id Microsoft.VisualStudioCode --exact --source winget
winget install --id astral-sh.uv --exact --source winget
```

安装后重新打开 PowerShell，让终端读取更新后的 `PATH`。项目构建脚本需要 Python 3.9 或更高版本。
已有合适版本时，uv 可以直接使用。否则可执行 `uv python install 3.12` 安装 Python。

```powershell
git --version
uv --version
uv run python --version
code --install-extension ms-vscode.cpptools
```

构建脚本优先使用 PowerShell 7（`pwsh`），也支持 Windows 自带的 Windows PowerShell。
如需安装 PowerShell 7，执行 `winget install --id Microsoft.PowerShell --exact --source winget`。[PowerShell 安装说明](https://learn.microsoft.com/zh-cn/powershell/scripting/install/install-powershell-on-windows)

### 安装 MSVC、Windows SDK、CMake 和 Ninja { #windows-msvc }

下载并运行 Visual Studio Build Tools 2022 安装器。已经安装 Visual Studio 2022 的读者，可以打开 **Visual Studio Installer**，对现有实例选择 **修改**。
日常编辑和调试使用 VS Code，编译使用这里安装的工具链。[下载 Build Tools 2022](https://aka.ms/vs/17/release/vs_buildtools.exe)、[VS 2022 安装组件说明](https://learn.microsoft.com/zh-cn/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022)

1. 在 **工作负载** 中勾选 **使用 C++ 的桌面开发**。
2. 在 **安装详细信息** 或 **单个组件** 中确认已选中以下组件。

    - **MSVC v143 - VS 2022 C++ x64/x86 生成工具（最新）**
    - **Windows 11 SDK**，也可使用已安装的 Windows 10 SDK
    - **适用于 Windows 的 C++ CMake 工具**，随组件安装 CMake 和 Ninja
    - **vcpkg 包管理器**

3. 完成安装后，从开始菜单打开 **Developer PowerShell for VS 2022**。如果快捷方式启动的是 x86 环境，执行以下命令切换到 x64，然后检查工具。[开发者终端说明](https://learn.microsoft.com/zh-cn/visualstudio/ide/reference/command-prompt-powershell?view=vs-2022)

```powershell
Enter-VsDevShell -VsInstallPath $env:VSINSTALLDIR -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSCMD_ARG_TGT_ARCH   # 应显示 x64
Get-Command cl.exe, rc.exe
cmake --version          # 3.25 或更高版本
ninja --version
```

如果缺少 CMake 或 Ninja，先在 Installer 中确认 CMake 工具组件已安装。如需单独安装 CMake，
可下载 3.25 或更高版本的 3.x Windows x64 MSI，安装时勾选添加到 `PATH`。Ninja 可执行
`winget install --id Ninja-build.Ninja --exact --source winget` 安装。重新打开终端后检查版本。[CMake 下载](https://cmake.org/files/)、[Ninja 下载](https://github.com/ninja-build/ninja/releases)

### 安装 Qt 6.12.0 { #windows-qt }

1. 运行 Windows x64 版 Qt Online Installer，登录 Qt Account 后选择 **自定义安装**，安装目录填写 `C:\Qt`。[Qt 在线安装说明](https://doc.qt.io/qt-6/qt-online-installation.html)
2. 展开 **Qt 6.12.0**，勾选 **MSVC 2022 64-bit**，并在附加库中选择 **Qt HTTP Server**、**Qt Multimedia**、**Qt WebSockets** 和 **Qt Shader Tools**。
   已有 Qt 安装时，可以通过 Qt Maintenance Tool 添加这些组件。
3. 确认 `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake` 存在。

在开发者 PowerShell 中设置 `Qt6_DIR`，使它指向本机包含 `Qt6Config.cmake` 的目录。CMake 预设和 `tools/build.py` 都可以读取该变量。

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

如果从开始菜单启动 VS Code，请设置同名的 Windows 用户环境变量，再完全退出并重新打开 VS Code。手动配置时也可用 `-DQt6_DIR=...` 指定目录。若已有构建目录缓存了旧的 Qt 路径，更换 Qt 安装后可用该参数更新缓存。

### 配置 vcpkg { #windows-vcpkg }

安装了 **vcpkg 包管理器** 组件后，`tools/build.py` 和 VS Code 启动任务会默认使用 Visual Studio 安装目录下的 `VC\vcpkg`。
项目通过仓库根目录的 `vcpkg.json` 声明依赖，首次 CMake 配置时会自动下载和构建。[vcpkg manifest 模式](https://learn.microsoft.com/zh-cn/vcpkg/consume/manifest-mode)

如需单独安装或管理 vcpkg，可在普通 PowerShell 中执行：

```powershell
git clone https://github.com/microsoft/vcpkg.git C:/src/vcpkg
& 'C:\src\vcpkg\bootstrap-vcpkg.bat'
$env:VCPKG_ROOT = 'C:\src\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" version
```

`$env:VCPKG_ROOT` 对当前终端生效。要让从开始菜单打开的 VS Code 也使用独立安装的 vcpkg，在 Windows 的 **编辑帐户的环境变量** 中新增用户变量 `VCPKG_ROOT`，值填 `C:\src\vcpkg`，再重启 VS Code 和终端。
手动使用 CMake 时，在开发者终端检查 `Test-Path "$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`。如果使用 Visual Studio 自带的 vcpkg，而变量尚未设置，可执行 `$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'`。

如果 vcpkg 下载源码或工具较慢，可以在当前终端通过 `X_VCPKG_ASSET_SOURCES` 配置可访问的资产缓存。[资产缓存配置](https://learn.microsoft.com/zh-cn/vcpkg/users/assetcaching)

### CMake 预设 { #cmake }

根目录的 `CMakePresets.json` 已定义下列预设：

| 用途 | 配置预设 | 构建预设 |
| --- | --- | --- |
| 日常 Debug 构建 | `windows-msvc-debug` | `debug` |
| Debug 构建并启用测试 | `windows-msvc-debug-tests` | `debug-tests` |
| Release 构建 | `windows-msvc-release` | `release` |
| Release 构建并启用测试 | `windows-msvc-release-tests` | `release-tests` |

首次配置时，vcpkg 会下载并构建 `vcpkg.json` 中锁定的依赖，耗时会比后续配置更长。
如果 vcpkg 使用浅克隆，缺少锁定基线时先补取该提交（无需切换分支）：

```powershell
$VcpkgBaseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
git -C $env:VCPKG_ROOT fetch --depth=1 origin $VcpkgBaseline
```

若 vcpkg 的构建工具下载失败，可在当前终端临时使用已经安装的系统工具：

```powershell
$env:VCPKG_FORCE_SYSTEM_BINARIES = "1"
uv run python tools/build.py --config Debug --target Darkeye
```

此方式需要系统已有可用的 CMake、Ninja、Git 等工具；Windows 构建脚本会把 VS 自带工具加入环境。

构建目录位于 `build/windows-msvc-*`；不要把生成文件提交到 Git。

### 命令行构建与运行 { #windows-build }

在仓库根目录打开 PowerShell，执行与 VS Code 调试前任务相同的构建命令。首次配置会下载依赖，后续构建会复用已有产物。

```powershell
uv run python tools/build.py --config Debug --target Darkeye
.\tools\run.ps1 -Configuration Debug
```

Debug 可执行文件位于 `build/windows-msvc-debug/Darkeye.exe`，Release 位于 `build/windows-msvc-release/Darkeye.exe`。
构建时 CMake 会调用 `windeployqt`，运行脚本会把仓库的 `config/`、`avwiki/` 和 `data/` 传给程序。
已有 Python 3.9 或更高版本并且 `python` 在 `PATH` 中时，也可以直接执行 `python tools/build.py`。

```powershell
uv run python tools/build.py --config Release --target Darkeye
uv run python tools/build.py --config Debug --test
uv run python tools/build.py --config Debug --dry-run
```

如需绕过构建脚本直接调用 CMake，在 x64 Developer PowerShell 中确认 `VCPKG_ROOT` 后，从仓库根目录执行：

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset debug --target Darkeye
& .\tools\run.ps1 -Configuration Debug
```

如需构建和运行测试，改用测试预设：

```powershell
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

`ctest --preset debug-tests` 会在测试失败时输出失败信息。也可用 `ctest --test-dir build/windows-msvc-debug-tests --output-on-failure`
运行同一套测试。

启用测试后，使用下列命令检查模块依赖和桌面运行时。新增生产模块时，同步更新 `tests/support/Architecture.cmake` 中的模块清单。依赖检查读取 CMake 目标的链接属性，源码检查覆盖通用组件的业务头文件引用和 UI 的直接 SQL 入口。

```powershell
ctest --preset debug-tests -R "darkeye_(architecture|desktop_runtime)_tests"
```

桌面重构的基准、分阶段提交及已知测试失败见[架构重构验收记录](architecture-refactoring.md)。

### VS Code 调试 { #vs-code }

用 VS Code 打开包含 `CMakePresets.json` 和 `.vscode/` 的仓库根目录。确认已安装 Microsoft 的 C/C++ 扩展（`ms-vscode.cpptools`），并可在 VS Code 的终端中执行 `uv --version`。
在 **运行和调试** 下拉框选择 **Darkeye MSVC Debug** 或 **Darkeye MSVC Release**，按 `F5` 开始调试，或按 `Ctrl+F5` 直接运行。
启动任务会初始化 x64 MSVC 环境、配置对应预设并增量构建 Darkeye。构建脚本默认使用 Visual Studio 自带的 vcpkg，也支持通过 `VCPKG_ROOT` 指定安装位置。程序通过启动参数使用项目根目录的 `config/`、`avwiki/` 和 `data/`。
Release 保留编译优化并生成 PDB，部分变量可能被优化掉，单步顺序也可能与源码不同。

### 安装目录与发布构建 { #windows-cmake-install }

在 Visual Studio 的 x64 Developer PowerShell 中执行以下命令。Qt 部署工具使用该环境查找 Windows SDK 中的 Direct3D 组件和 MSVC 运行库。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

四个预设的安装目录分别为 `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`。Install 只部署程序、运行依赖以及必要的 `config/` 和 `avwiki/`，不复制开发数据，也不生成 `data`、`seed-data` 或 `portable.ini`。对外发布安装包或便携包使用 `tools/package.py`。

安装步骤会复制程序、只读 `config/`、初始 `avwiki/`、Qt 运行时和所需的 vcpkg DLL。交付前请在未安装开发环境的 Windows
机器上验证 `Darkeye.exe` 能否直接启动。

### Windows 常见问题 { #windows-troubleshooting }

#### 找不到 cl.exe、CMake 或 Ninja { #clexecmake-ninja }

手动执行 CMake 命令时，请使用 x64 Developer PowerShell。若该终端仍找不到工具，回到 Visual Studio Installer 检查 MSVC x64/x86 和 C++ CMake 工具组件。若 VS Code 启动任务报找不到 `uv`，重新打开 VS Code 并运行 `Get-Command uv` 检查路径。

#### CMake 找不到 Qt6 { #cmake-qt6 }

确认 `Qt6_DIR` 指向类似
`C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6` 的目录，而不是 Qt 安装根目录；然后删除 CMake 缓存并重新配置。

#### vcpkg 工具链或依赖找不到 { #vcpkg }

确认 `VCPKG_ROOT` 是 vcpkg 根目录，其中包含 `scripts/buildsystems/vcpkg.cmake`。不要用全局安装的包替代 manifest
依赖；`vcpkg.json` 的 baseline 应随依赖更新一并提交。

#### 程序启动时缺少 Qt DLL 或插件 { #qt-dll }

先重新执行对应的 `cmake --build --preset ...`。默认构建会在可执行文件旁运行 `windeployqt`；如果关闭了
`DARKEYE_DEPLOY_QT_RUNTIME`，需自行部署 Qt runtime，或改用 `cmake --install` 生成安装目录。

## macOS arm64 开发 { #macos-arm64 }

### 确认系统和工具链 { #macos-tools }

| 项目 | 要求 |
| --- | --- |
| CPU | Apple Silicon，终端和 Python 均原生运行于 arm64 |
| 应用最低运行系统 | 当前预设为 macOS 14.4 |
| 构建工具链 | Apple Clang 和 macOS SDK（本次使用 Command Line Tools）；也可使用完整 Xcode |
| Qt | 6.12.0 或更新的 Qt 6，macOS Desktop kit 必须含 arm64 |
| 构建工具 | CMake 3.25–3.x、Ninja、Python 3.9+、Git |
| 依赖管理 | vcpkg，目标 triplet 为 arm64-osx |
| 打包工具 | ditto、codesign、lipo、hdiutil，由系统及开发工具提供 |

先检查架构：

```sh
uname -m
uv run python -c 'import platform; print(platform.machine())'
```

两条命令均应显示 `arm64`。不要使用 Rosetta 下的 x86_64 终端或 Python；本项目不生成 Intel 包。

先安装 Apple Command Line Tools，弹窗中完成安装后检查：

```sh
xcode-select --install
xcode-select -p
xcrun clang++ --version
xcrun --show-sdk-path
```

已经安装时，无需重复安装。此次原生编译使用 `/Library/Developer/CommandLineTools` 工具链。若选择安装完整 Xcode，完成首次启动初始化，并选择其工具链：

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
sudo xcodebuild -runFirstLaunch
xcode-select -p
xcrun clang++ --version
```

如果 Xcode 安装在别处，替换第一条命令的路径。构建机系统要求与应用最低运行系统是两回事，部署目标 14.4 不代表所有版本的 Xcode 都能安装在 14.4 上。[Qt 支持平台](https://doc.qt.io/qt-6/supported-platforms.html)

已安装 Homebrew 时，可以用它准备通用工具：

```sh
brew install ninja uv git pkg-config
ninja --version
uv run python --version
git --version
pkg-config --version
```

Homebrew 安装与支持系统要求见[官方说明](https://docs.brew.sh/Installation)。若当前系统不在其支持范围内，可分别从 CMake、uv 等工具的官方渠道安装。Python 脚本统一通过 uv 运行。无需通过 Homebrew 安装 Qt；以下步骤使用明确版本的 Qt kit。

另需安装 CMake 3.25–3.x：可在 Qt 安装器的 Tools 中选择 CMake（本次使用 3.30.5），或自行安装 CMake 3.x。当前 vcpkg baseline 包含旧版 Brotli，其 CMake 最低版本声明不兼容 CMake 4，因此不要直接使用 Homebrew 默认安装的 CMake 4。Qt 附带的 CMake 安装在默认位置时，先将它加入 PATH，再执行依赖安装和后续构建：

```sh
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
cmake --version
```

### 安装 Qt { #macos-qt }

通过 [Qt Online Installer](https://www.qt.io/download-qt-installer-oss) 安装 **Qt 6.12.0 的 macOS Desktop kit**，或更新的兼容 Qt 6 版本。应包含：

- Qt Core、Gui、Widgets、Network、Sql、Test 等基础模块。
- Qt Gui/Core 对应版本的私有开发头文件；项目使用 Qt 私有 API。
- Qt HttpServer、WebSockets、Svg、ShaderTools 模块及构建工具。

这些模块必须来自同一套 Qt 安装。当前项目不要求为了编译主程序而额外安装 Quick3D。若使用官方通用 macOS kit，库同时包含 Intel/arm64 切片也可以；本项目只编译 arm64 主程序。

假设安装目录为 `$HOME/Qt/6.12.0/macos`：

```sh
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
test -f "$Qt6_DIR/Qt6Config.cmake"
```

最后一条命令应成功退出。安装位置可能不同，请根据实际存在的 `Qt6Config.cmake` 设置变量，不要照搬 Windows 的 Qt 路径。

### 获取源码和配置 vcpkg { #macos-vcpkg }

如果已有源码，进入现有仓库即可。新机器可以执行：

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye.git
cd darkeye
```

源码需要包含最新的 macOS 预设与打包脚本。已有仓库请确认自己正在使用包含这些改动的版本。

单独安装 vcpkg，不要复制 Windows 的 `vcpkg_installed`：

```sh
git clone https://github.com/microsoft/vcpkg.git "$HOME/src/vcpkg"
"$HOME/src/vcpkg/bootstrap-vcpkg.sh"
export VCPKG_ROOT="$HOME/src/vcpkg"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

首次配置时，CMake 根据 `vcpkg.json` 自动构建 FreeType、msdfgen 及其依赖，使用仓库固定的 baseline。无需手动执行 `vcpkg install`，也不需要用 vcpkg 再安装一套 Qt。首次构建需联网。[vcpkg 配置说明](https://learn.microsoft.com/vcpkg/get_started/get-started?pivots=shell-bash)

仓库的 `arm64-osx` overlay triplet 将依赖的最低系统版本设为 macOS 14.4，与应用预设一致。如使用 `VCPKG_MANIFEST_MODE=OFF` 并遇到依赖库的最低版本高于 14.4 的链接警告，请使用 `--overlay-triplets=<仓库根目录>/cmake/vcpkg-triplets` 在新的安装目录重建依赖，再以 `VCPKG_INSTALLED_DIR` 指向该目录。

`export` 只影响当前终端。若需要每次打开终端自动生效，将以下三行加入自己的 `~/.zshrc`，路径按实际情况填写：

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
```

### 编译 Release 并运行测试 { #macos-build }

先确认位于包含 `CMakeLists.txt` 的项目根目录。仅编译：

```sh
uv run python tools/build.py --config Release
```

脚本自动选择 `macos-arm64-release` 预设，使用 Ninja 调用 Apple Clang。构建目录为 `build/macos-arm64-release/`，主程序目标是 `Darkeye.app`。可查找构建出的应用：

```sh
find build/macos-arm64-release -name Darkeye.app -type d
```

构建目录中的应用用于开发，尚未经过完整发布依赖部署。分发与干净机器验证请使用打包产物。

从终端打开开发构建：

```sh
open build/macos-arm64-release/apps/desktop/Darkeye.app
```

希望在终端中看到输出，或指定独立的开发数据目录时，直接运行内部可执行文件：

```sh
./build/macos-arm64-release/apps/desktop/Darkeye.app/Contents/MacOS/Darkeye \
  --config-dir "$PWD/config" \
  --avwiki-dir "$PWD/avwiki" \
  --data-dir "$PWD/data"
```

该命令使用源码中的配置与知识库，并将数据库等用户数据写入项目 `data/`。不传参数时按应用正常路径规则选择资源和用户数据目录。Debug 构建使用 `uv run python tools/build.py --config Debug`，运行路径相应替换为 `build/macos-arm64-debug/apps/desktop/Darkeye.app`。

编译测试并运行全部 CTest：

```sh
uv run python tools/build.py --config Release --test
```

测试使用独立目录 `build/macos-arm64-release-tests/`。界面和 Metal 渲染测试需要正常图形登录会话，不能用纯 SSH/headless 环境的结果替代桌面验收。系统钥匙串测试默认会跳过需要显式启用的用例；在可使用测试钥匙串的桌面会话中，可设置 `DARKEYE_TEST_SYSTEM_KEYRING=1` 后单独验证。

查看失败测试详情：

```sh
ctest --test-dir build/macos-arm64-release-tests -C Release --output-on-failure
```

也可直接使用 CMake：

```sh
cmake --preset macos-arm64-release -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-release
```

这里生成的是 Ninja 构建目录，不是 `.xcodeproj`；Xcode 提供编译工具链。更换 Qt 或编译器后可使用 `uv run python tools/build.py --config Release --clean` 重建；此操作会清理该预设的构建目录，用户数据不应放在那里。

#### 在 VS Code 中断点调试 { #macos-vs-code }

不必安装完整 Xcode：本机已有的 Command Line Tools 提供 Apple Clang、SDK 和 LLDB。完整 Xcode 只在需要其 IDE 或额外工具时安装。当前 CMake 预设使用 Ninja，不生成 Xcode 工程。

VS Code 中安装 CodeLLDB（`vadimcn.vscode-lldb`）用于断点调试；可另外安装 CMake Tools（`ms-vscode.cmake-tools`）管理构建，以及 C/C++（`ms-vscode.cpptools`）提供代码导航。

仓库已提供 `.vscode/launch.json`、`tasks.json` 和 `extensions.json`。在 VS Code 中打开整个项目目录 `darkeye`，在 `apps/desktop/main.cpp` 的 `main()` 内设置断点，进入“运行和调试”，选择 **Darkeye macOS Debug**，按 F5。首次会自动配置、编译 Debug 主程序，后续为增量构建；然后启动 `.app/Contents/MacOS/Darkeye` 内部可执行文件。F10 单步跳过，F11 单步进入，Shift+F5 停止。

手动构建本机 Debug 版本可执行：

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

也可以直接执行 `uv run python tools/build.py --config Debug`。

调试对象应使用 Debug 构建；Release 优化可能导致变量无法查看、断点行跳动。无需先打包 ZIP/DMG 才能调试。若系统首次提示允许开发者工具调试，请按系统提示授权。

配置参考：[VS Code 的 macOS C++ 开发说明](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDB 启动配置](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## 使用 uv 安装打包依赖 { #packaging-dependencies }

构建、测试和打包脚本统一通过 `uv run python` 运行。先安装 `uv`，并在项目根目录准备环境：

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

`uv venv` 创建项目内的 `.venv`；依赖只需在首次打包或依赖变更后安装。`uv run` 使用该虚拟环境运行脚本，无需手动激活环境。

复用已有 Release 构建时：

```sh
uv run python tools/package.py --skip-build
```

也可追加 `--build-dir` 指定构建目录，或用 `--test` 在构建并测试后打包。`zstandard` 用于生成带内置校验的 `.tar.zst` 更新包。更新包的 SHA-256 写入 `latest.json`，供自动更新验证。

## 打包参数与产物 { #packaging-options }

在各自原生系统执行：

```sh
uv run python tools/package.py
```

或先构建并测试，再复用已完成的 Release 测试构建：

```sh
# 根据平台选择对应目录：
uv run python tools/package.py --skip-build --build-dir build/windows-msvc-release-tests
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--test` 会在打包前构建并运行 DarkEye 测试和 Mosaic 协议冒烟测试，失败时停止打包。`--skip-build` 复用已验证的 DarkEye 构建。两者不能同时使用。打包始终从 `apps/mosaic` 独立构建 Mosaic，并将生成的 `mosaic.exe` 或 `mosaic` 放在 DarkEye 主程序旁。

- `--format portable|installer|both`：默认 both。
- `--destination out/某目录/Darkeye-版本-平台-架构`：隔离发布暂存目录与产物。
- 所有清理和输出限制在项目 `out/` 内；带有用户数据的暂存目录以及指向外部的链接不会被自动删除。
- 版本号取自顶层 CMake `project(VERSION)`。打包成功后清理暂存目录及中间文件。
- 安装资源包含项目 LICENSE、cgltf LICENSE、vcpkg 依赖 copyright，以及能从 Qt 安装目录找到的许可证。可通过 CMake `DARKEYE_QT_LICENSE_DIR` 指定 Qt 许可证目录；正式分发前应核对实际使用模块的完整第三方声明。

每个版本产生四个首次分发文件，另有各平台更新包和清单：

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```

## Windows x64 打包 { #windows-packaging }

### 准备环境 { #windows-packaging-tools }

在 Windows x64 上准备以下工具，具体编译环境配置见 [开发准备](#windows-x64)：

| 工具 | 用途 | 当前脚本要求 |
| --- | --- | --- |
| Python 3.9+ | 执行 `tools/package.py`、`tools/build.py` | 通过 `uv` 创建虚拟环境，并安装 `tools/requirements-packaging.txt` 中的压缩依赖 |
| Visual Studio C++ 工具链 | 编译主程序 | MSVC x64 和 Windows SDK；脚本自动加载开发环境 |
| CMake、Ninja、Qt、vcpkg 依赖 | 配置、构建与运行库部署 | CMake 3.25+；当前预设使用 Qt 6.12.0 MSVC 2022 64-bit kit |
| 7-Zip | 生成并校验便携压缩包 | PATH 中的 `7zz` / `7z` / `7za`，或常见 Program Files 下的 `7-Zip/7z.exe` |
| Inno Setup | 编译 Windows 安装程序 | `ISCC.exe`，安装脚本为 `tools/installer.iss` |

在终端中设置 `Qt6_DIR` 和 `VCPKG_ROOT`，并按本机安装位置调整路径。`Qt6_DIR` 指向包含 `Qt6Config.cmake` 的目录。

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

Inno Setup 编译器按以下顺序查找：命令行 `--iscc` 指定路径、PATH 中的 `ISCC`、项目内 `out/tooling/inno/ISCC.exe`、`C:/Program Files (x86)/Inno Setup 6/ISCC.exe`、`C:/Program Files/Inno Setup 7/ISCC.exe`。编译器装在其他位置时使用 `--iscc` 指定。

### 在仓库根目录执行打包 { #windows-package-command }

打开 PowerShell，切换到包含根 `CMakeLists.txt` 和 `tools` 的仓库目录，执行：

```powershell
# 默认：编译 Release，生成便携包和安装包
uv run python tools/package.py
```

脚本自动使用 `windows-msvc-release` 配置预设和 `release` 构建预设，构建目录为 `build/windows-msvc-release`。默认增量编译，不会每次清空整个构建目录。

只生成其中一种：

```powershell
# 便携版：只需要 7-Zip，不需要 Inno Setup
uv run python tools/package.py --format portable

# 安装版：只需要 Inno Setup，不需要 7-Zip
uv run python tools/package.py --format installer

# 指定 Inno Setup 编译器位置
uv run python tools/package.py --format installer --iscc "C:/path/to/ISCC.exe"
```

其他常用方式：

```powershell
# 已完成当前源码的 release 构建，只重新暂存、部署依赖和打包
uv run python tools/package.py --skip-build

# 清除发布构建目录并全量编译，再生成两个包
uv run python tools/package.py --clean

# 只显示步骤，不执行构建、覆盖或打包
uv run python tools/package.py --dry-run
```

`--skip-build` 默认读取 `build/windows-msvc-release`。源码或版本号修改后，应先正常构建再打包，避免使用旧程序。

### 获取生成的文件 { #windows-package-files }

版本号自动读取根 `CMakeLists.txt` 中的 `project(Darkeye VERSION ...)`，不需要单独修改打包脚本。

| 产物 | 默认输出位置 | 生成工具 |
| --- | --- | --- |
| 便携版 | `out/Darkeye-<版本>-windows-x64-portable.7z` | 7-Zip |
| 安装版 | `out/Darkeye-<版本>-windows-x64-setup.exe` | Inno Setup |

例如版本 `1.2.5`：

```text
out/
├── Darkeye-1.2.5-windows-x64-portable.7z
└── Darkeye-1.2.5-windows-x64-setup.exe
```

**目前便携版格式为 `.7z`，不是 `.zip`。** 安装包生成后不会自动在本机安装；运行 `setup.exe` 才会创建快捷方式和卸载注册项。

便携包解压后顶层为 `DarkEye`：

```text
DarkEye/
├── app-1.2.5/
│   ├── portable.ini    # [Portable] DataDirectory=../data
│   ├── Darkeye.exe
│   └── ...依赖、只读配置和初始知识库
└── data/              # 发布包中为空，运行后保存用户数据
```

两种正式发布包均不包含开发机的数据库、图片、个人配置或 `seed-data`。标准安装包也不含便携配置或标记。发布前须提供本平台的 `resources/updater.exe`。打包同时生成用于自动更新的程序 `tar.zst` 和平台清单。

### 脚本实际执行的步骤 { #windows-package-steps }

1. 用 CMake 配置、编译 Release 主程序。
2. 执行 `cmake --install`，将程序及 Qt、第三方 DLL 暂存到 `out/Darkeye-<版本>-windows-x64-install`。
3. 检查必要文件，拒绝把便携配置或开发机数据混入标准程序目录，并清理不用的运行库和工具元数据。
4. 生成便携版时，将同一份程序复制到 `out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`，创建 exe 同级 `portable.ini`（`DataDirectory=../data`）和上级空 `data`，调用 7-Zip 压缩，再用 `7z t` 校验完整性。
5. 生成安装版时，调用 `ISCC.exe` 编译 `tools/installer.iss`，把标准程序暂存目录封装为安装 exe。

运行库清理规则位于 `tools/package.py`：剔除 VC 安装程序、软件 OpenGL 库、非 SQLite 的 SQL 驱动、QML 调试插件和 `.qmltypes` 工具元数据。当前 Windows 渲染使用 Direct3D 11，还会剔除 Direct3D 12 Shader Model 6 使用的 `dxcompiler.dll`、`dxil.dll`，以及未启用的 TUIO 触摸输入插件 `plugins/generic/qtuiotouchplugin.dll`。保留 Direct3D 11 编译着色器需要的 `d3dcompiler_47.dll`，以及图片格式、SVG 图标、TLS、网络状态、Windows 平台和样式插件。如果以后启用 Direct3D 12 Shader Model 6 或 TUIO，需要同步调整剔除规则。

重新打包会覆盖相应的发布暂存目录和同名产物。便携暂存目录若已含用户数据，脚本会拒绝清理；日常使用应解压到单独位置，不要直接长期运行暂存目录中的程序。

## macOS arm64 打包 { #macos-packaging }

### 生成便携版和安装版 { #macos-package-command }

在 Apple Silicon 上按[通用打包步骤](#packaging-options)执行。只打包已有的 Release 构建时，可指定对应目录：

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

### 使用与校验产物 { #macos-package-verification }

使用 `zstd` 验证更新包的内置校验：

```sh
cd out
zstd -t ./*-macos-arm64-update.tar.zst
```

便携 ZIP 解压后为：

```text
DarkEye/
  Darkeye.app/
  portable.ini
  data/
```

把整个 `DarkEye` 文件夹放在可写位置，再打开 `Darkeye.app`。`portable.ini` 的 `DataDirectory=data` 以标记文件所在目录为基准，因此数据在 `.app` 外。迁移时携带整个文件夹；升级时退出程序，替换 `.app` 并保留 `portable.ini`、`data/`。不要在已签名的 `.app` 内创建数据文件。

例如将 ZIP 解压到一个新目录后启动（版本号按实际产物修改）：

```sh
ditto -x -k out/Darkeye-1.2.5-macos-arm64-portable.zip out/portable-run
open out/portable-run/DarkEye/Darkeye.app
```

打开 `.dmg`，将 `Darkeye.app` 拖入 `Applications` 快捷方式，安装到 `/Applications/Darkeye.app`。它不带便携标记，使用 Qt 的系统用户数据目录；实际位置可在软件设置的运行路径中查看。初始知识库从 `.app/Contents/Resources/avwiki` 复制到数据目录后才编辑和更新，安装资源保持只读。

也可从终端打开磁盘镜像，完成安装后启动应用：

```sh
open out/Darkeye-1.2.5-macos-arm64-setup.dmg
# 将应用拖入 Applications 后再执行
open /Applications/Darkeye.app
```

可检查签名和架构；下面路径需按实际暂存目录替换：

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

架构应仅显示 `arm64`。这些检查不等于 Gatekeeper 公证通过。

打包脚本在签名前会遍历 `.app` 内所有 Mach-O 文件，将 Qt 框架、插件等通用二进制裁剪为仅含 `arm64`，保留框架符号链接和文件权限。不含 `arm64` 的依赖会导致打包失败。裁剪后重新签名，再生成 ZIP、DMG 和更新包。

### 正式签名与公证 { #macos-signing }

默认打包使用 **ad-hoc 签名**，方便开发验证，不等于 Developer ID 签名或公证。已在钥匙串中安装相应证书时，可执行：

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)"
```

脚本部署依赖后，使用指定身份签名内部代码和应用，生成并校验 DMG。正式分发前需按 Apple 的流程完成公证和 stapling。 [Apple](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

### 常见问题与验收 { #macos-troubleshooting }

| 现象 | 处理 |
| --- | --- |
| 提示要求 arm64 host | 检查 `uname -m` 和 Python 架构，退出 Rosetta 终端 |
| 找不到 Ninja/CMake | 安装工具并确认它们位于 PATH |
| 找不到 Qt6/GuiPrivate/ShaderTools | 修正 Qt6_DIR，补齐同版本 kit 的模块和私有头文件 |
| vcpkg toolchain 不存在 | 检查 VCPKG_ROOT 指向 vcpkg 仓库根目录，执行 bootstrap |
| 更换 Qt 后链接或运行异常 | 用新的构建目录，或清理对应构建目录后重建 |
| 缺少 codesign/hdiutil 或 SDK | 检查 Xcode 安装、初始化和 xcode-select 指向 |
| 找不到签名身份 | 检查证书及私钥已导入当前用户钥匙串；本地验证可先用默认签名 |
| 无法打开、系统提示开发者未验证 | 检查分发签名和公证状态；ad-hoc 包不是正式公证包 |
| 数据目录不可写 | 移动整个便携目录到可写位置，检查 portable.ini 和数据目录权限 |
| 测试失败 | 保留 Testing/Temporary/LastTest.log 与具体断言，修复或明确诊断后再发布 |

在未安装 Qt、vcpkg 的另一台兼容 Mac 上分别验证 ZIP 和 DMG：启动、首次建库、知识库编辑、网络访问、凭据读写、图形渲染、中文路径、退出后重启。便携目录移动后应继续读取原数据；安装升级应保留用户数据库和知识库。系统钥匙串密码不会随便携目录自动迁移到另一台机器。

## 运行模式与数据目录 { #runtime-data }

| 内容 | Windows | macOS |
| --- | --- | --- |
| 程序 | 安装目录/Darkeye.exe | Darkeye.app/Contents/MacOS/Darkeye |
| 只读配置、知识库种子、许可证 | 程序目录 | .app/Contents/Resources |
| 标准模式数据 | Qt AppLocalDataLocation | Qt AppLocalDataLocation |
| 便携标记 | app-版本/portable.ini | .app 外同级 portable.ini |
| 便携数据 | DarkEye/data | DarkEye/data |

知识库首次运行从安装资源复制到数据目录的 `avwiki/`，随后编辑和下载更新均写入此副本。已有副本不会被启动或升级覆盖，用户删除的页面也不会在下次启动重新出现。原安装目录中的知识库保留不变。

`--config-dir`、`--avwiki-dir`、`--data-dir` 仍可显式覆盖默认目录；`--avwiki-dir` 表示直接使用调用者指定的工作知识库，不自动初始化。
数据目录优先级：命令行 > `DARKEYE_DATA_DIR` > `portable.ini` > Qt 系统用户目录。便携配置损坏或数据不可写时报告错误，不静默切换数据库。

知识库 ZIP 更新使用系统 `tar`，缺少工具会明确报错。

便携升级替换程序部分，保留 `data/`。macOS 用户应先把整个文件夹移到可写位置再打开 `.app`，不在只读镜像中运行。系统凭据存储中的密码仍绑定系统账号，换机器需重新输入；数据库中的外部媒体绝对路径也不会自动转换为另一个系统的路径。


双平台的每周自动检查和设置页手动检查均使用独立更新器。用户确认后退出主程序，由更新器下载、校验 SHA-256、覆盖程序文件并重启；失败时回滚。不兼容旧的 `DarkEyeUpdater.exe` 和顶层 `package` 清单。

### Windows 运行模式与迁移 { #windows-runtime }

运行模式与安装方式分别处理。同一个 `Darkeye.exe` 可以在任意目录运行：标准模式使用系统用户数据目录，便携模式使用明确指定的数据目录。安装程序只负责部署程序、快捷方式和卸载入口。

#### 标准模式 { #windows-standard-mode }

没有 `portable.ini` 或显式数据目录覆盖时，使用 Qt `AppLocalDataLocation`。当前应用标识下，Windows 路径为 `%LOCALAPPDATA%\Darkeye\Darkeye`。移动程序文件不会改变数据库和用户设置的位置。

安装版默认部署到 `%LOCALAPPDATA%\Programs\Darkeye`，当前用户安装无需管理员权限，提供开始菜单、可选桌面快捷方式和“已安装的应用”卸载入口。用户可以更改程序安装目录；卸载保留用户数据。

不经过安装程序、直接把标准程序目录复制到其他位置，也仍然是标准模式。

#### 便携模式：版本程序与数据解耦 { #windows-portable-mode }

便携发布包解压后的结构如下。示例版本号用于说明，实际版本号来自 CMake。

```text
DarkEye/
├── app-1.5.0/
│   ├── Darkeye.exe
│   ├── portable.ini        # DataDirectory=../data
│   ├── config/             # 随版本发布的只读配置
│   ├── avwiki/             # 当前版本使用的知识库
│   └── ...依赖文件
├── app-1.6.0/              # 同样包含 exe 同级 portable.ini
└── data/
    ├── settings.ini
    ├── public/
    ├── private/
    ├── cache/
    ├── temp/
    └── logs/
```

`portable.ini` 明确指定数据目录：

```ini
[Portable]
DataDirectory=../data
```

相对路径以 **portable.ini 所在目录** 为根，与当前工作目录和版本目录名无关。也可以填写 `profiles/user-a`、`../shared-data` 或用户指定的绝对路径。需要整个目录可搬迁时应使用相对路径。

只检查 exe 同级的 `portable.ini`，不检查父目录。各 `app-<版本>` 分别包含标记，默认通过 `../data` 共用上级数据目录；只有标记而未指定 DataDirectory 时也默认使用 `../data`。

显式配置损坏、`Portable/DataDirectory` 显式为空，或目标目录不可写时，启动失败并提示；不能悄悄退回系统目录或创建另一套数据库。标准安装程序也拒绝安装到会被识别为便携模式的位置。

路径选择优先级：`--data-dir`（或测试/工具的构造参数） → 兼容的 `DARKEYE_DATA_DIR` 环境变量 → exe 同级 `portable.ini` → 系统用户数据目录。环境变量相对值以程序目录解析；正常发布不设置环境变量。便携模式由 exe 同级标记判断，路径覆盖本身不作为便携标记。

启动参数支持 `--参数 目录` 和 `--参数=目录` 两种写法。相对路径以启动时的工作目录为基准，参数值缺失或为空时程序会终止启动。用户设置保存在数据目录的 `settings.ini`。

应用管理的数据库、配置、图片、备份、JSON、日志、缓存及临时下载目录均基于选定的数据目录。系统网络缓存、操作系统临时文件和安全凭据存储不保证完全没有系统痕迹；WebDAV 凭据目前仍由系统凭据管理器保存，移动设备后可能需要重新登录。

#### 升级与版本切换 { #windows-upgrade }

新便携版本只增加包含 `portable.ini` 的 `app-<新版本>`，保留整个上级 `data`。从新发布包中只复制新版本的程序目录；已有版本的标记不覆盖。直接运行对应版本目录中的 `Darkeye.exe` 即可。

删除不再使用的版本时只删除对应 `app-<版本>`；备份时复制 `data`、知识库以及各版本的 `portable.ini`，完整离线备份可复制整个 `DarkEye` 目录。

不要同时启动两个版本访问同一数据目录。程序目录可回退并不代表数据库可以降级；新版本迁移数据库前应备份，旧版是否能读取新数据库取决于数据库兼容性。

标准模式和便携模式共用 `-update.tar.zst` 程序更新包，原目录递归覆盖，包外文件保留；不修改已有 `portable.ini` 或用户数据。自动更新使用随包部署的 `updater.exe`，从系统临时目录启动，不再调用旧的 `DarkEyeUpdater.exe`。首次分发的便携完整包和安装程序不作为自动更新包。发布步骤见[自动更新发布](#auto-update-release)。

#### 数据内部路径规则 { #windows-data-paths }

新配置包含 `Paths/Version=2`。`Paths/Database=public/public.db` 等相对路径从数据目录解析；绝对路径保持原样。旧配置第一次启动时去掉旧的 `data/` 前缀，其他自定义相对路径转换成原程序目录下的绝对路径。迁移只调整配置，不移动外部文件。

#### 从旧便携目录迁移 { #windows-portable-migration }

退出旧程序并备份数据，将旧程序目录下的 `data/` 整体复制到 `DarkEye/data/`。

旧版若在 exe 同级的 `avwiki/` 保存过修改，将该目录复制到 `DarkEye/data/avwiki/`；也可继续使用原目录，通过 `--avwiki-dir` 显式指定。

确认新版本 exe 同级的 `portable.ini` 指向 `../data`，再启动新版本。

如果旧配置包含依赖旧程序目录的自定义相对路径，应在迁移前改为绝对路径，或迁移后重新配置。新版本的相对路径都应基于共享数据目录。

## 初始人物资料发布 { #people-seed-release }

初始人物资料由桌面客户端按需从 Cloudflare R2 下载。它独立于程序安装包和自动更新，`config/people-seed/` 仅用于准备发布产物。更新人物名单或头像可以单独发布，无需重新构建应用。以下命令均从仓库根目录执行，使用 Python 3.10 或更高版本。

### 从公库导出 { #people-seed-export }

1. 编辑 `tools/export_init_people.py` 顶部的 `ACTRESS_JP_NAMES` 和 `ACTOR_JP_NAMES`，填写公库已收录的日文主名或艺名。每个名字必须能唯一定位一人，至少填写一组中的一个名字。
2. 运行导出。脚本默认以只读方式读取仓库下的 `data/public/public.db`，头像默认从该库同级的 `actressimages/` 和 `actorimages/` 读取。如果公库在其他位置，用 `--source` 指定；头像目录可分别用 `--actress-images` 和 `--actor-images` 覆盖。

    ```bash
    python3 tools/export_init_people.py
    # 从另一个公库导出
    python3 tools/export_init_people.py --source /path/to/public.db
    ```

3. 检查输出和警告。默认输出目录 `config/people-seed/` 包含 `Init-people.sql`、`actressimages/` 和 `actorimages/`。导出包含所选人物的记录、姓名和可读取的本地头像。缺失的本地头像会产生警告，对应图片字段留空。脚本会用当前公库初始化 SQL 验证导出的 SQL。

### 生成 ZIP 和发布清单 { #people-seed-build }

```bash
python3 tools/publish_people_seed.py
```

脚本读取 `config/people-seed/`，校验 SQL 和引用头像，写入 `out/people-seed/`。如果导出时用了 `--output`，打包时用 `--source` 指向该目录。打包输出目录也可以用打包脚本的 `--output` 指定。

| 文件 | 内容 |
| --- | --- |
| `people-seed-<sha256>.zip` | `Init-people.sql` 和 SQL 引用的头像。文件名中的 SHA-256 来自整个 ZIP。 |
| `latest.json` | `schema`、`archive`、`size` 和 `sha256`，分别记录公库结构版本、ZIP 文件名、字节数和校验值。 |

目录中如果保留了多个旧 ZIP，以本次 `latest.json` 的 `archive` 字段为准，发布时保留原文件名。当前公库结构版本为 `3`，对应 R2 对象前缀 `data/people-seed/v3/`。这个版本来自公库结构，和应用发布版本独立。公库结构升级时应按新结构重新验证导出、更新发布脚本的 `PUBLIC_SCHEMA`，并向新版本前缀发布。

### 在 Cloudflare 控制台手动上传 { #people-seed-upload }

1. 打开 Cloudflare 控制台 → **R2 Object Storage** → Darkeye 发布使用的 bucket，进入 `data/people-seed/v3/`。如果前缀尚未建立，用 **Create folder** 逐级建好，再在 `v3` 目录下点 **Upload**。bucket 的自定义域名或 Worker 需要把相同路径映射到 `https://darkeye.win/`。 [Cloudflare R2 控制台上传说明](https://developers.cloudflare.com/r2/objects/upload-objects/#upload-via-dashboard)
2. 先上传 `latest.json` 中 `archive` 指定的 ZIP。确认 `https://darkeye.win/data/people-seed/v3/<ZIP 文件名>` 可以直接下载，避免客户端读到清单时 ZIP 还不可用。
3. 再上传本次的 `latest.json`，替换同一路径上的旧清单。为 `latest.json` 禁用边缘缓存或清除旧缓存。如果可以设置对象的 `Cache-Control`，清单使用 `no-cache, max-age=0, must-revalidate`，带哈希的 ZIP 使用 `public, max-age=31536000, immutable`。
4. 打开公开清单，核对其中的 `archive`、`size` 和 `sha256` 与本地这次产物一致。 [初始人物资料公开清单](https://darkeye.win/data/people-seed/v3/latest.json)

### 用脚本上传到 R2 { #people-seed-script-upload }

在运行脚本的 Python 环境中安装 `boto3`，并设置 `R2_ENDPOINT_URL`、`R2_BUCKET`、`AWS_ACCESS_KEY_ID` 和 `AWS_SECRET_ACCESS_KEY`。endpoint 使用 R2 控制台提供的 S3 API 地址，访问密钥需要目标 bucket 的对象写入权限。

```bash
python3 -m pip install boto3
python3 tools/publish_people_seed.py --publish
```

`--publish` 会先在本地重新打包，再按 **ZIP → 清单** 的顺序上传，并设置对应的内容类型和缓存策略。人物资料通过上述手动或脚本流程发布，`Native Release` 工作流发布的是程序安装包和更新包。

### 客户端下载、导入与验收 { #people-seed-verification }

1. 用 `--data-dir` 指定一个新的空目录启动桌面程序。首次创建公库且男优和女优表均为空时，程序会以繁体中文询问是否下载初始人物资料。如果选择「從空白開始」，之后可在人物页点击「下载初始人物资料」。该入口在两类人物均为空时可见。
2. 客户端按公库结构版本读取 `https://darkeye.win/data/people-seed/v<结构版本>/latest.json`，校验清单和 ZIP 的大小、SHA-256，再解压到临时目录并核对头像哈希。
3. 导入在确认人物库仍为空后执行数据库事务，写入人物与姓名记录，并将头像复制到当前数据目录配置的头像路径。默认公库为 `public/public.db`，默认头像目录为 `public/actressimages/` 和 `public/actorimages/`。导入失败会回滚数据库，并清理本次新写入的头像。通过人物页导入成功时，变更通知会刷新已打开的人物列表。
4. 验收时分别打开男优页和女优页，核对所选人物、姓名及头像，重启后确认资料仍可读取。已有任一类人物时，检查下载入口已隐藏。如果客户端报错，先检查公开清单是否仍为旧缓存、`archive` 是否能直接下载，以及清单的结构版本、大小和 SHA-256 是否匹配。

## MCP 本地桥与只读 Tag 查询 { #mcp-development }

P0 的 MCP 只读 Tag 工作流由三部分组成：`darkeye-mcp` stdio 控制台程序（`apps/mcp`）、轻量 Qt Core/Network IPC 库 `darkeye::mcp`（`libs/bridge`）以及 GUI 进程中的 `McpTagController` 与只读 `TagQueryRepository`。helper 不链接数据库、不启动 GUI，默认 MCP 服务关闭，必须在 GUI 设置页 **MCP 本地服务** 中显式启用。

- 构建 helper：`cmake --build --preset <原生测试预设> --target darkeye-mcp`。开发构建会把 helper 复制到主程序旁；安装/打包时 Windows 位于 `Darkeye.exe` 同级，macOS 位于 `Darkeye.app/Contents/MacOS/darkeye-mcp`。
- 测试：新增 `darkeye_mcp_stdio_tests`、`darkeye_mcp_ipc_tests`、`darkeye_mcp_tag_query_tests`，并保留 `darkeye_local_api_tests` 回归。macOS arm64 可执行：

  ```bash
  ctest --test-dir build/macos-arm64-debug-tests --output-on-failure -R 'mcp|local_api|public_repository'
  ```

- 所有测试使用隔离临时数据库；不要用真实收藏做外部模型测试。
- 客户端配置、stdin/stdout 帧限制、认证令牌、权限、错误码、隐私说明、含空格路径和便携/多库端点选择见 [DarkEye MCP（P0）](../mcp-tag.md)。

## 自动更新发布 { #auto-update-release }

- 更新包统一直接上传到 `https://darkeye.win/releases/`，不创建版本号子目录；文件名保留版本号，例如 `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`。

- 各原生平台构建独立更新器，将本平台产物放入 `resources/updater.exe`（Windows）或 `resources/updater`（macOS）。构建和安装会将它部署到主程序旁。
- 打包前按下文使用 `uv` 安装压缩依赖 `zstandard`。
- `tools/package.py` 额外生成 `Darkeye-版本-平台-架构-update.tar.zst`和包含 SHA-256 的 `latest.json`。Windows 更新 tar.zst 无包装目录；macOS 更新包只包含顶层 `Darkeye.app/`，整份替换应用并清理旧文件。更新包只包含程序，不包含数据或便携配置；包内保留原有相对符号链接和可执行权限，不重复存储链接目标；更新器在解包完成后恢复安全的内部链接；外部链接、循环链接和空包会拒绝生成。tar.zst 通过完整性校验后才替换正式产物，JSON 中的 SHA-256 自动从最终包体计算；安装和便携模式共用它。不要将首次分发的便携包、系统安装包用作更新包。
- 默认更新地址模板由 `apps/desktop/app_config.h` 定义。`{target}` 根据当前应用构建目标替换为 `windows-x64` 或 `macos-arm64`。随包发布的 `config/update.ini` 可填写 `LatestJsonUrl` 以覆盖默认值。
- 每个平台的清单独立发布，结构为 `latestVersion`、`releaseNotes`、`packages`；`packages` 以目标名为键，每个条目必须有 HTTPS `url` 和真实 `sha256`。发布前填写更新说明，并核对生成的下载地址。
- 先上传版本化更新 tar.zst，确认可下载后，再将生成的 `latest.json` 上传到对应目标目录（不同平台的本地产物也应分目录保存）。不同平台可停留在不同版本。
- Windows 更新根目录为 exe 所在目录，Mac 为 `.app` 根目录（从包内 `Darkeye.app/` 取出完整应用内容替换）；更新器先复制到系统临时目录运行，日志为该临时目录内的 `update.log`。
- 包内文件递归覆盖，包外已有文件保留，`data` 和顶层 `portable.ini` 显式保护。重启时带回原来的数据、配置和知识库路径。
- 程序目录必须可写；系统管理的只读安装位置需通过系统安装程序或包管理器更新。应用不自动提权。

## GitHub Actions 发布 { #native-release }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`) 在 Windows x64 和 macOS arm64 原生环境完成构建、测试和打包。手动运行时，默认只保留 Actions artifacts。勾选 `publish` 或推送 `v*` 标签会进入正式发布流程。

| 产物 | 去向 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
| `*-setup.exe` / `*-setup.dmg` | 同一个 GitHub Release |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

平台分别为 `windows-x64` 和 `macos-arm64`，各自的清单不会覆盖对方。

### 仓库配置 { #release-configuration }

在 GitHub 仓库 Settings → Secrets and variables → Actions 添加：

- Secret `R2_ENDPOINT_URL`：`https://<ACCOUNT_ID>.r2.cloudflarestorage.com`（以 R2 控制台提供的 S3 API endpoint 为准）。
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`：对应的 Secret Access Key。
- Variable `R2_BUCKET`：目标 bucket 名称。

R2 凭证需要目标 bucket 的对象读写权限。GitHub 使用工作流自带的 `GITHUB_TOKEN`，发布 job 已声明 `contents: write`。

将 R2 bucket 通过自定义域名或已有 Worker 映射到 `https://darkeye.win/`，保持上述对象路径原样可公开访问。现有客户端读取 `https://darkeye.win/updates/stable/{target}/latest.json`，清单内下载地址为 `https://darkeye.win/releases/<文件名>`。上传到 R2 本身不会配置域名或 Worker。为 `latest.json` 禁用边缘缓存，避免旧缓存延迟更新。

### 触发 { #release-trigger }

- 手动 Run workflow：勾选 `publish` 才会对外发布；不勾选时只构建并保存 Actions artifacts。
- 推送 `v*` 标签：自动构建并发布，标签必须与 `CMakeLists.txt` 的版本完全一致，例如 `v1.2.5`。
- 手动发布会使用项目版本创建标签，指向本次构建的 commit。

先校验两个平台全部文件、更新地址和 SHA256，再上传两个平台共四个发行文件到 GitHub 草稿 Release。两个更新包均上传完成后，才更新各平台清单，最后公开 GitHub Release。失败时草稿保留，可重试；已经公开的同版本 Release 会被拒绝覆盖。两个平台的 R2 清单无法跨对象原子更新，部分失败时可重试工作流。

本地检查下载后的 artifacts（保留 `Darkeye-windows-x64/` 和 `Darkeye-macos-arm64/` 两个子目录）：

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

参考：[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。

本地工具回归测试可运行 `uv run python tools/test_packaging.py`。发布前分别检查两个平台的原生构建和测试结果，并在干净环境启动下载的产物。
