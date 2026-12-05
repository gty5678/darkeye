# Windows 운영체제와 출시 패키지 { #windows }

실행 모드는 설치 방식과 각각 처리된다. 동일한 `Darkeye.exe`는任意目录에서 실행될 수 있다: 표준 모드는 시스템 사용자 데이터 목록, 휴대 모드는 명확하게 지정된 데이터 목록을 사용한다. 설치程序은 오직 프로그램 배포, 단축 및卸载 입구만을 담당한다.

## 표준 모델 { #_1 }

`portable.ini` 또는 명백한 데이터 카테고리가 커버되지 않은 경우 Qt `AppLocalDataLocation`를 사용한다. 현재 애플리케이션 표기 아래는 Windows의 경로가 `%LOCALAPPDATA%\Darkeye\Darkeye`이다. 모바일 프로그램 파일은 데이터베이스와 사용자 설정을 변경하지 않습니다.

설치 버전은 기본적으로 배포됩니다 `%LOCALAPPDATA%\Programs\Darkeye`현재 사용자는 관리자 권한이 필요없이 설치하여 시작 메뉴, 선택 가능한 데스크톱 단축키 및 설치된 응용 프로그램  ⁇ 卸 출입을 제공합니다. 사용자가 프로그램 설치 카테고리를 변경할 수 있으며 사용자 데이터를 유지하도록 해제합니다.

설치 프로그램을 통해 표준 프로그램 카테고리를 다른 곳으로 직접 복사하는 것은 여전히 표준 모델입니다.

## 휴대용 모드: 버전 프로그램 및 데이터 해독 { #_2 }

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

시작 매개 변수는 `--config-dir <目录>`、`--avwiki-dir <目录>`、`--data-dir <目录>`, 개별적으로 지정, 지원 `--参数=目录`▲参数 내의 상대적인 경로가 시작 시 작업 카테고리로 절대적인 경로로 변환되는데, 상자 값 또는 빈값이 없는 경우 시작을 종료한다. `<exe目录>/config`、`<exe目录>/avwiki`△config는 사용자가 사용하는 리소스配置 목록입니다. `settings.ini` 아직 데이터에 있습니다.

응용 프로그램 관리 데이터베이스, 구성, 이미지, 백업, JSON, 로그, 캐시 및 임시 다운로드 카테고리는 선택된 데이터 카테고리를 기반으로합니다. 시스템 네트워크 캐시, 운영 체제 임시 파일 및 보안 자격증 저장은 시스템 흔적이 전혀 없는 것을 보장하지 않습니다. 웹DAV 자격증은 현재 시스템 자격증 관리자가 보존하고 있으며 모바일 장치에 다시 로그인해야 할 수 있습니다.

## 업데이트 및 버전 전환 { #_3 }

새로운 휴대용 버전은 추가로 포함됩니다 `portable.ini` 的 `app-<新版本>`그리고 모든 상위권 `data`◆ 새 발매 패키지에서 새로운 버전의 프로그램 카테고리를 복사할 뿐이며, 기존 버전의 표시가 포함되지 않습니다. `Darkeye.exe` - 그래요.

더 이상 사용되지 않은 버전을 삭제하면 `app-<版本>`에 해당하는 것을 삭제할 뿐; 백업 시 `data`, 지식기반 및 각 버전의 `portable.ini`를 복사할 수 있으며, 완전한 오프라인 백업은 전체 `DarkEye` 카테고리를 복사할 수 있습니다.

동일한 데이터 카테고리에 두 버전의 접근을 동시에 실행하지 마십시오. 프로그램 카테고리가 되돌릴 수 있는 것은 데이터베이스가 다운받을 수 있음을 의미하지는 않습니다. 새로운 버전이 데이터베이스를 이전하기 전에 백업해야 하며, 오래된 버전은 새로운 데이터베이스를 읽을 수 있는지 데이터베이스 호환성에 달려 있습니다.

