# 文件與網頁 { #_1 }

DarkEye 的文件網頁由 MkDocs 和 Material 主題生成。修改 Markdown 原始檔後，在本地透過 `uv run mkdocs gh-deploy` 構建並推送網頁。

## 1. 檔案和網頁的位置 { #1 }

| 內容 | 倉庫內的位置 / 地址 |
| --- | --- |
| 文件原始檔 | `docs/zh/`、`docs/zh-TW/`、`docs/ja/`、`docs/ko/` 存放同名 Markdown 檔案，共用 `docs/resources/` 的畫面擷取；文件也隨軟體封裝，可在「說明」分頁離線閱讀。 |
| 當前頁面 | `docs/zh-TW/doc-webpage.md` |
| 網站名稱、導航、主題配置 | `mkdocs.yml` |
| Python 文件依賴 | `requirements-docs.txt` |
| 網頁釋出分支 | GitHub 倉庫的 `gh-pages` 分支，由 `mkdocs gh-deploy` 生成並推送 |
| 本地構建產物 | `site/`，已被 Git 忽略，無需提交 |
| 線上文件首頁 | <https://gty5678.github.io/darkeye/> |
| 當前頁面的釋出地址 | <https://gty5678.github.io/darkeye/doc-webpage/> |

以下命令都在倉庫根目錄執行，也就是包含 `mkdocs.yml` 的目錄。

## 2. 安裝文件環境 { #2 }

需要 uv 和 Git。文件構建不需要安裝 Qt 或編譯 C++ 程式。

安裝 uv（已經安裝的可以跳過）：

### macOS { #macos }

```bash
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### Windows PowerShell { #windows-powershell }

```powershell
powershell -ExecutionPolicy ByPass -c "irm https://astral.sh/uv/install.ps1 | iex"
```

安裝後重新開啟終端，在倉庫根目錄建立環境並安裝文件依賴：

```bash
uv venv --python 3.13
uv pip install -r requirements-docs.txt
```

以上命令使用倉庫根目錄的 `.venv` 環境，後續直接使用 `uv run`，無需手動啟用。不要提交虛擬環境檔案。

## 3. 修改、預覽和構建 { #3 }

修改 `docs/` 中對應的 Markdown 檔案。新增頁面時，還要在 `mkdocs.yml` 的 `nav` 中加入入口，例如：

```yaml
nav:
  - 文档与网页: doc-webpage.md
```

這裡的路徑相對於 `docs/`，不要再加 `docs/` 字首；冒號後需要保留空格。以上只是新增導航項的示例，實際修改時保留其他已有導航項。

啟動本地預覽：

```bash
uv run mkdocs serve
```

瀏覽器開啟 <http://127.0.0.1:8000/>。儲存 Markdown 或配置後，預覽會自動重新整理；在終端按 `Ctrl+C` 停止。

需要嚴格檢查文件配置和連結時執行：

```bash
uv run mkdocs build --strict
```

構建成功後，靜態網頁位於 `site/`。嚴格檢查會將警告視為錯誤；普通釋出命令未啟用嚴格模式，仍應檢視輸出中的警告並修複相關問題。

## 4. 推送和釋出 { #4 }

先確認當前分支與改動範圍：

```bash
git branch --show-current
git status --short
git diff -- docs/zh-TW/doc-webpage.md mkdocs.yml
```

以提交本頁及導航修改為例：

```bash
git add docs/zh-TW/doc-webpage.md mkdocs.yml
git commit -m "docs: add documentation website guide"
git push origin HEAD
```

按實際修改的檔案調整 `git add` 列表。以上 Git 命令儲存並推送文件原始碼；網頁釋出使用下面的命令：

```bash
uv run mkdocs gh-deploy
```

該命令會構建當前本地文件，將生成的靜態網頁提交到 `gh-pages` 分支並推送到 `origin`，需要當前 Git 賬號有倉庫推送許可權。它使用當前工作區的內容，釋出前應確認改動範圍；無需手動提交 `site/`，也無需切換到 `gh-pages` 分支。

GitHub 倉庫的 **Settings → Pages → Build and deployment → Source** 應選擇 **Deploy from a branch**，分支選擇 **`gh-pages`**，目錄選擇 **`/ (root)`**。首次釋出生成該分支後即可選擇。

命令成功後，等待 GitHub Pages 更新，再開啟[線上文件](https://gty5678.github.io/darkeye/)檢查內容；如瀏覽器仍顯示舊內容，可嘗試強制重新整理。

## 5. 多語言文件 { #5 }

以 `docs/zh/usage.md` 為原稿，將變更同步到 `docs/zh-TW/usage.md`、`docs/ja/usage.md` 和 `docs/ko/usage.md`。請一起提交原稿與譯文。新增頁面時，也請在 `mkdocs.yml` 的 `nav_translations` 補上各語言的導覽標題。

各語言分別發布於網站根目錄、`/zh-TW/`、`/ja/` 和 `/ko/`，路徑皆相對於 GitHub Pages 的 `/darkeye/`。暫無譯文的頁面會顯示簡體中文原稿。

相對連結沿用 `usage.md` 等原稿檔名，螢幕截圖可共用 `resources/`。翻譯時保留命令、程式碼識別碼、URL 和章節錨點，讓各語言的連結都能抵達同一節。

## 6. 常見問題 { #6 }

- **提示找不到 `mkdocs`**：確認在倉庫根目錄執行命令，已經建立 `.venv`，並重新執行 `uv pip install -r requirements-docs.txt`。
- **本地埠被佔用**：使用 `uv run mkdocs serve -a 127.0.0.1:8001`，然後訪問 <http://127.0.0.1:8001/>。
- **頁面沒有出現在導航中**：檢查 `mkdocs.yml` 的 `nav` 是否包含該檔案，路徑和大小寫是否正確。
- **原始碼已推送但網頁沒更新**：還需要執行 `uv run mkdocs gh-deploy`，並確認 Pages 使用 `gh-pages` 分支的根目錄。
- **釋出失敗**：檢視本地命令的錯誤輸出。構建錯誤需修復文件或配置；Git 推送錯誤需檢查 `origin` 地址、SSH / HTTPS 認證和倉庫寫入許可權。
