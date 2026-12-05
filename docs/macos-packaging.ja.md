# macOS arm64 インストール,コンパイル,実行,パッケージ { #macos-arm64 }

この記事は,Apple Silicon Macの環境準備から始まり,Darkeyeをコンパイルする方法を説明します。 実行テストを行い,ポータブルZIPを生成し,DMGをインストールします。コマンドは端末で実行されます.

主要プログラムと示例は,Apple Silicon,21,MacOS SDK27,Qt 6.12.0およびCMake 3.30.5で原生コンパイルを完了しました.リポジトリ内の vcpkgオーバーレイは,現代のmacOS SDKとの固定ベースライン内 zlib/libpngの互換性を修正しました.Windowsは元のコンパイル部門を維持しています.最低限のシステムバージョンとクリーンなマシン動作はまだ本文末での承認が必要です.

`uv run python tools/package.py`の完全なコンパイル・デプロイメント・パッケージングプロセスと`--skip-build --build-dir build/macos-arm64-release`は,ポータブルZIP生成およびDMGインストールに成功している.検証にはZIP完全性,ポータブルマークと外部データディレクトリ,アプリケーションアドホック署名,DMGコンテンツリストが含まれています.この検証は旧バージョンのPKGプロセスのために,現行のDMGプロセスは再確認が必要です.実行されていないシステムインストールまたは開発者 ID証明書が必要です.実行前にQt,vcpkg,CMake 3.x環境を設定します。

この環境ではすべてのテスト目標がコンパイルできる.ネイティブ CTestは58/70で,起動を伴う,UIの煙煙,3D/DVD演示の煙煙),データベースマッチング,経路/インターフェースを言及するGPU/DPRのチェックに関する12項が失敗したがまだ全部通過していない.リリースツールの4項のテストが通過した.この検証は本機デフォルトシステム部署目標に基づいて構築されているため,macOS 14.4の実行互換性の確認を構成しない.

## 0. 現在のコンピュータを直接使用する { #0 }

本節は,すでに完成した依存準備を完了したコンピュータに適用されます.新しいコンピューターは第1節からインストール開始し,本節の vcpkg経路を直接複製しないでください.

脚本構築は `$HOME/Qt/6.12.0/macos`と `$HOME/.local/share/vcpkg`を自動的に識別します。 PATHでCMake 4が選択された場合,Qt付属した CMake 3.xが優先される.本機依存しているときに環境変数を設定せずに`uv run python tools/package.py`を実行できます.明示的に設定された Qt/vcpkg/toolchain経路が優先されます. CMakeを直接実行する際には以下の環境変数を使用します。

端末が起動するたびに:

```sh
cd /Users/yin/Desktop/darkeye
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export VCPKG_ROOT="$HOME/.local/share/vcpkg"
cmake --version
```

CMake 3.xの輸出を確認します。 変更による最初の使用またはパッケージ化後,先は uv環境を準備します:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

操作環境を手動で起動する必要はありません. 下記のコマンドを選択してください:

| 目的 | 命令 |
| --- | --- |
| Release を編入する |  `uv run python tools/build.py --config Release`  |
| 実行したコンパイル後のアプリケーション |  `open build/macos-arm64-release/apps/desktop/Darkeye.app`  |
| 携帯版とインストール版を組み立て,同時に梱包する |  `uv run python tools/package.py`  |
| 既存の Release を直接複製してパッケージ化します |  `uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release`  |
| 携帯のZIPのみを生成する |  `uv run python tools/package.py --format portable`  |
| DMGをインストールするだけで生成 |  `uv run python tools/package.py --format installer`  |

現在バージョン 1.2.5 の製品は`out/Darkeye-1.2.5-macos-arm64-portable.zip`と`out/Darkeye-1.2.5-macos-arm64-setup.dmg`で,同時に`.tar.zst`更新パッケージを生成します。 `latest.json` (内蔵更新パッケージ SHA256) 〜ポータル版が完全に解圧された後に動作する必要があります.

本機は独立した vcpkg Git リポジトリを使用します。最初の配置では,CMakeが`vcpkg.json`によって FreeType、msdfgenおよびその依存性をインストールします。 `build/`を清掃した後,再配置により,構築されたファイルとプロジェクト依存性のディレクトリを再生成されます.

## 1. システムとツール・チェーンの確認 { #1 }