표준 모델과 휴대용 모델의 공유 `-update.tar.zst` 프로그램 업데이트 패키지, 원본 카테고리가 복귀되어 있으며, 외부 파일은 유지됩니다. 변경되지 않은 이미 사용되고 있습니다 `portable.ini` 또는 사용자 데이터. `updater.exe`시스템 임시 목록에서 시작하여 오래된 것을 더 이상 호출하지 않습니다 `DarkEyeUpdater.exe`◆ 최초로 배포된 휴대용 전용 패키지와 설치 프로그램은 자동 업데이트 패키지로 간주되지 않습니다.[자동 업데이트](cross-platform-packaging.md#auto-update-release)。

## 데이터 내부 경로 규칙 { #_4 }

새로운 구성 `Paths/Version=2`。`Paths/Database=public/public.db` 상대적인 경로를 데이터 카테고리에서解析하도록 한다. 절대적인 경로는 그대로 유지된다. `data/` 전개: 다른 사용자 정의 상대적인 경로가 원자 프로그램 목록의 절대적인 경로로 변환된다. 마이그레이션은 외부 파일을 이동하지 않고 구성만 조정한다.

지식기록은 `--avwiki-dir`가 지정한 카테고리를 직접 사용하며, 명시되지 않은 경우 exe와 동등한 `avwiki`를 사용하여 데이터에 복사하지 않습니다. 편집, 저장 및 지식기록 업데이트 모두 이 카테고리를 작동합니다.

<a id="windows-packaging"></a>

## Windows 설치와 휴대용 버전의 생성 방법 { #windows_1 }

### 1. 환경 준비 { #1 }

Windows x64에서 다음과 같은 도구를 준비하고, 특정 컴파일 환경 구성 참조 [개발 준비](development.md)：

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

### 2. 창고 루트 목록에서 패키징을 수행 { #2 }

PowerShell을 열고, `CMakeLists.txt`와 `tools`의 루트를 포함하는 저장소 목록으로 전환하여:

프로젝트 루트 카테고리를 설치하기 전에 패키징 의존 (`uv`) 를 설치해야 합니다):

```powershell
uv venv
uv pip install -r tools/requirements-packaging.txt
```

