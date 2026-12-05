# Windows 動作モードとリリースパッケージ { #windows }

`Darkeye.exe`は任意のディレクトリで動作する.標準モードではシステムユーザーデータディレクトリ,ポータルモードでは明確に指定されたデータディレクトリを使用する.インストール程序はプログラム部署,快捷方式および卸着入力のみを担当する.

## 標準モデル { #_1 }

`portable.ini`または公開データディレクトリが覆われていない場合,Qt `AppLocalDataLocation`を使用します。現在のアプリケーションマークの下では,Windowsの経路は `%LOCALAPPDATA%\Darkeye\Darkeye`です.モバイルプログラムファイルはデータベースとユーザー設定の位置を変更しません.

インストール版は `%LOCALAPPDATA%\Programs\Darkeye`にデフォルトで展開され,現在のユーザが管理者許可なくインストールし,スタートメニュー,可選なデスクトップ快捷方式と,インストールされたアプリケーションのアンテナ卸載入口を提供します。

標準プログラムディレクトリを直接他の場所へコピーする際には,インストールも行われず,標準モデルであり続ける.

## ポータブルモード:バージョンプログラムとデータ解読 { #_2 }

ポータブルパケット解压後の構造は以下のとおり.例バージョン番号が説明するために使用され,実際のバージョン番号はCMakeから来ています.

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

`portable.ini`は,データディレクトリを明確に指定する:

```ini
[Portable]
DataDirectory=../data
```

相対の経路は ** portable.ini のディレクトリ ** に根ざし,現在の作業ディレクトリとバージョンディレクトリ名とは関係ありません.また `profiles/user-a`、 `../shared-data` またはユーザー指定の絶対な経路を記入できます.

exe 同級の`portable.ini`のみをチェックし,父ディレクトリをチェックしない.各 `app-<版本>`はそれぞれ標識を含み,`../data`で上級データディレクトリをデフォルトで共有する;マークされた DataDirectoryのみが指定されていない場合もデフォルトで`../data`を使用します。

`Portable/DataDirectory`が明らかに空いているとき,または目標ディレクトリが書き込めないとき,起動し提示が失敗;システムディレクトリに戻り,別のデータベースを作成することはできません.標準のインストーラはポータブルモードとして認識される場所までインストールを拒否します。

経路選択優先順位: `--data-dir` (またはテスト/ツールの構成参数) → 互換性のある `DARKEYE_DATA_DIR`環境変数 → exe 同級の `portable.ini` → システムユーザーデータディレクトリ. 環境変数の相対値はプログラムディレクトリ解析で解析; 通常は環境変数を設定していない.

開始パラメータは `--config-dir <目录>`、`--avwiki-dir <目录>`、`--data-dir <目录>`指定,サポート `--参数=目录`・参数内の相対的な経路は起動時に作業ディレクトリで絶対的な経路に変換され;参数値が欠けているまたは空値は起動を終了します。 `<exe目录>/config`、`<exe目录>/avwiki`設定は,リソース配置のディレクトリであり,ユーザ `settings.ini` メディアは,

アプリケーション管理のデータベース,配置,画像,バックアップ,JSON,日記,キャッシュおよび一時ダウンロードディレクトリは,選択されたデータディレクトリに基づいています.システムネットワークキャッシュ,オペレーティングシステムの临时ファイルおよびセキュリティ証明書の保存は完全にシステム痕跡がないことを保証しません.WebDAV証明書は現在システム証明書管理者が保存しているため,モバイルデバイスでログインする必要があります.

## アップグレードとバージョンの変更 { #_3 }

新しいポータルバージョンは,`portable.ini`を含む `app-<新版本>`のみを追加し,上級の `data`全体を保持する.新しいリリースパッケージから新しいバージョンのプログラムディレクトリのみをコピー;既存のバージョンの標識が覆われていない.直接実行する対応版ディレクトリの `Darkeye.exe`です.

