# C++/Qt 개발, 구축 및 조정 { #c-qt }

이 저장소는 C++ / Qt, CMake, Ninja 및 vcpkg manifest 모드를 사용한다. [macOS arm64 컴파일 및 패키지](macos-packaging.md)발매 규칙[양 플랫폼 구축 및 출시](cross-platform-packaging.md)。

## Windows x64 개발 환경 { #windows-x64 }

### 1. Git, VS Code 및 uv을 설치 { #1-gitvs-code-uv }

PowerShell에서 다음 명령어를 실행합니다. 도구가 설치되어있는 경우 해당 명령을 건너뛰는 것이 좋습니다.
또한 공식 설치 설명서를 사용할 수 있습니다.[Git for Windows](https://git-scm.com/install/windows)、[VS Code](https://code.visualstudio.com/docs/setup/windows)、[uv](https://docs.astral.sh/uv/getting-started/installation/)

```powershell
winget install --id Git.Git --exact --source winget
winget install --id Microsoft.VisualStudioCode --exact --source winget
winget install --id astral-sh.uv --exact --source winget
```

PowerShell을 다시 시작하여 `PATH`를 읽을 수 있도록 합니다. Python 3.9 이상의 버전이 필요합니다.
적절한 버전이 있는 경우,uv는 직접 사용할 수 있습니다. `uv python install 3.12`를 실행하면 Python을 설치할 수 있습니다.

```powershell
git --version
uv --version
uv run python --version
code --install-extension ms-vscode.cpptools
```

PowerShell 7 (`pwsh`) 를 우선적으로 사용해서 스크립트를 구축하고, Windows 자율주행 Windows PowerShell을 지원합니다.
PowerShell 7를 설치하면 실행됩니다. `winget install --id Microsoft.PowerShell --exact --source winget`。[PowerShell 설치 설명](https://learn.microsoft.com/zh-cn/powershell/scripting/install/install-powershell-on-windows)

### 2. MSVC, Windows SDK, CMake 및 Ninja를 설치 { #2-msvcwindows-sdkcmake-ninja }

이미 Visual Studio 2022를 설치한 독자는 ** Visual Studio Installer **을 열고, 기존의 사례에 대해 **를 수정하여 **을 선택할 수 있습니다.
매일 VS Code를 사용하여 편집하고 조정하여 여기에 설치된 도구 체인을 사용하여 컴파일합니다.[Build Tools 2022을 다운로드하십시오](https://aka.ms/vs/17/release/vs_buildtools.exe)、[VS 2022 설치 부품 설명](https://learn.microsoft.com/zh-cn/visualstudio/install/workload-component-id-vs-build-tools?view=vs-2022)

1. 이 모든 **작업 부하** 선택 **C++를 활용한 데스크톱 개발**。
2. ** 설치 세부 정보는 ** 또는 **의 개별 구성 요소 **에서 다음과 같은 구성 요소가 선택되었다는 것을 확인합니다.

    - **MSVC v143 - VS 2022 C++ x64/x86 생성 도구 (최종)**
    - ** Windows 11 SDK **, 또한 설치된 Windows 10 SDK를 사용할 수 있습니다.
    - ** Windows의 C++ CMake 도구 **, 구성 요소와 함께 CMake 및 Ninja를 설치
    - ** vcpkg 패키지 관리자 **

3. 설치 완료 후 시작 메뉴를 열 **Developer PowerShell for VS 2022**x86 환경으로 가동되는 경우, 다음 명령어를 실행하여 x64로 전환하고 도구를 확인합니다.[개발자 단말기 설명](https://learn.microsoft.com/zh-cn/visualstudio/ide/reference/command-prompt-powershell?view=vs-2022)

```powershell
Enter-VsDevShell -VsInstallPath $env:VSINSTALLDIR -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$env:VSCMD_ARG_TGT_ARCH   # 应显示 x64
Get-Command cl.exe, rc.exe
cmake --version          # 3.25 或更高版本
ninja --version
```

CMake 또는 Ninja이 없는 경우, CMake 도구 구성 요소가 설치되어 있음을 Installer에서 확인합니다.
3.25 또는 그 이상의 버전의 3.x Windows x64 MSI를 다운로드할 수 있으며, 설치 시 `PATH`에 추가 할 수 있습니다.
`winget install --id Ninja-build.Ninja --exact --source winget` 설치: 터미널을 다시 열은 후 테스트 버전[CMake 다운로드](https://cmake.org/files/)、[닌자 다운로드](https://github.com/ninja-build/ninja/releases)

### 3. Qt 6.12.0을 설치 { #3-qt-6120 }

1. Windows x64 버전의 Qt Online Installer를 실행하고, Qt 계정에 로그인 후 선택 **사용자 정의 설치**설치 카테고리를 작성 `C:\Qt`。[Qt 온라인 설치 설명](https://doc.qt.io/qt-6/qt-online-installation.html)
2. 개장 **Qt 6.12.0**선택 **MSVC 2022 64-bit**추가 도서관에서 선택 **Qt HTTP Server**、**Qt Multimedia**、**Qt WebSockets** 그리고 **Qt Shader Tools**。
   이미 Qt를 설치한 경우 Qt Maintenance Tool을 통해 이러한 구성 요소들을 추가할 수 있습니다.
3. `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake`의 존재를 확인합니다.

개발자 PowerShell에서 `Qt6_DIR`를 설정하여 `Qt6Config.cmake`가 있는 디렉터를 가리키도록 합니다. CMake 기본 설정과 `tools/build.py` 모두 이 변수를 읽을 수 있습니다.

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

시작 메뉴에서 VS Code를 시작하면, 같은 이름의 Windows 사용자 환경 변수를 설정하고 완전히 종료하여 VS Code를 다시 열기를 요청합니다. 수동 구성에서는 `-DQt6_DIR=...` 지정 카테고리를 사용할 수도 있습니다. 이미 구축된 카테고리가 구 Qt 경로를 캐시한 경우, Qt 설치를 교체한 후 해당 매개 변수를 업데이트할 수 있습니다.

### 4. vcpkg를 구성 { #4-vcpkg }

** vcpkg 패키지 관리자 ** 컴포넌트를 설치한 후, `tools/build.py` 및 VS Code의 시작 작업은 기본적으로 Visual Studio 설치 목록에서 `VC\vcpkg`를 사용합니다.
이 프로젝트들은 백화점 루트 카테고리를 통해 `vcpkg.json` CMake를 처음 구성할 때 자동으로 다운로드하고 구축하는 것을 의존합니다.[vcpkg 선언 모형](https://learn.microsoft.com/zh-cn/vcpkg/consume/manifest-mode)

vcpkg를 개별적으로 설치하거나 관리하려면 일반 PowerShell에서 실행할 수 있습니다.

```powershell
git clone https://github.com/microsoft/vcpkg.git C:/src/vcpkg
& 'C:\src\vcpkg\bootstrap-vcpkg.bat'
$env:VCPKG_ROOT = 'C:\src\vcpkg'
& "$env:VCPKG_ROOT\vcpkg.exe" version
```

`$env:VCPKG_ROOT`는 현재 단말기에 적용된다. 시작 메뉴에서 열리는 VS Code를 독립적으로 설치된 vcpkg로 사용하도록 하고, Windows의 ** 편집 계정 환경 변수 **에 새로운 사용자 변수를 추가하여 `VCPKG_ROOT`을 입력하여 `C:\src\vcpkg` 값을 채우면 VS Code와 단말기를 다시 활성화한다.
CMake를 수동으로 사용할 때 개발자 단말기에서 `Test-Path "$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"`을 확인합니다. Visual Studio 자율로 vcpkg를 사용한다면 변수가 설정되지 않은 경우 `$env:VCPKG_ROOT = Join-Path $env:VSINSTALLDIR 'VC/vcpkg'`을 실행할 수 있습니다.

만약 vcpkg에서 소스 코드 또는 도구를 느리게 다운로드한다면, 현재 단말기에서 `X_VCPKG_ASSET_SOURCES` 접근 가능한 자산 캐시를 구성합니다.[자산 캐시 설정](https://learn.microsoft.com/zh-cn/vcpkg/users/assetcaching)

## CMake의 기본 설정 { #cmake }

루트 카테고리의 `CMakePresets.json`는 다음과 같은 설정을 정의했습니다.

| 사용법 | 설정을 설정 | 미리 설정 |
| --- | --- | --- |
| 일상의 디버그 구축 |  `windows-msvc-debug`  |  `debug`  |
| 디버그 구축 및 테스트를 활성화 |  `windows-msvc-debug-tests`  |  `debug-tests`  |
| Release 구축 |  `windows-msvc-release`  |  `release`  |
| Release 테스트를 구축하고 활성화 |  `windows-msvc-release-tests`  |  `release-tests`  |

Vcpkg는 `vcpkg.json`에서 잠금된 의존성을 다운로드하고 구축하는 것을 처음 구성할 때, 후속 설정보다 더 많은 시간이 소요됩니다.
만약 vcpkg이 아사클론을 사용한다면, 로킹 기반선이 부족할 때 제출 (부문을 전환하지 않아도) 를 보충합니다.

```powershell
$VcpkgBaseline = (Get-Content vcpkg.json -Raw | ConvertFrom-Json).'builtin-baseline'
git -C $env:VCPKG_ROOT fetch --depth=1 origin $VcpkgBaseline
```

vcpkg의 구축 도구 다운로드가 실패하면 현재 단말기에서 일시적으로 설치된 시스템 도구를 사용할 수 있습니다.

```powershell
$env:VCPKG_FORCE_SYSTEM_BINARIES = "1"
uv run python tools/build.py --config Debug --target Darkeye
```

이 방법은 시스템에서 이미 사용 가능한 CMake, Ninja, Git 등의 도구를 필요로 합니다. Windows의 스크립트 구축은 VS 자동 도구를 환경으로 추가합니다.

생성 목록은 `build/windows-msvc-*`에 위치하고 있으며, 생성 파일을 Git에 제출하지 마십시오.

## 명령줄을 구축하고 실행 { #_1 }

저장소 루트 카탈렉터에서 PowerShell을 열고 VS Code를 조정하기 전과 동일한 구성 명령을 실행합니다. 첫 번째 구성은 의존성을 다운로드하고, 후속 구축은 이미 존재하는 제품을 복제합니다.

```powershell
uv run python tools/build.py --config Debug --target Darkeye
.\tools\run.ps1 -Configuration Debug
```

Debug는 `build/windows-msvc-debug/Darkeye.exe`에 위치하고, Release는 `build/windows-msvc-release/Darkeye.exe`에 위치하고 있습니다.
CMake는 `windeployqt`를 호출하고, 실행 스크린은 저장소의 `config/`, `avwiki/` 및 `data/`을 프로그램에 전달합니다.
이미 Python 3.9 또는 그 이상의 버전이 있으며 `python`는 `PATH`에서 `python tools/build.py`을 직접 실행할 수 있습니다.

```powershell
uv run python tools/build.py --config Release --target Darkeye
uv run python tools/build.py --config Debug --test
uv run python tools/build.py --config Debug --dry-run
```

Windows 아래 스크립트는 자동으로 Visual Studio를 검색하고 x64 MSVC/Windows SDK 환경을 로드합니다.
MacOS에서 PATH의 CMake를 사용하여 상위 CMake 설정을 사용하여 카테고리를 구성합니다.
`build/<platform>-<config>`。macOS arm64 빌드와 ZIP·DMG 패키징 절차는 [macOS를 설치하고, 컴파일하고, 실행하고, 패키지](macos-packaging.md)를 참조하세요.

Windows 설치판과 휴대용 버전의 통합은 스크립트를 포장하여 생성됩니다:

```powershell
uv run python tools/package.py                     # 构建并生成安装 exe 和便携 7z
uv run python tools/package.py --format portable   # 仅便携版
uv run python tools/package.py --format installer  # 仅安装版
uv run python tools/package.py --skip-build        # 使用现有 Release 构建重新打包
```

추가로 7Zip 및 Inno Setup을 필요로 합니다. `release` 이 모든 것은
`out/Darkeye-<版本>-windows-x64-portable.7z` 및 `out/Darkeye-<版本>-windows-x64-setup.exe` 출력
`--clean`를 사용하여 전체 재구성. 환경 구성, 완전한 동작 단계, 목록 배치 및 설치 규칙을 참조
[Windows 설치 및 휴대용 버전 생성 방법](windows-packaging.md#windows-packaging)。

제작 스크립트를 우회하려면 CMake를 직접 호출하고 x64 개발자 PowerShell에서 `VCPKG_ROOT`을 확인한 후 저장소 루트 카테고리에서 실행합니다.

```powershell
cmake --preset windows-msvc-debug
cmake --build --preset debug --target Darkeye
& .\tools\run.ps1 -Configuration Debug
```

테스트를 구성하고 실행하려면, 테스트를 변경하여 설정합니다.

```powershell
cmake --preset windows-msvc-debug-tests
cmake --build --preset debug-tests
ctest --preset debug-tests
```

`ctest --preset debug-tests`는 테스트 실패 시 오류 정보를 출력합니다. `ctest --test-dir build/windows-msvc-debug-tests --output-on-failure`도 사용 가능합니다.
이 실험은 동일한 테스트를 수행했습니다.

## VS 코드 조정 { #vs-code }

VS Code를 사용하여 열 수 있습니다 `CMakePresets.json` 그리고 `.vscode/` Microsoft의 C/C++ 확장 프로그램을 설치한 것을 확인합니다.`ms-vscode.cpptools`VS Code의 터미널에서 실행할 수 있습니다. `uv --version`。
이 모든 **실행 및 조정** 다운로드 칸 선택 **Darkeye MSVC Debug** 또는 **Darkeye MSVC Release**그리고 `F5` 튜브를 클릭하여 `Ctrl+F5` 바로 작동합니다.
시작 작업은 x64 MSVC 환경을 초기화하고, 그에 맞게 설정 및 추가로 Darkeye를 구성합니다. 스크립트를 기본으로 Visual Studio 자율주행 vcpkg을 사용하여 구축하고, `VCPKG_ROOT`를 통해 설치를 지정하는 것을 지원합니다. 프로그램에서는 파라미터를 시작하여 프로젝트 루트 카테고리의 `config/`, `avwiki/` 및 `data/`을 사용합니다.
Release는 컴파일 최적화를 유지하여 PDB를 생성합니다. 일부 변수는 최적화될 수 있으며, 단일 단계 순서는 소스 코드와 다를 수도 있습니다.

## 설치 카테고리 및 게시물 구축 { #_2 }

Visual Studio의 x64 Developer PowerShell에서 다음 명령을 실행합니다. Qt 배포 도구는 이 환경을 사용하여 Windows SDK 내의 Direct3D 컴포넌트 및 MSVC 라이브러리를 찾습니다.

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

4개의 미리 설정된 설치 목록은 `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`■ 설치하는 데 필요한 프로그램만 설치하고, 실행할 수 있고, `config/` 그리고 `avwiki/`개발 데이터를 복사하거나 생성하지 않고 `data`、`seed-data` 또는 `portable.ini`◆ 외부에서 설치 패키지 또는 휴대용 패키지를 사용할 수 있도록 `tools/package.py`。

설치 단계는 프로그램을 복사하고, `config/`, 초기 `avwiki/`, Qt를 읽기만 하고, 필요한 vcpkg DLL를 제공해야 합니다.
`Darkeye.exe`이 직접 시작될 수 있는지 확인하는 기계

## 일반적인 문제 { #_3 }

### cl.exe, CMake 또는 Ninja를 찾을 수 없습니다 { #clexecmake-ninja }

CMake 명령어를 수동으로 실행할 때 x64 Developer PowerShell을 사용하십시오. 단말기가 여전히 도구를 찾을 수 없다면 Visual Studio Installer로 돌아가 MSVC x64/x86 및 C++ CMake 도구 구성 요소를 확인하세요. VS Code 시작 작업 리포트가 찾을 수 없는 경우 `uv`VS Code를 다시 열고 실행합니다. `Get-Command uv` 경로를 확인합니다.

### CMake는 Qt6를 찾을 수 없습니다. { #cmake-qt6 }

`Qt6_DIR`는 비슷한 것을 가리키는 것으로 확인되었습니다.
Qt가 아닌 `C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6`의 카테고리를 설치하고, CMake의 캐시를 삭제하고 재구성합니다.

### vcpkg 툴 체인 또는 의존성 찾을 수 없습니다 { #vcpkg }

`VCPKG_ROOT`은 vcpkg 로트 카테고리로 `scripts/buildsystems/vcpkg.cmake`을 포함하고 있음을 확인합니다.
의존; `vcpkg.json`의 기본은 업데이트와 함께 제출되어야 합니다.

### Qt DLL 또는 플러그인이 실행될 때 결여되어 있습니다. { #qt-dll }

먼저 대응 `cmake --build --preset ...`를 다시 실행합니다. 기본 구성은 실행 가능한 파일 옆에 `windeployqt`을 실행합니다.;
`DARKEYE_DEPLOY_QT_RUNTIME`, 자율적으로 Qt 런타임을 배포하거나 `cmake --install`을 사용하여 설치 카테고리를 생성해야 합니다.

## C++/Qt 쌍색 SVG 아이콘과 주제가 변경된 { #c-qt-svg }

쌍색 아이콘은 주체가 주제가 변화하는 색으로 설정할 수 있고, 지점을 고정된 색으로 설정할 수 있다. 변경사항을 채우면 `fill="currentColor"`, 변경 사항의 도표면으로는 `stroke="currentColor"`를 사용해야 한다.; 지점이 직접 `#00aaff`와 같은 색상 값을 채우면 된다.

아래는 `.svg` 파일로 직접 저장할 수 있는 예제입니다. 주체는 원형이고, 지점은 파란색 작은 원형입니다:

```svg
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24">
  <circle cx="12" cy="12" r="9" fill="currentColor"/>
  <circle cx="16" cy="8" r="3" fill="#00aaff"/>
</svg>
```

도형변경 아이콘에 대해서는 루트 요소에서 `fill="none" stroke="currentColor"`를 설정하고 점점 요소에 개별적으로 고정된 `fill` 또는 `stroke`을 지정할 수 있다. 주제가 변경되는 부분을 따라 `#000000` 또는 `black`로 필기해야 하는 것을 피하기 위해, 그것은 항상 검은색으로 유지될 것이다.

### 현재 색상 처리 논리

`libs/darkeye_ui/theme/IconProvider.cpp`에서 `IconProvider::fromSvg()`는 SVG를 읽고, 모든 `currentColor`을 호출자 쪽으로 입력된 색으로 대체하고 `QSvgRenderer`로 아이콘으로 염색합니다.

일반적인 아이콘은 `ThemeTokens::icon`를 사용하며, 현재 밝은 어두운 주제가 기본 효과는 다음과 같습니다.

| SVG 부분 | 밝은 색상 | 어두운 색상 |
| --- | --- | --- |
| 주체 `currentColor` | 진흙 `#333333` | ⁇ 은灰 `#e0e0e0` |
| 점포 `#00aaff`  | 파란색 `#00aaff`  | 파란색 `#00aaff`  |

따라서 주체는 밝은 암흑 모드로 어두운 색 또는 가벼운 색으로 변할 수 있지만, 현재의 기본 값은 순수한 검은색과 순수한 흰색이 아닙니다. 특정 대체 색상은 호출자에 의해 결정됩니다. 예를 들어 반색 또는 선택된 상태는 `textInverse`을 사용할 수 있으며 활성 상태는 주체의 주체 `primary`를 사용할 수 있습니다.

### 로딩 방식과 자동 업데이트

- `IconButton`: `ThemeService`를 입력하고, `setIconPath()`을 통해 SVG 경로를 설정한 후, `themeChanged`을 듣게 되고 아이콘을 재생한다. 일반 상태에서는 `tokens.icon`를 사용하며 반색 상태에서는 `tokens.textInverse`를 사용한다.
- `ChamferButton`: 접속 후 `ThemeService`는 주제를 전환할 때 다시 그려지며, `IconProvider`를 통해 SVG를 로드합니다. 일반 상태에서는 `tokens.icon`을 사용하며 선택 상태에서는 `tokens.textInverse`을 사용합니다.
- `DesignButton`: 아이콘은 구성 중에 생성되며, 아이콘의 색깔을 지정하지 않은 상태에서 기본적으로 검은색을 사용한다. 컨트롤 자체는 주제가 변경되는 것을 듣지 않고, 호출자는 주제를 전환할 때 다시 생성하고 아이콘을 설정해야 한다.
- 직접 `IconProvider::fromSvg()` 호출: 반환은 이번 염색에서 생성된 아이콘이며, 이후의 주제가 변경되면 호출자가 다시 생성되어야 합니다.
- `QIcon("xxx.svg")` 또는 QML `Image`를 직접 로드: 이 프로젝트의 `currentColor` 대체와 주제를 업데이트하는 프로세스를 통과하지 않고, 상기 합의된 자동 변경 색상에 의존할 수 없습니다.

현재 `IconProvider`는 하나의 동적인 색상 매개 변수를 제공한다. 만약 점들이 주제가 변화될 경우, 추가적인 색상의 로직이 필요하거나 각각 밝은색과 암흑색 SVG를 제공해야 한다. 주체와 점들을 모두 `currentColor`로 작성하면 두 가지가 같은 색으로 바뀌게 된다.

## Webdav 테스트 { #webdav }

```
winget install Rclone.Rclone
```

```
mkdir D:\webdav-test
```

```
rclone serve webdav D:\webdav-test --addr 127.0.0.1:8090 --user test --pass 123456
```

### 자격 증명 형식 및 호환성

현재 C++ 버전은 이전 Python 버전의 `keyring` 자격 증명 형식을 따릅니다.

- service: `darkeye/webdav/<profile>`, profile 윗부분의 빈 공간을 제거하고 `default`를 사용한다.
- 계정 / 사용자 이름 속성: `credentials`로 고정되어 있습니다.
- 비밀: `username`와 `password`의 JSON를 포함하고, 사용자 이름을 제거하여 암호가 그대로 유지됩니다.

| 플랫폼 | 뒷면 | 구축 및 운영 요구 사항 |
| --- | --- | --- |
| Windows | Credential Manager | 링크 시스템 Advapi32; UTF-16LE로 작성하고 오래된 C++ UTF-8 데이터를 읽습니다. |
| macOS | Keychain，generic password | 링크 시스템 보안, 코어Foundation; 시스템에서 키줄에 대한 접근 권한을 요구할 수 있습니다. |


macOS는 Python의 기본 Keychain 뒷면과 동일한 쿼리 필드를 사용하여 그 뒷면에 저장된 자격증을 읽을 수 있습니다.

테스트 목표는 `darkeye_webdav_credential_tests`이다. 랜덤 테스트 프로필을 사용하여 실제 WebDAV 자격증을 사용하지 않고 테스트 후 삭제합니다. Windows 기본 실행 시스템 액세스 및 Python/옛 C++ 코딩 호환성 테스트; macOS은 데스크톱 세션에서 `DARKEYE_TEST_SYSTEM_KEYRING=1`를 설정한 후에 시스템 액세스 테스트를 수행합니다.
