# 개발, 빌드 및 릴리스

Darkeye는 C++20, Qt, CMake, Ninja와 vcpkg 매니페스트 모드를 사용합니다. 플랫폼별 개발 환경을 준비하고 빌드와 테스트를 마친 뒤 배포 및 업데이트 패키지를 만듭니다.

## 지원 범위: { #supported-platforms }

공식적으로 Windows x64 및 macOS ARM64를 지원합니다. 리눅스 구축, 설치 패키지 또는 자동 업데이트가 제공되지 않습니다.

- Qt ** 6.12.0 또는 업데이트 된 Qt 6 **;; C++20; CMake 3.25+; Ninja; Python 3.9+
- Windows x64: MSVC 2022; 휴대용 `.7z` 및 Inno Setup `.exe`.
- macOS ** arm64 **: Xcode 16+, macOS 14.4+; 휴대용 `.zip` 및 설치된 `.dmg`.

Qt의 최소 운영체제는 실제 사용된 Qt 키트로 결정된다. 업데이트 버전을 사용할 때 시스템 요구사항을 재확인해야 한다.
이 프로젝트는 Qt의 사설 API를 사용하므로, 각 발급 패키지는 다른 Qt 버전을 혼동하지 않고 해당 Qt 라이브러리를 구성할 때 가져가야 합니다.

