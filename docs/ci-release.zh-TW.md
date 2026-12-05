# GitHub Actions 釋出 { #github-actions }

`Native Release` 在 Windows x64 和 macOS ARM64 完成構建、測試、打包後，統一發布。

| 產物 | 去向 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
| `*-setup.exe` / `*-setup.dmg` | 同一個 GitHub Release |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

平臺分別為 `windows-x64` 和 `macos-arm64`，各自的清單不會覆蓋對方。

## 倉庫配置 { #_1 }

在 GitHub 倉庫 Settings → Secrets and variables → Actions 新增：

- Secret `R2_ENDPOINT_URL`：`https://<ACCOUNT_ID>.r2.cloudflarestorage.com`（以 R2 控制檯提供的 S3 API endpoint 為準）。
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`：對應的 Secret Access Key。
- Variable `R2_BUCKET`：目標 bucket 名稱。

R2 憑證需要目標 bucket 的物件讀寫許可權。GitHub 使用工作流自帶的 `GITHUB_TOKEN`，釋出 job 已宣告 `contents: write`。

將 R2 bucket 透過自定義域名或已有 Worker 對映到 `https://darkeye.win/`，保持上述物件路徑原樣可公開訪問。現有客戶端讀取 `https://darkeye.win/updates/stable/{target}/latest.json`，清單內下載地址為 `https://darkeye.win/releases/<文件名>`。上傳到 R2 本身不會配置域名或 Worker。為 `latest.json` 禁用邊緣快取，避免舊快取延遲更新。

## 觸發 { #_2 }

- 手動 Run workflow：勾選 `publish` 才會對外發布；不勾選時只構建並儲存 Actions artifacts。
- 推送 `v*` 標籤：自動構建併發布，標籤必須與 `CMakeLists.txt` 的版本完全一致，例如 `v1.2.5`。
- 手動釋出會使用專案版本建立標籤，指向本次構建的 commit。

先校驗兩個平臺全部檔案、更新地址和 SHA256，再上傳四個發行檔案到 GitHub 草稿 Release。兩個更新包均上傳完成後，才更新各平臺清單，最後公開 GitHub Release。失敗時草稿保留，可重試；已經公開的同版本 Release 會被拒絕覆蓋。兩個平臺的 R2 清單無法跨物件原子更新，部分失敗時可重試工作流。

本地檢查下載後的 artifacts（保留 `Darkeye-windows-x64/` 和 `Darkeye-macos-arm64/` 兩個子目錄）：

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

參考：[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。
