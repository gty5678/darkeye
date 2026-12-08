# C++ / Qt 開発,構築,調整 { #c-qt }

このリポジトリはC++/Qt、CMake、Ninjaとvcpkg manifestのモデルを使用します.本記事は主にWindows/MSVCのローカル開発プロセスについて説明します;macOS参照 [MacOS arm64のコンパイルとパッケージ](macos-packaging.md)公開規則[双プラットフォーム構築とリリース](cross-platform-packaging.md)。

## Windows x64開発環境 { #windows-x64 }

### 1. Git,VS Codeと uvをインストール { #1-gitvs-code-uv }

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

### 2. MSVC,Windows SDK,CMake,Ninjaをインストール { #2-msvcwindows-sdkcmake-ninja }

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

### 3. Qt 6.12.0をインストール { #3-qt-6120 }

1. Windows x64版の Qt Online Installer を実行し,Qt アカウントにログインすると選択します. **カスタムインストール**インストールディレクトリを記入する `C:\Qt`。[Qt オンラインインストール説明書](https://doc.qt.io/qt-6/qt-online-installation.html)
2. オープン **Qt 6.12.0**選んで **MSVC 2022 64-bit**追加図書から選べる **Qt HTTP Server**、**Qt Multimedia**、**Qt WebSockets** そして **Qt Shader Tools**。
   Qtがインストールされている場合,Qt Maintenance Toolでこれらのコンポーネントを追加できます.
3. `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake`の存在を確認する

`Qt6_DIR`は,開発者のPowerShellで設定され,本機に`Qt6Config.cmake`が含まれるディレクトリを指すようにします。CMakeプリセットと`tools/build.py`の両方がこの変数を読み取ることができます.

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

スタートメニューからVS Codeを起動する場合は,同名のWindowsユーザー環境変数を設定し,完全に退出してVS Codeを再開します。手動配置では `-DQt6_DIR=...`指定ディレクトリも使用できます.既に構築されているディレクトリが古いQt経路をキャッシュしている場合,Qtをインストールした後にそのパラメータを更新してキャッシュすることができます.

### 4. vcpkgを配置する { #4-vcpkg }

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

## CMakeの設定 { #cmake }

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

## コマンドラインの構築と実行 { #_1 }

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

Windows の脚本で自動的に Visual Studio を検索し, x64 MSVC / Windows SDK 環境をアップロードします。
MacOSでは,PATHのCMakeを使用し,ディレクトリを
`build/<platform>-<config>`。macOS arm64 のビルドと ZIP・DMG の作成手順は [macOSをインストール,コンパイル,実行,パッケージ化](macos-packaging.md)を参照してください。

Windows のインストール版とポータル版は,パッケージの脚本で生成されます.

```powershell
uv run python tools/package.py                     # 构建并生成安装 exe 和便携 7z
uv run python tools/package.py --format portable   # 仅便携版
uv run python tools/package.py --format installer  # 仅安装版
uv run python tools/package.py --skip-build        # 使用现有 Release 构建重新打包
```

包装には7ZipとInno Setupが追加される. `release` 増やされた建設
`out/Darkeye-<版本>-windows-x64-portable.7z`と `out/Darkeye-<版本>-windows-x64-setup.exe`を輸出する.
`--clean`を使用した全量再構築.環境配置,完全な操作手順,ディレクトリ布局とインストールルールを参照
[Windowsのインストールとポータルバージョンの生成方法](windows-packaging.md#windows-packaging)。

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

## VS Code 調節 { #vs-code }

VS Code で `CMakePresets.json` と `.vscode/` を含むリポジトリ根ディレクトリを開く. Microsoft の C/C++ 拡張子がインストールされていることを確認する ([[`ms-vscode.cpptools`]]),および VS Code の端末で `uv --version` を実行できる.
**で **を動かすと調節する ** Darkeye MSVC Debug **または ** Darkeye MSVC Release **を選んで,`F5`で調節を開始するか,または `Ctrl+F5`で直接実行します。
起動タスクは x64 MSVC環境を初始化します。対応設定を配置し,ダークイーを構築します。 スクリプトをデフォルトでVisual Studio自带の vcpkg を使用して作成し,また `VCPKG_ROOT`によって指定されたインストール位置をサポートします。 プログラムが参数を起動することでプロジェクトルーツカタログの `config/`, `avwiki/`, `data/`を使用します。
Releaseは,コンパイルを最適化してPDBを生成することを保存し,部分変数は最適化され,単段階の順序が源コードとは異なる可能性があります.

## インストール・リリース・カタログ構築 { #_2 }

Visual Studio の x64 Developer PowerShell で以下のコマンドを実行します。Qt 部署ツールが環境を使って Windows SDK の Direct3D コンポーネントと MSVC オペレーティング・ライブラリを検索します。

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

4つの預設のインストールディレクトリがそれぞれ `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`■ インストールするだけで,程序を部署し,実行し,依存し,必要とする `config/` そして `avwiki/`開発データをコピーしたり,生成したりしない `data`、`seed-data` 持っていた. `portable.ini`・外で装着包や携帯用包を公開 `tools/package.py`。

インストール手順では,プログラムをコピーし,`config/`,初始`avwiki/`,Qtを読み取ります.実行時に必要な vcpkg DLLです.
`Darkeye.exe`が直接起動できるかどうか確認する.

## 一般的な問題 { #_3 }

### cl.exe,CMake,Ninjaは見つかりませんでした { #clexecmake-ninja }

手動でCMakeコマンドを実行する際には,x64 Developer PowerShellを使用してください。この端末がまだツールが見つからない場合は, Visual Studio Installer に戻って MSVC x64/x86とC++ CMake ツールコンポーネントをチェックします。 `uv`VS Codeを再開して実行する `Get-Command uv` 路線をチェックする

### CMakeはQt6が見つかりませんでした { #cmake-qt6 }

`Qt6_DIR`は類似の標的に示されています.
Qtではなく`C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6`のカタログを rootカタログにインストールし,CMakeのキャッシュを削除して再配置します。

### vcpkg ツールチェンジまたは依存度が見つかりませんでした { #vcpkg }

`VCPKG_ROOT`は vcpkgのルーツディレクトリで `scripts/buildsystems/vcpkg.cmake`を含んでいることを確認します。
`vcpkg.json`のベースラインは,依存性による更新が一斉に提出される.

### Qt DLLまたはプラグインが起動時に欠けている { #qt-dll }

`cmake --build --preset ...`の対応を再実行する. デフォルトは,実行可能なファイルに隣接して `windeployqt`を実行します。
`DARKEYE_DEPLOY_QT_RUNTIME`は,Qt runtimeを自主展開するか, installed directoryを生成するために `cmake --install`を改装する.

## C++ / Qt 双色 SVG アイコンとテーマの切り替え { #c-qt-svg }

双色アイコンは主題を主題変化のカラーに設定し,点を固定カラーに設定する. `fill="currentColor"`変化の描き方 `stroke="currentColor"`・点击で色値を直接記入します。 `#00aaff`。

以下は `.svg`ファイルとして直接保存できる例で,主体は円形であり,点子は青い小円です.

```svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">
  <circle cx="12" cy="12" r="9" fill="currentColor"/>
  <circle cx="16" cy="8" r="3" fill="#00aaff"/>
</svg>
```

図面アイコンでは,根要素に`fill="none" stroke="currentColor"`を設定し,点点元素に個別に固定的`fill`または`stroke`を指定できます.主題の変化の部分を追いかけるために `#000000`または `black`と死書きする必要がなくなり,否ならそれは常に黒のままになります.

### 現在の色処理論理

`libs/darkeye_ui/theme/IconProvider.cpp`の`IconProvider::fromSvg()`は SVGを読み,すべての`currentColor`を呼び方に送信された色に置き換えて `QSvgRenderer`でアイコンに染める.

一般的なアイコンは `ThemeTokens::icon`を使用し,現在の明るい暗黒テーマのデフォルト効果は以下の通りです.

| SVGの部分 | 鮮やかなパターン | 暗黒のパターン |
| --- | --- | --- |
| 主題 `currentColor`  | 灰の深さ `#333333`  | 灰色 `#e0e0e0`  |
| ポイント `#00aaff`  | 青い `#00aaff`  | 青い `#00aaff`  |

したがって,主体は明るい暗色モードで深色または浅色に変えることができるが,現在のデフォルト値は純粋黒と純白ではない.具体的な代替色は呼び方によって決定される.例えば反色または選択状態は `textInverse`を使用可能であり,アクティベーション状態は主題主体 `primary`を使用可能である.

### 自動更新の方法

- `IconButton`: `ThemeService`を入力し,`setIconPath()`でSVG経路を設定した後,`themeChanged`を聴いてアイコンを再生成する.通常の状態は`tokens.icon`を使用し,反色状態は`tokens.textInverse`を使用します。主題サービスに送信されていない場合,鮮やかな主題色を使用します。
- `ChamferButton`: `ThemeService`を入力すると主題の切り替え時に再描かれ,`IconProvider`で SVGをアップロードします。通常の状態は `tokens.icon`を使用し,選択状態は `tokens.textInverse`を使用します。
- `DesignButton`:アイコンが構成時に生成され,アイコンの色を指定しないときにデフォルトで黒を使用します。 コントロール自体は主題変化を聴くことはなく,呼び方には主題切换時にアイコンを再生成し設定する必要があります.
- `IconProvider::fromSvg()`を直接呼び出す:この染色で生成されたアイコンが返されます.次のような主題変更により,呼び方を再生成する必要があります.
- `QIcon("xxx.svg")`または QML `Image`で直接アップロード:このプロジェクトでは,`currentColor`の代替と主題を刷新するプロセスを通過せず,上記の約定による自動色の切り替えに依存することはできません.

現在 `IconProvider`は,動的な色参数のみを提供している.もし点点点点点も主題変化に伴い,追加の色置き換える論理を必要とする場合,またはそれぞれ明るい色と暗い色 SVGを提供する場合;主体と点点点点の両方を`currentColor`に書き込むことで,それらは同じ色になる.

## Webdav テスト { #webdav }

```
winget install Rclone.Rclone
```

```
mkdir D:\webdav-test
```

```
rclone serve webdav D:\webdav-test --addr 127.0.0.1:8090 --user test --pass 123456
```

### 資格情報の形式と互換性

現行の C++ 版は旧 Python 版の `keyring` と同じ資格情報の形式を使います。

- service: `darkeye/webdav/<profile>`,profile 首尾空白を削除し,空值は `default`を使用します。
- アカウント/ユーザー名属性: `credentials`に固定された.
- secret: `username`と `password`を含む JSON;ユーザ名は先端空白を削除し,パスワードが元のままでします。

| プラットフォーム | 背面 | 建設・運用要求 |
| --- | --- | --- |
| Windows | Credential Manager | リンクシステム Advapi32;UTF-16LEに書き込み,古いC++ UTF-8データを読み取ります |
| macOS | Keychain，generic password | リンクシステム Security、CoreFoundation; システムに鍵串のアクセス権限が要求される可能性があります |


macOSは Pythonのデフォルト Keychain のバックエンドと同じ查询フィールドを使用し,そのバックエンドが保存した証明書を読み取ることができます.

テスト対象は`darkeye_webdav_credential_tests`です. ランダムなテストプロフィールを使用し,実際の WebDAV証明書を使わずにテスト後に削除します。 Windows のデフォルト実行システム アクセスと Python/旧 C++ のコードの兼容性テスト; MacOS がデスクトップセッションで `DARKEYE_TEST_SYSTEM_KEYRING=1` を設定した後に実行システム アクセステストを行います.