削除されたバージョンを削除するときにのみ対応を削除します `app-<版本>`バックアップ時にコピーする `data`知識庫と様々なバージョンの `portable.ini`完全にオフラインのバックアップをコピーする `DarkEye` 記録

同じデータ・カタログにアクセスする2つのバージョンを同時に起動しないでください. プログラム・カタログの復旧は,データベースを降低できるわけではありません.新しいバージョンがデータベースを移動する前にバックアップする必要があります.古いバージョンが新しいデータベースを読み取れるかどうかは,データベースの互換性によって異なります.

スタンダードモデルとポータブルモデルの共有 `-update.tar.zst` プログラム更新パック,元のディレクトリが覆われ,外ファイルは保存され;変更されていないものが存在している `portable.ini` パッケージ配備で自动更新する `updater.exe`システム一時的なディレクトリから起動し,古い呼び出しを停止する `DarkEyeUpdater.exe`・初めて配布されたポータブルフルパッケージとインストールプログラムは自動更新パッケージとして扱われません.[自動更新が公開](cross-platform-packaging.md#auto-update-release)。

## データの内部経路規則 { #_4 }

新しい配置には `Paths/Version=2`. `Paths/Database=public/public.db`などの相対的な経路がデータディレクトリから解析され,絶対的な経路は元のままである. 旧配置が初めて起動すると古い`data/`前線を削除し,他の自定义的相対的な経路は原始プログラムディレクトリの下にある絶対的な経路に変換される. 移行は構成のみ調整し,外部ファイルを移動しない.

知識庫は `--avwiki-dir`が指定したディレクトリを直接使用し,指定されていない場合 exe 同級の `avwiki`を使用し,データにコピーされない.編集,保存,知識庫更新の両方がそのディレクトリを操作する.代替版の前に知識庫の修正を自主的に保持する必要がある.

<a id="windows-packaging"></a>

## Windows インストールとポータル版の生成方法 { #windows_1 }

### 1. 環境を準備する { #1 }

Windows x64で以下のツールを用意し,具体的なコンパイル環境の配置を参照 [開発準備](development.md)：

| ツール | 目的 | 脚本要求 |
| --- | --- | --- |
| Python 3.9+ | 実行 `tools/package.py`、`tools/build.py`  | 通過した `uv` 仮想環境を作成し,インストールする `tools/requirements-packaging.txt` 圧縮による依存 |
| Visual Studio C++ ツールチェーン | 主要プログラムを編成する | MSVC x64と Windows SDK;脚本が開発環境を自動ロードする |
| CMake,Ninja,Qt,vcpkg 依存 | 配置,構築,運用データベース部署 | CMake 3.25+;現在 Qt 6.12.0 MSVC 2022 64-bit キットで設定されている |
| 7-Zip | 運搬式圧縮包を製造・テスト | パートで `7zz` / `7z` / `7za`プログラムファイルの下にある `7-Zip/7z.exe`  |
| Inno Setup | Windows インストールプログラムを編入する |  `ISCC.exe`脚本をインストールして `tools/installer.iss`  |

端末に`Qt6_DIR`と`VCPKG_ROOT`を設定し,本機のインストール位置に応じて経路を調整します。 `Qt6_DIR`は,`Qt6Config.cmake`を含むディレクトリを指します。

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

Inno Setup 6.7.3 がインストールされている. `C:/Program Files (x86)/Inno Setup 6/`編集者全体の経路は `C:/Program Files (x86)/Inno Setup 6/ISCC.exe`・現在のパッケージングスクリプトは,追加配置なしで自動的にこの経路を見つけることができます. `out/` 編集者とその配備ファイルを削除する.

Inno Setup コンパイラは次の順序で検索します:命令行 `--iscc`は路線を指定し,PATHの `ISCC`は,項目内の `out/tooling/inno/ISCC.exe`, `C:/Program Files (x86)/Inno Setup 6/ISCC.exe`, `C:/Program Files/Inno Setup 7/ISCC.exe`です.コンパイラが他の位置に装着するときに `--iscc`を指定します。

### 2. リポジトリ根ディレクトリで包装を実行する { #2 }

PowerShellを起動して,根の `CMakeLists.txt`と `tools`を含むリポジトリディレクトリに切り替えて実行します:

`uv`をインストールする必要があります)

