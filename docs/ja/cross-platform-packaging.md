# 双プラットフォーム構築とリリース { #_1 }

各プラットフォームは環境準備から製品受付までの独立した操作文書まで:

- [Windows x64](windows-packaging.md)
- [macOS arm64](macos-packaging.md)

## サポート範囲 { #_2 }

公式にはWindows x64とmacOS ARM64がサポートされています. Linuxは構築,インストール,または自動更新など提供されていません.

- Qt ** 6.12.0または更新された Qt 6 **;;C++20、CMake 3.25+、Ninja、Python 3.9+
- Windows x64:MSVC 2022; `.7z`と Inno Setup `.exe`を搭載する.
- macOS ** arm64 **:Xcode 16+,macOS 14.4+;ポータブルな `.zip`と `.dmg`をインストールする.

Qtの最小オペレーティングシステムは,実際に使用されたQtキットによって決定される.更新バージョンを使用する際にシステムの要求を再確認する必要があります.
このプロジェクトはQtのプライベート APIを使用しているため,各リリースパケットは他の Qtバージョンを混ぜないために,その対応するQtオペレーティング・ライブラリを持ち込む必要があります.

参照:[Qtサポートプラットフォーム](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake部署](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## ディレクトリとデータ { #_3 }

| 内容 | Windows | macOS |
| --- | --- | --- |
| プログラム | インストールディレクトリ/Darkeye.exe | Darkeye.app/Contents/MacOS/Darkeye |
| 配置,知識庫の種子,ライセンスのみ | プログラムディレクトリ | .app/Contents/Resources |
| 標準モデルデータ | Qt AppLocalDataLocation | Qt AppLocalDataLocation |
| 運行標識 | アップ版/portable.ini | .app外同級型 portable.ini |
| 携帯データ | DarkEye/data | DarkEye/data |

知識庫は最初にインストールリソースのコピーからデータディレクトリの`avwiki/`に運行され,その後編集とダウンロード更新の両方がこのコピーを書き込みます.既にあるコピーは起動またはアップグレードが覆われず,ユーザーが削除したページは次の起動時に再現されません.元のインストールディレクトリにある知識庫は変わらず保存されます.

`--config-dir`, `--avwiki-dir`, `--data-dir`はデフォルトディレクトリを明らかに覆うことができます. `--avwiki-dir`は,直接呼び出し者が指定した作業知識庫を使用して自動起動しないことを示します。
データディレクトリ優先順位:命令行 > `DARKEYE_DATA_DIR` > `portable.ini` > Qtシステムユーザーディレクトリ. 携帯配置が故障したり,データが書き留まらないときのエラーを報告し,静かにデータベースを切り替える.

知識庫 ZIPは`tar`の利用システムを更新し,ツール不足により明らかにエラーが発生します。

ポータブルアップグレードの代替プログラムの一部は,`data/`を保持する.MacOSユーザーは `.app`を読み込みのみではなく,書き込み可能な場所に移動して開く必要があります.システム証明書に保存されているパスワードは依然としてシステムアカウントに縛られ,交換機器が再入力する必要があります.データベース内の外部メディアの絶対経路も自動的に他のシステムの経路に変換されません.


両プラットフォームの毎週自動チェックと設定ページ手動チェックは,独立した更新器を使用します。 ユーザーが確認した後に主プログラムを退却し,更新器からダウンロード・SHA-256を検証し,プログラムファイルをカバーして再起動します。 失敗時にロールアウトします。 古い`DarkEyeUpdater.exe`と上層の`package`リストが不適合です.

### 自動更新が公開 { #auto-update-release }

- 更新パケットは `https://darkeye.win/releases/`に直接アップロードされ,バージョン番号のディレクトリを作成しない.ファイル名はバージョン番号を保持する.例えば `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`.

- 各ネイティブプラットフォームは独立した更新器を構築し,このプラットフォームの製品を`resources/updater.exe` (Windows) または`resources/updater` (macOS) に配置する.
- 包装前に下記で使用する `uv` 圧縮依存を設置する `zstandard`。
- `tools/package.py`は `Darkeye-版本-平台-架构-update.tar.zst`と SHA-256を含む `latest.json`を追加生成する.Windowsの更新 tar.zst はパッケージなしのディレクトリ;macOSの更新包には,上層のみの `Darkeye.app/`が含まれ,完全なアプリケーションが置き換えられ,古いファイルを清掃されます.更新包には,プログラムのみが含まれ,データやポータブル配置を含まない;パッケージ内に元の相対的な符号リンクと実行可能な権限が保持され,リピートされた保存リンクの目標が繰り返されない;更新器は解封完了後,安全な内部リンクを再生します。外部リンク,ループリンク,空包は生成を拒否します。tar.zstは完全テストを経て正式な製品校園に変更されるまで,JSONのSHA-256は最終パッケージから自動計算;インストールおよびポータブルモードを使用します。
- 既定更新アドレステンプレートは`apps/desktop/app_config.h`によって定義される. `{target}`は,現在のアプリケーションによる構築目標の代替として`windows-x64`または`macos-arm64`に変更されます. パッケージでリリースされた`config/update.ini`は,既定値をカバーするために`LatestJsonUrl`を記入できます.
- 各プラットフォームのリストは独立してリリースされ, `latestVersion`、 `releaseNotes`、 `packages`と構成される; `packages`はターゲット名キーとして,各項目には HTTPS `url`と本物の `sha256`が含まれる.
- tar.zst をバージョンアップして,ダウンロード可能なことを確認した後,生成された `latest.json` が対応する目標ディレクトリにアップロードされる (異なるプラットフォームのローカル製品も保存されるべき).
- Windows の更新ルートディレクトリは exe のディレクトリで,Mac は `.app` の rootディレクトリで (パッケージから `Darkeye.app/` を削除し,アプリケーションの内容を完全に置き換える) );更新器が最初にシステム一時的なディレクトリにコピーされ,日記がその一時的なディレクトリ内の `update.log` として実行されます.
- パッケージ内のファイルは再覆され,パッケージの外にはファイルが保存されており,`data`と上層の`portable.ini`が明らかに保護されています. 再起動時に元のデータ,配置,知識庫経路を戻します。
- プログラムディレクトリは書き換えられる;システム管理の読み込みのみのインストール位置は,システムインストールプログラムまたはパッケージ管理者によって更新される.アプリケーションは自動提升されません.