| プロジェクト | 要求 |
| --- | --- |
| CPU | アップルシリコン,ターミナルとPythonは全て arm64で動作します。 |
| 最低のオペレーティングシステム | MacOS 14.4 に設定されている |
| ツールチェーンの構築 | Apple Clang と macOS SDK (コマンドラインツールを使用) を使用し,全Xcodeも利用できます. |
| Qt | 6.12.0または更新された Qt 6,macOS Desktop kitは arm64を搭載する必要があります |
| 構築ツール | CMake 3.25–3.x、Ninja、Python 3.9+、Git |
| 管理に頼る | vcpkg,目標三角形は arm64-osx |
| 包装ツール | ditto、code design、lipo、hdiutil システムと開発ツールによって提供されています |

建築をチェックする

```sh
uname -m
uv run python -c 'import platform; print(platform.machine())'
```

両コマンドは `arm64` を表示する. Rosetta のx86_64端末や Python を使用しないでください;このプロジェクトはIntel パッケージを生成しません.

Apple Command Line Tools をインストールする前に,起動ウィンドウでインストール完了後確認します:

```sh
xcode-select --install
xcode-select -p
xcrun clang++ --version
xcrun --show-sdk-path
```

インストールされたとき,再インストールする必要はありません.本作は `/Library/Developer/CommandLineTools`ツールチェーンの使用でコンパイルします。完全なXcodeをインストールする場合は,最初の起動初期化を実行し,そのツールチェーンの選択を行う:

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
sudo xcodebuild -runFirstLaunch
xcode-select -p
xcrun clang++ --version
```

Xcodeが他の場所にインストールされている場合,最初のコマンドの経路を置き換える. 機械システム構築に必要なことは,最小限のオペレーティングシステムを適用する事と二重である.目標14.4をデプロイすることはすべてのバージョンのXcodeが14.4にインストールできるわけではありません.[Qtサポートプラットフォーム](https://doc.qt.io/qt-6/supported-platforms.html)

Homebrewがインストールされた場合,一般的なツールのために使用できます.

```sh
brew install ninja uv git pkg-config
ninja --version
uv run python --version
git --version
pkg-config --version
```

Homebrew インストールとサポートシステム要求参照[公式説明](https://docs.brew.sh/Installation)・現在のシステムがサポート範囲内にない場合,CMake、uvなどのツールから別々に公式チャネルをインストールできます.※Python 脚本統一は uvを通じて行われます.※Qt を Homebrew でインストールする必要はありません;次のステップは明確なバージョンの Qt キットを使用します.

また,CMake 3.25  ⁇ 3.x をインストールする:Qt インストーラの Tools 中から CMake を選択できます (*3.30.5) または自主的に CMake 3.x をインストールします.現在の vcpkg バスラインには古いバージョンの Brotli が含まれていますが,その CMake の最小版は CMake 4 に対応していないことを宣言しています.したがって,ホームブルーがデフォルトでインストールした CMake 4 ・Qt 付属している CMake を直接使用しないでください.

```sh
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
cmake --version
```

## 2. Qtをインストール { #2-qt }

通過した [Qt Online Installer](https://www.qt.io/download-qt-installer-oss) 設置 **Qt 6.12.0 の macOS デスクトップキット**Qt 6 のバージョンは,以下の内容を含みます.

- Qt Core,Gui,Widgets,Network,Sql,Testなどの基本的なモジュールです.
- Qt Gui/Core の対応バージョンのプライベート開発ヘッドファイル;プロジェクトはQt プライベート API を使用します。
- Qt HttpServer,WebSockets,Svg,ShaderTools モジュールや構築ツール

これらのモジュールは,同じQtのインストールから来る必要があります.現在のプロジェクトでは主プログラムをコンパイルするために追加にQuick3Dをインストールする必要はありません.公式通用macOSキットを使用する場合,库には同時にIntel/arm64の切片が含まれます.このプロジェクトはArm64主体をのみコンパイルします。

`$HOME/Qt/6.12.0/macos`というインストールディレクトリを想定します。

```sh
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
test -f "$Qt6_DIR/Qt6Config.cmake"
```

最後の命令は成功して退出すべきです. インストール位置が異なる可能性がありますので,実際に存在する `Qt6Config.cmake` に基づいて変数を設定してください。

## 3. ソースコードを取得し,vcpkgを配置する { #3-vcpkg }

既存のリポジトリへのアクセスが可能な場合.新しいマシンでは:

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye-cpp.git
cd darkeye-cpp
```

