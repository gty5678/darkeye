# C++ / Qt 開發、構建與除錯 { #c-qt }

本倉庫使用 C++ / Qt、CMake、Ninja 和 vcpkg manifest 模式。本文主要介紹 Windows / MSVC 的本地開發流程；macOS 見 [macOS arm64 編譯與打包](macos-packaging.md)，釋出規則見[雙平臺構建與釋出](cross-platform-packaging.md)。

## Windows x64 開發環境 { #windows-x64 }

### 1. 安裝 Git、VS Code 和 uv { #1-gitvs-code-uv }

在 PowerShell 中執行以下命令。有已安裝的工具時，可跳過對應命令。
也可以使用官方安裝說明。[Git for Windows](https://git-scm.com/install/windows)、[VS Code](https://code.visualstudio.com/docs/setup/windows)、[uv](https://docs.astral.sh/uv/getting-started/installation/)

```powershell
winget install --id Git.Git --exact --source winget
winget install --id Microsoft.VisualStudioCode --exact --source winget
winget install --id astral-sh.uv --exact --source winget
```

安裝後重新開啟 PowerShell，讓終端讀取更新後的 `PATH`。專案構建指令碼需要 Python 3.9 或更高版本。
已有合適版本時，uv 可以直接使用。否則可執行 `uv python install 3.12` 安裝 Python。

```powershell
git --version
uv --version
uv run python --version
code --install-extension ms-vscode.cpptools
```

構建指令碼優先使用 PowerShell 7（`pwsh`），也支援 Windows 自帶的 Windows PowerShell。
如需安裝 PowerShell 7，執行 `winget install --id Microsoft.PowerShell --exact --source winget`。[PowerShell 安裝說明](https://learn.microsoft.com/zh-cn/powershell/scripting/install/install-powershell-on-windows)

### 2. 安裝 MSVC、Windows SDK、CMake 和 Ninja { #2-msvcwindows-sdkcmake-ninja }

下載並執行 Visual Studio Build Tools 2022 安裝器。已經安裝 Visual Studio 2022 的讀者，可以開啟 **Visual Studio Installer**，對現有例項選擇 **修改**。
日常編輯和除錯使用 VS Code，編譯使用這裡安裝的工具鏈。[下載 Build Tools 2022](https://aka.ms/vs/17/release/vs_buildtools.exe)、[VS 2022 安裝元件說明](https://learn.microsoft.com/zh-cn/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022)

1. 在 **工作負載** 中勾選 **使用 C++ 的桌面開發**。
2. 在 **安裝詳細資訊** 或 **單個元件** 中確認已選中以下元件。

    - **MSVC v143 - VS 2022 C++ x64/x86 生成工具（最新）**
    - **Windows 11 SDK**，也可使用已安裝的 Windows 10 SDK
    - **適用於 Windows 的 C++ CMake 工具**，隨元件安裝 CMake 和 Ninja
    - **vcpkg 包管理器**

3. 完成安裝後，從開始選單開啟 **Developer PowerShell for VS 2022**。如果快捷方式啟動的是 x86 環境，執行以下命令切換到 x64，然後檢查工具。[開發者終端說明](https://learn.microsoft.com/zh-cn/visualstudio/ide/reference/command-prompt-powershell?view=vs-2022)

```powershell
Enter-VsDevShell -VsInstallPath $env:VSINSTALLDIR -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSCMD_ARG_TGT_ARCH   # 应显示 x64
Get-Command cl.exe, rc.exe
cmake --version          # 3.25 或更高版本
ninja --version
```

如果缺少 CMake 或 Ninja，先在 Installer 中確認 CMake 工具元件已安裝。如需單獨安裝 CMake，
可下載 3.25 或更高版本的 3.x Windows x64 MSI，安裝時勾選新增到 `PATH`。Ninja 可執行
`winget install --id Ninja-build.Ninja --exact --source winget` 安裝。重新開啟終端後檢查版本。[CMake 下載](https://cmake.org/files/)、[Ninja 下載](https://github.com/ninja-build/ninja/releases)

### 3. 安裝 Qt 6.12.0 { #3-qt-6120 }

1. 執行 Windows x64 版 Qt Online Installer，登入 Qt Account 後選擇 **自定義安裝**，安裝目錄填寫 `C:\Qt`。[Qt 線上安裝說明](https://doc.qt.io/qt-6/qt-online-installation.html)
2. 展開 **Qt 6.12.0**，勾選 **MSVC 2022 64-bit**，並在附加庫中選擇 **Qt HTTP Server**、**Qt WebSockets** 和 **Qt Shader Tools**。
   已有 Qt 安裝時，可以透過 Qt Maintenance Tool 新增這些元件。
3. 確認 `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake` 存在。

在開發者 PowerShell 中設定 `Qt6_DIR`，使它指向本機包含 `Qt6Config.cmake` 的目錄。CMake 預設和 `tools/build.py` 都可以讀取該變數。

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

如果從開始選單啟動 VS Code，請設定同名的 Windows 使用者環境變數，再完全退出並重新開啟 VS Code。手動配置時也可用 `-DQt6_DIR=...` 指定目錄。若已有構建目錄快取了舊的 Qt 路徑，更換 Qt 安裝後可用該引數更新快取。

### 4. 配置 vcpkg { #4-vcpkg }

安裝了 **vcpkg 包管理器** 元件後，`tools/build.py` 和 VS Code 啟動任務會預設使用 Visual Studio 安裝目錄下的 `VC\vcpkg`。
專案透過倉庫根目錄的 `vcpkg.json` 宣告依賴，首次 CMake 配置時會自動下載和構建。[vcpkg manifest 模式](https://learn.microsoft.com/zh-cn/vcpkg/consume/manifest-mode)

如需單獨安裝或管理 vcpkg，可在普通 PowerShell 中執行：

```powershell
git clone https://github.com/microsoft/vcpkg.git C:/src/vcpkg
& 'C:\src\vcpkg\bootstrap-vcpkg.bat'
$env:VCPKG_ROOT = 'C:\src\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" version
```

`$env:VCPKG_ROOT` 對當前終端生效。要讓從開始選單開啟的 VS Code 也使用獨立安裝的 vcpkg，在 Windows 的 **編輯帳戶的環境變數** 中新增使用者變數 `VCPKG_ROOT`，值填 `C:\src\vcpkg`，再重啟 VS Code 和終端。
手動使用 CMake 時，在開發者終端檢查 `Test-Path "$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`。如果使用 Visual Studio 自帶的 vcpkg，而變數尚未設定，可執行 `$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'`。

如果 vcpkg 下載原始碼或工具較慢，可以在當前終端透過 `X_VCPKG_ASSET_SOURCES` 配置可訪問的資產快取。[資產快取配置](https://learn.microsoft.com/zh-cn/vcpkg/users/assetcaching)

## CMake 預設 { #cmake }

根目錄的 `CMakePresets.json` 已定義下列預設：

| 用途 | 配置預設 | 構建預設 |
| --- | --- | --- |
| 日常 Debug 構建 | `windows-msvc-debug` | `debug` |
| Debug 構建並啟用測試 | `windows-msvc-debug-tests` | `debug-tests` |
| Release 構建 | `windows-msvc-release` | `release` |
| Release 構建並啟用測試 | `windows-msvc-release-tests` | `release-tests` |

首次配置時，vcpkg 會下載並構建 `vcpkg.json` 中鎖定的依賴，耗時會比後續配置更長。
如果 vcpkg 使用淺克隆，缺少鎖定基線時先補取該提交（無需切換分支）：

```powershell
$VcpkgBaseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
git -C $env:VCPKG_ROOT fetch --depth=1 origin $VcpkgBaseline
```

若 vcpkg 的構建工具下載失敗，可在當前終端臨時使用已經安裝的系統工具：

```powershell
$env:VCPKG_FORCE_SYSTEM_BINARIES = "1"
uv run python tools/build.py --config Debug --target Darkeye
```

此方式需要系統已有可用的 CMake、Ninja、Git 等工具；Windows 構建指令碼會把 VS 自帶工具加入環境。

構建目錄位於 `build/windows-msvc-*`；不要把生成檔案提交到 Git。

## 命令列構建與執行 { #_1 }

在倉庫根目錄開啟 PowerShell，執行與 VS Code 除錯前任務相同的構建命令。首次配置會下載依賴，後續構建會複用已有產物。

```powershell
uv run python tools/build.py --config Debug --target Darkeye
.\tools\run.ps1 -Configuration Debug
```

Debug 可執行檔案位於 `build/windows-msvc-debug/Darkeye.exe`，Release 位於 `build/windows-msvc-release/Darkeye.exe`。
構建時 CMake 會呼叫 `windeployqt`，執行指令碼會把倉庫的 `config/`、`avwiki/` 和 `data/` 傳給程式。
已有 Python 3.9 或更高版本並且 `python` 在 `PATH` 中時，也可以直接執行 `python tools/build.py`。

```powershell
uv run python tools/build.py --config Release --target Darkeye
uv run python tools/build.py --config Debug --test
uv run python tools/build.py --config Debug --dry-run
```

Windows 下指令碼自動查詢 Visual Studio、載入 x64 MSVC / Windows SDK 環境，
並使用上面的 CMake 預設。macOS 下使用 PATH 中的 CMake，構建目錄為
`build/<系统>-<配置>`；需自行安裝相應編譯器、Qt 和依賴。macOS arm64 已完成本機編譯與 ZIP/PKG 打包驗證，依賴清單、環境配置、編譯執行命令和本機快捷操作見 [macOS 安裝依賴、編譯、執行與打包](macos-packaging.md)。正式支援範圍為 Windows x64 和 macOS ARM64，不提供 Linux 版本。

Windows 安裝版和便攜版統一透過打包指令碼生成：

```powershell
uv run python tools/package.py                     # 构建并生成安装 exe 和便携 7z
uv run python tools/package.py --format portable   # 仅便携版
uv run python tools/package.py --format installer  # 仅安装版
uv run python tools/package.py --skip-build        # 使用现有 Release 构建重新打包
```

打包額外需要 7-Zip 和 Inno Setup（只生成一種時只需對應工具）。預設使用 `release` 增量構建，
輸出 `out/Darkeye-<版本>-windows-x64-portable.7z` 和 `out/Darkeye-<版本>-windows-x64-setup.exe`。
全量重建使用 `--clean`。環境配置、完整操作步驟、目錄佈局和安裝規則見
[Windows 安裝版與便攜版生成方法](windows-packaging.md#windows-packaging)。

如需繞過構建指令碼直接呼叫 CMake，在 x64 Developer PowerShell 中確認 `VCPKG_ROOT` 後，從倉庫根目錄執行：

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset debug --target Darkeye
& .\tools\run.ps1 -Configuration Debug
```

如需構建和執行測試，改用測試預設：

```powershell
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

`ctest --preset debug-tests` 會在測試失敗時輸出失敗資訊。也可用 `ctest --test-dir build/windows-msvc-debug-tests --output-on-failure`
執行同一套測試。

## VS Code 除錯 { #vs-code }

用 VS Code 開啟包含 `CMakePresets.json` 和 `.vscode/` 的倉庫根目錄。確認已安裝 Microsoft 的 C/C++ 擴充套件（`ms-vscode.cpptools`），並可在 VS Code 的終端中執行 `uv --version`。
在 **執行和除錯** 下拉框選擇 **Darkeye MSVC Debug** 或 **Darkeye MSVC Release**，按 `F5` 開始除錯，或按 `Ctrl+F5` 直接執行。
啟動任務會初始化 x64 MSVC 環境、配置對應預設並增量構建 Darkeye。構建指令碼預設使用 Visual Studio 自帶的 vcpkg，也支援透過 `VCPKG_ROOT` 指定安裝位置。程式透過啟動引數使用專案根目錄的 `config/`、`avwiki/` 和 `data/`。
Release 保留編譯最佳化並生成 PDB，部分變數可能被最佳化掉，單步順序也可能與原始碼不同。

## 安裝目錄與釋出構建 { #_2 }

在 Visual Studio 的 x64 Developer PowerShell 中執行以下命令。Qt 部署工具使用該環境查詢 Windows SDK 中的 Direct3D 元件和 MSVC 執行庫。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

四個預設的安裝目錄分別為 `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`。Install 只部署程式、執行依賴以及必要的 `config/` 和 `avwiki/`，不復制開發資料，也不生成 `data`、`seed-data` 或 `portable.ini`。對外發布安裝包或便攜包使用 `tools/package.py`。

安裝步驟會複製程式、只讀 `config/`、初始 `avwiki/`、Qt 執行時和所需的 vcpkg DLL。交付前請在未安裝開發環境的 Windows
機器上驗證 `Darkeye.exe` 能否直接啟動。

## 常見問題 { #_3 }

### 找不到 cl.exe、CMake 或 Ninja { #clexecmake-ninja }

手動執行 CMake 命令時，請使用 x64 Developer PowerShell。若該終端仍找不到工具，回到 Visual Studio Installer 檢查 MSVC x64/x86 和 C++ CMake 工具元件。若 VS Code 啟動任務報找不到 `uv`，重新開啟 VS Code 並執行 `Get-Command uv` 檢查路徑。

### CMake 找不到 Qt6 { #cmake-qt6 }

確認 `Qt6_DIR` 指向類似
`C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6` 的目錄，而不是 Qt 安裝根目錄；然後刪除 CMake 快取並重新配置。

### vcpkg 工具鏈或依賴找不到 { #vcpkg }

確認 `VCPKG_ROOT` 是 vcpkg 根目錄，其中包含 `scripts/buildsystems/vcpkg.cmake`。不要用全域性安裝的包替代 manifest
依賴；`vcpkg.json` 的 baseline 應隨依賴更新一併提交。

### 程式啟動時缺少 Qt DLL 或外掛 { #qt-dll }

先重新執行對應的 `cmake --build --preset ...`。預設構建會在可執行檔案旁執行 `windeployqt`；如果關閉了
`DARKEYE_DEPLOY_QT_RUNTIME`，需自行部署 Qt runtime，或改用 `cmake --install` 生成安裝目錄。

# webdav測試 { #webdav }

```
winget install Rclone.Rclone
```

```
mkdir D:\webdav-test
```

```
rclone serve webdav D:\webdav-test --addr 127.0.0.1:8090 --user test --pass 123456
```