## UVをインストールしてパッケージング依存 { #packaging-dependencies }

`uv run python`を統一して実行します。 `uv`を最初にインストールし,プロジェクトルーツディレクトリに環境を準備します:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
uv run python tools/package.py
```

`uv venv`は,プロジェクト内の `.venv`を作成し,最初のパッケージ化や変更に依存した後にインストールするのみに依存している. `uv run`は仮想環境で動作する脚本を使用し,環境を手動的に活性化する必要はありません.

複製は Release が作成されたとき:

```sh
uv run python tools/package.py --skip-build
```

`--build-dir`を指定した構築ディレクトリを追加したり, `--test`で作成とテスト後にパッケージ化することもできます. `zstandard`は各プラットフォームの生成のための `.tar.zst`更新パック,JSONおよび SHA-256が自动生成される.

## 建設環境の準備 { #_4 }

両プラットフォームはそれぞれに対応する Qt Core/Gui 架構をインストールし (プライベートヘッドファイルを含む) ・ Widgets、HttpServer、WebSockets、Network、Sql、Svg、ShaderTools;テストにはQt Test が必要である. vcpkg を設定し,そのベースラインは `vcpkg.json` によって固定されている.

Windows：

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

脚本がMSVC環境に自動的に輸入され,VCPKG_ROOTを設定していない場合,Visual Studioを自主的に vcpkgと使用してみてください.Windowsのパッケージには7-Zipと Inno Setupが必要です.

macOS（Apple Silicon）：

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

`CMAKE_OSX_ARCHITECTURES=arm64`を強制する設定とデプロイ目標14.4です. `lipo`で再確認されるパッケージは,主プログラムにarm64のみが含まれます. Xcode Command Line Tools、Ninja、`ditto`、`codesign`、`hdiutil`が必要である.


オフスクリーンを完全に代用できないデスクトップセッションを必要とするネイティブインターフェースと GPU テスト.システムキーの文字列のテストは,macOSでデフォルトに跳ね上がり, `DARKEYE_TEST_SYSTEM_KEYRING=1`が設定されるのは,実際のキーリングが準備された後のみです.

すべてのプラットフォームは`--build-dir`で独立構築ディレクトリを指定し,`--clean`を再建し,`--dry-run`プレビューを用意する. macOSのCMakeが `macos-arm64-release[-tests]`に設定され,Windowsの元々のデフォルト名名は対応している.環境中のQt6_DIR、CMAKE_TOOLCHAIN_FILE、VCPKG_TARGET_TRIPLETはデフォルト値を覆うことができる.

## 包装を統一 { #_5 }

国内で実施される:

```sh
uv run python tools/package.py
```

または最初に構築してテストし,完成した Release テストを再利用して:

```sh
# 根据平台选择对应目录：
uv run python tools/package.py --skip-build --build-dir build/windows-msvc-release-tests
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--test` はパッケージ作成前に DarkEye のテストと Mosaic のプロトコルのスモークテストをビルドして実行します。失敗するとパッケージ作成を中止します。`--skip-build` は検証済みの DarkEye ビルドを再利用します。両オプションの併用はできません。パッケージ作成時は常に `apps/mosaic` から Mosaic を個別にビルドし、`mosaic.exe` または `mosaic` を DarkEye 本体と同じディレクトリに配置します。

- `--format portable|installer|both`:デフォルトで両方
- `--destination out/某目录/Darkeye-版本-平台-架构`: 隔離して一時保存のディレクトリと商品を公開します。
- すべての清掃と輸出は,`out/`項目内に制限される;ユーザーデータを含む一時保存ディレクトリおよび外部へのリンクは自動的に削除されません.
- バージョン番号は上層CMake `project(VERSION)`から取られ;更新パッケージ SHA256は`latest.json`に書き込み,個別の`.sha256`ファイルを生成しない.成功してインストール,携帯の一時保存ディレクトリおよび中間ファイルを清掃した.
- インストールリソースには,プロジェクト LICENSE、cgltf LICENSE、vcpkgが著作権に依存し,Qtのインストーラディレクトリから入手できるライセンスが含まれます. CMake `DARKEYE_QT_LICENSE_DIR`で指定可能なQtのライセンスディレクトリ;正式な配布の前に実際に使用するモジュールに関する完全な第三者の声明を検証する必要があります.

各バージョンでは4つの初配ファイルが生成され,他のプラットフォームは更新パッケージとリストを提供しています.

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```


