# 開発・ビルド・リリース

Darkeye は C++20、Qt、CMake、Ninja、vcpkg のマニフェストモードを使用します。プラットフォームごとに環境を準備し、ビルドとテストを終えてから配布用・更新用パッケージを作成します。

## サポート範囲 { #supported-platforms }

公式にはWindows x64とmacOS ARM64がサポートされています. Linuxは構築,インストール,または自動更新など提供されていません.

- Qt ** 6.12.0または更新された Qt 6 **;;C++20、CMake 3.25+、Ninja、Python 3.9+
- Windows x64:MSVC 2022; `.7z`と Inno Setup `.exe`を搭載する.
- macOS ** arm64 **:Xcode 16+,macOS 14.4+;ポータブルな `.zip`と `.dmg`をインストールする.

Qtの最小オペレーティングシステムは,実際に使用されたQtキットによって決定される.更新バージョンを使用する際にシステムの要求を再確認する必要があります.
このプロジェクトはQtのプライベート APIを使用しているため,各リリースパケットは他の Qtバージョンを混ぜないために,その対応するQtオペレーティング・ライブラリを持ち込む必要があります.

参照:[Qtサポートプラットフォーム](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake部署](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## Windows x64開発環境 { #windows-x64 }

### Git,VS Codeと uvをインストール { #windows-tools }

PowerShellで次のコマンドを実行します。 ツールがインストールされている場合,対応命令を跳ねることができます.
また,公式のインストール説明書も使用できます.[Git for Windows](https://git-scm.com/install/windows)、[VS Code](https://code.visualstudio.com/docs/setup/windows)、[uv](https://docs.astral.sh/uv/getting-started/installation/)

```powershell
winget install --id Git.Git --exact --source winget
winget install --id Microsoft.VisualStudioCode --exact --source winget
winget install --id astral-sh.uv --exact --source winget
```

インストール後 PowerShell を再開して,端末が更新された `PATH` を読み取れるようにします。 Python 3.9 またはそれ以上のバージョンが必要とするスクリプトを構築するプロジェクトです.
適切なバージョンがある場合,uvは直接使用できます. `uv python install 3.12`が実行されなければ Pythonをインストールできます.

```powershell
git --version
uv --version
uv run python --version
code --install-extension ms-vscode.cpptools
```

PowerShell 7 (`pwsh`) を優先して脚本を作成し,Windowsの自主用 Windows PowerShellをサポートします。
PowerShell 7をインストールするには実行します `winget install --id Microsoft.PowerShell --exact --source winget`。[PowerShellのインストール説明書](https://learn.microsoft.com/zh-cn/powershell/scripting/install/install-powershell-on-windows)

### MSVC,Windows SDK,CMake,Ninjaをインストール { #windows-msvc }

Visual Studio 2022 をインストールしている読者は,** Visual Studio Installer ** を開くことができ,既存の事例から** を変更して ** を選択できます.
日常の編集と调整は VS Code を使用し,ここでインストールされているツールチェーンの使用でコンパイルします.[Build Tools 2022 をダウンロードする](https://aka.ms/vs/17/release/vs_buildtools.exe)、[VS 2022 インストールコンポーネント説明](https://learn.microsoft.com/zh-cn/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022)

1. **の作業負荷中,**から**を選んで C++でデスクトップ開発する**を選択します。
2. **のインストール詳細情報 **または **の単一のコンポーネント **で以下のコンポーネントが選択されたことを確認します。

    - **MSVC v143 - VS 2022 C++ x64/x86生成ツール (最新)**
    - ** Windows 11 SDK **は,インストールされている Windows 10 SDK を使用することもできます.
    - ** Windows の C++ CMake ツール **,コンポーネントで CMake と Ninja をインストールする
    - ** vcpkg パッケージ管理器 **

3. インストール完了後,スタートメニューを開きます **Developer PowerShell for VS 2022**ショートカットが x86環境で起動されている場合,次のコマンドを実行して x64に切り替えてツールを確認します.[開発者端末説明](https://learn.microsoft.com/zh-cn/visualstudio/ide/reference/command-prompt-powershell?view=vs-2022)

```powershell
Enter-VsDevShell -VsInstallPath $env:VSINSTALLDIR -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSCMD_ARG_TGT_ARCH   # 应显示 x64
Get-Command cl.exe, rc.exe
cmake --version          # 3.25 或更高版本
ninja --version
```

CMakeや Ninja が欠けている場合は,CMake ツールコンポーネントがインストールされていることをインスタラーで確認します。
3.x Windows x64 MSI バージョン 3.25 またはそれ以上をダウンロードし,インストール時に`PATH`に追加する.
`winget install --id Ninja-build.Ninja --exact --source winget` 端末を再開してバージョンを確認します.[CMake ダウンロード](https://cmake.org/files/)、[忍者ダウンロード](https://github.com/ninja-build/ninja/releases)

### Qt 6.12.0をインストール { #windows-qt }

1. Windows x64版の Qt Online Installer を実行し,Qt アカウントにログインすると選択します. **カスタムインストール**インストールディレクトリを記入する `C:\Qt`。[Qt オンラインインストール説明書](https://doc.qt.io/qt-6/qt-online-installation.html)
2. オープン **Qt 6.12.0**選んで **MSVC 2022 64-bit**追加図書から選べる **Qt HTTP Server**、**Qt Multimedia**、**Qt WebSockets** そして **Qt Shader Tools**。
   Qtがインストールされている場合,Qt Maintenance Toolでこれらのコンポーネントを追加できます.
3. `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake`の存在を確認する

`Qt6_DIR`は,開発者のPowerShellで設定され,本機に`Qt6Config.cmake`が含まれるディレクトリを指すようにします。CMakeプリセットと`tools/build.py`の両方がこの変数を読み取ることができます.

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

スタートメニューからVS Codeを起動する場合は,同名のWindowsユーザー環境変数を設定し,完全に退出してVS Codeを再開します。手動配置では `-DQt6_DIR=...`指定ディレクトリも使用できます.既に構築されているディレクトリが古いQt経路をキャッシュしている場合,Qtをインストールした後にそのパラメータを更新してキャッシュすることができます.

### vcpkgを配置する { #windows-vcpkg }

** vcpkg パッケージ管理器 ** コンポーネントをインストールした後に,`tools/build.py`とVS Codeの起動タスクはデフォルトで Visual Studioのインストーラディレクトリの下にある `VC\vcpkg`を使用します。
リポジトリの根ディレクトリを通過したプロジェクト `vcpkg.json` CMakeが最初に配置されたときに自動的にダウンロードされ,構築されます.[Vcpkg マネスティックモデル](https://learn.microsoft.com/zh-cn/vcpkg/consume/manifest-mode)

vcpkgを別々にインストールまたは管理するには,通常の PowerShellで実行できます:

```powershell
git clone https://github.com/microsoft/vcpkg.git C:/src/vcpkg
& 'C:\src\vcpkg\bootstrap-vcpkg.bat'
$env:VCPKG_ROOT = 'C:\src\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" version
```

`$env:VCPKG_ROOT`は現在の端末に有効です.スタートメニューから開いている VS Code も独立インストールされた vcpkg を使用して Windows の ** エディートアカウントの環境変数 ** に新しいユーザー変数 `VCPKG_ROOT` を追加し,`C:\src\vcpkg` を記入すると, VS Code と端末を再起動します。
手動でCMakeを使用すると,開発者の端末で`Test-Path "$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`をチェックします。 Visual Studio自带 vcpkgを使用して変数が設定されていない場合は,`$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'`を実行できます.

vcpkgがソースコードやツールをダウンロードする時間が遅ければ,現在の端末で `X_VCPKG_ASSET_SOURCES` アクセス可能な資産キャッシュを配置します.[資産キャッシュ配置](https://learn.microsoft.com/zh-cn/vcpkg/users/assetcaching)

### CMakeの設定 { #cmake }

根ディレクトリの`CMakePresets.json`は,次の設定を定義しています.

| 目的 | 設定を設定する | 設定を構築する |
| --- | --- | --- |
| 日常のデバッグ構築 |  `windows-msvc-debug`  |  `debug`  |
| Debug テストを構築し有効にする |  `windows-msvc-debug-tests`  |  `debug-tests`  |
| Release 構築 |  `windows-msvc-release`  |  `release`  |
| Release テストを構築し有効にする |  `windows-msvc-release-tests`  |  `release-tests`  |

Vcpkgは `vcpkg.json`でロックされた依存をダウンロードして構築し,次回の配置よりも時間がかかる.
vcpkgが浅クロンを使用し,基線をロックしていない場合,まずこの提交を補完します (支部切換する必要はありません):

```powershell
$VcpkgBaseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
git -C $env:VCPKG_ROOT fetch --depth=1 origin $VcpkgBaseline
```

vcpkg の構築ツールがダウンロードできなければ,既存の端末にインストールされているシステムツールを一時的に使用できます:

```powershell
$env:VCPKG_FORCE_SYSTEM_BINARIES = "1"
uv run python tools/build.py --config Debug --target Darkeye
```

この方法は,システムに既に利用可能な CMake,Ninja,Gitなどのツールを必要とする.Windowsの脚本構築では,VS自带工具を環境に加える.

作成ディレクトリは `build/windows-msvc-*`にあります;生成ファイルを Gitに提出しないでください.

### コマンドラインの構築と実行 { #windows-build }

PowerShellをリポジトリルーツディレクトリで開き,VS Codeの调動前の任務と同じ構成命令を実行します。最初の配置は依存をダウンロードし,次のような構築は既存の製品を再利用します。

```powershell
uv run python tools/build.py --config Debug --target Darkeye
.\tools\run.ps1 -Configuration Debug
```

Debugは `build/windows-msvc-debug/Darkeye.exe`で実行可能であり,Releaseは `build/windows-msvc-release/Darkeye.exe`で実行可能である.
CMakeは `windeployqt`を呼び出し,実行脚本がリポジトリの `config/`, `avwiki/`, `data/`をプログラムに送信します。
Python 3.9またはそれ以上のバージョンがあり,`python`は `PATH`で `python tools/build.py`を直接実行することもできます.

```powershell
uv run python tools/build.py --config Release --target Darkeye
uv run python tools/build.py --config Debug --test
uv run python tools/build.py --config Debug --dry-run
```

X64 Developer PowerShell で `VCPKG_ROOT` を確認した後,リポジトリルーツディレクトリから実行する:

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset debug --target Darkeye
& .\tools\run.ps1 -Configuration Debug
```

テストの構築と実行に必要な場合,改用テストを設定します。

```powershell
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

`ctest --preset debug-tests` テストが失敗した場合の失敗情報を出します。 `ctest --test-dir build/windows-msvc-debug-tests --output-on-failure`
テストは同じです.

テストを有効にしてから、次のコマンドでモジュール依存関係とデスクトップランタイムを検証します。製品モジュールの追加時には `tests/support/Architecture.cmake` の一覧も更新してください。検査対象は CMake のリンク属性、汎用コンポーネントからの業務ヘッダー参照、UI での直接的な SQL 利用です。

```powershell
ctest --preset debug-tests -R "darkeye_(architecture|desktop_runtime)_tests"
```

### VS Code 調節 { #vs-code }

VS Code で `CMakePresets.json` と `.vscode/` を含むリポジトリ根ディレクトリを開く. Microsoft の C/C++ 拡張子がインストールされていることを確認する ([[`ms-vscode.cpptools`]]),および VS Code の端末で `uv --version` を実行できる.
**で **を動かすと調節する ** Darkeye MSVC Debug **または ** Darkeye MSVC Release **を選んで,`F5`で調節を開始するか,または `Ctrl+F5`で直接実行します。
起動タスクは x64 MSVC環境を初始化します。対応設定を配置し,ダークイーを構築します。 スクリプトをデフォルトでVisual Studio自带の vcpkg を使用して作成し,また `VCPKG_ROOT`によって指定されたインストール位置をサポートします。 プログラムが参数を起動することでプロジェクトルーツカタログの `config/`, `avwiki/`, `data/`を使用します。
Releaseは,コンパイルを最適化してPDBを生成することを保存し,部分変数は最適化され,単段階の順序が源コードとは異なる可能性があります.

### インストール・リリース・カタログ構築 { #windows-cmake-install }

Visual Studio の x64 Developer PowerShell で以下のコマンドを実行します。Qt 部署ツールが環境を使って Windows SDK の Direct3D コンポーネントと MSVC オペレーティング・ライブラリを検索します。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

4つの預設のインストールディレクトリがそれぞれ `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`■ インストールするだけで,程序を部署し,実行し,依存し,必要とする `config/` そして `avwiki/`開発データをコピーしたり,生成したりしない `data`、`seed-data` 持っていた. `portable.ini`・外で装着包や携帯用包を公開 `tools/package.py`。

インストール手順では,プログラムをコピーし,`config/`,初始`avwiki/`,Qtを読み取ります.実行時に必要な vcpkg DLLです.
`Darkeye.exe`が直接起動できるかどうか確認する.

### Windows のトラブルシューティング { #windows-troubleshooting }

#### cl.exe,CMake,Ninjaは見つかりませんでした { #clexecmake-ninja }

手動でCMakeコマンドを実行する際には,x64 Developer PowerShellを使用してください。この端末がまだツールが見つからない場合は, Visual Studio Installer に戻って MSVC x64/x86とC++ CMake ツールコンポーネントをチェックします。 `uv`VS Codeを再開して実行する `Get-Command uv` 路線をチェックする

#### CMakeはQt6が見つかりませんでした { #cmake-qt6 }

`Qt6_DIR`は類似の標的に示されています.
Qtではなく`C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6`のカタログを rootカタログにインストールし,CMakeのキャッシュを削除して再配置します。

#### vcpkg ツールチェンジまたは依存度が見つかりませんでした { #vcpkg }

`VCPKG_ROOT`は vcpkgのルーツディレクトリで `scripts/buildsystems/vcpkg.cmake`を含んでいることを確認します。
`vcpkg.json`のベースラインは,依存性による更新が一斉に提出される.

#### Qt DLLまたはプラグインが起動時に欠けている { #qt-dll }

`cmake --build --preset ...`の対応を再実行する. デフォルトは,実行可能なファイルに隣接して `windeployqt`を実行します。
`DARKEYE_DEPLOY_QT_RUNTIME`は,Qt runtimeを自主展開するか, installed directoryを生成するために `cmake --install`を改装する.

## macOS arm64 の開発 { #macos-arm64 }

### システムとツール・チェーンの確認 { #macos-tools }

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

### Qtをインストール { #macos-qt }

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

### ソースコードを取得し,vcpkgを配置する { #macos-vcpkg }

既存のリポジトリへのアクセスが可能な場合.新しいマシンでは:

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye.git
cd darkeye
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

### Releaseをまとめ,テストを実行する { #macos-build }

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

#### VS Codeの中断点调度 { #macos-vs-code }

完全なXcodeをインストールする必要はありません.本機で既存の Command Line Tools は Apple Clang,SDK,LLDB を提供します。完全なXcodeは IDEや追加のツールが必要な場合にのみインストールできます.現在のCMakeは Ninja を使用し,Xcode エンジニアを生成しません.

VS CodeにCodeLLDB (`vadimcn.vscode-lldb`) を断点调度に使用し,CMake Tools (`ms-vscode.cmake-tools`) の管理構築とC/C++ (`ms-vscode.cpptools`) のコードナビレーションをインストールする.

本機作業部署が準備中 `.vscode/launch.json`、`tasks.json` そして `extensions.json`VS Codeでプロジェクトリストをすべて開く `darkeye`⁇ に `apps/desktop/main.cpp` " `main()` 断点を設定し,電池の実行と調節電池に入力し,選択 **Darkeye macOS Debug**F5で.まず自動設定,デバッグをコンパイルし,追加として構築し,起動します. `.app/Contents/MacOS/Darkeye` F10は1ステップで跳ね,F11が1ステップで入力し,Shift+F5が停止します.

手動で本機のデバッグを作成する:

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

`uv run python tools/build.py --config Debug`を直接実行することもできます.

调整対象は Debug を使って構築する;Release の最適化により変数が閲覧できない,断点行が跳ね上がる. ZIP/DMG を先程包装する必要はありません.

配置参照:[VS Code の macOS C++ 開発説明書](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDBの設定を開始](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## UVをインストールしてパッケージング依存 { #packaging-dependencies }

`uv run python`を統一して実行します。 `uv`を最初にインストールし,プロジェクトルーツディレクトリに環境を準備します:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

`uv venv`は,プロジェクト内の `.venv`を作成し,最初のパッケージ化や変更に依存した後にインストールするのみに依存している. `uv run`は仮想環境で動作する脚本を使用し,環境を手動的に活性化する必要はありません.

複製は Release が作成されたとき:

```sh
uv run python tools/package.py --skip-build
```

`--build-dir`を指定した構築ディレクトリを追加したり, `--test`で作成とテスト後にパッケージ化することもできます. `zstandard` はチェックサム付きの `.tar.zst` 更新パッケージを生成します。自動更新時の検証に使う SHA-256 は `latest.json` に記録します。

## パッケージ化のオプションと成果物 { #packaging-options }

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
- バージョン番号は最上位の CMake `project(VERSION)` で指定します。パッケージ作成後に一時ファイルを削除します。
- インストールリソースには,プロジェクト LICENSE、cgltf LICENSE、vcpkgが著作権に依存し,Qtのインストーラディレクトリから入手できるライセンスが含まれます. CMake `DARKEYE_QT_LICENSE_DIR`で指定可能なQtのライセンスディレクトリ;正式な配布の前に実際に使用するモジュールに関する完全な第三者の声明を検証する必要があります.

各バージョンでは4つの初配ファイルが生成され,他のプラットフォームは更新パッケージとリストを提供しています.

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```

## Windows x64 のパッケージ化 { #windows-packaging }

### 環境を準備する { #windows-packaging-tools }

Windows x64で以下のツールを用意し,具体的なコンパイル環境の配置を参照 [開発準備](#windows-x64)：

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

### リポジトリ根ディレクトリで包装を実行する { #windows-package-command }

PowerShellを起動して,根の `CMakeLists.txt`と `tools`を含むリポジトリディレクトリに切り替えて実行します:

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

### 作成されたファイルを取得する { #windows-package-files }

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

### 脚本が実際に実行されるステップ { #windows-package-steps }

1. CMakeを配置し,release主プログラムをコンパイルする.
2. `cmake --install`を実行し,プログラムとQtや第三者のDLLを `out/Darkeye-<版本>-windows-x64-install`に一時的に保存します。
3. 必要な書類をチェックし,携帯配置または開発機器データを標準プログラムディレクトリに混ぜることを拒否し,未使用なオペレーティング・ライブラリーやツールメーターデータを清掃します。
4. ポータブル版が作成されたとき,同じプログラムを`out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`にコピーし, exe 同級の`portable.ini` (`DataDirectory=../data`) と上級空の`data`を作成し,7-Zip圧縮を呼び出し, `7z t`の校閲完整性を確認します。
5. インストール版が作成されたとき,`ISCC.exe`を `tools/installer.iss`に呼び出し,標準程序の一時保存ディレクトリをパッケージして exeをインストールします。

実行庫清掃規則は `tools/package.py`にあります: VCインストーラ,ソフトウェア OpenGL ライブラリ,SQLドライブ以外の SQL Drive,QML调整插件および `.qmltypes`ツールメーターを削除します。現在の Windows 染色は Direct3D 11 を使用し, Direct3D 12 Shader Model 6 を使用する `dxcompiler.dll`, `dxil.dll`,および無効な TUIO タッチ入力插件 `plugins/generic/qtuiotouchplugin.dll`を削除します。 Direct3D 11 コンパイルカラーの `d3dcompiler_47.dll`,および画像フォーマット,SVGアイコン,TLS,ネットワーク状態,Windows 平台,スタイル插件を保持する必要があります. その後,3D 12 Shader Model 6 または TUIO を有効にすると,同步調節規則を削除する必要があります.

再包装は,相応の公開暫定保存ディレクトリと同名の製品を覆う. 携帯暫定保存ディレクトリがユーザーデータを含んでいる場合,脚本が清掃を拒否する. 日常使用は,暫定保存ディレクトリ内の程序を直接長期間実行せず,別々の位置に圧縮すべきである.

## macOS arm64 のパッケージ化 { #macos-packaging }

### 携帯版とインストール版を生産する { #macos-package-command }

Apple Silicon で[共通のパッケージ化手順](#packaging-options)を実行します。既存の Release ビルドを使う場合は、対象ディレクトリを指定します。

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

### 製品の使用と試験 { #macos-package-verification }

`zstd` で更新パッケージのチェックサムを検証します。

```sh
cd out
zstd -t ./*-macos-arm64-update.tar.zst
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
# 将应用拖入 Applications 后再执行
open /Applications/Darkeye.app
```

署名と架構を確認できる.以下の経路は,実際の暫定保存ディレクトリで置き換えられる:

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

構造は`arm64`のみを表示する.これらの検査は,Gatekeeperの公認が承認されたものとは等しいものではありません.

パッケージの脚本が署名で行われます `.app` Qt フレームワークやプラグインなどの通用二次制裁を切り抜くのは Mach-O のすべてのファイルで `arm64`フレームワーク符号リンクとファイル権限を保持する. `arm64` ZIP,DMGと更新されたパッケージに再生され,再署名される.

### 正式署名と証明書 { #macos-signing }

** ad-hoc署名で **をデフォルトでパッケージ化することで,開発に便利な検証ができます. Developer IDのサインや証明書とは等しくありません.

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)"
```

スクリプトは依存関係の配置後、指定した ID で内部コードとアプリを署名し、DMG を作成して検証します。一般公開の前に Apple の手順に従い、公証とステープル処理を完了してください。 [Apple](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

### 常見問題と受付 { #macos-troubleshooting }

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

## ディレクトリとデータ { #runtime-data }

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

### Windows の動作モードと移行 { #windows-runtime }

`Darkeye.exe`は任意のディレクトリで動作する.標準モードではシステムユーザーデータディレクトリ,ポータルモードでは明確に指定されたデータディレクトリを使用する.インストール程序はプログラム部署,快捷方式および卸着入力のみを担当する.

#### 標準モデル { #windows-standard-mode }

`portable.ini`または公開データディレクトリが覆われていない場合,Qt `AppLocalDataLocation`を使用します。現在のアプリケーションマークの下では,Windowsの経路は `%LOCALAPPDATA%\Darkeye\Darkeye`です.モバイルプログラムファイルはデータベースとユーザー設定の位置を変更しません.

インストール版は `%LOCALAPPDATA%\Programs\Darkeye`にデフォルトで展開され,現在のユーザが管理者許可なくインストールし,スタートメニュー,可選なデスクトップ快捷方式と,インストールされたアプリケーションのアンテナ卸載入口を提供します。

標準プログラムディレクトリを直接他の場所へコピーする際には,インストールも行われず,標準モデルであり続ける.

#### ポータブルモード:バージョンプログラムとデータ解読 { #windows-portable-mode }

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

起動オプションは `--オプション ディレクトリ` と `--オプション=ディレクトリ` の両形式に対応します。相対パスは起動時の作業ディレクトリが基準です。値が欠けているか空の場合は起動を中止します。ユーザー設定はデータディレクトリの `settings.ini` に保存します。

アプリケーション管理のデータベース,配置,画像,バックアップ,JSON,日記,キャッシュおよび一時ダウンロードディレクトリは,選択されたデータディレクトリに基づいています.システムネットワークキャッシュ,オペレーティングシステムの临时ファイルおよびセキュリティ証明書の保存は完全にシステム痕跡がないことを保証しません.WebDAV証明書は現在システム証明書管理者が保存しているため,モバイルデバイスでログインする必要があります.

#### アップグレードとバージョンの変更 { #windows-upgrade }

新しいポータルバージョンは,`portable.ini`を含む `app-<新版本>`のみを追加し,上級の `data`全体を保持する.新しいリリースパッケージから新しいバージョンのプログラムディレクトリのみをコピー;既存のバージョンの標識が覆われていない.直接実行する対応版ディレクトリの `Darkeye.exe`です.

削除されたバージョンを削除するときにのみ対応を削除します `app-<版本>`バックアップ時にコピーする `data`知識庫と様々なバージョンの `portable.ini`完全にオフラインのバックアップをコピーする `DarkEye` 記録

同じデータ・カタログにアクセスする2つのバージョンを同時に起動しないでください. プログラム・カタログの復旧は,データベースを降低できるわけではありません.新しいバージョンがデータベースを移動する前にバックアップする必要があります.古いバージョンが新しいデータベースを読み取れるかどうかは,データベースの互換性によって異なります.

スタンダードモデルとポータブルモデルの共有 `-update.tar.zst` プログラム更新パック,元のディレクトリが覆われ,外ファイルは保存され;変更されていないものが存在している `portable.ini` パッケージ配備で自动更新する `updater.exe`システム一時的なディレクトリから起動し,古い呼び出しを停止する `DarkEyeUpdater.exe`・初めて配布されたポータブルフルパッケージとインストールプログラムは自動更新パッケージとして扱われません.[自動更新が公開](#auto-update-release)。

#### データの内部経路規則 { #windows-data-paths }

新しい配置には `Paths/Version=2`. `Paths/Database=public/public.db`などの相対的な経路がデータディレクトリから解析され,絶対的な経路は元のままである. 旧配置が初めて起動すると古い`data/`前線を削除し,他の自定义的相対的な経路は原始プログラムディレクトリの下にある絶対的な経路に変換される. 移行は構成のみ調整し,外部ファイルを移動しない.

#### 古い携帯ディレクトリから移動 { #windows-portable-migration }

旧バージョンを終了し、データをバックアップしたうえで、旧プログラムの `data/` を `DarkEye/data/` にコピーします。

旧版で exe と同じ階層の `avwiki/` に変更を保存していた場合は、そのディレクトリを `DarkEye/data/avwiki/` にコピーするか、`--avwiki-dir` で元の場所を指定してください。

新しい exe と同じ階層の `portable.ini` が `../data` を指していることを確認してから起動します。

旧配置が古い程序ディレクトリに依存する自定义相対的な経路を含んでいる場合,移行前に絶対的な経路に変更するか,移動後に再配置すべきである.新しいバージョンの相対的な経路は共有データディレクトリに基づいたものとする.

## 自動更新が公開 { #auto-update-release }

- 更新パケットは `https://darkeye.win/releases/`に直接アップロードされ,バージョン番号のディレクトリを作成しない.ファイル名はバージョン番号を保持する.例えば `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`.

- 各ネイティブプラットフォームは独立した更新器を構築し,このプラットフォームの製品を`resources/updater.exe` (Windows) または`resources/updater` (macOS) に配置する.
- 包装前に下記で使用する `uv` 圧縮依存を設置する `zstandard`。
- `tools/package.py` は `Darkeye-版本-平台-架构-update.tar.zst` と、SHA-256 を含む `latest.json` を追加で生成します。Windows の更新アーカイブには外側のディレクトリがなく、macOS 版には最上位の `Darkeye.app/` だけが含まれ、アプリ全体を置き換えて古いファイルを削除します。更新パッケージにはプログラム本体のみが入り、データやポータブル版の設定は含まれません。元の相対シンボリックリンクと実行権限を保持し、リンク先の内容は重複して格納しません。更新ツールは展開後に安全な内部リンクを復元します。外部へのリンク、循環リンク、空のパッケージがある場合は生成を中止します。整合性を確認した後に正式な更新アーカイブを置き換え、最終アーカイブの SHA-256 を JSON に記録します。インストール版とポータブル版は同じ更新パッケージを使います。
- 既定更新アドレステンプレートは`apps/desktop/app_config.h`によって定義される. `{target}`は,現在のアプリケーションによる構築目標の代替として`windows-x64`または`macos-arm64`に変更されます. パッケージでリリースされた`config/update.ini`は,既定値をカバーするために`LatestJsonUrl`を記入できます.
- 各プラットフォームのリストは独立してリリースされ, `latestVersion`、 `releaseNotes`、 `packages`と構成される; `packages`はターゲット名キーとして,各項目には HTTPS `url`と本物の `sha256`が含まれる.
- tar.zst をバージョンアップして,ダウンロード可能なことを確認した後,生成された `latest.json` が対応する目標ディレクトリにアップロードされる (異なるプラットフォームのローカル製品も保存されるべき).
- Windows の更新ルートディレクトリは exe のディレクトリで,Mac は `.app` の rootディレクトリで (パッケージから `Darkeye.app/` を削除し,アプリケーションの内容を完全に置き換える) );更新器が最初にシステム一時的なディレクトリにコピーされ,日記がその一時的なディレクトリ内の `update.log` として実行されます.
- パッケージ内のファイルは再覆され,パッケージの外にはファイルが保存されており,`data`と上層の`portable.ini`が明らかに保護されています. 再起動時に元のデータ,配置,知識庫経路を戻します。
- プログラムディレクトリは書き換えられる;システム管理の読み込みのみのインストール位置は,システムインストールプログラムまたはパッケージ管理者によって更新される.アプリケーションは自動提升されません.

## GitHub Actions によるリリース { #native-release }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`) は Windows x64 と macOS arm64 のネイティブ環境でビルド、テスト、パッケージ化を行います。手動実行時の既定は Actions の成果物の保存です。`publish` を選ぶか `v*` タグをプッシュするとリリースを公開します。

| 製品 | 移動する |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub のリリース |
| `*-update.tar.zst` | GitHub Release + R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

プラットフォームは`windows-x64`と`macos-arm64`で,それぞれのリストは互いに覆われません.

### リポジトリ配置 { #release-configuration }

GitHubのリポジトリに Settings → Secrets and variables → Actions を追加する

- Secret `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2コントローラで提供された S3 APIエンドポイントを設定)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- Secret `R2_SECRET_ACCESS_KEY`:対応する Secret Access Key.
- 変数 `R2_BUCKET`:目標バケットの名前

R2証明書には目標バケットのオブジェクトの読み書き権限が必要です.GitHubは`GITHUB_TOKEN`のワークフロー自带を使用し,jobを公開しました `contents: write`が宣言されました.

R2 バケットを定義ドメイン名または Worker でマッピングする `https://darkeye.win/`既存のクライアントで読み取れる. `https://darkeye.win/updates/stable/{target}/latest.json`リストのダウンロードアドレスは: `https://darkeye.win/releases/<文件名>`R2にアップロードすると,ドメイン名や Workerが配置されない. `latest.json` エッジキャッシュを禁用し,古いキャッシュの更新遅延を回避します。

### 触発する { #release-trigger }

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
