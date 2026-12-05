# macOS arm64 安裝依賴、編譯、執行與打包 { #macos-arm64 }

本文從一臺 Apple Silicon Mac 的環境準備開始，說明如何編譯 Darkeye、執行測試，並生成便攜 ZIP 與安裝 DMG。命令在終端中執行；進入原始碼目錄後，後續命令均以倉庫根目錄為工作目錄。

主程式及演示程式已在 Apple Silicon、Apple Clang 21、macOS SDK 27、Qt 6.12.0 和 CMake 3.30.5 下完成 Release 原生編譯。倉庫中的 vcpkg overlay 修復了固定 baseline 內 zlib/libpng 對現代 macOS SDK 的相容問題；Windows 保留原有編譯分支。最低系統版本和乾淨機器執行仍需進行本文末尾的驗收。

`uv run python tools/package.py` 的完整編譯、部署、打包流程以及 `--skip-build --build-dir build/macos-arm64-release` 均已實測成功，生成便攜 ZIP 和安裝 DMG。驗證包括 ZIP 完整性、便攜標記與外部 data 目錄、應用 ad-hoc 簽名、DMG 內容清單；該驗證針對舊版 PKG 流程，當前 DMG 流程需重新驗收；未執行系統安裝或 Developer ID 公證。執行前需按下文設定 Qt、vcpkg 和 CMake 3.x 環境。

該環境下全部測試目標可編譯；原生 CTest 為 58/70 透過（含啟動、UI 冒煙、3D/DVD 演示冒煙），12 項失敗涉及資料庫夾具、路徑/介面斷言及 GPU/DPR 檢查，尚未全部透過。釋出工具的 4 項測試透過。此次驗證的依賴在本機預設系統部署目標下構建，因此不構成對 macOS 14.4 執行相容性的驗證。

## 0. 當前電腦直接使用 { #0 }

本節適用於已經完成依賴準備的這臺電腦。新電腦請從第 1 節開始安裝，不要直接複製本節的 vcpkg 路徑。

構建指令碼會自動識別 `$HOME/Qt/6.12.0/macos` 和 `$HOME/.local/share/vcpkg`。如果 PATH 中選中 CMake 4，會優先使用 Qt 附帶的 CMake 3.x。已有本機依賴時，無需設定環境變數即可執行 `uv run python tools/package.py`。顯式設定的 Qt/vcpkg/toolchain 路徑仍優先使用。直接執行 CMake 時使用下面的環境變數。

每次新開終端，先執行：

```sh
cd /Users/yin/Desktop/darkeye
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export VCPKG_ROOT="$HOME/.local/share/vcpkg"
cmake --version
```

確認輸出為 CMake 3.x。首次使用或打包依賴變更後，先準備 uv 環境：

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

後續無需手動啟用環境。按需要選擇下面的命令：

| 目的 | 命令 |
| --- | --- |
| 編譯 Release | `uv run python tools/build.py --config Release` |
| 執行編譯後的應用 | `open build/macos-arm64-release/apps/desktop/Darkeye.app` |
| 編譯並同時打包便攜版、安裝版 | `uv run python tools/package.py` |
| 直接複用現有 Release 結果打包 | `uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release` |
| 只生成便攜 ZIP | `uv run python tools/package.py --format portable` |
| 只生成安裝 DMG | `uv run python tools/package.py --format installer` |

當前版本 1.2.5 的產物為 `out/Darkeye-1.2.5-macos-arm64-portable.zip` 和 `out/Darkeye-1.2.5-macos-arm64-setup.dmg`，同時生成 `.tar.zst` 更新包、`latest.json`（內含更新包 SHA256）。便攜版需完整解壓後執行，見第 6 節。

本機使用獨立的 vcpkg Git 倉庫。首次配置時，CMake 按 `vcpkg.json` 安裝 FreeType、msdfgen 及其依賴。清理 `build/` 後重新配置會重新生成構建檔案和專案依賴目錄。

## 1. 確認系統和工具鏈 { #1 }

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

## 2. 安裝 Qt { #2-qt }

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

## 3. 獲取原始碼和配置 vcpkg { #3-vcpkg }

如果已有原始碼，進入現有倉庫即可。新機器可以執行：

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye-cpp.git
cd darkeye-cpp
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

## 4. 編譯 Release 並執行測試 { #4-release }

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

### 在 VS Code 中斷點除錯 { #vs-code }

不必安裝完整 Xcode：本機已有的 Command Line Tools 提供 Apple Clang、SDK 和 LLDB。完整 Xcode 只在需要其 IDE 或額外工具時安裝。當前 CMake 預設使用 Ninja，不生成 Xcode 工程。

