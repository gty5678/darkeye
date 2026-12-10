# 양 플랫폼 구축 및 출시 { #_1 }

각 플랫폼은 환경 준비에서 제품 수용까지의 독립적인 운영 문서를 제공합니다.

- [Windows x64](windows-packaging.md)
- [macOS arm64](macos-packaging.md)

## 지원 범위: { #_2 }

공식적으로 Windows x64 및 macOS ARM64를 지원합니다. 리눅스 구축, 설치 패키지 또는 자동 업데이트가 제공되지 않습니다.

- Qt ** 6.12.0 또는 업데이트 된 Qt 6 **;; C++20; CMake 3.25+; Ninja; Python 3.9+
- Windows x64: MSVC 2022; 휴대용 `.7z` 및 Inno Setup `.exe`.
- macOS ** arm64 **: Xcode 16+, macOS 14.4+; 휴대용 `.zip` 및 설치된 `.dmg`.

Qt의 최소 운영체제는 실제 사용된 Qt 키트로 결정된다. 업데이트 버전을 사용할 때 시스템 요구사항을 재확인해야 한다.
이 프로젝트는 Qt의 사설 API를 사용하므로, 각 발급 패키지는 다른 Qt 버전을 혼동하지 않고 해당 Qt 라이브러리를 구성할 때 가져가야 합니다.