ソースコードは最新の macOS プロセットとパッケージングスクリプトを含む必要があります.既にリポジトリがあるので,変更を含むバージョンを使用していることを確認してください。

Vcpkgを別々にインストールし,Windowsの`vcpkg_installed`をコピーしないでください.

```sh
git clone https://github.com/microsoft/vcpkg.git "$HOME/src/vcpkg"
"$HOME/src/vcpkg/bootstrap-vcpkg.sh"
export VCPKG_ROOT="$HOME/src/vcpkg"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

CMakeが最初に配置されたとき,CMakeは `vcpkg.json` FreeType、msdfgenとその依存を自動で構築し,リポジトリ固定的ベースラインを使用します. `vcpkg install`Qtのセットを Vcpkgで再インストールする必要はありません.[Vcpkgの配置説明](https://learn.microsoft.com/vcpkg/get_started/get-started?pivots=shell-bash)

リポジトリの`arm64-osx`オーバーレイ tripletは,依存度最小システムバージョンを macOS 14.4 に設定し,アプリケーションの預設と一致します。 `VCPKG_MANIFEST_MODE=OFF`を使用して,依存度データベースの最小バージョンが14.4 以上で遇った場合は,新しいインストールディレクトリに `--overlay-triplets=<仓库根目录>/cmake/vcpkg-triplets`を使用して依存度を再構築し, `VCPKG_INSTALLED_DIR` をそのディレクトリを指すようにしてください。

`export`は現在の端末にのみ影響する.端末を開くたびに自動的に有効になる必要がある場合,以下の三行を自分の `~/.zshrc` に追加し,経路を実際の状況に応じて記入します:

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
```

## 4. Releaseをまとめ,テストを実行する { #4-release }

`CMakeLists.txt`を含む項目ルートディレクトリを確認する.

```sh
uv run python tools/build.py --config Release
```

脚本が自動的に `macos-arm64-release`を設定して,Ninja を使用して Apple Clang を呼び出す. `build/macos-arm64-release/`としてカタログを構築する.主プログラム目標は `Darkeye.app`である.

```sh
find build/macos-arm64-release -name Darkeye.app -type d
```

作成ディレクトリのアプリケーションは開発用であり,完全公開による展開がまだ行われていない. 分配と清潔な機械認証は,製品包装を使用してください。

端末から開通開発を構築する:

```sh
open build/macos-arm64-release/apps/desktop/Darkeye.app
```

端末で出力を表示したいとき,または独立した開発データディレクトリを指定すると,内部実行可能なファイルを直接実行します。

```sh
./build/macos-arm64-release/apps/desktop/Darkeye.app/Contents/MacOS/Darkeye \
  --config-dir "$PWD/config" \
  --avwiki-dir "$PWD/avwiki" \
  --data-dir "$PWD/data"
```

このコマンドは,ソースコード内の配置と知識データベースを使用し,データベースなどのユーザーデータをプロジェクトに書き込みます. `data/`・参数を伝達しない場合,通常の経路規則に従ってリソースとユーザーデータカタログを選択します。 `uv run python tools/build.py --config Debug`移動路線は, `build/macos-arm64-debug/apps/desktop/Darkeye.app`。

テストをまとめ,すべてのCTestを実行します:

```sh
uv run python tools/build.py --config Release --test
```

テストは独立したディレクトリ `build/macos-arm64-release-tests/`を使用します。インターフェースとメタル染色テストには正常なグラフィックログインセッションが必要であり,純粋なSSH/headless環境の結果で代弁できないデスクトップ受付です.システム鍵串テストはデフォルトで公開啟動を必要とする使用例を跳ねます;テスト可能な鍵串のデスクトップセッションでは,`DARKEYE_TEST_SYSTEM_KEYRING=1` を設定して単独認証できます.

失敗テストの詳細はこちらです.

```sh
ctest --test-dir build/macos-arm64-release-tests -C Release --output-on-failure
```

CMakeを直接使用することもできます.

```sh
cmake --preset macos-arm64-release -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-release
```

