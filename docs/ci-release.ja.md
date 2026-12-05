# GitHub Actionsが公開されました { #github-actions }

`Native Release`は,Windows x64とmacOS ARM64で構築,テスト,パッケージを完了した後,統一的にリリースされた.

| 製品 | 移動する |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub のリリース |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

プラットフォームは`windows-x64`と`macos-arm64`で,それぞれのリストは互いに覆われません.

## リポジトリ配置 { #_1 }

GitHubのリポジトリに Settings → Secrets and variables → Actions を追加する

- Secret `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2コントローラで提供された S3 APIエンドポイントを設定)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`:対応する Secret Access Key.
- 変数 `R2_BUCKET`:目標バケットの名前

R2証明書には目標バケットのオブジェクトの読み書き権限が必要です.GitHubは`GITHUB_TOKEN`のワークフロー自带を使用し,jobを公開しました `contents: write`が宣言されました.

R2 バケットを定義ドメイン名または Worker でマッピングする `https://darkeye.win/`既存のクライアントで読み取れる. `https://darkeye.win/updates/stable/{target}/latest.json`リストのダウンロードアドレスは: `https://darkeye.win/releases/<文件名>`R2にアップロードすると,ドメイン名や Workerが配置されない. `latest.json` エッジキャッシュを禁用し,古いキャッシュの更新遅延を回避します。

## 触発する { #_2 }

- 手動 Run ワークフロー: `publish`を選べば外に出される.選べない場合はActions artifactsのみを作成し保存する.
- `v*`タグを推す:自動で作成してリリースされ,タグは `CMakeLists.txt`のバージョンと完全に一致する必要があります.例えば `v1.2.5`.
- プロジェクトバージョンでタグを作成し,本作の commitを指します。

2つの更新パックがアップロード完了した後,各プラットフォームのリストを更新し,最後に GitHub Release を公開します。失敗した場合,稿は保存され,再テストできます.既に公開された同バージョンの Release が覆われることを拒否されます.

ダウンロードされたアーティファクトをローカルで確認する (`Darkeye-windows-x64/`と`Darkeye-macos-arm64/`の2つのサブカタログを保持する):

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

参照:[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。
