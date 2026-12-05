# macOS arm64를 설치, 컴파일, 실행 및 패키징 { #macos-arm64 }

이 문서는 애플 실리콘 맥의 환경 준비에서 시작하여 Darkeye를 컴파일하고 실행 테스트를 수행하고 휴대용 ZIP을 생성하고 DMG를 설치하는 방법을 설명합니다. 명령어는 터미널에서 실행됩니다.

메인프로그램과 시범 프로그램은 Apple Silicon, Apple Clang 21, macOS SDK 27, Qt 6.12.0 및 CMake 3.30.5에서 Release 원본 컴파일 완료되었습니다. 저장소 내 vcpkg 오버레이는 고정 된 baseline zlib/libpng에 대한 현대 macOS SDK의 호환성을 수정했습니다. Windows은 원본 컴파일 부문을 유지했습니다. 최소한의 시스템 버전과 깨끗한 기계 운영은 여전히 본 문서의 마지막 인증을 받아야합니다.

`uv run python tools/package.py`의 완전한 컴파일, 배포, 패키지 프로세스 및 `--skip-build --build-dir build/macos-arm64-release`는 성공적으로 검증되었으며 휴대용 ZIP을 생성하고 DMG를 설치했습니다. 검증은 ZIP 완전성, 휴대용 지표와 외부 데이터 디렉터리, 애플리케이션 ad-hoc 서명, DMG 콘텐츠 목록을 포함합니다. 기존 버전의 PKG 프로세스에 대한 검증이 필요합니다. 현재 DMG 프로세스는 재확인해야합니다. 실행되지 않은 시스템 설치 또는 개발자 ID 인증서가 필요합니다. 실행 전에 Qt, vcpkg 및 CMake 3.x 환경을 설정하십시오.

이 환경에서는 모든 테스트 목표가 컴파일될 수 있다. 원천 CTest은 58/70로 시작, UI 스카프, 3D/DVD 디스플레이 스카프, 데이터베이스 가시, 로드/ 인터페이스 해체 언급 GPU/DPR 검사와 관련된 12개의 실패가 모두 통과되지 않았다. 4개의 테스트가 통과되었다. 발급 도구의 테스트는 네이버 기본 시스템 배포 목표에 의존하고 따라서 macOS 14.4의 실행 호환성을 확인하는 것은 아니다.

## 0. 현재 컴퓨터의 직접 사용 { #0 }

이 섹션은 이미 완료된 의존 준비된 컴퓨터에 적용됩니다. 새로운 컴퓨터는 제1부에서 시작하여 직접 vcpkg 경로를 복사하지 마십시오.

스크린을 구성하면 `$HOME/Qt/6.12.0/macos`와 `$HOME/.local/share/vcpkg`를 자동으로 식별합니다. PATH에서 CMake 4을 선택하면 Qt 가동된 CMake 3.x를 우선적으로 사용합니다. 자국 의존성이있는 경우 환경 변수를 설정하지 않고 `uv run python tools/package.py`을 실행할 수 있습니다. 명백하게 설정된 Qt/vcpkg/toolchain 경로는 여전히 우선적으로 사용됩니다. 직접 CMake를 실행할 때 다음 환경 변수를 사용합니다.

새로운 터미널을 개설할 때마다 먼저:

```sh
cd /Users/yin/Desktop/darkeye
export PATH="$HOME/Qt/Tools/CMake/CMake.app/Contents/bin:$PATH"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
export VCPKG_ROOT="$HOME/.local/share/vcpkg"
cmake --version
```

CMake 3.x로 출력을 확인합니다. 처음 사용 또는 패키지 변경에 따라 uv 환경을 준비하십시오:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

다음으로 수동적으로 활성화하는 환경이 필요하지 않습니다. 필요한 명령에 따라 다음을 선택하십시오:

| 목적 | 명령 |
| --- | --- |
| 릴레이스를 작성 |  `uv run python tools/build.py --config Release`  |
| 컴파일 후 실행된 응용 프로그램 |  `open build/macos-arm64-release/apps/desktop/Darkeye.app`  |
| 휴대용 버전과 설치판을 컴파일하고 동시에 포장 |  `uv run python tools/package.py`  |
| 기존 Release 결과물을 직접 복사해서 포장 |  `uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release`  |
| 포터블 지프만 생성 |  `uv run python tools/package.py --format portable`  |
| DMG를 설치할 수 있습니다. |  `uv run python tools/package.py --format installer`  |

