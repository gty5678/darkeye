<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <img src="https://raw.githubusercontent.com/gty5678/darkeye/main/resources/icons/logo.svg" alt="DarkEye" width="128" />
  </a>
  <h1>DarkEye</h1>
  <p><strong>통찰과 질서</strong></p>
  <p>로컬에서 모든 데이터를 관리하는 개인 미디어 라이브러리이자 메타데이터 편집기, 관계 분석 도구, 아카이브 탐색기입니다.</p>
  <br />

[![README · 繁體中文][badge-readme-zh-TW]](README.md)
[![README · 日本語][badge-readme-ja]](README.ja.md)
[![README · 简体中文][badge-readme-zh-CN]](README.CN.md)
[![README · 한국어][badge-readme-ko]](README.ko.md)

![Qt 6.12.0][badge-qt]
![C++][badge-cpp]
![CMake 3.25+][badge-cmake]
![MSVC 2022][badge-msvc]
![Apple Clang][badge-clang]
[![SQLite][badge-sqlite]](https://sqlite.org/)
![Platform][badge-platform]
![License][badge-license]
![GitHub last commit][badge-last-commit]
![GitHub release][badge-release]
![GitHub Repo stars][badge-stars]
![GitHub all releases][badge-downloads]

<br />

[📖 온라인 문서][link-docs]
[🎥 소개 영상][link-video]
[🌐 공식 웹사이트][link-website]
[💬 Discord][link-discord]

</div>

<p align="center">
  <a href="#download">다운로드 및 사용</a> •
  <a href="#compliance">적법한 사용 안내</a> •
  <a href="#features">DarkEye를 선택하는 이유</a> •
  <a href="#screenshots">화면 미리 보기</a> •
  <a href="#privacy">개인정보 및 데이터</a> •
  <a href="#migration">이전 및 가져오기</a> •
  <a href="#crawler">스크래핑 안내</a> •
  <a href="#development">개발 및 기술</a> •
  <a href="#community">커뮤니티</a> •
  <a href="#references">참고 프로젝트</a>
</p>

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases" target="_blank">
    <img src="./docs/assets/show.jpg" alt="실물 DVD 진열장을 재현한 DarkEye 화면" width="100%" />
  </a>
</div>

<a id="download"></a>

## 다운로드 및 사용

**Windows x64**와 **macOS ARM64(Apple Silicon)**를 지원합니다. [Releases][link-releases]에서 사용 중인 플랫폼에 맞는 설치판 또는 포터블 버전을 선택하세요.

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Windows%20x64%20%EC%84%A4%EC%B9%98%ED%8C%90-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="Windows x64 설치판 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Windows%20x64%20%ED%8F%AC%ED%84%B0%EB%B8%94%20%EB%B2%84%EC%A0%84-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="Windows x64 포터블 버전 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-macOS%20ARM64%20%EC%84%A4%EC%B9%98%ED%8C%90-black?style=for-the-badge&logo=apple" alt="macOS ARM64 설치판 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-macOS%20ARM64%20%ED%8F%AC%ED%84%B0%EB%B8%94%20%EB%B2%84%EC%A0%84-black?style=for-the-badge&logo=apple" alt="macOS ARM64 포터블 버전 다운로드" />
  </a>
</div>

- **Windows x64 설치판**은 `.exe` 설치 파일을 실행하세요.
- **Windows x64 포터블 버전**은 `.7z` 파일의 압축을 모두 푼 뒤 `app-<버전>/Darkeye.exe`를 실행하세요.
- **macOS ARM64 설치판(Apple Silicon)**은 `.dmg` 파일을 열고 `Darkeye.app`을 `Applications` 폴더로 옮긴 뒤 `/Applications/Darkeye.app`을 실행하세요.
- **macOS ARM64 포터블 버전(Apple Silicon)**은 `.zip` 파일의 압축을 모두 풀고 `DarkEye` 폴더 전체를 쓰기 가능한 위치에 둔 뒤 그 안의 `Darkeye.app`을 실행하세요.

설치와 데이터 이전에 관한 자세한 내용은 [Windows 패키징 안내](https://gty5678.github.io/darkeye/ko/windows-packaging/)와 [macOS 패키징 안내](https://gty5678.github.io/darkeye/ko/macos-packaging/)를 참조하세요.

### 브리지 및 브라우저 확장 프로그램 설치

👉 [온라인 문서의 브라우저 확장 프로그램 설치 안내](https://gty5678.github.io/darkeye/ko/usage/#_2)

정보 수집 서비스는 독립된 [mosaic](https://github.com/gty5678/mosaic.git) 프로젝트에서 제공합니다.

<div align="center">
  <a href="https://github.com/gty5678/mosaic/releases/download/v1.0/mosic-win-x64.exe">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Windows%20x64%20%EB%B8%8C%EB%A6%AC%EC%A7%80-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="Windows x64 브리지 다운로드" />
  </a>
  <a href="https://github.com/gty5678/mosaic/releases/download/v1.0/mosic-macos-arm64">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-macOS%20ARM64%20%EB%B8%8C%EB%A6%AC%EC%A7%80-black?style=for-the-badge&logo=apple" alt="macOS ARM64 브리지 다운로드" />
  </a>
  <a href="https://github.com/gty5678/mosaic/releases/download/v1.0/firefox.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Firefox%20%EB%B8%8C%EB%9D%BC%EC%9A%B0%EC%A0%80%20%ED%99%95%EC%9E%A5%20%ED%94%84%EB%A1%9C%EA%B7%B8%EB%9E%A8-orange?style=for-the-badge&logo=firefoxbrowser" alt="Firefox 브라우저 확장 프로그램 다운로드" />
  </a>
  <a href="https://github.com/gty5678/mosaic/releases/download/v1.0/chrome.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Chrome%20%2F%20Edge%20%EB%B8%8C%EB%9D%BC%EC%9A%B0%EC%A0%80%20%ED%99%95%EC%9E%A5%20%ED%94%84%EB%A1%9C%EA%B7%B8%EB%9E%A8-blue?style=for-the-badge&logo=googlechrome" alt="Chrome / Edge 브라우저 확장 프로그램 다운로드" />
  </a>
</div>

### 사용 방법

👉 [온라인 사용 설명서](https://gty5678.github.io/darkeye/ko/usage/#_4)

### 버전 및 업데이트

👉 [업데이트 및 이전 FAQ](https://gty5678.github.io/darkeye/ko/faq/)

설정에서 **앱 본체 업데이트**를 시작할 수 있습니다. **브라우저 확장 프로그램**은 앱의 `extensions` 폴더에서 업데이트되므로 브라우저에서 **수동으로 다시 불러와야** 합니다. 확장 프로그램은 [Releases][link-releases]에서 직접 다운로드할 수도 있습니다.

버전을 이전할 때 **브라우저 확장 프로그램도 업데이트**하세요. 사이트가 변경되면 스크래퍼가 곧 작동하지 않을 수 있으며, 사용자 피드백을 바탕으로 수동으로 유지보수합니다. 프록시 문제는 앱에서 해결할 수 없습니다. 대상 사이트가 브라우저에서 열리면 일반적으로 정보를 수집할 수 있습니다.

---

<a id="compliance"></a>

## 적법한 사용 안내

- 이 도구는 사용자가 적법하게 소유하거나 이용 허가를 받았거나 법적으로 처리할 수 있는 데이터와 메타데이터를 관리하는 데만 사용하세요.
- 도구를 사용할 때는 각국의 현행 법령과 관련 규정을 준수하세요.
- 불법 스크래핑, 권리를 침해하는 배포, 사이트 접근 제어 우회, 다른 사람의 데이터 무단 처리 등에 사용하는 행위를 금지합니다.
- 제3자 사이트의 콘텐츠, 인터페이스 및 접근 규칙에는 해당 플랫폼의 약관이 적용됩니다. 사용자는 이용 권한을 직접 확인하고 관련 규정 준수에 대한 책임을 집니다.

---

<a id="features"></a>

## DarkEye를 선택하는 이유

- 실물 DVD를 진열하듯 가상 컬렉션을 꾸밀 수 있습니다.
- 자유롭게 구성할 수 있는 작업 공간에서 편집, 검색, 탐색 기능을 오갈 수 있습니다.
- 작품과 여배우 등을 중심으로 데이터를 분석하고 관련 화면을 함께 탐색할 수 있습니다.
- macOS와 Windows를 지원합니다.
- 스크래핑, 번역, 초해상도 처리, 동영상 열기 기능을 자유롭게 조합할 수 있습니다.
- 숙련된 사용자가 데이터를 심층적으로 탐색할 수 있습니다.
- 데이터베이스는 전부 로컬에 저장되며 모든 데이터는 사용자가 소유합니다.
- 표준 가져오기 및 내보내기 기능을 지원해 다른 관리 도구에서 쉽게 이전할 수 있습니다.

---

<a id="migration"></a>

## 이전 및 가져오기

### mdcz 프로젝트에서 만든 NFO 가져오기

[mdcz](https://github.com/ShotHeadman/mdcz)에서 생성한 NFO 파일을 가져올 수 있습니다.

👉 [온라인 문서의 mdcz NFO 안내](https://gty5678.github.io/darkeye/ko/usage/#mdcz-nfo)

### Jvedio에서 데이터 이전

👉 [온라인 문서의 Jvedio 이전 안내](https://gty5678.github.io/darkeye/ko/usage/#jvedio)

---

<a id="privacy"></a>

## 개인정보 및 데이터

- **데이터 저장 및 네트워크 사용**. 포터블 모드의 저장 위치는 `portable.ini`에서 지정합니다. Windows 포터블 버전은 최상위 폴더의 공용 `data/`를, macOS 포터블 버전은 `.app` 외부의 `data/`를 사용합니다. 설치판은 운영체제의 사용자 데이터 폴더를 사용하며, 실제 경로는 앱 설정에서 확인할 수 있습니다. 포터블 버전을 옮길 때는 데이터 폴더와 `portable.ini`를 함께 보관하세요. 앱은 로컬 자료를 제3자에게 자동으로 업로드하지 않습니다. 네트워크는 주로 스크래핑과 리소스 가져오기에 사용되며, 선택적으로 업데이트 다운로드(Cloudflare R2)와 번역(Google 또는 직접 구성한 LLM API)에도 사용됩니다. 제3자 서비스는 사용자가 직접 활성화하며 관련 규정 준수에 대한 책임도 사용자에게 있습니다. 저장 위치에 관한 자세한 내용은 [Windows 배포 안내](https://gty5678.github.io/darkeye/ko/windows-packaging/)와 [macOS 사용 및 패키징 안내](https://gty5678.github.io/darkeye/ko/macos-packaging/)를 참조하세요.


---

<a id="screenshots"></a>

## 화면 미리 보기

### 실물처럼 꾸민 DVD 진열장

![DVD 컬렉션](docs/assets/dvd.jpg)

![DVD 케이스 펼치기](docs/assets/dvd2.jpg)

![여배우 화면](docs/assets/actress.jpg)

### 힘 기반 배치 그래프

![힘 기반 배치 그래프](docs/assets/directforceview.jpg)

### 분석 차트

![분석 차트](docs/assets/chart.jpg)

### 여러 작품을 보는 벽돌형 그리드

![여러 작품을 보는 화면](docs/assets/mutiwork.jpg)

### 편집 화면

![편집 화면](docs/assets/edit.jpg)

### 브라우저 확장 프로그램(사이트 예시)

확장 프로그램을 열면 로컬 앱에 연결됩니다. ‘추가’를 클릭하면 스크래퍼가 실행되어 정보를 로컬 라이브러리로 가져옵니다. 페이지의 ‘즐겨찾기’나 ‘라이브러리에 추가’ 기능은 로컬 앱에 연결된 상태에서만 사용할 수 있습니다.

![브라우저 확장 프로그램 연동 예시](docs/assets/capture.JPG)

---

<a id="crawler"></a>

## 스크래핑 안내

스크래퍼는 작품의 출시일, 감독, 중국어 및 일본어 제목과 소개, 여배우와 남배우(해당하는 경우), 태그, 표지 이미지, 재생 시간, 제작사, 레이블, 시리즈, 스틸컷 등의 정보 수집을 시도합니다.

여배우의 프로필 사진, 생년월일, 데뷔일, 신체 치수, 키, 컵 사이즈, 이전 활동명 등을 수집합니다. 이전 활동명을 갱신하는 기능은 아직 구현되지 않아 처음에 예전 이름으로 등록한 경우 이름이 일치하지 않을 수 있습니다.

처음 스크래핑할 때 사이트의 접근 정책에 따라 인증이 요구되거나 접근이 제한될 수 있습니다. 계속 진행할 수 있는지는 사이트 규칙과 사용자의 접근 권한에 따라 달라집니다.

여러 공개 데이터 사이트를 지원합니다. 실제로 이용할 수 있는 사이트는 앱 버전과 대상 사이트의 정책에 따라 달라질 수 있으므로 최신 온라인 문서를 확인하세요.

---

<a id="development"></a>

## 개발 및 기술

C++20 / Qt 6과 SQLite를 기반으로 하며, 로컬 HTTP API를 통해 브라우저 확장 프로그램과 연동합니다. 힘 기반 배치 그래프는 QRhi로 렌더링합니다.

개발에 참여하려면 먼저 아래 문서를 참고해 앱을 실행하세요.

👉 [개발 문서](https://gty5678.github.io/darkeye/ko/development/)

Windows x64 설치판과 포터블 버전을 만드는 방법은 [Windows 패키징 및 배포 안내](https://gty5678.github.io/darkeye/ko/windows-packaging/)를 참조하세요.

macOS(Apple Silicon)에 필요한 도구, Qt/vcpkg 설정, 빌드 및 실행 명령, 포터블 ZIP과 설치용 PKG 생성 절차는 [macOS 빌드·실행·패키징 안내](https://gty5678.github.io/darkeye/ko/macos-packaging/)를 참조하세요. 개발 환경이 이미 구성되어 있다면 문서의 0절에 있는 명령을 바로 실행할 수 있습니다.

---

<a id="community"></a>

## 커뮤니티

질문이나 아이디어가 있다면 Discord에 참여해 주세요. [커뮤니티 참여][link-discord]

- **처음 사용하는 분을 위한 지원**. 문서를 읽다가 궁금한 점이 있으면 질문해 주세요. 온라인 문서는 계속 보완하고 있습니다.
- **개발 소식 미리 보기**. 새 기능, 개발 진행 상황, 사전 출시 버전을 Discord에서 먼저 논의합니다.
- **개발 방향 논의**. 로드맵에 반영하고 싶은 의견이 있다면 함께 이야기해 주세요.

---

<a id="references"></a>

## 참고 프로젝트

- [mdcz](https://github.com/ShotHeadman/mdcz) (데이터 이전 호환성 참고)
- [Jvedio](https://github.com/hitchao/Jvedio) (데이터 이전 호환성 참고)
- [JavSP](https://github.com/Yuukiy/JavSP) (사이트별 연동 방식 참고)
- [JAV-JHS](https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs) (정보 정리 방식 참고)
- [JAV_MovieManager](https://github.com/4evergaeul/JAV_MovieManager) (미디어 관리 인터페이스 참고)
- [stash](https://github.com/stashapp/stash)
- [AMMDS](https://github.com/QYG2297248353/AMMDS-Docker)
- [mdc-ng](https://github.com/mdc-ng/mdc-ng)

---

<a id="license"></a>

## 라이선스

이 프로젝트는 [GNU General Public License v3.0](LICENSE)에 따라 배포됩니다.

---
## 기여자

<a href="https://github.com/gty5678/darkeye/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=gty5678/darkeye" alt="기여자" width="500" />
</a>

---

<div align="center" style="color: gray;">DarkEye, 로컬 자료를 안전하게 직접 관리하는 미디어 진열장.</div>

<!-- Badge images -->

[badge-readme-zh-CN]: https://img.shields.io/badge/README%20%C2%B7%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-555555?style=for-the-badge
[badge-readme-zh-TW]: https://img.shields.io/badge/README%20%C2%B7%20%E7%B9%81%E9%AB%94%E4%B8%AD%E6%96%87-555555?style=for-the-badge
[badge-readme-ja]: https://img.shields.io/badge/README%20%C2%B7%20%E6%97%A5%E6%9C%AC%E8%AA%9E-555555?style=for-the-badge
[badge-readme-ko]: https://img.shields.io/badge/README%20%C2%B7%20%ED%95%9C%EA%B5%AD%EC%96%B4-2ea44f?style=for-the-badge
[badge-qt]: https://img.shields.io/badge/Qt-6.12.0-41CD52?logo=qt&logoColor=white
[badge-cpp]: https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus
[badge-cmake]: https://img.shields.io/badge/CMake-3.25%2B-064F8C?logo=cmake&logoColor=white
[badge-msvc]: https://img.shields.io/badge/MSVC-2022-5C2D91?logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB2aWV3Qm94PSIwIDAgMjQgMjQiIHhtbG5zPSJodHRwOi8vd3d3LnczLm9yZy8yMDAwL3N2ZyI%2BPHBhdGggZmlsbD0iI0YyNTAyMiIgZD0iTTEgMWgxMHYxMEgxeiIvPjxwYXRoIGZpbGw9IiM3RkJBMDAiIGQ9Ik0xMyAxaDEwdjEwSDEzeiIvPjxwYXRoIGZpbGw9IiMwMEE0RUYiIGQ9Ik0xIDEzaDEwdjEwSDF6Ii8%2BPHBhdGggZmlsbD0iI0ZGQjkwMCIgZD0iTTEzIDEzaDEwdjEwSDEzeiIvPjwvc3ZnPg%3D%3D
[badge-sqlite]: https://img.shields.io/badge/SQLite-local%20storage-003B57?logo=sqlite&logoColor=white
[badge-platform]: https://img.shields.io/badge/Platform-Windows%20x64%20%7C%20macOS%20ARM64-0078D4
[badge-license]: https://img.shields.io/github/license/gty5678/darkeye
[badge-last-commit]: https://img.shields.io/github/last-commit/gty5678/darkeye
[badge-release]: https://img.shields.io/github/v/release/gty5678/darkeye
[badge-stars]: https://img.shields.io/github/stars/gty5678/darkeye?style=social
[badge-downloads]: https://img.shields.io/github/downloads/gty5678/darkeye/total

<!-- Links -->

[link-docs]: https://gty5678.github.io/darkeye/ko/
[link-video]: https://youtu.be/VCsw1D0ccgY?si=e9typx4kPnzaVFZq
[link-website]: https://gty5678.github.io/darkeye-webpage/
[link-discord]: https://discord.gg/3thnEguWUk
[link-releases]: https://github.com/gty5678/darkeye/releases

[badge-clang]: https://img.shields.io/badge/Apple%20Clang-arm64-black?logo=apple
