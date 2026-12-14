# 開發、建置與發布

Darkeye 使用 C++20、Qt、CMake、Ninja 和 vcpkg manifest 模式。依平台準備開發環境，完成建置與測試後，再產生發行套件和更新套件。

## 支援範圍 { #supported-platforms }

正式支援 Windows x64 和 macOS ARM64；不提供 Linux 構建、安裝包或自動更新。

- Qt **6.12.0 或更新的 Qt 6**；C++20、CMake 3.25+、Ninja、Python 3.9+。
- Windows x64：MSVC 2022；便攜 `.7z` 和 Inno Setup `.exe`。
- macOS **arm64**：Xcode 16+，macOS 14.4+；便攜 `.zip` 和安裝 `.dmg`。不生成 Intel 版本。

Qt 的最低執行系統隨實際使用的 Qt kit 確定。使用更新版本時需重新核對其系統要求。
本專案使用 Qt 私有 API，因此每個釋出包必須攜帶構建時對應的 Qt 執行庫，不可混裝其他 Qt 版本。

參考：[Qt 支援平臺](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake 部署](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## Windows x64 開發環境 { #windows-x64 }

### 安裝 Git、VS Code 和 uv { #windows-tools }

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

### 安裝 MSVC、Windows SDK、CMake 和 Ninja { #windows-msvc }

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

### 安裝 Qt 6.12.0 { #windows-qt }

1. 執行 Windows x64 版 Qt Online Installer，登入 Qt Account 後選擇 **自定義安裝**，安裝目錄填寫 `C:\Qt`。[Qt 線上安裝說明](https://doc.qt.io/qt-6/qt-online-installation.html)
2. 展開 **Qt 6.12.0**，勾選 **MSVC 2022 64-bit**，並在附加庫中選擇 **Qt HTTP Server**、**Qt WebSockets** 和 **Qt Shader Tools**。
   已有 Qt 安裝時，可以透過 Qt Maintenance Tool 新增這些元件。
3. 確認 `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake` 存在。

在開發者 PowerShell 中設定 `Qt6_DIR`，使它指向本機包含 `Qt6Config.cmake` 的目錄。CMake 預設和 `tools/build.py` 都可以讀取該變數。

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

如果從開始選單啟動 VS Code，請設定同名的 Windows 使用者環境變數，再完全退出並重新開啟 VS Code。手動配置時也可用 `-DQt6_DIR=...` 指定目錄。若已有構建目錄快取了舊的 Qt 路徑，更換 Qt 安裝後可用該引數更新快取。

### 配置 vcpkg { #windows-vcpkg }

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

### CMake 預設 { #cmake }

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

### 命令列構建與執行 { #windows-build }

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

啟用測試後，可使用下列命令檢查模組相依性與桌面執行階段。新增正式模組時，請同步更新 `tests/support/Architecture.cmake` 的模組清單。測試會檢查 CMake 連結屬性、通用元件引用的業務標頭與 UI 的直接 SQL 入口。

```powershell
ctest --preset debug-tests -R "darkeye_(architecture|desktop_runtime)_tests"
```

### VS Code 除錯 { #vs-code }

用 VS Code 開啟包含 `CMakePresets.json` 和 `.vscode/` 的倉庫根目錄。確認已安裝 Microsoft 的 C/C++ 擴充套件（`ms-vscode.cpptools`），並可在 VS Code 的終端中執行 `uv --version`。
在 **執行和除錯** 下拉框選擇 **Darkeye MSVC Debug** 或 **Darkeye MSVC Release**，按 `F5` 開始除錯，或按 `Ctrl+F5` 直接執行。
啟動任務會初始化 x64 MSVC 環境、配置對應預設並增量構建 Darkeye。構建指令碼預設使用 Visual Studio 自帶的 vcpkg，也支援透過 `VCPKG_ROOT` 指定安裝位置。程式透過啟動引數使用專案根目錄的 `config/`、`avwiki/` 和 `data/`。
Release 保留編譯最佳化並生成 PDB，部分變數可能被最佳化掉，單步順序也可能與原始碼不同。

### 安裝目錄與釋出構建 { #windows-cmake-install }

在 Visual Studio 的 x64 Developer PowerShell 中執行以下命令。Qt 部署工具使用該環境查詢 Windows SDK 中的 Direct3D 元件和 MSVC 執行庫。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

四個預設的安裝目錄分別為 `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`。Install 只部署程式、執行依賴以及必要的 `config/` 和 `avwiki/`，不復制開發資料，也不生成 `data`、`seed-data` 或 `portable.ini`。對外發布安裝包或便攜包使用 `tools/package.py`。

安裝步驟會複製程式、只讀 `config/`、初始 `avwiki/`、Qt 執行時和所需的 vcpkg DLL。交付前請在未安裝開發環境的 Windows
機器上驗證 `Darkeye.exe` 能否直接啟動。

### Windows 常見問題 { #windows-troubleshooting }

#### 找不到 cl.exe、CMake 或 Ninja { #clexecmake-ninja }

手動執行 CMake 命令時，請使用 x64 Developer PowerShell。若該終端仍找不到工具，回到 Visual Studio Installer 檢查 MSVC x64/x86 和 C++ CMake 工具元件。若 VS Code 啟動任務報找不到 `uv`，重新開啟 VS Code 並執行 `Get-Command uv` 檢查路徑。

#### CMake 找不到 Qt6 { #cmake-qt6 }

確認 `Qt6_DIR` 指向類似
`C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6` 的目錄，而不是 Qt 安裝根目錄；然後刪除 CMake 快取並重新配置。

#### vcpkg 工具鏈或依賴找不到 { #vcpkg }

確認 `VCPKG_ROOT` 是 vcpkg 根目錄，其中包含 `scripts/buildsystems/vcpkg.cmake`。不要用全域性安裝的包替代 manifest
依賴；`vcpkg.json` 的 baseline 應隨依賴更新一併提交。

#### 程式啟動時缺少 Qt DLL 或外掛 { #qt-dll }

先重新執行對應的 `cmake --build --preset ...`。預設構建會在可執行檔案旁執行 `windeployqt`；如果關閉了
`DARKEYE_DEPLOY_QT_RUNTIME`，需自行部署 Qt runtime，或改用 `cmake --install` 生成安裝目錄。

## macOS arm64 開發 { #macos-arm64 }

### 確認系統和工具鏈 { #macos-tools }

| 專案 | 要求 |
| --- | --- |
| CPU | Apple Silicon，終端和 Python 均原生執行於 arm64 |
| 應用最低執行系統 | 當前預設為 macOS 14.4 |
| 構建工具鏈 | Apple Clang 和 macOS SDK（本次使用 Command Line Tools）；也可使用完整 Xcode |
| Qt | 6.12.0 或更新的 Qt 6，macOS Desktop kit 必須含 arm64 |
| 構建工具 | CMake 3.25–3.x、Ninja、Python 3.9+、Git |
| 依賴管理 | vcpkg，目標 triplet 為 arm64-osx |
| 打包工具 | ditto、codesign、lipo、hdiutil，由系統及開發工具提供 |

先檢查架構：

```sh
uname -m
uv run python -c 'import platform; print(platform.machine())'
```

兩條命令均應顯示 `arm64`。不要使用 Rosetta 下的 x86_64 終端或 Python；本專案不生成 Intel 包。

先安裝 Apple Command Line Tools，彈窗中完成安裝後檢查：

```sh
xcode-select --install
xcode-select -p
xcrun clang++ --version
xcrun --show-sdk-path
```

已經安裝時，無需重複安裝。此次原生編譯使用 `/Library/Developer/CommandLineTools` 工具鏈。若選擇安裝完整 Xcode，完成首次啟動初始化，並選擇其工具鏈：

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
sudo xcodebuild -runFirstLaunch
xcode-select -p
xcrun clang++ --version
```

如果 Xcode 安裝在別處，替換第一條命令的路徑。構建機系統要求與應用最低執行系統是兩回事，部署目標 14.4 不代表所有版本的 Xcode 都能安裝在 14.4 上。[Qt 支援平臺](https://doc.qt.io/qt-6/supported-platforms.html)

已安裝 Homebrew 時，可以用它準備通用工具：

```sh
brew install ninja uv git pkg-config
ninja --version
uv run python --version
git --version
pkg-config --version
```

Homebrew 安裝與支援系統要求見[官方說明](https://docs.brew.sh/Installation)。若當前系統不在其支援範圍內，可分別從 CMake、uv 等工具的官方渠道安裝。Python 指令碼統一透過 uv 執行。無需透過 Homebrew 安裝 Qt；以下步驟使用明確版本的 Qt kit。

另需安裝 CMake 3.25–3.x：可在 Qt 安裝器的 Tools 中選擇 CMake（本次使用 3.30.5），或自行安裝 CMake 3.x。當前 vcpkg baseline 包含舊版 Brotli，其 CMake 最低版本宣告不相容 CMake 4，因此不要直接使用 Homebrew 預設安裝的 CMake 4。Qt 附帶的 CMake 安裝在預設位置時，先將它加入 PATH，再執行依賴安裝和後續構建：

```sh
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
cmake --version
```

### 安裝 Qt { #macos-qt }

透過 [Qt Online Installer](https://www.qt.io/download-qt-installer-oss) 安裝 **Qt 6.12.0 的 macOS Desktop kit**，或更新的相容 Qt 6 版本。應包含：

- Qt Core、Gui、Widgets、Network、Sql、Test 等基礎模組。
- Qt Gui/Core 對應版本的私有開發標頭檔案；專案使用 Qt 私有 API。
- Qt HttpServer、WebSockets、Svg、ShaderTools 模組及構建工具。

這些模組必須來自同一套 Qt 安裝。當前專案不要求為了編譯主程式而額外安裝 Quick3D。若使用官方通用 macOS kit，庫同時包含 Intel/arm64 切片也可以；本專案只編譯 arm64 主程式。

假設安裝目錄為 `$HOME/Qt/6.12.0/macos`：

```sh
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
test -f "$Qt6_DIR/Qt6Config.cmake"
```

最後一條命令應成功退出。安裝位置可能不同，請根據實際存在的 `Qt6Config.cmake` 設定變數，不要照搬 Windows 的 Qt 路徑。

### 獲取原始碼和配置 vcpkg { #macos-vcpkg }

如果已有原始碼，進入現有倉庫即可。新機器可以執行：

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye.git
cd darkeye
```

原始碼需要包含最新的 macOS 預設與打包指令碼。已有倉庫請確認自己正在使用包含這些改動的版本。

單獨安裝 vcpkg，不要複製 Windows 的 `vcpkg_installed`：

```sh
git clone https://github.com/microsoft/vcpkg.git "$HOME/src/vcpkg"
"$HOME/src/vcpkg/bootstrap-vcpkg.sh"
export VCPKG_ROOT="$HOME/src/vcpkg"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

首次配置時，CMake 根據 `vcpkg.json` 自動構建 FreeType、msdfgen 及其依賴，使用倉庫固定的 baseline。無需手動執行 `vcpkg install`，也不需要用 vcpkg 再安裝一套 Qt。首次構建需聯網。[vcpkg 配置說明](https://learn.microsoft.com/vcpkg/get_started/get-started?pivots=shell-bash)

倉庫的 `arm64-osx` overlay triplet 將依賴的最低系統版本設為 macOS 14.4，與應用預設一致。如使用 `VCPKG_MANIFEST_MODE=OFF` 並遇到依賴庫的最低版本高於 14.4 的連結警告，請使用 `--overlay-triplets=<仓库根目录>/cmake/vcpkg-triplets` 在新的安裝目錄重建依賴，再以 `VCPKG_INSTALLED_DIR` 指向該目錄。

`export` 隻影響當前終端。若需要每次開啟終端自動生效，將以下三行加入自己的 `~/.zshrc`，路徑按實際情況填寫：

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
```

### 編譯 Release 並執行測試 { #macos-build }

先確認位於包含 `CMakeLists.txt` 的專案根目錄。僅編譯：

```sh
uv run python tools/build.py --config Release
```

指令碼自動選擇 `macos-arm64-release` 預設，使用 Ninja 呼叫 Apple Clang。構建目錄為 `build/macos-arm64-release/`，主程式目標是 `Darkeye.app`。可查詢構建出的應用：

```sh
find build/macos-arm64-release -name Darkeye.app -type d
```

構建目錄中的應用用於開發，尚未經過完整發布依賴部署。分發與乾淨機器驗證請使用打包產物。

從終端開啟開發構建：

```sh
open build/macos-arm64-release/apps/desktop/Darkeye.app
```

希望在終端中看到輸出，或指定獨立的開發資料目錄時，直接執行內部可執行檔案：

```sh
./build/macos-arm64-release/apps/desktop/Darkeye.app/Contents/MacOS/Darkeye \
  --config-dir "$PWD/config" \
  --avwiki-dir "$PWD/avwiki" \
  --data-dir "$PWD/data"
```

該命令使用原始碼中的配置與知識庫，並將資料庫等使用者資料寫入專案 `data/`。不傳引數時按應用正常路徑規則選擇資源和使用者資料目錄。Debug 構建使用 `uv run python tools/build.py --config Debug`，執行路徑相應替換為 `build/macos-arm64-debug/apps/desktop/Darkeye.app`。

編譯測試並執行全部 CTest：

```sh
uv run python tools/build.py --config Release --test
```

測試使用獨立目錄 `build/macos-arm64-release-tests/`。介面和 Metal 渲染測試需要正常圖形登入會話，不能用純 SSH/headless 環境的結果替代桌面驗收。系統鑰匙串測試預設會跳過需要顯式啟用的用例；在可使用測試鑰匙串的桌面會話中，可設定 `DARKEYE_TEST_SYSTEM_KEYRING=1` 後單獨驗證。

檢視失敗測試詳情：

```sh
ctest --test-dir build/macos-arm64-release-tests -C Release --output-on-failure
```

也可直接使用 CMake：

```sh
cmake --preset macos-arm64-release -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-release
```

這裡生成的是 Ninja 構建目錄，不是 `.xcodeproj`；Xcode 提供編譯工具鏈。更換 Qt 或編譯器後可使用 `uv run python tools/build.py --config Release --clean` 重建；此操作會清理該預設的構建目錄，使用者資料不應放在那裡。

#### 在 VS Code 中斷點除錯 { #macos-vs-code }

不必安裝完整 Xcode：本機已有的 Command Line Tools 提供 Apple Clang、SDK 和 LLDB。完整 Xcode 只在需要其 IDE 或額外工具時安裝。當前 CMake 預設使用 Ninja，不生成 Xcode 工程。

VS Code 中安裝 CodeLLDB（`vadimcn.vscode-lldb`）用於斷點除錯；可另外安裝 CMake Tools（`ms-vscode.cmake-tools`）管理構建，以及 C/C++（`ms-vscode.cpptools`）提供程式碼導航。

本機工作區已準備 `.vscode/launch.json`、`tasks.json` 和 `extensions.json`。在 VS Code 中開啟整個專案目錄 `darkeye`，在 `apps/desktop/main.cpp` 的 `main()` 內設定斷點，進入“執行和除錯”，選擇 **Darkeye macOS Debug**，按 F5。首次會自動配置、編譯 Debug 主程式，後續為增量構建；然後啟動 `.app/Contents/MacOS/Darkeye` 內部可執行檔案。F10 單步跳過，F11 單步進入，Shift+F5 停止。

手動構建本機 Debug 版本可執行：

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

也可以直接執行 `uv run python tools/build.py --config Debug`。

除錯物件應使用 Debug 構建；Release 最佳化可能導致變數無法檢視、斷點行跳動。無需先打包 ZIP/DMG 才能除錯。若系統首次提示允許開發者工具除錯，請按系統提示授權。

配置參考：[VS Code 的 macOS C++ 開發說明](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDB 啟動配置](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## 使用 uv 安裝打包依賴 { #packaging-dependencies }

構建、測試和打包指令碼統一透過 `uv run python` 執行。先安裝 `uv`，並在專案根目錄準備環境：

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

`uv venv` 建立專案內的 `.venv`；依賴只需在首次打包或依賴變更後安裝。`uv run` 使用該虛擬環境執行指令碼，無需手動啟用環境。

複用已有 Release 構建時：

```sh
uv run python tools/package.py --skip-build
```

也可追加 `--build-dir` 指定構建目錄，或用 `--test` 在構建並測試後打包。`zstandard` 用於產生內建校驗的 `.tar.zst` 更新套件。更新套件的 SHA-256 寫入 `latest.json`，供自動更新驗證。

## 打包參數與產物 { #packaging-options }

在各自原生系統執行：

```sh
uv run python tools/package.py
```

或先構建並測試，再複用已完成的 Release 測試構建：

```sh
# 根据平台选择对应目录：
uv run python tools/package.py --skip-build --build-dir build/windows-msvc-release-tests
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--test` 會在打包前建置並執行 DarkEye 測試及 Mosaic 通訊協定冒煙測試，失敗時停止打包。`--skip-build` 會重用已驗證的 DarkEye 建置結果。兩者無法同時使用。打包時一律從 `apps/mosaic` 獨立建置 Mosaic，並將產生的 `mosaic.exe` 或 `mosaic` 放在 DarkEye 主程式旁。

- `--format portable|installer|both`：預設 both。
- `--destination out/某目录/Darkeye-版本-平台-架构`：隔離釋出暫存目錄與產物。
- 所有清理和輸出限制在專案 `out/` 內；帶有使用者資料的暫存目錄以及指向外部的連結不會被自動刪除。
- 版本號取自頂層 CMake `project(VERSION)`。打包成功後清理暫存目錄及中間檔案。
- 安裝資源包含專案 LICENSE、cgltf LICENSE、vcpkg 依賴 copyright，以及能從 Qt 安裝目錄找到的許可證。可透過 CMake `DARKEYE_QT_LICENSE_DIR` 指定 Qt 許可證目錄；正式分發前應核對實際使用模組的完整第三方宣告。

每個版本產生四個首次分發檔案，另有各平臺更新包和清單：

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```

## Windows x64 打包 { #windows-packaging }

### 準備環境 { #windows-packaging-tools }

在 Windows x64 上準備以下工具，具體編譯環境配置見 [開發準備](#windows-x64)：

| 工具 | 用途 | 當前指令碼要求 |
| --- | --- | --- |
| Python 3.9+ | 執行 `tools/package.py`、`tools/build.py` | 透過 `uv` 建立虛擬環境，並安裝 `tools/requirements-packaging.txt` 中的壓縮依賴 |
| Visual Studio C++ 工具鏈 | 編譯主程式 | MSVC x64 和 Windows SDK；指令碼自動載入開發環境 |
| CMake、Ninja、Qt、vcpkg 依賴 | 配置、構建與執行庫部署 | CMake 3.25+；當前預設使用 Qt 6.12.0 MSVC 2022 64-bit kit |
| 7-Zip | 生成並校驗便攜壓縮包 | PATH 中的 `7zz` / `7z` / `7za`，或常見 Program Files 下的 `7-Zip/7z.exe` |
| Inno Setup | 編譯 Windows 安裝程式 | `ISCC.exe`，安裝指令碼為 `tools/installer.iss` |

在終端中設定 `Qt6_DIR` 和 `VCPKG_ROOT`，並按本機安裝位置調整路徑。`Qt6_DIR` 指向包含 `Qt6Config.cmake` 的目錄。

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

本機已安裝 Inno Setup 6.7.3，安裝目錄為 `C:/Program Files (x86)/Inno Setup 6/`，編譯器完整路徑為 `C:/Program Files (x86)/Inno Setup 6/ISCC.exe`。當前打包指令碼可以自動找到該路徑，無需額外配置。建議將 Inno Setup 安裝在專案外的固定目錄，避免清理 `out/` 時一併刪除編譯器及其配套檔案。

Inno Setup 編譯器按以下順序查詢：命令列 `--iscc` 指定路徑、PATH 中的 `ISCC`、專案內 `out/tooling/inno/ISCC.exe`、`C:/Program Files (x86)/Inno Setup 6/ISCC.exe`、`C:/Program Files/Inno Setup 7/ISCC.exe`。編譯器裝在其他位置時使用 `--iscc` 指定。

### 在倉庫根目錄執行打包 { #windows-package-command }

開啟 PowerShell，切換到包含根 `CMakeLists.txt` 和 `tools` 的倉庫目錄，執行：

```powershell
# 默认：编译 Release，生成便携包和安装包
uv run python tools/package.py
```

指令碼自動使用 `windows-msvc-release` 配置預設和 `release` 構建預設，構建目錄為 `build/windows-msvc-release`。預設增量編譯，不會每次清空整個構建目錄。

只生成其中一種：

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

`--skip-build` 固定讀取 `build/windows-msvc-release`。原始碼或版本號修改後，應先正常構建再打包，避免使用舊程式。

### 獲取生成的檔案 { #windows-package-files }

版本號自動讀取根 `CMakeLists.txt` 中的 `project(Darkeye VERSION ...)`，不需要單獨修改打包指令碼。

| 產物 | 預設輸出位置 | 生成工具 |
| --- | --- | --- |
| 便攜版 | `out/Darkeye-<版本>-windows-x64-portable.7z` | 7-Zip |
| 安裝版 | `out/Darkeye-<版本>-windows-x64-setup.exe` | Inno Setup |

例如當前版本 `1.2.5`：

```text
out/
├── Darkeye-1.2.5-windows-x64-portable.7z
└── Darkeye-1.2.5-windows-x64-setup.exe
```

**目前便攜版格式為 `.7z`，不是 `.zip`。** 安裝包生成後不會自動在本機安裝；執行 `setup.exe` 才會建立快捷方式和解除安裝註冊項。

便攜包解壓後頂層為 `DarkEye`：

```text
DarkEye/
├── app-1.2.5/
│   ├── portable.ini    # [Portable] DataDirectory=../data
│   ├── Darkeye.exe
│   └── ...依赖、只读配置和初始知识库
└── data/              # 发布包中为空，运行后保存用户数据
```

兩種正式釋出包均不包含開發機的資料庫、圖片、個人配置或 `seed-data`。標準安裝包也不含便攜配置或標記。釋出前須提供本平臺的 `resources/updater.exe`。打包同時生成用於自動更新的程式 `tar.zst` 和平臺清單。

### 指令碼實際執行的步驟 { #windows-package-steps }

1. 用 CMake 配置、編譯 Release 主程式。
2. 執行 `cmake --install`，將程式及 Qt、第三方 DLL 暫存到 `out/Darkeye-<版本>-windows-x64-install`。
3. 檢查必要檔案，拒絕把便攜配置或開發機資料混入標準程式目錄，並清理不用的執行庫和工具後設資料。
4. 生成便攜版時，將同一份程式複製到 `out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`，建立 exe 同級 `portable.ini`（`DataDirectory=../data`）和上級空 `data`，呼叫 7-Zip 壓縮，再用 `7z t` 校驗完整性。
5. 生成安裝版時，呼叫 `ISCC.exe` 編譯 `tools/installer.iss`，把標準程式暫存目錄封裝為安裝 exe。

執行庫清理規則位於 `tools/package.py`：剔除 VC 安裝程式、軟體 OpenGL 庫、非 SQLite 的 SQL 驅動、QML 除錯外掛和 `.qmltypes` 工具後設資料。當前 Windows 渲染使用 Direct3D 11，還會剔除 Direct3D 12 Shader Model 6 使用的 `dxcompiler.dll`、`dxil.dll`，以及未啟用的 TUIO 觸控輸入外掛 `plugins/generic/qtuiotouchplugin.dll`。保留 Direct3D 11 編譯著色器需要的 `d3dcompiler_47.dll`，以及圖片格式、SVG 圖示、TLS、網路狀態、Windows 平臺和樣式外掛。如果以後啟用 Direct3D 12 Shader Model 6 或 TUIO，需要同步調整剔除規則。

重新打包會覆蓋相應的釋出暫存目錄和同名產物。便攜暫存目錄若已含使用者資料，指令碼會拒絕清理；日常使用應解壓到單獨位置，不要直接長期執行暫存目錄中的程式。

## macOS arm64 打包 { #macos-packaging }

### 生成便攜版和安裝版 { #macos-package-command }

在 Apple Silicon 上依[通用打包步驟](#packaging-options)執行。若要重用現有的 Release 建置，可指定對應目錄：

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

### 使用與校驗產物 { #macos-package-verification }

使用 `zstd` 驗證更新套件的內建校驗：

```sh
cd out
zstd -t ./*-macos-arm64-update.tar.zst
```

便攜 ZIP 解壓後為：

```text
DarkEye/
  Darkeye.app/
  portable.ini
  data/
```

把整個 `DarkEye` 資料夾放在可寫位置，再開啟 `Darkeye.app`。`portable.ini` 的 `DataDirectory=data` 以標記檔案所在目錄為基準，因此資料在 `.app` 外。遷移時攜帶整個資料夾；升級時退出程式，替換 `.app` 並保留 `portable.ini`、`data/`。不要在已簽名的 `.app` 內建立資料檔案。

例如將 ZIP 解壓到一個新目錄後啟動（版本號按實際產物修改）：

```sh
ditto -x -k out/Darkeye-1.2.5-macos-arm64-portable.zip out/portable-run
open out/portable-run/DarkEye/Darkeye.app
```

開啟 `.dmg`，將 `Darkeye.app` 拖入 `Applications` 快捷方式，安裝到 `/Applications/Darkeye.app`。它不帶便攜標記，使用 Qt 的系統使用者資料目錄；實際位置可在軟體設定的執行路徑中檢視。初始知識庫從 `.app/Contents/Resources/avwiki` 複製到資料目錄後才編輯和更新，安裝資源保持只讀。

也可從終端開啟安裝嚮導，完成安裝後啟動應用：

```sh
open out/Darkeye-1.2.5-macos-arm64-setup.dmg
# 将应用拖入 Applications 后再执行
open /Applications/Darkeye.app
```

可檢查簽名和架構；下面路徑需按實際暫存目錄替換：

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

架構應僅顯示 `arm64`。這些檢查不等於 Gatekeeper 公證透過。

打包指令碼在簽名前會遍歷 `.app` 內所有 Mach-O 檔案，將 Qt 框架、外掛等通用二進位制裁剪為僅含 `arm64`，保留框架符號連結和檔案許可權。不含 `arm64` 的依賴會導致打包失敗。裁剪後重新簽名，再生成 ZIP、DMG 和更新包。

### 正式簽名與公證 { #macos-signing }

預設打包使用 **ad-hoc 簽名**，方便開發驗證，不等於 Developer ID 簽名或公證。已在鑰匙串中安裝相應證書時，可執行：

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)"
```

指令碼部署相依項目後，使用指定身分簽署內部程式碼與應用程式，並產生及驗證 DMG。正式發行前須依 Apple 流程完成公證和 stapling。 [Apple](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

### 常見問題與驗收 { #macos-troubleshooting }

| 現象 | 處理 |
| --- | --- |
| 提示要求 arm64 host | 檢查 `uname -m` 和 Python 架構，退出 Rosetta 終端 |
| 找不到 Ninja/CMake | 安裝工具並確認它們位於 PATH |
| 找不到 Qt6/GuiPrivate/ShaderTools | 修正 Qt6_DIR，補齊同版本 kit 的模組和私有標頭檔案 |
| vcpkg toolchain 不存在 | 檢查 VCPKG_ROOT 指向 vcpkg 倉庫根目錄，執行 bootstrap |
| 更換 Qt 後連結或執行異常 | 用新的構建目錄，或清理對應構建目錄後重建 |
| 缺少 codesign/hdiutil 或 SDK | 檢查 Xcode 安裝、初始化和 xcode-select 指向 |
| 找不到簽名身份 | 檢查證書及私鑰已匯入當前使用者鑰匙串；本地驗證可先用預設簽名 |
| 無法開啟、系統提示開發者未驗證 | 檢查分發簽名和公證狀態；ad-hoc 包不是正式公證包 |
| 資料目錄不可寫 | 移動整個便攜目錄到可寫位置，檢查 portable.ini 和資料目錄許可權 |
| 測試失敗 | 保留 Testing/Temporary/LastTest.log 與具體斷言，修復或明確診斷後再發布 |

在未安裝 Qt、vcpkg 的另一臺相容 Mac 上分別驗證 ZIP 和 DMG：啟動、首次建庫、知識庫編輯、網路訪問、憑據讀寫、圖形渲染、中文路徑、退出後重啟。便攜目錄移動後應繼續讀取原資料；安裝升級應保留使用者資料庫和知識庫。系統鑰匙串密碼不會隨便攜目錄自動遷移到另一臺機器。

## 目錄與資料 { #runtime-data }

| 內容 | Windows | macOS |
| --- | --- | --- |
| 程式 | 安裝目錄/Darkeye.exe | Darkeye.app/Contents/MacOS/Darkeye |
| 只讀配置、知識庫種子、許可證 | 程式目錄 | .app/Contents/Resources |
| 標準模式資料 | Qt AppLocalDataLocation | Qt AppLocalDataLocation |
| 便攜標記 | app-版本/portable.ini | .app 外同級 portable.ini |
| 便攜資料 | DarkEye/data | DarkEye/data |

知識庫首次執行從安裝資源複製到資料目錄的 `avwiki/`，隨後編輯和下載更新均寫入此副本。已有副本不會被啟動或升級覆蓋，使用者刪除的頁面也不會在下次啟動重新出現。原安裝目錄中的知識庫保留不變。

`--config-dir`、`--avwiki-dir`、`--data-dir` 仍可顯式覆蓋預設目錄；`--avwiki-dir` 表示直接使用呼叫者指定的工作知識庫，不自動初始化。
資料目錄優先順序：命令列 > `DARKEYE_DATA_DIR` > `portable.ini` > Qt 系統使用者目錄。便攜配置損壞或資料不可寫時報告錯誤，不靜默切換資料庫。

知識庫 ZIP 更新使用系統 `tar`，缺少工具會明確報錯。

便攜升級替換程式部分，保留 `data/`。macOS 使用者應先把整個資料夾移到可寫位置再開啟 `.app`，不在只讀映象中執行。系統憑據儲存中的密碼仍繫結系統賬號，換機器需重新輸入；資料庫中的外部媒體絕對路徑也不會自動轉換為另一個系統的路徑。


雙平臺的每週自動檢查和設定頁手動檢查均使用獨立更新器。使用者確認後退出主程式，由更新器下載、校驗 SHA-256、覆蓋程式檔案並重啟；失敗時回滾。不相容舊的 `DarkEyeUpdater.exe` 和頂層 `package` 清單。

### Windows 執行模式與遷移 { #windows-runtime }

執行模式與安裝方式分別處理。同一個 `Darkeye.exe` 可以在任意目錄執行：標準模式使用系統使用者資料目錄，便攜模式使用明確指定的資料目錄。安裝程式只負責部署程式、快捷方式和解除安裝入口。

#### 標準模式 { #windows-standard-mode }

沒有 `portable.ini` 或顯式資料目錄覆蓋時，使用 Qt `AppLocalDataLocation`。當前應用標識下，Windows 路徑為 `%LOCALAPPDATA%\Darkeye\Darkeye`。移動程式檔案不會改變資料庫和使用者設定的位置。

安裝版預設部署到 `%LOCALAPPDATA%\Programs\Darkeye`，當前使用者安裝無需管理員許可權，提供開始選單、可選桌面快捷方式和“已安裝的應用”解除安裝入口。使用者可以更改程式安裝目錄；解除安裝保留使用者資料。

不經過安裝程式、直接把標準程式目錄複製到其他位置，也仍然是標準模式。

#### 便攜模式：版本程式與資料解耦 { #windows-portable-mode }

便攜釋出包解壓後的結構如下。示例版本號用於說明，實際版本號來自 CMake。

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

`portable.ini` 明確指定資料目錄：

```ini
[Portable]
DataDirectory=../data
```

相對路徑以 **portable.ini 所在目錄** 為根，與當前工作目錄和版本目錄名無關。也可以填寫 `profiles/user-a`、`../shared-data` 或使用者指定的絕對路徑。需要整個目錄可搬遷時應使用相對路徑。

只檢查 exe 同級的 `portable.ini`，不檢查父目錄。各 `app-<版本>` 分別包含標記，預設透過 `../data` 共用上級資料目錄；只有標記而未指定 DataDirectory 時也預設使用 `../data`。

顯式配置損壞、`Portable/DataDirectory` 顯式為空，或目標目錄不可寫時，啟動失敗並提示；不能悄悄退回系統目錄或建立另一套資料庫。標準安裝程式也拒絕安裝到會被識別為便攜模式的位置。

路徑選擇優先順序：`--data-dir`（或測試/工具的構造引數） → 相容的 `DARKEYE_DATA_DIR` 環境變數 → exe 同級 `portable.ini` → 系統使用者資料目錄。環境變數相對值以程式目錄解析；正常釋出不設定環境變數。便攜模式由 exe 同級標記判斷，路徑覆蓋本身不作為便攜標記。

啟動參數支援 `--參數 目錄` 與 `--參數=目錄` 兩種寫法。相對路徑以啟動時的工作目錄為基準，參數值缺少或空白時程式會停止啟動。使用者設定儲存在資料目錄的 `settings.ini`。

應用管理的資料庫、配置、圖片、備份、JSON、日誌、快取及臨時下載目錄均基於選定的資料目錄。系統網路快取、作業系統臨時檔案和安全憑據儲存不保證完全沒有系統痕跡；WebDAV 憑據目前仍由系統憑據管理器儲存，移動裝置後可能需要重新登入。

#### 升級與版本切換 { #windows-upgrade }

新便攜版本只增加包含 `portable.ini` 的 `app-<新版本>`，保留整個上級 `data`。從新發布包中只複製新版本的程式目錄；已有版本的標記不覆蓋。直接執行對應版本目錄中的 `Darkeye.exe` 即可。

刪除不再使用的版本時只刪除對應 `app-<版本>`；備份時複製 `data`、知識庫以及各版本的 `portable.ini`，完整離線備份可複製整個 `DarkEye` 目錄。

不要同時啟動兩個版本訪問同一資料目錄。程式目錄可回退並不代表資料庫可以降級；新版本遷移資料庫前應備份，舊版是否能讀取新資料庫取決於資料庫相容性。

標準模式和便攜模式共用 `-update.tar.zst` 程式更新包，原目錄遞迴覆蓋，包外檔案保留；不修改已有 `portable.ini` 或使用者資料。自動更新使用隨包部署的 `updater.exe`，從系統臨時目錄啟動，不再呼叫舊的 `DarkEyeUpdater.exe`。首次分發的便攜完整包和安裝程式不作為自動更新包。釋出步驟見[自動更新發布](#auto-update-release)。

#### 資料內部路徑規則 { #windows-data-paths }

新配置包含 `Paths/Version=2`。`Paths/Database=public/public.db` 等相對路徑從資料目錄解析；絕對路徑保持原樣。舊配置第一次啟動時去掉舊的 `data/` 字首，其他自定義相對路徑轉換成原程式目錄下的絕對路徑。遷移只調整配置，不移動外部檔案。

#### 從舊便攜目錄遷移 { #windows-portable-migration }

結束舊程式並備份資料，把舊程式目錄下的 `data/` 完整複製到 `DarkEye/data/`。

舊版若在 exe 同層的 `avwiki/` 儲存過修改，請將該目錄複製到 `DarkEye/data/avwiki/`，也可透過 `--avwiki-dir` 指定原目錄。

確認新版本 exe 同層的 `portable.ini` 指向 `../data`，再啟動新版本。

如果舊配置包含依賴舊程式目錄的自定義相對路徑，應在遷移前改為絕對路徑，或遷移後重新配置。新版本的相對路徑都應基於共享資料目錄。

## 自動更新發布 { #auto-update-release }

- 更新包統一直接上傳到 `https://darkeye.win/releases/`，不建立版本號子目錄；檔名保留版本號，例如 `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`。

- 各原生平臺構建獨立更新器，將本平臺產物放入 `resources/updater.exe`（Windows）或 `resources/updater`（macOS）。構建和安裝會將它部署到主程式旁。
- 打包前按下文使用 `uv` 安裝壓縮依賴 `zstandard`。
- `tools/package.py` 額外生成 `Darkeye-版本-平台-架构-update.tar.zst`和包含 SHA-256 的 `latest.json`。Windows 更新 tar.zst 無包裝目錄；macOS 更新包只包含頂層 `Darkeye.app/`，整份替換應用並清理舊檔案。更新包只包含程式，不包含資料或便攜配置；包內保留原有相對符號連結和可執行許可權，不重複儲存連結目標；更新器在解包完成後恢復安全的內部連結；外部連結、迴圈連結和空包會拒絕生成。tar.zst 透過完整性校驗後才替換正式產物，JSON 中的 SHA-256 自動從最終包體計算；安裝和便攜模式共用它。不要將首次分發的便攜包、系統安裝包用作更新包。
- 預設更新地址模板由 `apps/desktop/app_config.h` 定義。`{target}` 根據當前應用構建目標替換為 `windows-x64` 或 `macos-arm64`。隨包釋出的 `config/update.ini` 可填寫 `LatestJsonUrl` 以覆蓋預設值。
- 每個平臺的清單獨立釋出，結構為 `latestVersion`、`releaseNotes`、`packages`；`packages` 以目標名為鍵，每個條目必須有 HTTPS `url` 和真實 `sha256`。釋出前填寫更新說明，並核對生成的下載地址。
- 先上傳版本化更新 tar.zst，確認可下載後，再將生成的 `latest.json` 上傳到對應目標目錄（不同平臺的本地產物也應分目錄儲存）。不同平臺可停留在不同版本。
- Windows 更新根目錄為 exe 所在目錄，Mac 為 `.app` 根目錄（從包內 `Darkeye.app/` 取出完整應用內容替換）；更新器先複製到系統臨時目錄執行，日誌為該臨時目錄內的 `update.log`。
- 包內檔案遞迴覆蓋，包外已有檔案保留，`data` 和頂層 `portable.ini` 顯式保護。重啟時帶回原來的資料、配置和知識庫路徑。
- 程式目錄必須可寫；系統管理的只讀安裝位置需透過系統安裝程式或包管理器更新。應用不自動提權。

## GitHub Actions 發布 { #native-release }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`) 在 Windows x64 和 macOS arm64 原生環境完成建置、測試與打包。手動執行預設只保留 Actions artifacts。勾選 `publish` 或推送 `v*` 標籤會進入正式發布流程。

| 產物 | 去向 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
| `*-setup.exe` / `*-setup.dmg` | 同一個 GitHub Release |
| `*-update.tar.zst` | GitHub Release + R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

平臺分別為 `windows-x64` 和 `macos-arm64`，各自的清單不會覆蓋對方。

### 倉庫配置 { #release-configuration }

在 GitHub 倉庫 Settings → Secrets and variables → Actions 新增：

- Secret `R2_ENDPOINT_URL`：`https://<ACCOUNT_ID>.r2.cloudflarestorage.com`（以 R2 控制檯提供的 S3 API endpoint 為準）。
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`：對應的 Secret Access Key。
- Variable `R2_BUCKET`：目標 bucket 名稱。

R2 憑證需要目標 bucket 的物件讀寫許可權。GitHub 使用工作流自帶的 `GITHUB_TOKEN`，釋出 job 已宣告 `contents: write`。

將 R2 bucket 透過自定義域名或已有 Worker 對映到 `https://darkeye.win/`，保持上述物件路徑原樣可公開訪問。現有客戶端讀取 `https://darkeye.win/updates/stable/{target}/latest.json`，清單內下載地址為 `https://darkeye.win/releases/<文件名>`。上傳到 R2 本身不會配置域名或 Worker。為 `latest.json` 禁用邊緣快取，避免舊快取延遲更新。

### 觸發 { #release-trigger }

- 手動 Run workflow：勾選 `publish` 才會對外發布；不勾選時只構建並儲存 Actions artifacts。
- 推送 `v*` 標籤：自動構建併發布，標籤必須與 `CMakeLists.txt` 的版本完全一致，例如 `v1.2.5`。
- 手動釋出會使用專案版本建立標籤，指向本次構建的 commit。

先校驗兩個平臺全部檔案、更新地址和 SHA256，再上傳兩個平台共八個發行檔案到 GitHub 草稿 Release。兩個更新包均上傳完成後，才更新各平臺清單，最後公開 GitHub Release。失敗時草稿保留，可重試；已經公開的同版本 Release 會被拒絕覆蓋。兩個平臺的 R2 清單無法跨物件原子更新，部分失敗時可重試工作流。

本地檢查下載後的 artifacts（保留 `Darkeye-windows-x64/` 和 `Darkeye-macos-arm64/` 兩個子目錄）：

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

參考：[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。

本機工具迴歸測試可執行 `uv run python tools/test_packaging.py`。發布前請分別確認兩個平台的原生建置與測試結果，並在乾淨環境啟動下載的產物。
