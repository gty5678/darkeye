# ドキュメントサイト { #_1 }

DarkEye のドキュメントサイトは MkDocs と Material テーマで生成します。Markdown を編集したら、`uv run mkdocs gh-deploy` でビルドして公開できます。

## 1. ファイルと公開先 { #1 }

| 内容 | リポジトリ内のパスまたは公開先 |
| --- | --- |
| ドキュメント原稿 | `docs/zh/`、`docs/zh-TW/`、`docs/ja/`、`docs/ko/` に同名の Markdown ファイルを配置し、画像は `docs/resources/` で共有します。同じ文書をアプリの「ヘルプ」タブでオフライン閲覧できます。 |
| このページ | `docs/ja/doc-webpage.md` |
| サイト名、ナビゲーション、テーマの設定 | `mkdocs.yml` |
| Python の依存関係 | `requirements-docs.txt` |
| 公開ブランチ | `gh-pages`。`mkdocs gh-deploy` が生成してプッシュ |
| ローカルのビルド出力 | `site/`。Git の管理対象外 |
| オンラインドキュメントのトップ | <https://gty5678.github.io/darkeye/> |
| このページの公開先 | <https://gty5678.github.io/darkeye/doc-webpage/> |

以下のコマンドは、`mkdocs.yml` があるリポジトリのルートで実行します。

## 2. ドキュメント環境のセットアップ { #2 }

uv と Git が必要です。Qt のインストールや C++ のコンパイルは不要です。

uv をインストールします。すでにインストール済みの場合はスキップしてください。

### macOS

```bash
curl -LsSf https://astral.sh/uv/install.sh | sh
```

### Windows PowerShell

```powershell
powershell -ExecutionPolicy ByPass -c "irm https://astral.sh/uv/install.ps1 | iex"
```

インストール後はターミナルを開き直し、リポジトリのルートで環境を作成して必要なパッケージをインストールします。

```bash
uv venv --python 3.13
uv pip install -r requirements-docs.txt
```

上のコマンドはルートの `.venv` を使います。以降は `uv run` から実行できます。仮想環境はコミット対象から外してください。

## 3. 編集・プレビュー・ビルド { #3 }

`docs/` の Markdown を編集します。ページを追加する際は、`mkdocs.yml` の `nav` にも追加します。

```yaml
nav:
  - 文档与网页: doc-webpage.md
```

パスは `docs/` からの相対パスで記述し、コロンの後にスペースを入れます。既存のナビゲーション項目はそのまま残します。

ローカルプレビューを開始します。

```bash
uv run mkdocs serve
```

ブラウザで <http://127.0.0.1:8000/> を開きます。ファイルを保存すると自動で再読み込みされます。停止するにはターミナルで `Ctrl+C` を押します。

設定やリンクを厳密に確認するには次を実行します。

```bash
uv run mkdocs build --strict
```

ビルド結果は `site/` に出力されます。厳密モードでは警告がエラーになります。通常の公開時も出力された警告を確認してください。

## 4. プッシュと公開 { #4 }

作業ブランチと変更範囲を確認します。

```bash
git branch --show-current
git status --short
git diff -- docs/ja/doc-webpage.md mkdocs.yml
```

このページとナビゲーションをコミットする例です。

```bash
git add docs/ja/doc-webpage.md mkdocs.yml
git commit -m "docs: add documentation website guide"
git push origin HEAD
```

`git add` には実際に変更したファイルを指定してください。上のコマンドは原稿をプッシュします。サイトの公開には次を実行します。

```bash
uv run mkdocs gh-deploy
```

このコマンドは作業ツリーの内容からサイトをビルドし、生成ファイルを `gh-pages` にコミットして `origin` へプッシュします。公開前に変更内容とプッシュ権限を確認してください。`site/` の手動コミットやブランチの切り替えは不要です。

GitHub の **Settings → Pages → Build and deployment → Source** で **Deploy from a branch** を選びます。公開するブランチは **`gh-pages`**、フォルダーは **`/ (root)`** です。

GitHub Pages の更新後に[オンラインドキュメント](https://gty5678.github.io/darkeye/)を開きます。古い内容が引き続き表示される場合は、ブラウザで強制再読み込みしてください。

## 5. 多言語ドキュメント { #5 }

`docs/zh/usage.md` を原稿として、変更を `docs/zh-TW/usage.md`、`docs/ja/usage.md`、`docs/ko/usage.md` に反映します。原稿と翻訳は一緒にコミットしてください。ページを追加する場合は、`mkdocs.yml` の `nav_translations` に各言語のタイトルも追加します。

GitHub Pages の `/darkeye/` を基準に、簡体字中国語はルート、繁体字中国語は `/zh-TW/`、日本語は `/ja/`、韓国語は `/ko/` で公開されます。翻訳がまだないページでは簡体字中国語の原稿が表示されます。

相対リンクには `usage.md` など原稿のファイル名を使います。画像は `resources/` から共有できます。翻訳時はコマンド、コード内の識別子、URL、見出しのアンカーを維持してください。

## 6. よくある質問 { #6 }

- **`mkdocs` が見つからない**。リポジトリのルートに `.venv` があることを確認し、`uv pip install -r requirements-docs.txt` を再実行します。
- **ローカルポートが使用中**。`uv run mkdocs serve -a 127.0.0.1:8001` を実行し、<http://127.0.0.1:8001/> を開きます。
- **ページがナビゲーションに表示されない**。`mkdocs.yml` の `nav` にページがあり、パスの大文字小文字が合っているか確認します。
- **プッシュ後もサイトが更新されない**。`uv run mkdocs gh-deploy` を実行し、Pages の公開元が `gh-pages` 直下か確認します。
- **公開に失敗する**。ローカルの出力を確認します。ビルドエラーなら設定や原稿を、プッシュエラーなら `origin` の URL、SSH / HTTPS 認証、書き込み権限を確認します。
