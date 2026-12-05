# Windows 執行模式與釋出包 { #windows }

執行模式與安裝方式分別處理。同一個 `Darkeye.exe` 可以在任意目錄執行：標準模式使用系統使用者資料目錄，便攜模式使用明確指定的資料目錄。安裝程式只負責部署程式、快捷方式和解除安裝入口。

## 標準模式 { #_1 }

沒有 `portable.ini` 或顯式資料目錄覆蓋時，使用 Qt `AppLocalDataLocation`。當前應用標識下，Windows 路徑為 `%LOCALAPPDATA%\Darkeye\Darkeye`。移動程式檔案不會改變資料庫和使用者設定的位置。config 和 avwiki 預設從 exe 同級讀取。

安裝版預設部署到 `%LOCALAPPDATA%\Programs\Darkeye`，當前使用者安裝無需管理員許可權，提供開始選單、可選桌面快捷方式和“已安裝的應用”解除安裝入口。使用者可以更改程式安裝目錄；解除安裝保留使用者資料。

不經過安裝程式、直接把標準程式目錄複製到其他位置，也仍然是標準模式。

## 便攜模式：版本程式與資料解耦 { #_2 }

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

啟動引數為 `--config-dir <目录>`、`--avwiki-dir <目录>`、`--data-dir <目录>`，可分別指定，支援 `--参数=目录`。引數中的相對路徑在啟動時以工作目錄轉換成絕對路徑；缺少引數值或空值會終止啟動。未指定的 config 和 avwiki 分別為 `<exe目录>/config`、`<exe目录>/avwiki`。config 是資源配置目錄，使用者 `settings.ini` 仍位於 data。

應用管理的資料庫、配置、圖片、備份、JSON、日誌、快取及臨時下載目錄均基於選定的資料目錄。系統網路快取、作業系統臨時檔案和安全憑據儲存不保證完全沒有系統痕跡；WebDAV 憑據目前仍由系統憑據管理器儲存，移動裝置後可能需要重新登入。

## 升級與版本切換 { #_3 }

新便攜版本只增加包含 `portable.ini` 的 `app-<新版本>`，保留整個上級 `data`。從新發布包中只複製新版本的程式目錄；已有版本的標記不覆蓋。直接執行對應版本目錄中的 `Darkeye.exe` 即可。

刪除不再使用的版本時只刪除對應 `app-<版本>`；備份時複製 `data`、知識庫以及各版本的 `portable.ini`，完整離線備份可複製整個 `DarkEye` 目錄。

不要同時啟動兩個版本訪問同一資料目錄。程式目錄可回退並不代表資料庫可以降級；新版本遷移資料庫前應備份，舊版是否能讀取新資料庫取決於資料庫相容性。