ここでは,`.xcodeproj`ではなく Ninja 構築ディレクトリが生成される;Xcodeはコンパイルツールチェーンを提供する. Qt またはコンパイル器を交換した後に `uv run python tools/build.py --config Release --clean` を再建できる.この操作により,その設定の構成ディレクトリが清掃され,ユーザデータはそこに置かれない.

### VS Codeの中断点调度 { #vs-code }

完全なXcodeをインストールする必要はありません.本機で既存の Command Line Tools は Apple Clang,SDK,LLDB を提供します。完全なXcodeは IDEや追加のツールが必要な場合にのみインストールできます.現在のCMakeは Ninja を使用し,Xcode エンジニアを生成しません.

VS CodeにCodeLLDB (`vadimcn.vscode-lldb`) を断点调度に使用し,CMake Tools (`ms-vscode.cmake-tools`) の管理構築とC/C++ (`ms-vscode.cpptools`) のコードナビレーションをインストールする.

本機作業部署が準備中 `.vscode/launch.json`、`tasks.json` そして `extensions.json`VS Codeでプロジェクトリストをすべて開く `/Users/yin/Desktop/darkeye`⁇ に `apps/desktop/main.cpp` " `main()` 断点を設定し,電池の実行と調節電池に入力し,選択 **Darkeye macOS Debug**F5で.まず自動設定,デバッグをコンパイルし,追加として構築し,起動します. `.app/Contents/MacOS/Darkeye` F10は1ステップで跳ね,F11が1ステップで入力し,Shift+F5が停止します.

本機は Qt 6.12.0、Qt付属のCMake 3.x,および第0節のvcpkgリポジトリを使用する配置. `config/`、`avwiki/` そして `data/`。`.vscode/` 本機配置では,新しいコンピュータは実際のQt、vcpkg経路に設定する必要があります.

手動で本機のデバッグを作成する:

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

`uv run python tools/build.py --config Debug`を直接実行することもできます.

调整対象は Debug を使って構築する;Release の最適化により変数が閲覧できない,断点行が跳ね上がる. ZIP/DMG を先程包装する必要はありません.