macOSでは,公開の開発者 IDの署名と認証等に等しいものではなく,検証を構築するために使用される ad-hoc サインをデフォルトで実行します. `--mac-sign-identity` 本機の鍵串で準備されたDeveloper IDを指定します.正式な公開は,配送パックへの認証とスタプリングも必要です.この入力では自動的にアップロードまたは認証されません.参照 [Appleの配布説明書](https://developer.apple.com/documentation/xcode/packaging-mac-software-for-distribution)。

## GitHub Actions によるリリース { #_6 }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`) は Windows x64 と macOS arm64 のネイティブ環境でビルド、テスト、パッケージ化を行います。手動実行時の既定は Actions の成果物の保存です。`publish` を選ぶか `v*` タグをプッシュするとリリースを公開します。

| 製品 | 移動する |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub のリリース |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

プラットフォームは`windows-x64`と`macos-arm64`で,それぞれのリストは互いに覆われません.

### リポジトリ配置

GitHubのリポジトリに Settings → Secrets and variables → Actions を追加する

- Secret `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2コントローラで提供された S3 APIエンドポイントを設定)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`:対応する Secret Access Key.
- 変数 `R2_BUCKET`:目標バケットの名前

R2証明書には目標バケットのオブジェクトの読み書き権限が必要です.GitHubは`GITHUB_TOKEN`のワークフロー自带を使用し,jobを公開しました `contents: write`が宣言されました.

R2 バケットを定義ドメイン名または Worker でマッピングする `https://darkeye.win/`既存のクライアントで読み取れる. `https://darkeye.win/updates/stable/{target}/latest.json`リストのダウンロードアドレスは: `https://darkeye.win/releases/<文件名>`R2にアップロードすると,ドメイン名や Workerが配置されない. `latest.json` エッジキャッシュを禁用し,古いキャッシュの更新遅延を回避します。

### 触発する

- 手動 Run ワークフロー: `publish`を選べば外に出される.選べない場合はActions artifactsのみを作成し保存する.
- `v*`タグを推す:自動で作成してリリースされ,タグは `CMakeLists.txt`のバージョンと完全に一致する必要があります.例えば `v1.2.5`.
- プロジェクトバージョンでタグを作成し,本作の commitを指します。

2つの更新パックがアップロード完了した後,各プラットフォームのリストを更新し,最後に GitHub Release を公開します。失敗した場合,稿は保存され,再テストできます.既に公開された同バージョンの Release が覆われることを拒否されます.

ダウンロードされたアーティファクトをローカルで確認する (`Darkeye-windows-x64/`と`Darkeye-macos-arm64/`の2つのサブカタログを保持する):

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

参照:[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。

ツールの回帰テストは `uv run python tools/test_packaging.py` で実行できます。公開前に両環境のネイティブビルドとテスト結果を確認し、取得したパッケージをクリーンな環境で実行してください。