VS Code 中安裝 CodeLLDB（`vadimcn.vscode-lldb`）用於斷點除錯；可另外安裝 CMake Tools（`ms-vscode.cmake-tools`）管理構建，以及 C/C++（`ms-vscode.cpptools`）提供程式碼導航。

本機工作區已準備 `.vscode/launch.json`、`tasks.json` 和 `extensions.json`。在 VS Code 中開啟整個專案目錄 `/Users/yin/Desktop/darkeye`，在 `apps/desktop/main.cpp` 的 `main()` 內設定斷點，進入“執行和除錯”，選擇 **Darkeye macOS Debug**，按 F5。首次會自動配置、編譯 Debug 主程式，後續為增量構建；然後啟動 `.app/Contents/MacOS/Darkeye` 內部可執行檔案。F10 單步跳過，F11 單步進入，Shift+F5 停止。

該本機配置使用 Qt 6.12.0、Qt 附帶的 CMake 3.x，以及第 0 節的 vcpkg 倉庫。除錯時顯式使用專案 `config/`、`avwiki/` 和 `data/`。`.vscode/` 是本機配置，新電腦需按實際 Qt、vcpkg 路徑設定。

手動構建本機 Debug 版本可執行：

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

也可以直接執行 `uv run python tools/build.py --config Debug`。

除錯物件應使用 Debug 構建；Release 最佳化可能導致變數無法檢視、斷點行跳動。無需先打包 ZIP/DMG 才能除錯。若系統首次提示允許開發者工具除錯，請按系統提示授權。

配置參考：[VS Code 的 macOS C++ 開發說明](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDB 啟動配置](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## 5. 生成便攜版和安裝版 { #5 }

環境配置完成後，在專案根目錄使用 `uv` 安裝打包依賴（需已安裝 `uv`）：

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

依賴只需首次打包或變更後安裝，無需手動啟用 `.venv`。然後構建並打包：

```sh
uv run python tools/package.py
```

該命令預設不執行測試。希望測試透過後才打包，執行：

```sh
uv run python tools/package.py --test
```

程式碼未變化、只希望重新打包現有 Release 構建時：

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

如果第 4 節的 Release 測試構建已經透過，也可複用測試構建目錄：

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--skip-build` 不會重新執行測試；不要用它把測試失敗的構建標記為合格釋出。它不能與 `--test` 或 `--clean` 同時使用。

預設輸出：

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

版本自動讀取頂層 `CMakeLists.txt`。僅生成一種格式，或先預覽命令：

```sh
uv run python tools/package.py --format portable
uv run python tools/package.py --format installer
uv run python tools/package.py --dry-run
```

重複執行會替換同名暫存目錄和產物。若暫存的便攜目錄已經含有使用者資料，指令碼會拒絕刪除；此時可透過 `--destination out/new-release/Darkeye-<版本>-macos-arm64` 使用新位置，`<版本>` 需替換為實際版本。

## 6. 使用與校驗產物 { #6 }

驗證校驗和：

```sh
shasum -a 256 out/*-macos-arm64-update.tar.zst
# 与 out/latest.json 中 packages.macos-arm64.sha256 比对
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
# 在安装向导中完成安装后再执行：
open /Applications/Darkeye.app
```

可檢查簽名和架構；下面路徑需按實際暫存目錄替換：

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

架構應僅顯示 `arm64`。這些檢查不等於 Gatekeeper 公證透過。

打包指令碼在簽名前會遍歷 `.app` 內所有 Mach-O 檔案，將 Qt 框架、外掛等通用二進位制裁剪為僅含 `arm64`，保留框架符號連結和檔案許可權。不含 `arm64` 的依賴會導致打包失敗。裁剪後重新簽名，再生成 ZIP、DMG 和更新包。

## 7. 正式簽名與公證 { #7 }

預設打包使用 **ad-hoc 簽名**，方便開發驗證，不等於 Developer ID 簽名或公證。已在鑰匙串中安裝相應證書時，可執行：

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)" \
  --mac-installer-identity "Developer ID Installer: 你的开发者名称 (TEAMID)"
```

指令碼會先部署依賴，再簽名內部程式碼和 `.app`，並使用 Installer 身份簽名 DMG。**當前指令碼不自動提交公證、不自動 stapling**；正式公開分發需完成 Apple 的公證流程，再重新生成最終分發檔案的校驗和。不要把本地簽名校驗成功當作已完成公證。[Apple 公證說明](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

## 8. 常見問題與驗收 { #8 }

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

通用規則見[雙平臺構建與釋出](cross-platform-packaging.md)。