配置参照:[VS Code の macOS C++ 開発説明書](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDBの設定を開始](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## 5. 携帯版とインストール版を生産する { #5 }

環境配置が完了すると,プロジェクトルーツディレクトリで`uv`をインストールして包装に依存する (`uv`がインストールされている必要があります):

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

頼りになるのは,最初のパッケージ化や変更後のインストールのみで,手動のアクティベーションは必要ありません `.venv`そして,その後に組み立て,包装します。

```sh
uv run python tools/package.py
```

この命令はテストをデフォルトで実行しない.テストが後期にパッケージ化され,実行される:

```sh
uv run python tools/package.py --test
```

コードは変更されていないが,既存の Release の構築時にのみ再パッケージを希望する:

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

第4節のReleaseテストコンストラクションが承認された場合,テストコンストラクションディレクトリも可用です:

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--skip-build`はテストを再実行しない;試験に失敗したコンストラクションマークを合格として使用してはならない. `--test`または `--clean`と同時に使用することはできません.

デフォルト出力:

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

バージョンは `CMakeLists.txt`の上層を自動的に読みます.ただひとつのフォーマットを作成するか,先見直す命令:

```sh
uv run python tools/package.py --format portable
uv run python tools/package.py --format installer
uv run python tools/package.py --dry-run
```

再実行は,同名の一時保存ディレクトリと製品に替わる.一時保存された便携ディレクトリがユーザーデータを既に含んでいる場合,脚本は削除を拒否します。このとき,新しい位置を使用して`--destination out/new-release/Darkeye-<版本>-macos-arm64`を使用し,`<版本>`を実際のバージョンに置き換える必要があります.

## 6. 製品の使用と試験 { #6 }

テストは:

```sh
shasum -a 256 out/*-macos-arm64-update.tar.zst
# 与 out/latest.json 中 packages.macos-arm64.sha256 比对
```

ZIPを運びながら圧縮すると:

```text
DarkEye/
  Darkeye.app/
  portable.ini
  data/
```

完全に `DarkEye` フォルダを書き込み場所に置いて,開きます `Darkeye.app`。`portable.ini` " `DataDirectory=data` 文書のディレクトリを基準に標的にし,データには `.app` 移行時にファイル全体を運び,アップグレード時にプログラムを退却して置き換え `.app` 保存する `portable.ini`、`data/`署名したものを `.app` 内部でデータファイルを作成します。

ZIPを新しいディレクトリに圧縮して起動すると,バージョン番号は実際の製品に変更されます.

```sh
ditto -x -k out/Darkeye-1.2.5-macos-arm64-portable.zip out/portable-run
open out/portable-run/DarkEye/Darkeye.app
```

`.dmg` を開くと `Darkeye.app` を `Applications` ショートカットで `/Applications/Darkeye.app` に挿入する.ポータブルマークが付いていない,Qt を使用したシステムユーザーデータカタログ;実際の位置はソフトウェア設定の実行経路で閲覧できます.初期知識庫は `.app/Contents/Resources/avwiki` のコピーからデータカタログまで編集および更新され,インストールリソースは読み書きのみです.

また,端末からインストールガイドを開けて,インストール完了後アプリケーションを起動することもできます.

```sh
open out/Darkeye-1.2.5-macos-arm64-setup.dmg
# 在安装向导中完成安装后再执行：
open /Applications/Darkeye.app
```

署名と架構を確認できる.以下の経路は,実際の暫定保存ディレクトリで置き換えられる:

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

構造は`arm64`のみを表示する.これらの検査は,Gatekeeperの公認が承認されたものとは等しいものではありません.

パッケージの脚本が署名で行われます `.app` Qt フレームワークやプラグインなどの通用二次制裁を切り抜くのは Mach-O のすべてのファイルで `arm64`フレームワーク符号リンクとファイル権限を保持する. `arm64` ZIP,DMGと更新されたパッケージに再生され,再署名される.

## 7. 正式署名と証明書 { #7 }

** ad-hoc署名で **をデフォルトでパッケージ化することで,開発に便利な検証ができます. Developer IDのサインや証明書とは等しくありません.

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)" \
  --mac-installer-identity "Developer ID Installer: 你的开发者名称 (TEAMID)"
```

脚本は,最初に依存部署し,その後内部コードと署名する. `.app`また,インスタラー IDの DMG を使用します.**現在の脚本が自動で証明書を提出しない,自動でスタッピングできない**・正式な公開配布は,Appleの認証プロセスを完了し,最終的な配信文書の検証を再生成する必要性がある. 地元の署名認証を成功させたことを証明済みとみなさないでください.[アップルの証明書](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

## 8. 常見問題と受付 { #8 }

| 現象 | 処理 |
| --- | --- |
| Arm64 ホストの提示 | チェック `uname -m` ローゼッタ端末から外れる Pythonの架構 |
| 忍者/CMakeは見つかりませんでした | ツールをインストールし,PATHの位置を確認 |
| Qt6/GuiPrivate/ShaderToolsは見つかりませんでした | Qt6_DIRを修正し,バージョンキットのモジュールとプライベートヘッドファイルを補完する |
| vcpkgツールチェーンは存在しない | VCPKG_ROOT を vcpkg リポジトリのルーツディレクトリに指して実行する |
| Qt を交換した後にリンクまたは実行異常 | 新しい建物のディレクトリ,またはクリアされた相応の建物のディレクトリで再構築 |
| コードデザイン/hdiutilやSDKが欠けている | Xcode のインストール,初期化,および xcode-select を確認する |
| 署名証明書が見つかりませんでした | 証明書とプライベートキーは現在のユーザの鍵串に輸入されていることを確認し,先ずデフォルト署名でローカル認証を行う |
| システム提示開発者が確認していない | 配布署名と証明書の状態を確認する; ad-hoc包は正式な証明書包ではありません |
| データのディレクトリは書き出せない | ポータブル・ディレクトリを書き込める場所に移動し, portable.iniとデータ・ディレクトリ権限を確認します |
| テストの失敗 | Testing/Temporary/LastTest.logを保存し,具体的な主張や修正または明確な診断を受け,再公開する |

Qt,vcpkgがインストールされていない他の互換性MacではZIPとDMGをそれぞれ確認します:起動,最初のビルド,知識庫編集,ネットワークアクセス,証明書読み書き,グラフィック染色,中国語経路,退出後再起動.ポータルディレクトリ移動後にデータを読み続けなければならない;インストールアップグレードは元のユーザーデータベースと知識庫を維持しなければならない.システム鍵串密碼は自動的にディレクトリを別のマシンに移動しない.

一般規則参照[双プラットフォーム構築とリリース](cross-platform-packaging.md)。
