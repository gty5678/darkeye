# 雙平臺構建與釋出 { #_1 }

各平臺從環境準備到產物驗收的獨立操作文件：

- [Windows x64](windows-packaging.md)
- [macOS arm64](macos-packaging.md)

## 支援範圍 { #_2 }

正式支援 Windows x64 和 macOS ARM64；不提供 Linux 構建、安裝包或自動更新。

- Qt **6.12.0 或更新的 Qt 6**；C++20、CMake 3.25+、Ninja、Python 3.9+。
- Windows x64：MSVC 2022；便攜 `.7z` 和 Inno Setup `.exe`。
- macOS **arm64**：Xcode 16+，macOS 14.4+；便攜 `.zip` 和安裝 `.dmg`。不生成 Intel 版本。

Qt 的最低執行系統隨實際使用的 Qt kit 確定。使用更新版本時需重新核對其系統要求。
本專案使用 Qt 私有 API，因此每個釋出包必須攜帶構建時對應的 Qt 執行庫，不可混裝其他 Qt 版本。

參考：[Qt 支援平臺](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake 部署](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## 目錄與資料 { #_3 }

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

### 自動更新發布 { #auto-update-release }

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

## 使用 uv 安裝打包依賴 { #packaging-dependencies }

構建、測試和打包指令碼統一透過 `uv run python` 執行。先安裝 `uv`，並在專案根目錄準備環境：

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
uv run python tools/package.py
```

`uv venv` 建立專案內的 `.venv`；依賴只需在首次打包或依賴變更後安裝。`uv run` 使用該虛擬環境執行指令碼，無需手動啟用環境。

複用已有 Release 構建時：

```sh
uv run python tools/package.py --skip-build
```

也可追加 `--build-dir` 指定構建目錄，或用 `--test` 在構建並測試後打包。`zstandard` 用於生成各平臺的 `.tar.zst` 更新包，JSON 和 SHA-256 隨包自動生成。

## 準備構建環境 { #_4 }

雙平臺均需安裝對應架構的 Qt Core/Gui（含私有標頭檔案）、Widgets、HttpServer、WebSockets、Network、Sql、Svg、ShaderTools；測試還需要 Qt Test。配置 vcpkg，其 baseline 由 `vcpkg.json` 固定。

Windows：

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

指令碼自動匯入 MSVC 環境；未設定 VCPKG_ROOT 時嘗試使用 Visual Studio 自帶 vcpkg。Windows 打包需 7-Zip 和 Inno Setup。

macOS（Apple Silicon）：

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

預設強制 `CMAKE_OSX_ARCHITECTURES=arm64` 和部署目標 14.4。打包會用 `lipo` 再次核對主程式僅包含 arm64。需要 Xcode Command Line Tools、Ninja、`ditto`、`codesign`、`hdiutil`。


原生介面和 GPU 測試需要桌面會話，不能全部使用 offscreen 替代。系統鑰匙串測試在 macOS 預設跳過，只有準備好真實 keyring 後才設定 `DARKEYE_TEST_SYSTEM_KEYRING=1`。

所有平臺可用 `--build-dir` 指定獨立構建目錄、`--clean` 重建、`--dry-run` 預覽。macOS 的 CMake 預設為 `macos-arm64-release[-tests]`；Windows 原有預設名稱保持相容。環境中的 Qt6_DIR、CMAKE_TOOLCHAIN_FILE、VCPKG_TARGET_TRIPLET 可以覆蓋預設中的預設值。

## 統一打包 { #_5 }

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
- 版本號取自頂層 CMake `project(VERSION)`；更新包 SHA256 寫入 `latest.json`，不生成單獨的 `.sha256` 檔案；成功後清理安裝、便攜暫存目錄及中間檔案。
- 安裝資源包含專案 LICENSE、cgltf LICENSE、vcpkg 依賴 copyright，以及能從 Qt 安裝目錄找到的許可證。可透過 CMake `DARKEYE_QT_LICENSE_DIR` 指定 Qt 許可證目錄；正式分發前應核對實際使用模組的完整第三方宣告。

每個版本產生四個首次分發檔案，另有各平臺更新包和清單：

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```


macOS 預設進行 ad-hoc 簽名，適用於構建驗證，不等於面向公眾的 Developer ID 簽名和公證。可透過 `--mac-sign-identity` 指定已在本機鑰匙串準備好的 Developer ID 身份。正式釋出還需對分發包進行公證和 stapling；本入口不會自動上傳或公證。參見 [Apple 分發說明](https://developer.apple.com/documentation/xcode/packaging-mac-software-for-distribution)。

## GitHub Actions 發布 { #_6 }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`) 在 Windows x64 和 macOS arm64 原生環境完成建置、測試與打包。手動執行預設只保留 Actions artifacts。勾選 `publish` 或推送 `v*` 標籤會進入正式發布流程。

| 產物 | 去向 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
| `*-setup.exe` / `*-setup.dmg` | 同一個 GitHub Release |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

平臺分別為 `windows-x64` 和 `macos-arm64`，各自的清單不會覆蓋對方。

### 倉庫配置

在 GitHub 倉庫 Settings → Secrets and variables → Actions 新增：

- Secret `R2_ENDPOINT_URL`：`https://<ACCOUNT_ID>.r2.cloudflarestorage.com`（以 R2 控制檯提供的 S3 API endpoint 為準）。
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`：對應的 Secret Access Key。
- Variable `R2_BUCKET`：目標 bucket 名稱。

R2 憑證需要目標 bucket 的物件讀寫許可權。GitHub 使用工作流自帶的 `GITHUB_TOKEN`，釋出 job 已宣告 `contents: write`。

將 R2 bucket 透過自定義域名或已有 Worker 對映到 `https://darkeye.win/`，保持上述物件路徑原樣可公開訪問。現有客戶端讀取 `https://darkeye.win/updates/stable/{target}/latest.json`，清單內下載地址為 `https://darkeye.win/releases/<文件名>`。上傳到 R2 本身不會配置域名或 Worker。為 `latest.json` 禁用邊緣快取，避免舊快取延遲更新。

### 觸發

- 手動 Run workflow：勾選 `publish` 才會對外發布；不勾選時只構建並儲存 Actions artifacts。
- 推送 `v*` 標籤：自動構建併發布，標籤必須與 `CMakeLists.txt` 的版本完全一致，例如 `v1.2.5`。
- 手動釋出會使用專案版本建立標籤，指向本次構建的 commit。

先校驗兩個平臺全部檔案、更新地址和 SHA256，再上傳四個發行檔案到 GitHub 草稿 Release。兩個更新包均上傳完成後，才更新各平臺清單，最後公開 GitHub Release。失敗時草稿保留，可重試；已經公開的同版本 Release 會被拒絕覆蓋。兩個平臺的 R2 清單無法跨物件原子更新，部分失敗時可重試工作流。

本地檢查下載後的 artifacts（保留 `Darkeye-windows-x64/` 和 `Darkeye-macos-arm64/` 兩個子目錄）：

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

參考：[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。

本機工具迴歸測試可執行 `uv run python tools/test_packaging.py`。發布前請分別確認兩個平台的原生建置與測試結果，並在乾淨環境啟動下載的產物。