標準模式和便攜模式共用 `-update.tar.zst` 程式更新包，原目錄遞迴覆蓋，包外檔案保留；不修改已有 `portable.ini` 或使用者資料。自動更新使用隨包部署的 `updater.exe`，從系統臨時目錄啟動，不再呼叫舊的 `DarkEyeUpdater.exe`。首次分發的便攜完整包和安裝程式不作為自動更新包。釋出步驟見[自動更新發布](cross-platform-packaging.md#auto-update-release)。

## 資料內部路徑規則 { #_4 }

新配置包含 `Paths/Version=2`。`Paths/Database=public/public.db` 等相對路徑從資料目錄解析；絕對路徑保持原樣。舊配置第一次啟動時去掉舊的 `data/` 字首，其他自定義相對路徑轉換成原程式目錄下的絕對路徑。遷移只調整配置，不移動外部檔案。

知識庫直接使用 `--avwiki-dir` 指定的目錄，未指定時使用 exe 同級 `avwiki`，不復制到 data。編輯、儲存和知識庫更新都操作該目錄；更換版本前需要自行保留知識庫修改。

<a id="windows-packaging"></a>

## Windows 安裝版與便攜版的生成方法 { #windows_1 }

### 1. 準備環境 { #1 }

在 Windows x64 上準備以下工具，具體編譯環境配置見 [開發準備](development.md)：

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

### 2. 在倉庫根目錄執行打包 { #2 }

開啟 PowerShell，切換到包含根 `CMakeLists.txt` 和 `tools` 的倉庫目錄，執行：

先在專案根目錄安裝打包依賴（需已安裝 `uv`）：

```powershell
uv venv
uv pip install -r tools/requirements-packaging.txt
```

使用虛擬環境執行打包指令碼，無需手動啟用。後續示例同樣使用 `uv run`，詳見[跨平臺依賴安裝說明](cross-platform-packaging.md#packaging-dependencies)。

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

### 3. 獲取生成的檔案 { #3 }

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

### 4. 指令碼實際執行的步驟 { #4 }

1. 用 CMake 配置、編譯 Release 主程式。
2. 執行 `cmake --install`，將程式及 Qt、第三方 DLL 暫存到 `out/Darkeye-<版本>-windows-x64-install`。
3. 檢查必要檔案，拒絕把便攜配置或開發機資料混入標準程式目錄，並清理不用的執行庫和工具後設資料。
4. 生成便攜版時，將同一份程式複製到 `out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`，建立 exe 同級 `portable.ini`（`DataDirectory=../data`）和上級空 `data`，呼叫 7-Zip 壓縮，再用 `7z t` 校驗完整性。
5. 生成安裝版時，呼叫 `ISCC.exe` 編譯 `tools/installer.iss`，把標準程式暫存目錄封裝為安裝 exe。

執行庫清理規則位於 `tools/package.py`：剔除 VC 安裝程式、軟體 OpenGL 庫、非 SQLite 的 SQL 驅動、QML 除錯外掛和 `.qmltypes` 工具後設資料。當前 Windows 渲染使用 Direct3D 11，還會剔除 Direct3D 12 Shader Model 6 使用的 `dxcompiler.dll`、`dxil.dll`，以及未啟用的 TUIO 觸控輸入外掛 `plugins/generic/qtuiotouchplugin.dll`。保留 Direct3D 11 編譯著色器需要的 `d3dcompiler_47.dll`，以及圖片格式、SVG 圖示、TLS、網路狀態、Windows 平臺和樣式外掛。如果以後啟用 Direct3D 12 Shader Model 6 或 TUIO，需要同步調整剔除規則。

重新打包會覆蓋相應的釋出暫存目錄和同名產物。便攜暫存目錄若已含使用者資料，指令碼會拒絕清理；日常使用應解壓到單獨位置，不要直接長期執行暫存目錄中的程式。

### 5. CMake Install 與正式釋出打包 { #5-cmake-install }

CMake 配置預設為 `windows-msvc-debug`、`windows-msvc-debug-tests`、`windows-msvc-release`、`windows-msvc-release-tests`，對應的構建預設為 `debug`、`debug-tests`、`release`、`release-tests`。四個預設的 Install 都只部署程式、執行依賴、config 和 avwiki，不攜帶開發資料，也不生成便攜標記。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release --target Darkeye
cmake --install build/windows-msvc-release --config Release
```

預設輸出到 `out/install/release`，程式同級包含 `config/` 和 `avwiki/`。`tools/package.py` 在此標準程式佈局上封裝安裝包；生成便攜包時再增加 exe 同級的 `portable.ini` 和上級空 data，均不復制開發資料。

普通開發構建不生成 `portable.ini`，也不在 exe 同級建立 `data`。VS Code 的除錯配置透過啟動引數使用專案根目錄的 `config/`、`avwiki/` 和 `data/`。直接雙擊無標記的 build 目錄 exe 時使用系統使用者資料目錄。`tools/run.ps1` 也預設透過三個引數使用專案目錄，支援 `-ConfigDirectory`、`-AvwikiDirectory`、`-DataDirectory` 單獨覆蓋。

## 從舊便攜目錄遷移 { #_5 }

退出舊程式並備份資料，把舊 `<exe目录>/data` 整體複製到新 `DarkEye/data`。若舊版知識庫尚在 exe 同級 `avwiki` 且含有修改，把它複製到 `DarkEye/app-<版本>/avwiki`，或透過 `--avwiki-dir` 指定保留目錄。確認 exe 同級 `portable.ini` 指向 `../data`，再啟動 `app-<版本>/Darkeye.exe`。

如果舊配置包含依賴舊程式目錄的自定義相對路徑，應在遷移前改為絕對路徑，或遷移後重新配置。新版本的相對路徑都應基於共享資料目錄。

## 後續平臺移植 { #_6 }

標準模式資料位置透過 Qt `AppLocalDataLocation` 獲取；便攜配置與版本目錄規則不依賴 Windows API。macOS 的 `.app/Contents/Resources` 佈局及其包、依賴部署和簽名，仍需在 macOS 驗證。