참고로:[Qt 지원 플랫폼](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake 배포](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## Windows x64 개발 환경 { #windows-x64 }

### Git, VS Code 및 uv을 설치 { #windows-tools }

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

### MSVC, Windows SDK, CMake 및 Ninja를 설치 { #windows-msvc }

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

### Qt 6.12.0을 설치 { #windows-qt }

1. Windows x64 버전의 Qt Online Installer를 실행하고, Qt 계정에 로그인 후 선택 **사용자 정의 설치**설치 카테고리를 작성 `C:\Qt`。[Qt 온라인 설치 설명](https://doc.qt.io/qt-6/qt-online-installation.html)
2. 개장 **Qt 6.12.0**선택 **MSVC 2022 64-bit**추가 도서관에서 선택 **Qt HTTP Server**、**Qt Multimedia**、**Qt WebSockets** 그리고 **Qt Shader Tools**。
   이미 Qt를 설치한 경우 Qt Maintenance Tool을 통해 이러한 구성 요소들을 추가할 수 있습니다.
3. `C:\Qt\6.12.0\msvc2022_64\lib\cmake\Qt6\Qt6Config.cmake`의 존재를 확인합니다.

개발자 PowerShell에서 `Qt6_DIR`를 설정하여 `Qt6Config.cmake`가 있는 디렉터를 가리키도록 합니다. CMake 기본 설정과 `tools/build.py` 모두 이 변수를 읽을 수 있습니다.

```powershell
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

시작 메뉴에서 VS Code를 시작하면, 같은 이름의 Windows 사용자 환경 변수를 설정하고 완전히 종료하여 VS Code를 다시 열기를 요청합니다. 수동 구성에서는 `-DQt6_DIR=...` 지정 카테고리를 사용할 수도 있습니다. 이미 구축된 카테고리가 구 Qt 경로를 캐시한 경우, Qt 설치를 교체한 후 해당 매개 변수를 업데이트할 수 있습니다.

### vcpkg를 구성 { #windows-vcpkg }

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

### CMake의 기본 설정 { #cmake }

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

### 명령줄을 구축하고 실행 { #windows-build }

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

테스트를 활성화한 다음 아래 명령으로 모듈 의존성과 데스크톱 런타임을 검증합니다. 제품 모듈을 추가하면 `tests/support/Architecture.cmake`의 모듈 목록도 갱신하세요. CMake 링크 속성, 공통 구성 요소에서 참조하는 업무 헤더, UI의 직접 SQL 사용을 검사합니다.

```powershell
ctest --preset debug-tests -R "darkeye_(architecture|desktop_runtime)_tests"
```

### VS 코드 조정 { #vs-code }

VS Code를 사용하여 열 수 있습니다 `CMakePresets.json` 그리고 `.vscode/` Microsoft의 C/C++ 확장 프로그램을 설치한 것을 확인합니다.`ms-vscode.cpptools`VS Code의 터미널에서 실행할 수 있습니다. `uv --version`。
이 모든 **실행 및 조정** 다운로드 칸 선택 **Darkeye MSVC Debug** 또는 **Darkeye MSVC Release**그리고 `F5` 튜브를 클릭하여 `Ctrl+F5` 바로 작동합니다.
시작 작업은 x64 MSVC 환경을 초기화하고, 그에 맞게 설정 및 추가로 Darkeye를 구성합니다. 스크립트를 기본으로 Visual Studio 자율주행 vcpkg을 사용하여 구축하고, `VCPKG_ROOT`를 통해 설치를 지정하는 것을 지원합니다. 프로그램에서는 파라미터를 시작하여 프로젝트 루트 카테고리의 `config/`, `avwiki/` 및 `data/`을 사용합니다.
Release는 컴파일 최적화를 유지하여 PDB를 생성합니다. 일부 변수는 최적화될 수 있으며, 단일 단계 순서는 소스 코드와 다를 수도 있습니다.

### 설치 카테고리 및 게시물 구축 { #windows-cmake-install }

Visual Studio의 x64 Developer PowerShell에서 다음 명령을 실행합니다. Qt 배포 도구는 이 환경을 사용하여 Windows SDK 내의 Direct3D 컴포넌트 및 MSVC 라이브러리를 찾습니다.

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release
cmake --install build/windows-msvc-release --config Release
```

4개의 미리 설정된 설치 목록은 `out/install/debug`、`out/install/debug-tests`、`out/install/release`、`out/install/release-tests`■ 설치하는 데 필요한 프로그램만 설치하고, 실행할 수 있고, `config/` 그리고 `avwiki/`개발 데이터를 복사하거나 생성하지 않고 `data`、`seed-data` 또는 `portable.ini`◆ 외부에서 설치 패키지 또는 휴대용 패키지를 사용할 수 있도록 `tools/package.py`。

설치 단계는 프로그램을 복사하고, `config/`, 초기 `avwiki/`, Qt를 읽기만 하고, 필요한 vcpkg DLL를 제공해야 합니다.
`Darkeye.exe`이 직접 시작될 수 있는지 확인하는 기계

### Windows 문제 해결 { #windows-troubleshooting }

#### cl.exe, CMake 또는 Ninja를 찾을 수 없습니다 { #clexecmake-ninja }

CMake 명령어를 수동으로 실행할 때 x64 Developer PowerShell을 사용하십시오. 단말기가 여전히 도구를 찾을 수 없다면 Visual Studio Installer로 돌아가 MSVC x64/x86 및 C++ CMake 도구 구성 요소를 확인하세요. VS Code 시작 작업 리포트가 찾을 수 없는 경우 `uv`VS Code를 다시 열고 실행합니다. `Get-Command uv` 경로를 확인합니다.

#### CMake는 Qt6를 찾을 수 없습니다. { #cmake-qt6 }

`Qt6_DIR`는 비슷한 것을 가리키는 것으로 확인되었습니다.
Qt가 아닌 `C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6`의 카테고리를 설치하고, CMake의 캐시를 삭제하고 재구성합니다.

#### vcpkg 툴 체인 또는 의존성 찾을 수 없습니다 { #vcpkg }

`VCPKG_ROOT`은 vcpkg 로트 카테고리로 `scripts/buildsystems/vcpkg.cmake`을 포함하고 있음을 확인합니다.
의존; `vcpkg.json`의 기본은 업데이트와 함께 제출되어야 합니다.

#### Qt DLL 또는 플러그인이 실행될 때 결여되어 있습니다. { #qt-dll }

먼저 대응 `cmake --build --preset ...`를 다시 실행합니다. 기본 구성은 실행 가능한 파일 옆에 `windeployqt`을 실행합니다.;
`DARKEYE_DEPLOY_QT_RUNTIME`, 자율적으로 Qt 런타임을 배포하거나 `cmake --install`을 사용하여 설치 카테고리를 생성해야 합니다.

## macOS arm64 개발 { #macos-arm64 }

### 시스템 및 도구 체인을 확인 { #macos-tools }

| 프로젝트 | 요구 |
| --- | --- |
| CPU | 애플 실리콘, 터미널 및 파이썬 모두 arm64에서 자생적으로 작동합니다. |
| 최소 운영체제를 적용 | 현재 macOS 14.4로 설정되어 있습니다. |
| 도구 연쇄 구축 | 애플 클랑과 macOS SDK (Command Line Tools) 를 사용하며, 전체 Xcode를 사용할 수 있습니다. |
| Qt | 6.12.0 또는 최신 Qt 6, macOS 데스크톱 키트는 arm64을 포함해야 합니다. |
| 구축 도구 | CMake 3.25–3.x、Ninja、Python 3.9+、Git |
| 관리에 의존 | vcpkg, 목표 트리플렛은 arm64-osx |
| 포장 도구 | ditto, 코드 디자인, lipo, hdiutil, 시스템 및 개발 도구로 제공 |

먼저 구조를 확인하세요:

```sh
uname -m
uv run python -c 'import platform; print(platform.machine())'
```

두 명령어 모두 `arm64`를 표시해야 한다. Rosetta의 x86_64 단말기 또는 Python을 사용하지 마십시오. 이 프로젝트는 Intel 패키지를 생성하지 않습니다.

먼저 Apple Command Line Tools를 설치하고, 실행 창에서 설치 완료 후 확인:

```sh
xcode-select --install
xcode-select -p
xcrun clang++ --version
xcrun --show-sdk-path
```

이미 설치된 경우, 반복적인 설치가 필요하지 않습니다. 본인 컴파일에서는 `/Library/Developer/CommandLineTools` 툴 체인을 사용한다. 전체 Xcode를 설치할 경우, 첫 번째 시작 초기화를 완료하고 그 툴 체인을 선택:

```sh
sudo xcode-select --switch /Applications/Xcode.app/Contents/Developer
sudo xcodebuild -runFirstLaunch
xcode-select -p
xcrun clang++ --version
```

만약 Xcode가 다른 곳에 설치되어 있다면, 첫 번째 명령의 경로를 대체한다. 기계 시스템 구성 요구 사항은 최소 운영 체제를 적용하는 것과 두 가지일 것이고, 목표 14.4를 배포하는 것은 모든 버전의 Xcode가 14.4에 설치될 수 있음을 의미하지는 않습니다.[Qt 지원 플랫폼](https://doc.qt.io/qt-6/supported-platforms.html)

Homebrew를 설치하면 다음과 같은 공용 도구를 사용할 수 있습니다.

```sh
brew install ninja uv git pkg-config
ninja --version
uv run python --version
git --version
pkg-config --version
```

Homebrew 설치 및 지원 시스템 요구 사항 참조[공식 설명](https://docs.brew.sh/Installation)■ 현 시스템에서 지원되지 않는 경우 CMake,uv 등의 도구의 공식 채널을 분리하여 설치할 수 있습니다.• 파이썬 스크립트 통일이 uv를 통해 실행됩니다.• Qt를 Homebrew로 설치할 필요가 없습니다. 다음 단계는 명확한 버전의 Qt 키트를 사용하여 수행합니다.

CMake 3.25 ?? 3.x: Qt 설치기의 Tools에서 CMake를 선택할 수 있습니다. (이번 3.30.5) 를 사용하거나 CMake 3.x을 자율적으로 설치할 수 있습니다. 현재 vcpkg 기본은 이전 버전의 Brotli를 포함하고 있으며, CMake의 최하위 버전은 CMake 4에 호환되지 않는다고 선언합니다. 따라서 Homebrew의 기본적으로 설치된 CMake 4을 직접 사용하지 마십시오.

```sh
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
cmake --version
```

### Qt를 설치 { #macos-qt }

제정된 [Qt Online Installer](https://www.qt.io/download-qt-installer-oss) 설치 **Qt 6.12.0의 macOS 데스크톱 키트**, 또는 업데이트된 Qt 6 호환성 버전.

- Qt Core, Gui, Widgets, Network, SQL, Test 등의 기본 모듈입니다.
- Qt Gui/Core의 대응 버전의 개인 개발 헤드 파일; 프로젝트는 Qt 개인 API를 사용합니다.
- Qt HttpServer, WebSockets, Svg, ShaderTools 모듈 및 구축 도구

이 모듈들은 동일한 Qt 설치의 집합에서 있어야 한다. 현재 프로젝트는 메인프로그램을 컴파일하기 위해 추가적으로 Quick3D를 설치할 필요가 없다. 공식적인 일반 macOS 키트를 사용하면 라이브러리가 동시에 Intel/arm64 조각을 포함할 수 있다. 이 프로젝트는 오직 arm64 메인프로그램만을 컴파일한다.

설치 카테고리가 `$HOME/Qt/6.12.0/macos`라고 가정하면:

```sh
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
test -f "$Qt6_DIR/Qt6Config.cmake"
```

마지막 명령은 성공적으로 종료되어야 합니다. 설치 위치가 다를 수 있으므로 실제로 존재하는 `Qt6Config.cmake` 변수에 따라 설정하여 Windows의 Qt 경로를 이동하지 마십시오.

### 소스 코드를 얻고 vcpkg를 구성 { #macos-vcpkg }

이미 소스 코드를 가지고 있다면 기존 창고에 접속할 수 있다. 새로운 기계는 다음과 같이 실행할 수 있습니다:

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye.git
cd darkeye
```

소스 코드는 최신 macOS 기본 설정 및 패키지 스크립트를 포함해야 합니다. 이미 저장소에서 이러한 변경 사항을 포함하는 버전을 사용하고 있는지 확인하시기 바랍니다.

vcpkg를 개별적으로 설치하고 Windows의 `vcpkg_installed`를 복사하지 마십시오.

```sh
git clone https://github.com/microsoft/vcpkg.git "$HOME/src/vcpkg"
"$HOME/src/vcpkg/bootstrap-vcpkg.sh"
export VCPKG_ROOT="$HOME/src/vcpkg"
test -f "$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake"
```

CMake는 처음 구성되었을 때, `vcpkg.json` FreeType,msdfgen 및 그 의존성을 자동으로 구축하여 저장소 고정된 기본선을 사용하여 수행할 필요가 없습니다. `vcpkg install`Vcpkg를 사용하여 Qt 세트를 다시 설치할 필요가 없습니다.[vcpkg 구성 설명](https://learn.microsoft.com/vcpkg/get_started/get-started?pivots=shell-bash)

창고의 `arm64-osx` 오버레이 트리플렛은 애플리케이션 기본 설정과 일치하는 최소한의 의존 시스템 버전을 macOS 14.4로 설정합니다. 만약 `VCPKG_MANIFEST_MODE=OFF`를 사용해서 14.4보다 높은 최소 의존 데이터베이스 버전의 링크 경보가 발생하면, 새로운 설치 카테롤에서 `--overlay-triplets=<仓库根目录>/cmake/vcpkg-triplets`를 사용하여 의존을 재구성하고 `VCPKG_INSTALLED_DIR`로 해당 카테롤을 가리키십시오.

`export`는 현재 단말기에만 영향을 미칩니다. 만약 단말기를 열 때마다 자동으로 효력이 필요한 경우, 다음 세 줄을 자신의 `~/.zshrc`에 추가하여 실제 상황에 따라 경로를 채우면:

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
```

### Release를 컴파일하고 테스트를 실행 { #macos-build }

먼저 `CMakeLists.txt`를 포함하는 프로젝트 루트 카테고리를 확인합니다.

```sh
uv run python tools/build.py --config Release
```

자율 스크립트 선택 `macos-arm64-release` 네이저를 사용하여 Apple Clang을 호출하도록 설정합니다. `build/macos-arm64-release/`이 프로그램은 `Darkeye.app`◆ 구축된 응용 프로그램을 검색할 수 있습니다:

```sh
find build/macos-arm64-release -name Darkeye.app -type d
```

카테고리를 구성하는 응용 프로그램은 개발에 사용되고 있으며, 완전히 공개되지 않은 의존 배포를 수행합니다. 분배 및 깨끗한 기계 검증은 제품 패키지 사용을 요청합니다.

이 부분의 본문은

```sh
open build/macos-arm64-release/apps/desktop/Darkeye.app
```

터미널에서 출력을 보고 싶거나 독립된 개발 데이터 카테고리를 지정할 때 직접 내부에서 실행 가능한 파일을 실행합니다.

```sh
./build/macos-arm64-release/apps/desktop/Darkeye.app/Contents/MacOS/Darkeye \
  --config-dir "$PWD/config" \
  --avwiki-dir "$PWD/avwiki" \
  --data-dir "$PWD/data"
```

이 명령은 소스 코드 내의 구성과 지식 라이브러리를 사용하여 데이터베이스와 같은 사용자 데이터를 프로젝트에 작성합니다. `data/`○ 매개 변수를 전달하지 않을 때 정상 경로 규칙에 따라 리소스와 사용자 데이터 카테고리를 선택합니다. `uv run python tools/build.py --config Debug`그리고 그 경로를 대체하여 `build/macos-arm64-debug/apps/desktop/Darkeye.app`。

CTest을 작성하고 실행합니다.

```sh
uv run python tools/build.py --config Release --test
```

독립된 카테고리를 사용하여 테스트 `build/macos-arm64-release-tests/`■ 인터페이스 및 메탈 렌더링 테스트는 정상적인 그래픽 로그인 세션이 필요하며, 순수한 SSH/headless 환경의 결과를 대신하여 데스크톱 승인을 할 수 없습니다. `DARKEYE_TEST_SYSTEM_KEYRING=1` 이후 개별 검증.

이 시험에 실패한 경우

```sh
ctest --test-dir build/macos-arm64-release-tests -C Release --output-on-failure
```

CMake를 직접 사용할 수도 있습니다.

```sh
cmake --preset macos-arm64-release -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-release
```

여기서 생성되는 것은 Ninja 구축 카테고리이고 `.xcodeproj`가 아닙니다.; Xcode는 컴파일 도구 연쇄를 제공합니다. Qt 또는 컴파일러를 교체한 후 `uv run python tools/build.py --config Release --clean`을 다시 만들 수 있습니다. 이 작업은 기본적으로 설정된 구축 카테고리를 제거합니다. 사용자 데이터가 거기에 보관되어서는 안 됩니다.

#### VS Code에서 중점 조정 { #macos-vs-code }

전체 Xcode를 설치할 필요가 없습니다: 이 컴퓨터의 기존 Command Line Tools는 Apple Clang, SDK 및 LLDB를 제공합니다. 완전한 Xcode는 IDE 또는 추가 도구가 필요할 때만 설치됩니다. 현재 CMake는 Xcode 공학을 생성하지 않고 Ninja를 사용하도록 설정합니다.

VS Code에 CodeLLDB (`vadimcn.vscode-lldb`) 를 설치하여 단점 조정; CMake Tools (`ms-vscode.cmake-tools`) 를 설치하여 관리 구성, 그리고 C/C++ (`ms-vscode.cpptools`) 로 코드 내비게이션을 제공할 수 있다.

본인 작업 구역이 준비되어 있습니다. `.vscode/launch.json`、`tasks.json` 그리고 `extensions.json`VS Code에서 전체 프로젝트 목록을 열기 `darkeye`，在 `apps/desktop/main.cpp` 的 `main()` 내로 설정하는 단점,  ⁇  실행 및 조정  ⁇ 에 입력, 선택 **Darkeye macOS Debug**F5에 따라 Debug 메인프로그램을 자동으로 구성하고, 추가로 구축하고, 실행합니다. `.app/Contents/MacOS/Darkeye` 내부에서 파일을 실행할 수 있습니다. F10는 한 단계 건너뛰고, F11은 한 단계 입력하고 Shift+F5는 중지됩니다.

수동으로 내장된 Debug 버전을 실행할 수 있습니다.

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

또한 `uv run python tools/build.py --config Debug`을 직접 실행할 수 있습니다.

디버깅 객체는 Debug를 사용해야 합니다. 리레즈 최적화는 변수를 볼 수 없게 만들 수 있습니다. 점프 라인이 뛰어나다. ZIP/DMG를 패키지하지 않아도 디버깅을 할 수 있습니다. 시스템에서 처음으로 개발자 도구의 디버깅을 허용하는 것을 시사하면 시스템 시사시에 따라 권한을 부여하십시오.

[기본][VS Code의 macOS C++ 개발 설명](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDB 설정 시작](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## UV를 설치하여 패키지 의존 { #packaging-dependencies }

`uv run python`를 통해 구성, 테스트 및 패키지 스크린을 통합적으로 실행합니다. 먼저 `uv`를 설치하고 프로젝트 루트 카테고리를 준비하는 환경:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

`uv venv`는 `.venv`를 생성하는 프로젝트의 일부이며, 첫 번째 패키지 또는 변경에 의존한 후만 설치할 수 있습니다. `uv run`은 이 가상 환경을 실행하기 위해 스크립트를 사용하며, 직접적으로 환경 활성화를 필요로 하지 않습니다.

복사용은 이미 Release를 만들 때:

```sh
uv run python tools/package.py --skip-build
```

또한 `--build-dir`를 지정하여 구성 카테고리를 추가하거나, `--test`을 사용하여 구축 및 테스트 후 패키지화할 수 있습니다. `zstandard`는 체크섬이 포함된 `.tar.zst` 업데이트 패키지를 생성합니다. 자동 업데이트 검증에 사용하는 SHA-256은 `latest.json`에 기록합니다.

## 패키징 옵션과 결과물 { #packaging-options }

각 원천 시스템에서 실행:

```sh
uv run python tools/package.py
```

또는 먼저 구축하고 테스트하고, 완료된 Release 테스트를 재사용하여:

```sh
# 根据平台选择对应目录：
uv run python tools/package.py --skip-build --build-dir build/windows-msvc-release-tests
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--test`는 패키징 전에 DarkEye 테스트와 Mosaic 프로토콜 스모크 테스트를 빌드하고 실행합니다. 테스트에 실패하면 패키징이 중단됩니다. `--skip-build`는 검증된 DarkEye 빌드 결과를 재사용합니다. 두 옵션은 함께 사용할 수 없습니다. 패키징할 때는 항상 `apps/mosaic`에서 Mosaic을 별도로 빌드하고 `mosaic.exe` 또는 `mosaic`을 DarkEye 실행 파일과 같은 디렉터리에 둡니다.

- `--format portable|installer|both`: 기본적으로 두 가지 모두
- `--destination out/某目录/Darkeye-版本-平台-架构`: 격리하여 일시 보관 목록과 제품을 공개합니다.
- 모든 청소와 출력은 `out/` 프로젝트 내에서 제한되어 있으며, 사용자 데이터를 포함하고 있는 임시 보관 카테고리와 외부로 향하는 링크는 자동으로 삭제되지 않습니다.
- 버전 번호는 최상위 CMake `project(VERSION)`에서 가져옵니다. 패키징이 끝나면 임시 파일을 정리합니다.
- 설치 리소스는 프로젝트 LICENSE, cgltf LICENSE, vcpkg 저작권에 의존하고 Qt 설치 목록에서 찾을 수 있는 라이센스를 포함합니다. CMake `DARKEYE_QT_LICENSE_DIR`를 통해 Qt 라이센스 목록을 지정할 수 있습니다. 공식 배포되기 전에 실제 사용 모듈에 대한 완전한 제3자 선언이 검증되어야 합니다.

각 버전은 네 개의 첫 번째 배포 파일을 생성하고 다른 플랫폼에서 업데이트 패키지와 목록을 제공합니다:

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```

## Windows x64 패키징 { #windows-packaging }

### 환경 준비 { #windows-packaging-tools }

Windows x64에서 다음과 같은 도구를 준비하고, 특정 컴파일 환경 구성 참조 [개발 준비](#windows-x64)：

| 도구 | 사용법 | 현재 스크립트 요구 |
| --- | --- | --- |
| Python 3.9+ | 실행 `tools/package.py`、`tools/build.py`  | 제정된 `uv` 가상 환경을 만들고 설치 `tools/requirements-packaging.txt` 압축 의존성 |
| 비주얼 스튜디오 C++ 툴 체인 | 메인프로그램을 작성 | MSVC x64 및 Windows SDK; 스크립트 자동으로 개발 환경을 로드 |
| CMake, Ninja, Qt, vcpkg | 구성, 구축 및 운영 라이브러리 배치 | CMake 3.25+; 현재 Qt 6.12.0 MSVC 2022 64-bit 키트를 사용하도록 설정 |
| 7-Zip | 휴대용 압축 패키지를 생산하고 검사 | PATH에서 `7zz` / `7z` / `7za`프로그램 파일의 경우 `7-Zip/7z.exe`  |
| Inno Setup | Windows 설치 프로그램을 컴파일 |  `ISCC.exe`이 문서는 `tools/installer.iss`  |

터미널에서 `Qt6_DIR`와 `VCPKG_ROOT`를 설정하고, 이 기계의 설치 위치에 따라 경로를 조정합니다. `Qt6_DIR`는 `Qt6Config.cmake`을 포함하는 카테고리를 가리킨다.

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
```

본기는 Inno Setup 6.7.3를 설치하고 있으며, `C:/Program Files (x86)/Inno Setup 6/`컴퓨터의 전체 경로가 `C:/Program Files (x86)/Inno Setup 6/ISCC.exe`◆ 현재 패키지 스크린은 추가적인 설정 없이 자동으로 그 경로를 찾을 수 있습니다. `out/` 컴파일러와 그 보조 파일을 삭제합니다.

Inno Setup 컴파일러는 다음과 같은 순서로 검색합니다. `--iscc` 경로를 지정하고 PATH `ISCC`프로젝트 내에서 `out/tooling/inno/ISCC.exe`、`C:/Program Files (x86)/Inno Setup 6/ISCC.exe`、`C:/Program Files/Inno Setup 7/ISCC.exe`○ 컴파일러가 다른 위치에서 설치되어 있는 경우 사용 `--iscc` 정해져 있습니다.

### 창고 루트 목록에서 패키징을 수행 { #windows-package-command }

PowerShell을 열고, `CMakeLists.txt`와 `tools`의 루트를 포함하는 저장소 목록으로 전환하여:

```powershell
# 默认：编译 Release，生成便携包和安装包
uv run python tools/package.py
```

스크린은 `windows-msvc-release`의 설정 전제와 `release`의 기본 설정을 자동으로 사용하여 `build/windows-msvc-release`로 카테고리를 구성합니다.

그 중 하나만 만들어 냅니다.

```powershell
# 便携版：只需要 7-Zip，不需要 Inno Setup
uv run python tools/package.py --format portable

# 安装版：只需要 Inno Setup，不需要 7-Zip
uv run python tools/package.py --format installer

# 指定 Inno Setup 编译器位置
uv run python tools/package.py --format installer --iscc "C:/path/to/ISCC.exe"
```

다른 일반적인 방법:

```powershell
# 已完成当前源码的 release 构建，只重新暂存、部署依赖和打包
uv run python tools/package.py --skip-build

# 清除发布构建目录并全量编译，再生成两个包
uv run python tools/package.py --clean

# 只显示步骤，不执行构建、覆盖或打包
uv run python tools/package.py --dry-run
```

`--skip-build`는 `build/windows-msvc-release`를 고정적으로 읽는다. 소스 코드 또는 버전 번호가 변경된 후, 기존의 프로그램을 사용하지 않도록 정상적으로 구성하고 다시 포장해야 한다.

### 생성된 파일을 얻는 { #windows-package-files }

버전 번호는 `CMakeLists.txt` 루트에서 자동으로 읽히는 `project(Darkeye VERSION ...)`이며, 개별적으로 포장 스크립트를 수정할 필요가 없습니다.

| 상품 | 기본 출력 위치 | 생산 도구 |
| --- | --- | --- |
| 휴대용 버전 |  `out/Darkeye-<版本>-windows-x64-portable.7z`  | 7-Zip |
| 설치판 |  `out/Darkeye-<版本>-windows-x64-setup.exe`  | Inno Setup |

예를 들어, 현재 버전의 `1.2.5`:

```text
out/
├── Darkeye-1.2.5-windows-x64-portable.7z
└── Darkeye-1.2.5-windows-x64-setup.exe
```

**는 현재 휴대용 버전의 형식을 `.7z`로 사용하고 있으며, `.zip`가 아닙니다. ** 설치 패키지는 생성된 후 자동으로 본체에 설치되지 않습니다. `setup.exe`를 실행하는 동안 단축키를 만들고 등록 항목을 제거합니다.

휴대용 가방 압축 후층은 `DarkEye`:

```text
DarkEye/
├── app-1.2.5/
│   ├── portable.ini    # [Portable] DataDirectory=../data
│   ├── Darkeye.exe
│   └── ...依赖、只读配置和初始知识库
└── data/              # 发布包中为空，运行后保存用户数据
```

두 가지 공식 발매 패키지는 개발자 데이터베이스, 이미지, 개인 설정 또는 `seed-data`◆ 표준 설치 패키지는 휴대용 구성이나 표시가 포함되어 있지 않습니다. `resources/updater.exe`■ 자동 업데이트를 위한 프로그램을 동시에 생성 `tar.zst` 그리고 플랫폼 목록.

### 스크립트 실제 실행 단계 { #windows-package-steps }

1. CMake를 사용하여 Release 메인프로그램을 구성하고 컴파일합니다.
2. `cmake --install`을 실행하여 프로그램과 Qt, 제3자 DLL를 `out/Darkeye-<版本>-windows-x64-install`로 일시적으로 저장합니다.
3. 필요한 파일을 확인하고, 휴대용 구성 또는 개발기기의 데이터를 표준 프로그램 목록에 섞지 않고, 사용되지 않은 운영체제 및 도구 메타데이터를 청소합니다.
4. 휴대용 버전을 생성할 때 동일한 프로그램을 `out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`로 복사하여 exe 동급 `portable.ini` (`DataDirectory=../data`) 및 상위 공백 `data`을 생성하고, 7-Zip 압축을 호출하여 `7z t` 검증 완전성을 사용한다.
5. 설치판을 생성할 때, `ISCC.exe`를 호출하여 `tools/installer.iss`를 컴파일하고 exe를 설치하기 위해 표준프로그램 잠정 보관 카테고리를 포장합니다.

운영 도서관 청소 규칙은 `tools/package.py`: VC 설치 프로그램, 소프트웨어 OpenGL 라이브러리, 비 SQLite의 SQL 드라이브, QML 디버드 플러그인 및 `.qmltypes` 도구 메타데이터: 현재 Windows 렌더링은 Direct3D 11을 사용하고 있으며, Direct3D 12 Shader Model 6를 사용했던 것을 제거합니다. `dxcompiler.dll`、`dxil.dll`그리고 비활성화된 TUIO 터치 입력 플러그인 `plugins/generic/qtuiotouchplugin.dll`● Direct3D 11을 유지하여 색인 제작에 필요한 `d3dcompiler_47.dll`, 그리고 이미지 포맷, SVG 아이콘, TLS, 네트워크 상태, Windows 플랫폼 및 스타일 플러그인.

재복합은 해당 출간 잠정 보관 목록과 같은 이름의 제품을 포함합니다. 휴대용 잠정 보관 목록은 이미 사용자 데이터를 포함하면 스크린이 청소를 거부합니다. 일상적인 사용은 개별 위치로 압축되어야 하며, 장기적으로 직접 실행되지 않는 잠정 보관 목록에 있는 프로세스를 다루어야 합니다.

## macOS arm64 패키징 { #macos-packaging }

### 휴대용 버전과 설치판을 제작 { #macos-package-command }

Apple Silicon에서 [공통 패키징 단계](#packaging-options)를 따릅니다. 기존 Release 빌드를 재사용하려면 빌드 디렉터리를 지정합니다.

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

### 시험 및 검사 제품 사용 { #macos-package-verification }

`zstd`로 업데이트 패키지의 체크섬을 검증합니다.

```sh
cd out
zstd -t ./*-macos-arm64-update.tar.zst
```

휴대용 ZIP 압축을 해제하면:

```text
DarkEye/
  Darkeye.app/
  portable.ini
  data/
```

이 모든 것을 `DarkEye` 파일이 쓰기 좋은 위치에 있고 다시 열 수 있습니다. `Darkeye.app`。`portable.ini` 的 `DataDirectory=data` 이 자료는 문서의 지목을 기준으로 표시하여 `.app` 외부. 마이그레이션할 때 전체 폴더를 가지고; 업그레이드 할 때 프로그램을 종료하고 교체 `.app` 그리고 보존 `portable.ini`、`data/`- 서명된 것을 하지 마세요 `.app` 내부에서 데이터 파일을 생성합니다.

예를 들어, ZIP를 새 카테고리로 압축한 후 시작 (본 번호는 실제 제품으로 수정됩니다):

```sh
ditto -x -k out/Darkeye-1.2.5-macos-arm64-portable.zip out/portable-run
open out/portable-run/DarkEye/Darkeye.app
```

열리세요 `.dmg`그리고 `Darkeye.app` 래그 `Applications` 단축법으로, `/Applications/Darkeye.app`◆ 휴대용 표시를 가지고 있지 않고 Qt의 시스템 사용자 데이터 카테고리를 사용하며 실제 위치를 소프트웨어 설정 실행 경로에서 볼 수 있다. `.app/Contents/Resources/avwiki` 데이터 카테고리로 복사된 후에 편집 및 업데이트, 설치 자원은 읽기 전용으로 유지됩니다.

단말기에서 설치 가이더를 열고, 설치가 완료되면 응용 프로그램을 시작할 수도 있습니다.

```sh
open out/Darkeye-1.2.5-macos-arm64-setup.dmg
# 将应用拖入 Applications 后再执行
open /Applications/Darkeye.app
```

서명 및 구조를 확인할 수 있으며, 아래의 경로는 실제 임시 보관 목록에 따라 교체되어야 합니다.

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

아키텍처는 `arm64`만을 표시해야 합니다. 이러한 검사는 Gatekeeper 공인 승인을 받지 않습니다.

패키징 스크린은 `.app` 내 모든 Mach-O 파일들을 지명으로 넘나들며, Qt 프레임워크와 플러그인 등 일반 바이럴 제재로 `arm64`만을 포함하고, 프레임워크 마크 링크와 파일 권한을 유지한다. `arm64`를 포함하지 않는 의존은 패키징 실패로 이어진다.

### 공식 서명 및 공인증 { #macos-signing }

기본 패키지는 ** ad-hoc 서명인 **를 사용하여 검증을 개발하기 편리하며, 개발자 ID 서명이나 공인증서에 해당하지 않습니다.

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)"
```

스크립트는 종속성을 배치한 뒤 지정한 ID로 내부 코드와 앱에 서명하고 DMG를 생성 및 검증합니다. 정식 배포 전에 Apple 절차에 따라 공증과 스테이플링을 완료하세요. [Apple](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

### 흔한 질문과 수용 { #macos-troubleshooting }

| 현상 | 처리 |
| --- | --- |
| arm64 호스팅을 요청하는 지적이 | 검사 `uname -m` 로세타 터미널에서 벗어나는 파이썬 아키텍처 |
| 닌자/CMake를 찾을 수 없습니다 | PATH에 있는 도구를 설치하고 확인 |
| Qt6/GuiPrivate/ShaderTools는 찾을 수 없습니다 | Qt6_DIR를 수정하여 버전 키트의 모듈과 개인 헤더 파일을 보완합니다 |
| vcpkg 툴 체인은 존재하지 않습니다 | VCPKG_ROOT를 vcpkg 저장소 루트 카테고리로 표시하여 bootstrap을 실행하십시오 |
| Qt를 교체한 후 링크 또는 실행 비정상 | 새로운 카테고리를 만들거나, 대조적인 카테고리를 만든 후 재건 |
| 코드 디자인/hdiutil 또는 SDK가 부족 | Xcode 설치, 초기화 및 xcode-select을 확인하여 |
| 서명을 찾을 수 없습니다 | 인증서와 개인 키가 현재 사용자 키줄에 입력된 것을 확인하고, 현지 검증은 기본적으로 서명할 수 있습니다. |
| 오픈할 수 없습니다. 시스템 개발자가 확인되지 않은 것을 알려줍니다 | 증권 및 공증서를 분배하는 상태를 확인; ad-hoc 패키지는 공식적인 공증서가 아닙니다 |
| 데이터 카테고리를 작성할 수 없습니다 | 전체 휴대용 카테고리를 쓸 수 있는 위치로 이동하고, portable.ini 및 데이터 카테고리 권한을 확인합니다 |
| 시험 실패 | Testing/Temporary/LastTest.log을 유지하여 특정 진술, 수정 또는 명확한 진단 후 게시합니다 |

Qt, vcpkg가 설치되지 않은 다른 호환 Mac에서 ZIP와 DMG를 각각 검증합니다: 시작, 첫 번째 구축, 지식박스 편집, 네트워크 액세스, 인증서 읽기, 그래픽 렌더링, 중국어 경로, 출력 후 다시 시작. 휴대용 카테고리가 이동된 후에 데이터를 계속 읽어야 합니다. 설치 업그레이드는 원래 사용자 데이터베이스와 지식박스를 유지해야 합니다. 시스템 키 문자열 암호는 자동으로 카테고리를 다른 기계로 옮기지 않습니다.

## 지서 및 데이터 { #runtime-data }

| 내용 | Windows | macOS |
| --- | --- | --- |
| 절차 | 설치 목록/Darkeye.exe | Darkeye.app/Contents/MacOS/Darkeye |
| 단지 구성, 지식기반 씨앗, 라이센스를 읽습니다. | 프로그램 목록 | .app/Contents/Resources |
| 표준 모델 데이터 | Qt AppLocalDataLocation | Qt AppLocalDataLocation |
| 휴대용 표기 | 앱 버전/portable.ini | .app 외급 portable.ini |
| 데이터 전송 | DarkEye/data | DarkEye/data |

지식박물관은 최초로 설치자원의 복사에서 데이터 카테고리의 `avwiki/`까지 실행되며, 그 후 편집 및 다운로드 업데이트 모두 이 복사본에 기록됩니다. 이미 만들어진 복사본은 시작되지 않거나 업그레이드되지 않습니다. 사용자가 삭제한 페이지는 다음 해제 시 다시 나타나지 않습니다. 원래 설치 카테고리의 지식박물관은 변하지 않습니다.

`--config-dir`, `--avwiki-dir`, `--data-dir`은 여전히 기본적으로 기본 디렉터리를 커버할 수 있습니다. `--avwiki-dir`는 호출자가 직접 지정하는 작업 지식박스를 사용하여 자동으로 초기화되지 않는 것을 나타냅니다.
데이터 카테고리 우선순위: 명령줄 > `DARKEYE_DATA_DIR` > `portable.ini` > Qt 시스템 사용자 카테고리. 휴대용 설정 손상 또는 데이터가 작성되지 않을 때 오류를 보고, 침묵으로 데이터베이스를 전환합니다.

지식기서 ZIP는 `tar` 사용 시스템을 업데이트하고, 도구가 부족하면 명확한 오류를 알 수 있습니다.

휴대용 업그레이드 대체 프로그램 부분, `data/`를 유지합니다. MacOS 사용자는 전체 파일이 기록 가능한 위치에 이동하여 `.app`을 열어야 하며, 단지 스펙트럼에서 읽지 않고 실행해야 합니다. 시스템 인증서 저장된 암호는 여전히 시스템 계정을 묶고 있으며, 교체 기계가 다시 입력해야합니다. 데이터베이스의 외부 미디어 절대 경로가 자동으로 다른 시스템의 경로로 변환되지 않습니다.


양 플랫폼의 주간 자동 검사와 설정 페이지 수동 검사는 모두 독립된 업데이트를 이용한다. 사용자가 확인한 후 메인프로그램을 탈퇴하고, 업데이트가 다운로드하여 SHA-256을 검증하고, 프로그램 파일을 커버하고 다시 시작; 실패하면 돌아갑니다. 오래된 `DarkEyeUpdater.exe` 및 상위 계층의 `package` 목록이 호환되지 않습니다.

### Windows 실행 모드 및 마이그레이션 { #windows-runtime }

실행 모드는 설치 방식과 각각 처리된다. 동일한 `Darkeye.exe`는任意目录에서 실행될 수 있다: 표준 모드는 시스템 사용자 데이터 목록, 휴대 모드는 명확하게 지정된 데이터 목록을 사용한다. 설치程序은 오직 프로그램 배포, 단축 및卸载 입구만을 담당한다.

#### 표준 모델 { #windows-standard-mode }

`portable.ini` 또는 명백한 데이터 카테고리가 커버되지 않은 경우 Qt `AppLocalDataLocation`를 사용한다. 현재 애플리케이션 표기 아래는 Windows의 경로가 `%LOCALAPPDATA%\Darkeye\Darkeye`이다. 모바일 프로그램 파일은 데이터베이스와 사용자 설정을 변경하지 않습니다.

설치 버전은 기본적으로 배포됩니다 `%LOCALAPPDATA%\Programs\Darkeye`현재 사용자는 관리자 권한이 필요없이 설치하여 시작 메뉴, 선택 가능한 데스크톱 단축키 및 설치된 응용 프로그램  ⁇ 卸 출입을 제공합니다. 사용자가 프로그램 설치 카테고리를 변경할 수 있으며 사용자 데이터를 유지하도록 해제합니다.

설치 프로그램을 통해 표준 프로그램 카테고리를 다른 곳으로 직접 복사하는 것은 여전히 표준 모델입니다.

#### 휴대용 모드: 버전 프로그램 및 데이터 해독 { #windows-portable-mode }

휴대용 포지션 해체 된 후 구조는 다음과 같습니다. 예제 버전 번호는 설명하기 위해 사용되며 실제 버전 번호는 CMake에서 왔습니다.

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

`portable.ini`는 데이터 카테고리를 명확하게 지정합니다.

```ini
[Portable]
DataDirectory=../data
```

상대방 경로는 ** portable.ini의 카테고리 **에 뿌리를 두고 있으며, 현재 작업 카테고리 및 버전 카테고리 이름과 관련이 없습니다. 또한 `profiles/user-a`, `../shared-data` 또는 사용자 지정 절대 경로를 작성할 수 있습니다. 전체 카테고리가 이동될 때 상대방 경로를 사용해야 합니다.

exe를 확인하는 것만으로도 `portable.ini`부모 목록을 확인하지 않습니다. `app-<版本>` 각각 표시를 포함하고, 기본적으로 통과 `../data` 상위 데이터 디렉터리를 공유하고, 표기된 데이터 디렉터리만 지정하지 않은 경우 기본으로 사용한다. `../data`。

명백한 설정 손상, `Portable/DataDirectory`이 명백히 공허하거나 목표 카테고리가 작성되지 않을 때 시작 및 시사 실패; 시스템 카테고리로 돌아가지거나 다른 데이터베이스를 만들 수 없습니다. 표준 설치 프로그램 또한 휴대용 모드로 인식될 때까지 설치하는 것을 거부합니다.

경로 선택 우선순위: `--data-dir` (또는 테스트/툴의 구성 매개 변수) → 호환성 `DARKEYE_DATA_DIR` 환경 변수 → exe 동급 `portable.ini` → 시스템 사용자 데이터 카테고리. 환경 변수의 상대값은 프로그램 카테고리로解析; 정상적으로 환경 변수를 설정하지 않는 게재이다.

실행 옵션은 `--옵션 디렉터리`와 `--옵션=디렉터리` 형식을 모두 지원합니다. 상대 경로는 실행 시 작업 디렉터리를 기준으로 해석합니다. 값이 없거나 비어 있으면 실행을 중단합니다. 사용자 설정은 데이터 디렉터리의 `settings.ini`에 저장됩니다.

응용 프로그램 관리 데이터베이스, 구성, 이미지, 백업, JSON, 로그, 캐시 및 임시 다운로드 카테고리는 선택된 데이터 카테고리를 기반으로합니다. 시스템 네트워크 캐시, 운영 체제 임시 파일 및 보안 자격증 저장은 시스템 흔적이 전혀 없는 것을 보장하지 않습니다. 웹DAV 자격증은 현재 시스템 자격증 관리자가 보존하고 있으며 모바일 장치에 다시 로그인해야 할 수 있습니다.

#### 업데이트 및 버전 전환 { #windows-upgrade }

새로운 휴대용 버전은 추가로 포함됩니다 `portable.ini` 的 `app-<新版本>`그리고 모든 상위권 `data`◆ 새 발매 패키지에서 새로운 버전의 프로그램 카테고리를 복사할 뿐이며, 기존 버전의 표시가 포함되지 않습니다. `Darkeye.exe` - 그래요.

더 이상 사용되지 않은 버전을 삭제하면 `app-<版本>`에 해당하는 것을 삭제할 뿐; 백업 시 `data`, 지식기반 및 각 버전의 `portable.ini`를 복사할 수 있으며, 완전한 오프라인 백업은 전체 `DarkEye` 카테고리를 복사할 수 있습니다.

동일한 데이터 카테고리에 두 버전의 접근을 동시에 실행하지 마십시오. 프로그램 카테고리가 되돌릴 수 있는 것은 데이터베이스가 다운받을 수 있음을 의미하지는 않습니다. 새로운 버전이 데이터베이스를 이전하기 전에 백업해야 하며, 오래된 버전은 새로운 데이터베이스를 읽을 수 있는지 데이터베이스 호환성에 달려 있습니다.

표준 모델과 휴대용 모델의 공유 `-update.tar.zst` 프로그램 업데이트 패키지, 원본 카테고리가 복귀되어 있으며, 외부 파일은 유지됩니다. 변경되지 않은 이미 사용되고 있습니다 `portable.ini` 또는 사용자 데이터. `updater.exe`시스템 임시 목록에서 시작하여 오래된 것을 더 이상 호출하지 않습니다 `DarkEyeUpdater.exe`◆ 최초로 배포된 휴대용 전용 패키지와 설치 프로그램은 자동 업데이트 패키지로 간주되지 않습니다.[자동 업데이트](#auto-update-release)。

#### 데이터 내부 경로 규칙 { #windows-data-paths }

새로운 구성 `Paths/Version=2`。`Paths/Database=public/public.db` 상대적인 경로를 데이터 카테고리에서解析하도록 한다. 절대적인 경로는 그대로 유지된다. `data/` 전개: 다른 사용자 정의 상대적인 경로가 원자 프로그램 목록의 절대적인 경로로 변환된다. 마이그레이션은 외부 파일을 이동하지 않고 구성만 조정한다.

#### 이전 휴대용 목록에서 이동 { #windows-portable-migration }

이전 프로그램을 종료하고 데이터를 백업한 다음, 기존 프로그램 폴더의 `data/`를 `DarkEye/data/`로 복사합니다.

이전 버전에서 exe 옆의 `avwiki/`에 변경 사항을 저장했다면 해당 디렉터리를 `DarkEye/data/avwiki/`로 복사하거나 `--avwiki-dir`로 기존 경로를 지정합니다.

새 exe 옆의 `portable.ini`가 `../data`를 가리키는지 확인한 뒤 새 버전을 실행합니다.

이전 구성은 이전 프로그램 카테고리에 의존하는 사용자 정의 상대적인 경로를 포함하면 이전 이전부터 절대적인 경로로 변경되거나 이전 후 재구성되어야 한다. 새로운 버전의 상대적인 경로는 공유 데이터 카테고리를 기반으로 해야 한다.

## 자동 업데이트: { #auto-update-release }

- 업데이트 패키지는 통합적으로 `https://darkeye.win/releases/`에 직접 업로드되며, 버전 번호 카테고리를 만들지 않습니다. 파일 이름은 `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`와 같은 버전 번호를 유지합니다.

- 네이티브 플랫폼들은 독립적인 업데이트를 구축하여 `resources/updater.exe` (Windows) 또는 `resources/updater` (macOS) 에 해당 플랫폼 제품을 넣습니다.
- `uv`를 사용하여 아래와 같이 포장하기 전에 압축을 설치하여 `zstandard`에 의존합니다.
- `tools/package.py`는 `Darkeye-版本-平台-架构-update.tar.zst`와 SHA-256이 포함된 `latest.json`을 추가로 생성합니다. Windows 업데이트 아카이브에는 바깥쪽 폴더가 없고, macOS 아카이브에는 최상위 `Darkeye.app/`만 포함됩니다. macOS에서는 앱 전체를 교체하고 이전 파일을 정리합니다. 업데이트 패키지에는 프로그램 파일만 포함되며 데이터나 포터블 설정은 포함되지 않습니다. 기존 상대 심볼릭 링크와 실행 권한을 유지하고 링크 대상은 중복 저장하지 않습니다. 업데이터는 압축을 푼 뒤 안전한 내부 링크를 복원합니다. 외부 링크, 순환 링크 또는 빈 패키지는 허용되지 않습니다. 무결성 검사가 끝나면 최종 업데이트 아카이브를 교체하고 그 파일의 SHA-256을 JSON에 기록합니다. 설치판과 포터블 버전은 같은 업데이트 패키지를 사용합니다.
- 기본 업데이트 주소 템플릿은 `apps/desktop/app_config.h` 정의:`{target}` 현재 응용 프로그램에 따라 목표를 구축하여 `windows-x64` 또는 `macos-arm64`● 패키지로 발매 `config/update.ini` 작성할 수 있습니다 `LatestJsonUrl` 기본값을 커버하는
- 각 플랫폼의 목록은 독립적으로 발매되며, `latestVersion`, `releaseNotes`, `packages`로 구성되어 있으며; `packages`는 목표명 키로 되어 있고, 각 항목에는 HTTPS `url`와 실제 `sha256`이 있어야 합니다.
- tar.zst를 업데이트하여 다운로드가 가능하다는 것을 확인하고, 생성된 `latest.json`을 해당 목표 목록에 업로드합니다.
- Windows 업데이트 루트 카테고리는 exe의 카테고리로, Mac는 `.app` 로트 카테고리로 ((paket에서 `Darkeye.app/`를 제거하여 전체 응용 콘텐츠를 대체합니다); 업데이트자는 먼저 시스템 임시 카테고리로 복사되어 이 임시 카테고리의 `update.log`로 로그가 실행됩니다.
- 패키지 내부의 파일은 복귀로 덮여 있고, 패키지 외부에는 이미 저장된 파일이 있으며, `data` 및 상위 계층의 `portable.ini`는 명백하게 보호됩니다. 다시 시작하면 원래 데이터, 구성 및 지식박스 경로를 가져옵니다.
- 프로그램 목록은 작성될 수 있어야 하며, 시스템 관리에서는 시스템 설치 프로그램이나 패키지 관리자로 업데이트를 해야 합니다. 애플리케이션은 자동으로 권한 부여되지 않습니다.

## GitHub Actions 릴리스 { #native-release }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`)는 Windows x64와 macOS arm64 네이티브 환경에서 빌드, 테스트 및 패키징을 수행합니다. 수동 실행은 기본적으로 Actions 아티팩트를 저장합니다. `publish`를 선택하거나 `v*` 태그를 푸시하면 릴리스를 게시합니다.

| 상품 | 이 모든 것이 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub 발매와 같은 |
| `*-update.tar.zst` | GitHub Release + R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

플랫폼은 각각 `windows-x64`와 `macos-arm64`이며, 각각의 목록은 서로를 다루지 않습니다.

### 창고 구성 { #release-configuration }

GitHub 저장소 Settings → Secrets and variables → Actions에 다음을 추가합니다.

- 비밀 `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2 콘솔에서 제공되는 S3 API 엔드포인트로 설정)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- 비밀 `R2_SECRET_ACCESS_KEY`: 대응 비밀 액세스 키.
- Variable `R2_BUCKET`: 목표 버킷 이름

R2 자격증은 목표 버킷을 필요로 하는 객체의 읽기 쓰기 권한을 제공합니다. GitHub는 `GITHUB_TOKEN`를 사용해서 `contents: write`를 선언했습니다.

R2 버킷을 사용자 지정 도메인이나 이미 Worker를 통해 매핑 `https://darkeye.win/`이 객체의 경로를 공개적으로 접근할 수 있도록 유지합니다. `https://darkeye.win/updates/stable/{target}/latest.json`이 목록에서 다운로드 된 주소는 `https://darkeye.win/releases/<文件名>`R2에 업로드하는 것은 도메인이나 워커를 구성하지 않습니다. `latest.json` 가장자리 캐저를 차단하여 오래된 캐저의 지연 업데이트를 피합니다.

### 발동 { #release-trigger }

- `publish`를 선택하면 외부에 게시됩니다. 선택하지 않은 경우 Actions artefacts만을 생성하고 저장합니다.
- `v*` 태그를 밀어넣기: 자동으로 생성되고 공개되며, 태그는 `CMakeLists.txt`의 버전과 완전히 일치해야 합니다. 예를 들어 `v1.2.5`.
- 만성 게시판은 프로젝트 버전으로 작성된 commit을 가리키는 태그를 사용합니다.

두 플랫폼의 모든 파일, 업데이트 주소와 SHA256을 먼저 검사하고 네 개의 배포 파일을 GitHub 스프레드시트 Release에 업로드합니다. 두 개 업데이트 패키지가 모두 업로드 완료되면 각 플랫폼 목록을 업데이트하고 마지막으로 GitHub Release를 공개합니다. 실패하면 스프레시트가 유지되고 재시험될 수 있습니다. 이미 공개된 동일한 버전의 발매는 커버링을 거부합니다.

로컬 다운로드 된 유물을 확인하세요 (`Darkeye-windows-x64/`와 `Darkeye-macos-arm64/`의 두 개의 서브 카테고리를 유지하십시오):

```bash
python3 tools/publish_release.py --artifacts artifacts --dry-run
```

참고로:[Cloudflare R2 boto3](https://developers.cloudflare.com/r2/examples/aws/boto3/)、[GitHub CLI release create](https://cli.github.com/manual/gh_release_create)。

도구 회귀 테스트는 `uv run python tools/test_packaging.py`로 실행합니다. 게시 전에 두 플랫폼의 네이티브 빌드와 테스트 결과를 확인하고 내려받은 패키지를 깨끗한 환경에서 실행하세요.