현재 버전 1.2.5의 제품들은 `out/Darkeye-1.2.5-macos-arm64-portable.zip` 그리고 `out/Darkeye-1.2.5-macos-arm64-setup.dmg`그리고 `.tar.zst` 팩의 업데이트`latest.json`(내용 업데이트 패키지 SHA256)  ⁇ . 휴대용 버전은 완전한 압축이 완료된 후 작동해야 합니다.

본기는 독립된 vcpkg Git 저장소를 사용한다. 처음 구성할 때, CMake는 `vcpkg.json`에 따라 FreeType와 그 의존성을 설치합니다. `build/`를 제거한 후 재설정하여 구축 파일 및 프로젝트 의존성 카테고리를 다시 생성합니다.

## 1. 시스템 및 도구 체인을 확인 { #1 }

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

## 2. Qt를 설치 { #2-qt }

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

## 3. 소스 코드를 얻고 vcpkg를 구성 { #3-vcpkg }

이미 소스 코드를 가지고 있다면 기존 창고에 접속할 수 있다. 새로운 기계는 다음과 같이 실행할 수 있습니다:

```sh
mkdir -p "$HOME/src"
cd "$HOME/src"
git clone https://github.com/gty5678/darkeye-cpp.git
cd darkeye-cpp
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

## 4. Release를 컴파일하고 테스트를 실행 { #4-release }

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

### VS Code에서 중점 조정 { #vs-code }

전체 Xcode를 설치할 필요가 없습니다: 이 컴퓨터의 기존 Command Line Tools는 Apple Clang, SDK 및 LLDB를 제공합니다. 완전한 Xcode는 IDE 또는 추가 도구가 필요할 때만 설치됩니다. 현재 CMake는 Xcode 공학을 생성하지 않고 Ninja를 사용하도록 설정합니다.

VS Code에 CodeLLDB (`vadimcn.vscode-lldb`) 를 설치하여 단점 조정; CMake Tools (`ms-vscode.cmake-tools`) 를 설치하여 관리 구성, 그리고 C/C++ (`ms-vscode.cpptools`) 로 코드 내비게이션을 제공할 수 있다.

본인 작업 구역이 준비되어 있습니다. `.vscode/launch.json`、`tasks.json` 그리고 `extensions.json`VS Code에서 전체 프로젝트 목록을 열기 `/Users/yin/Desktop/darkeye`，在 `apps/desktop/main.cpp` 的 `main()` 내로 설정하는 단점,  ⁇  실행 및 조정  ⁇ 에 입력, 선택 **Darkeye macOS Debug**F5에 따라 Debug 메인프로그램을 자동으로 구성하고, 추가로 구축하고, 실행합니다. `.app/Contents/MacOS/Darkeye` 내부에서 파일을 실행할 수 있습니다. F10는 한 단계 건너뛰고, F11은 한 단계 입력하고 Shift+F5는 중지됩니다.

본기는 Qt 6.12.0·Qt와 함께 CMake 3.x, 그리고 제0에 있는 vcpkg 저장소를 사용한다. `config/`、`avwiki/` 그리고 `data/`。`.vscode/` 본인 구성으로 새로운 컴퓨터는 실제 Qt, vcpkg 경로에 따라 설정되어야 합니다.

수동으로 내장된 Debug 버전을 실행할 수 있습니다.

```sh
cmake --preset macos-arm64-debug -DQt6_DIR="$Qt6_DIR"
cmake --build --preset macos-arm64-debug --target Darkeye --parallel 8
```

또한 `uv run python tools/build.py --config Debug`을 직접 실행할 수 있습니다.

디버깅 객체는 Debug를 사용해야 합니다. 리레즈 최적화는 변수를 볼 수 없게 만들 수 있습니다. 점프 라인이 뛰어나다. ZIP/DMG를 패키지하지 않아도 디버깅을 할 수 있습니다. 시스템에서 처음으로 개발자 도구의 디버깅을 허용하는 것을 시사하면 시스템 시사시에 따라 권한을 부여하십시오.

[기본][VS Code의 macOS C++ 개발 설명](https://code.visualstudio.com/docs/cpp/config-clang-mac)、[CodeLLDB 설정 시작](https://github.com/vadimcn/codelldb/blob/master/MANUAL.md)。

## 5. 휴대용 버전과 설치판을 제작 { #5 }

환경 설정이 완료되면 프로젝트 루트 목록에서 `uv` 설치를 사용하여 패키징 의존 (`uv` 설치가 필요합니다):

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
```