참고로:[Qt 지원 플랫폼](https://doc.qt.io/qt-6/supported-platforms.html)、[Qt CMake 배포](https://doc.qt.io/qt-6/qt-generate-deploy-app-script.html)。

## 지서 및 데이터 { #_3 }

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

### 자동 업데이트: { #auto-update-release }

- 업데이트 패키지는 통합적으로 `https://darkeye.win/releases/`에 직접 업로드되며, 버전 번호 카테고리를 만들지 않습니다. 파일 이름은 `https://darkeye.win/releases/Darkeye-1.2.5-macos-arm64-update.tar.zst`와 같은 버전 번호를 유지합니다.

- 네이티브 플랫폼들은 독립적인 업데이트를 구축하여 `resources/updater.exe` (Windows) 또는 `resources/updater` (macOS) 에 해당 플랫폼 제품을 넣습니다.
- `uv`를 사용하여 아래와 같이 포장하기 전에 압축을 설치하여 `zstandard`에 의존합니다.
- `tools/package.py`는 추가적으로 `Darkeye-版本-平台-架构-update.tar.zst`와 SHA-256를 포함하는 `latest.json`을 생성한다. Windows 업데이트 tar.zst 패키지 없는 카테고리를; macOS 업데이트 패키지는 단지 상위 계층의 `Darkeye.app/`, 전체 응용 프로그램을 대체하고 오래된 파일을 제거한다. 업데이트 패키지는 프로그램만 포함하며 데이터 또는 휴대용 구성도 포함하지 않습니다. 패키지는 원래의 상대적인 노트 링크와 실행 가능한 권한을 유지하며, 복제된 저장 링크 목표를 반복하지 않습니다. 업데이트가 해독이 완료되면 안전한 내부 링크를 복구합니다. 외부 링크, 순환 링크 및 빈 패키지를 생성하는 것은 거부됩니다.
- 기본 업데이트 주소 템플릿은 `apps/desktop/app_config.h` 정의:`{target}` 현재 응용 프로그램에 따라 목표를 구축하여 `windows-x64` 또는 `macos-arm64`● 패키지로 발매 `config/update.ini` 작성할 수 있습니다 `LatestJsonUrl` 기본값을 커버하는
- 각 플랫폼의 목록은 독립적으로 발매되며, `latestVersion`, `releaseNotes`, `packages`로 구성되어 있으며; `packages`는 목표명 키로 되어 있고, 각 항목에는 HTTPS `url`와 실제 `sha256`이 있어야 합니다.
- tar.zst를 업데이트하여 다운로드가 가능하다는 것을 확인하고, 생성된 `latest.json`을 해당 목표 목록에 업로드합니다.
- Windows 업데이트 루트 카테고리는 exe의 카테고리로, Mac는 `.app` 로트 카테고리로 ((paket에서 `Darkeye.app/`를 제거하여 전체 응용 콘텐츠를 대체합니다); 업데이트자는 먼저 시스템 임시 카테고리로 복사되어 이 임시 카테고리의 `update.log`로 로그가 실행됩니다.
- 패키지 내부의 파일은 복귀로 덮여 있고, 패키지 외부에는 이미 저장된 파일이 있으며, `data` 및 상위 계층의 `portable.ini`는 명백하게 보호됩니다. 다시 시작하면 원래 데이터, 구성 및 지식박스 경로를 가져옵니다.
- 프로그램 목록은 작성될 수 있어야 하며, 시스템 관리에서는 시스템 설치 프로그램이나 패키지 관리자로 업데이트를 해야 합니다. 애플리케이션은 자동으로 권한 부여되지 않습니다.

## UV를 설치하여 패키지 의존 { #packaging-dependencies }

`uv run python`를 통해 구성, 테스트 및 패키지 스크린을 통합적으로 실행합니다. 먼저 `uv`를 설치하고 프로젝트 루트 카테고리를 준비하는 환경:

```sh
uv venv
uv pip install -r tools/requirements-packaging.txt
uv run python tools/package.py
```

`uv venv`는 `.venv`를 생성하는 프로젝트의 일부이며, 첫 번째 패키지 또는 변경에 의존한 후만 설치할 수 있습니다. `uv run`은 이 가상 환경을 실행하기 위해 스크립트를 사용하며, 직접적으로 환경 활성화를 필요로 하지 않습니다.

복사용은 이미 Release를 만들 때:

```sh
uv run python tools/package.py --skip-build
```

또한 `--build-dir`를 지정하여 구성 카테고리를 추가하거나, `--test`을 사용하여 구축 및 테스트 후 패키지화할 수 있습니다. `zstandard`는 다양한 플랫폼의 `.tar.zst` 업데이트 팩, JSON 및 SHA-256을 자동으로 생성하기 위해 사용됩니다.

## 환경 조성을 위한 준비 { #_4 }

두 플랫폼 모두 각각 Qt Core/Gui (개인 파일 포함) 를 설치해야 하며, 위젯, HTTP 서버, WebSockets, Network, SQL, SVg, ShaderTools를 설치해야 하며, 테스트는 Qt Test을 필요로 한다. `vcpkg.json` 고정된

Windows：

```powershell
$env:VCPKG_ROOT = "C:/src/vcpkg"
$env:Qt6_DIR = "C:/Qt/6.12.0/msvc2022_64/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

스크립트를 자동으로 MSVC 환경으로 가져가며, VCPKG_ROOT을 설정하지 않은 상태에서 Visual Studio를 자율적으로 vcpkg와 함께 사용하려고 시도합니다. Windows 패키지에는 7-Zip 및 Inno Setup이 필요합니다.

macOS（Apple Silicon）：

```sh
export VCPKG_ROOT="$HOME/src/vcpkg"
export Qt6_DIR="$HOME/Qt/6.12.0/macos/lib/cmake/Qt6"
uv run python tools/build.py --config Release --test
```

`CMAKE_OSX_ARCHITECTURES=arm64`을 의무화하고 목표 14.4를 배포하도록 설정합니다. 패키지는 `lipo`로 다시 검증됩니다. 메인프로그램은 arm64만을 포함합니다. Xcode Command Line Tools, Ninja, `ditto`, `codesign`, `hdiutil`이 필요합니다.


네이티브 인터페이스와 GPU 테스트는 데스크톱 회의를 필요로 하며, 오프스 스크린을 완전히 대체할 수 없습니다. 시스템 키 문자열 테스트는 macOS에서 기본으로 건너뛰고, 실제 키링이 준비되어있을 때까지 `DARKEYE_TEST_SYSTEM_KEYRING=1`를 설정합니다.

모든 플랫폼은 `--build-dir`를 사용할 수 있습니다. 독립적인 구성 카테고리를 지정하고, `--clean`를 재건하고, `--dry-run` 미리보기; MacOS의 CMake는 `macos-arm64-release[-tests]`로 설정되어 있으며, Windows의 기본 이름에는 호환성이 유지됩니다. 환경 Qt6_DIR, CMAKE_TOOLCHAIN_FILE, VCPKG_TARGET_TRIPLET에서 기본값을 커버할 수 있습니다.

## 통일 패키지 { #_5 }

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
- 버전 번호는 상위 CMake `project(VERSION)`에서 가져온; 업데이트 패키지 SHA256은 `latest.json`로 작성되어, 별도의 `.sha256` 파일을 생성하지 않습니다. 설치, 휴대용 캐서리 및 중간 파일을 성공적으로 제거했습니다.
- 설치 리소스는 프로젝트 LICENSE, cgltf LICENSE, vcpkg 저작권에 의존하고 Qt 설치 목록에서 찾을 수 있는 라이센스를 포함합니다. CMake `DARKEYE_QT_LICENSE_DIR`를 통해 Qt 라이센스 목록을 지정할 수 있습니다. 공식 배포되기 전에 실제 사용 모듈에 대한 완전한 제3자 선언이 검증되어야 합니다.

각 버전은 네 개의 첫 번째 배포 파일을 생성하고 다른 플랫폼에서 업데이트 패키지와 목록을 제공합니다:

```text
Darkeye-版本-windows-x64-portable.7z
Darkeye-版本-windows-x64-setup.exe
Darkeye-版本-macos-arm64-portable.zip
Darkeye-版本-macos-arm64-setup.dmg
```


macOS는 공중으로 지향된 개발자 ID의 서명 및 인증과 동등하지 않은 검증을 구축하는 데 사용할 수 있는 ad-hoc 서명을 기본으로 합니다. `--mac-sign-identity` 본인 키줄에 준비된 개발자 ID를 지정합니다. 공식 공개 또한 배포 패키지에 대한 공증 및 stapling가 필요합니다. 이 입력은 자동으로 업로드되거나 공증되지 않습니다. 참조 [애플의 배포 설명서](https://developer.apple.com/documentation/xcode/packaging-mac-software-for-distribution)。

## GitHub Actions 릴리스 { #_6 }

[`Native Release`](https://github.com/gty5678/darkeye/blob/main/.github/workflows/native-release.yml) (`.github/workflows/native-release.yml`)는 Windows x64와 macOS arm64 네이티브 환경에서 빌드, 테스트 및 패키징을 수행합니다. 수동 실행은 기본적으로 Actions 아티팩트를 저장합니다. `publish`를 선택하거나 `v*` 태그를 푸시하면 릴리스를 게시합니다.

| 상품 | 이 모든 것이 |
| --- | --- |
| `*-portable.7z` / `*-portable.zip` | GitHub Release `v<项目版本>` |
|  `*-setup.exe` / `*-setup.dmg`  | GitHub 발매와 같은 |
| `*-update.tar.zst` | R2 `releases/<文件名>` |
| `latest.json` | R2 `updates/stable/<平台>/latest.json` |

플랫폼은 각각 `windows-x64`와 `macos-arm64`이며, 각각의 목록은 서로를 다루지 않습니다.

### 창고 구성

GitHub 저장소 Settings → Secrets and variables → Actions에 다음을 추가합니다.

- 비밀 `R2_ENDPOINT_URL`: `https://<ACCOUNT_ID>.r2.cloudflarestorage.com` (R2 콘솔에서 제공되는 S3 API 엔드포인트로 설정)
- Secret `R2_ACCESS_KEY_ID`：R2 S3 API Access Key ID。
- 비밀 `R2_SECRET_ACCESS_KEY`: 대응 비밀 액세스 키.
- Variable `R2_BUCKET`: 목표 버킷 이름

R2 자격증은 목표 버킷을 필요로 하는 객체의 읽기 쓰기 권한을 제공합니다. GitHub는 `GITHUB_TOKEN`를 사용해서 `contents: write`를 선언했습니다.

R2 버킷을 사용자 지정 도메인이나 이미 Worker를 통해 매핑 `https://darkeye.win/`이 객체의 경로를 공개적으로 접근할 수 있도록 유지합니다. `https://darkeye.win/updates/stable/{target}/latest.json`이 목록에서 다운로드 된 주소는 `https://darkeye.win/releases/<文件名>`R2에 업로드하는 것은 도메인이나 워커를 구성하지 않습니다. `latest.json` 가장자리 캐저를 차단하여 오래된 캐저의 지연 업데이트를 피합니다.

### 발동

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