```powershell
uv venv
uv pip install -r tools/requirements-packaging.txt
```

仮想環境で動作するパッケージングスクリプトは,手動のアクティベーションを必要としません. `uv run`詳細[インタープラットフォーム依存のインストール説明書](cross-platform-packaging.md#packaging-dependencies)。

```powershell
# 默认：编译 Release，生成便携包和安装包
uv run python tools/package.py
```

脚本は `windows-msvc-release`の配置預設と `release`の設定を自動で使用し,ディレクトリを `build/windows-msvc-release`として構築します。

唯一の1つが生まれる

```powershell
# 便携版：只需要 7-Zip，不需要 Inno Setup
uv run python tools/package.py --format portable

# 安装版：只需要 Inno Setup，不需要 7-Zip
uv run python tools/package.py --format installer

# 指定 Inno Setup 编译器位置
uv run python tools/package.py --format installer --iscc "C:/path/to/ISCC.exe"
```

他の一般的な方法:

```powershell
# 已完成当前源码的 release 构建，只重新暂存、部署依赖和打包
uv run python tools/package.py --skip-build

# 清除发布构建目录并全量编译，再生成两个包
uv run python tools/package.py --clean

# 只显示步骤，不执行构建、覆盖或打包
uv run python tools/package.py --dry-run
```

`--skip-build` 固定読み `build/windows-msvc-release`. ソースコードまたはバージョン番号の変更後,古いプログラムを使用しないように,正常に構築し再パッケージする必要があります.

### 3. 作成されたファイルを取得する { #3 }

バージョン番号は,`CMakeLists.txt`のルーツ `project(Darkeye VERSION ...)`を自動的に読み取ります.

| 製品 | デフォルト出力位置 | 製造ツール |
| --- | --- | --- |
| 携帯版 |  `out/Darkeye-<版本>-windows-x64-portable.7z`  | 7-Zip |
| インストール版 |  `out/Darkeye-<版本>-windows-x64-setup.exe`  | Inno Setup |

`1.2.5`の現在のバージョンは:

```text
out/
├── Darkeye-1.2.5-windows-x64-portable.7z
└── Darkeye-1.2.5-windows-x64-setup.exe
```

**は現在ポータブル版形式は`.7z`であり,`.zip`ではない. **のインストールパッケージが生成された後に本機で自動的にインストールされません. `setup.exe`を実行するだけで快捷方式を作成し,登録項目を卸すだけです.

`DarkEye`のポータブルバッグ解圧後層:

```text
DarkEye/
├── app-1.2.5/
│   ├── portable.ini    # [Portable] DataDirectory=../data
│   ├── Darkeye.exe
│   └── ...依赖、只读配置和初始知识库
└── data/              # 发布包中为空，运行后保存用户数据
```

2つの正式リリースパッケージは開発者のデータベース,画像,パーソナル配置または`seed-data`を含まない.標準インストールパッケージには携帯配置や標識も含まれていません. `resources/updater.exe`は本プラットフォーム提供される前にリリースされます.パッケージは自動的に更新するためのプログラム `tar.zst`とプラットフォームのリストを同時に生成します。

### 4. 脚本が実際に実行されるステップ { #4 }

1. CMakeを配置し,release主プログラムをコンパイルする.
2. `cmake --install`を実行し,プログラムとQtや第三者のDLLを `out/Darkeye-<版本>-windows-x64-install`に一時的に保存します。
3. 必要な書類をチェックし,携帯配置または開発機器データを標準プログラムディレクトリに混ぜることを拒否し,未使用なオペレーティング・ライブラリーやツールメーターデータを清掃します。
4. ポータブル版が作成されたとき,同じプログラムを`out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`にコピーし, exe 同級の`portable.ini` (`DataDirectory=../data`) と上級空の`data`を作成し,7-Zip圧縮を呼び出し, `7z t`の校閲完整性を確認します。
5. インストール版が作成されたとき,`ISCC.exe`を `tools/installer.iss`に呼び出し,標準程序の一時保存ディレクトリをパッケージして exeをインストールします。

実行庫清掃規則は `tools/package.py`にあります: VCインストーラ,ソフトウェア OpenGL ライブラリ,SQLドライブ以外の SQL Drive,QML调整插件および `.qmltypes`ツールメーターを削除します。現在の Windows 染色は Direct3D 11 を使用し, Direct3D 12 Shader Model 6 を使用する `dxcompiler.dll`, `dxil.dll`,および無効な TUIO タッチ入力插件 `plugins/generic/qtuiotouchplugin.dll`を削除します。 Direct3D 11 コンパイルカラーの `d3dcompiler_47.dll`,および画像フォーマット,SVGアイコン,TLS,ネットワーク状態,Windows 平台,スタイル插件を保持する必要があります. その後,3D 12 Shader Model 6 または TUIO を有効にすると,同步調節規則を削除する必要があります.

再包装は,相応の公開暫定保存ディレクトリと同名の製品を覆う. 携帯暫定保存ディレクトリがユーザーデータを含んでいる場合,脚本が清掃を拒否する. 日常使用は,暫定保存ディレクトリ内の程序を直接長期間実行せず,別々の位置に圧縮すべきである.

### 5. CMake Installと正式発表のパッケージ { #5-cmake-install }

CMakeの配置は `windows-msvc-debug`, `windows-msvc-debug-tests`, `windows-msvc-release`, `windows-msvc-release-tests`と設定され,対応構成は `debug`, `debug-tests`, `release`, `release-tests`と設定されています.

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release --target Darkeye
cmake --install build/windows-msvc-release --config Release
```

標準的な出力 `out/install/release`プログラム同級を含む `config/` そして `avwiki/`。`tools/package.py` この標準程序の配置では,インストールパッケージを包装する. `portable.ini` 高級空間のデータも開発データを複製していない.

一般的な開発は作れない `portable.ini`exeの同級で作成されることもありません `data`・VS Codeの调整配置は,参数を起動してプロジェクトルーツカタログを使用する `config/`、`avwiki/` そして `data/`・直接ダブルクリックして,無標識 build ディレクトリ exe でシステムユーザーデータディレクトリを使用する.`tools/run.ps1` 3つのパラメータでプロジェクトディレクトリをデフォルトで使用する `-ConfigDirectory`、`-AvwikiDirectory`、`-DataDirectory` 単一のカバー

## 古い携帯ディレクトリから移動 { #_5 }

古いプログラムを取り出し,データをバックアップし,古いプログラムを `<exe目录>/data` 完全複製して新しいものに `DarkEye/data`旧バージョンの知識庫は exe等級である場合 `avwiki` 改装したものを複製して `DarkEye/app-<版本>/avwiki`保護されたもの `--avwiki-dir` 保存ディレクトリを指定します。 exe等級を確認する `portable.ini` 方向を向ける `../data`再び起動 `app-<版本>/Darkeye.exe`。

旧配置が古い程序ディレクトリに依存する自定义相対的な経路を含んでいる場合,移行前に絶対的な経路に変更するか,移動後に再配置すべきである.新しいバージョンの相対的な経路は共有データディレクトリに基づいたものとする.

## フォローアッププラットフォーム移植 { #_6 }

Qtで標準モデルデータ位置 `AppLocalDataLocation` アクセス;ポータブル配置とバージョンディレクトリ規則は Windows API―macOSに依存しない `.app/Contents/Resources` 布局とパッケージは,部署や署名に依存し,macOSで確認される必要があります.