`.venv`를 수동적으로 활성화할 필요 없이, 처음 포장하거나 변경 후 설치만 하면 됩니다.

```sh
uv run python tools/package.py
```

이 명령은 기본적으로 테스트를 실행하지 않습니다. 테스트가 완료될 때까지 패키지화하고 실행하기를 바랍니다:

```sh
uv run python tools/package.py --test
```

코드 변경되지 않았습니다. 기존 Release를 재부팅할 때만:

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release
```

제4항의 Release 테스트 구축이 통과된 경우 테스트 구축 카테고리를 재사용할 수 있습니다.

```sh
uv run python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests
```

`--skip-build` 테스트를 다시 실행하지 않습니다. 테스트 실패한 구성 요소를 타겟으로 표시하는 것을 사용하지 마십시오. `--test` 또는 `--clean` 동시에 사용되기도 합니다.

기본 출력:

```text
out/Darkeye-<版本>-macos-arm64-portable.zip
out/Darkeye-<版本>-macos-arm64-setup.dmg
out/Darkeye-<版本>-macos-arm64-update.tar.zst
out/latest.json
```

버전은 자동으로 상위 계층 `CMakeLists.txt`를 읽습니다.

```sh
uv run python tools/package.py --format portable
uv run python tools/package.py --format installer
uv run python tools/package.py --dry-run
```

반복 실행은 동일한 이름의 임시 보관 카테고리와 제품을 대체합니다. 임시 보관 한 휴대용 카테고리가 이미 사용자 데이터를 포함하면 스크린이 삭제하는 것을 거부합니다. 이 경우 `--destination out/new-release/Darkeye-<版本>-macos-arm64`를 사용하여 새로운 위치를 사용할 수 있으며, `<版本>`는 실제 버전으로 교체해야합니다.

## 6. 시험 및 검사 제품 사용 { #6 }

검증 시험 및:

```sh
shasum -a 256 out/*-macos-arm64-update.tar.zst
# 与 out/latest.json 中 packages.macos-arm64.sha256 比对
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
# 在安装向导中完成安装后再执行：
open /Applications/Darkeye.app
```

서명 및 구조를 확인할 수 있으며, 아래의 경로는 실제 임시 보관 목록에 따라 교체되어야 합니다.

```sh
codesign --verify --deep --strict /Applications/Darkeye.app
lipo -archs /Applications/Darkeye.app/Contents/MacOS/Darkeye
```

아키텍처는 `arm64`만을 표시해야 합니다. 이러한 검사는 Gatekeeper 공인 승인을 받지 않습니다.

패키징 스크린은 `.app` 내 모든 Mach-O 파일들을 지명으로 넘나들며, Qt 프레임워크와 플러그인 등 일반 바이럴 제재로 `arm64`만을 포함하고, 프레임워크 마크 링크와 파일 권한을 유지한다. `arm64`를 포함하지 않는 의존은 패키징 실패로 이어진다.

## 7. 공식 서명 및 공인증 { #7 }

기본 패키지는 ** ad-hoc 서명인 **를 사용하여 검증을 개발하기 편리하며, 개발자 ID 서명이나 공인증서에 해당하지 않습니다.

```sh
uv run python tools/package.py \
  --mac-sign-identity "Developer ID Application: 你的开发者名称 (TEAMID)" \
  --mac-installer-identity "Developer ID Installer: 你的开发者名称 (TEAMID)"
```

스크린은 먼저 의존성을 배포하고 내부 코드를 서명합니다. `.app`그리고 Installer ID를 DMG로 서명합니다.**현재 스크립트는 인증서를 자동으로 제출하지 않고, 스태핑을 자동화하지 않습니다.**• 공식적인 공개 배포는 애플의 인증 절차를 완료하고 최종 배포 문서의 검증을 재생산해야 합니다.[애플의 인증서](https://developer.apple.com/documentation/security/notarizing-macos-software-before-distribution)

## 8. 흔한 질문과 수용 { #8 }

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

일반 규칙 참조[양 플랫폼 구축 및 출시](cross-platform-packaging.md)。