가상 환경으로 실행되는 패키징 스크린은 수동적으로 활성화할 필요가 없습니다. `uv run`이 부분의 본문은[플랫폼 간 설치 설명](cross-platform-packaging.md#packaging-dependencies)。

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

### 3. 생성된 파일을 얻는 { #3 }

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

### 4. 스크립트 실제 실행 단계 { #4 }

1. CMake를 사용하여 Release 메인프로그램을 구성하고 컴파일합니다.
2. `cmake --install`을 실행하여 프로그램과 Qt, 제3자 DLL를 `out/Darkeye-<版本>-windows-x64-install`로 일시적으로 저장합니다.
3. 필요한 파일을 확인하고, 휴대용 구성 또는 개발기기의 데이터를 표준 프로그램 목록에 섞지 않고, 사용되지 않은 운영체제 및 도구 메타데이터를 청소합니다.
4. 휴대용 버전을 생성할 때 동일한 프로그램을 `out/Darkeye-<版本>-windows-x64-portable/DarkEye/app-<版本>`로 복사하여 exe 동급 `portable.ini` (`DataDirectory=../data`) 및 상위 공백 `data`을 생성하고, 7-Zip 압축을 호출하여 `7z t` 검증 완전성을 사용한다.
5. 설치판을 생성할 때, `ISCC.exe`를 호출하여 `tools/installer.iss`를 컴파일하고 exe를 설치하기 위해 표준프로그램 잠정 보관 카테고리를 포장합니다.

운영 도서관 청소 규칙은 `tools/package.py`: VC 설치 프로그램, 소프트웨어 OpenGL 라이브러리, 비 SQLite의 SQL 드라이브, QML 디버드 플러그인 및 `.qmltypes` 도구 메타데이터: 현재 Windows 렌더링은 Direct3D 11을 사용하고 있으며, Direct3D 12 Shader Model 6를 사용했던 것을 제거합니다. `dxcompiler.dll`、`dxil.dll`그리고 비활성화된 TUIO 터치 입력 플러그인 `plugins/generic/qtuiotouchplugin.dll`● Direct3D 11을 유지하여 색인 제작에 필요한 `d3dcompiler_47.dll`, 그리고 이미지 포맷, SVG 아이콘, TLS, 네트워크 상태, Windows 플랫폼 및 스타일 플러그인.

재복합은 해당 출간 잠정 보관 목록과 같은 이름의 제품을 포함합니다. 휴대용 잠정 보관 목록은 이미 사용자 데이터를 포함하면 스크린이 청소를 거부합니다. 일상적인 사용은 개별 위치로 압축되어야 하며, 장기적으로 직접 실행되지 않는 잠정 보관 목록에 있는 프로세스를 다루어야 합니다.

### 5. CMake Install 및 공식 공개 패키지 { #5-cmake-install }

CMake의 구성은 `windows-msvc-debug`, `windows-msvc-debug-tests`, `windows-msvc-release`, `windows-msvc-release-tests`로 설정되어 있으며, 그에 따른 구성은 `debug`, `debug-tests`, `release`, `release-tests`로 설정되어 있습니다. 네 개의 설정된 Install는 프로그램만 배포하고, 의존성을 실행하고, config 및 avwiki 개발을 수행하며, 데이터를 가지고 있지 않으며 휴대용 지표를 생성하지 않습니다.

```powershell
cmake --preset windows-msvc-release
cmake --build --preset release --target Darkeye
cmake --install build/windows-msvc-release --config Release
```

기본 출력은 `out/install/release`으로, 프로그램 동급은 `config/`와 `avwiki/`를 포함합니다. `tools/package.py`는 이 표준 프로그램 배치에서 설치 패키지를 포장하고; 휴대용 패키지를 생성할 때 exe 동급의 `portable.ini` 및 상위 빈 데이터를 추가하여 개발 데이터를 복제하지 않습니다.

일반 개발 구축 생성되지 않습니다 `portable.ini`exe의 동급을 만들지 `data`VS Code의 조정 구성은 매개 변수를 시작하여 프로젝트 루트 카테고리를 사용하여 `config/`、`avwiki/` 그리고 `data/`● 직접 두 번의 클릭으로 표시되지 않은 build 디렉터리 exe를 사용할 때 시스템 사용자 데이터 디렉터리를 사용합니다.`tools/run.ps1` 또한 기본으로 3개의 매개 변수를 사용하여 프로젝트 카테고리를 지원합니다. `-ConfigDirectory`、`-AvwikiDirectory`、`-DataDirectory` 이 부분의 본문은

## 이전 휴대용 목록에서 이동 { #_5 }

이전 프로그램을 꺼내서 데이터를 백업하고 `<exe目录>/data` 전체 복사 `DarkEye/data`● 이전 버전의 지식 저장소가 exe 수준에 있는 경우 `avwiki` 그리고 수정된 내용을 복사하여 `DarkEye/app-<版本>/avwiki`또는 `--avwiki-dir` 저장된 카테고리를 지정합니다. exe등급을 확인합니다 `portable.ini` 이 문서는 `../data`다시 시작하세요 `app-<版本>/Darkeye.exe`。

이전 구성은 이전 프로그램 카테고리에 의존하는 사용자 정의 상대적인 경로를 포함하면 이전 이전부터 절대적인 경로로 변경되거나 이전 후 재구성되어야 한다. 새로운 버전의 상대적인 경로는 공유 데이터 카테고리를 기반으로 해야 한다.

## 후속 플랫폼 이식 { #_6 }

표준 모형 데이터 위치 Qt `AppLocalDataLocation` 접근성; 휴대용 구성 및 버전 목록 규칙은 Windows API·macOS에 의존하지 않습니다. `.app/Contents/Resources` 배포와 서명에 의존하는 배포와 패키지는 macOS에서 검증되어야합니다.
