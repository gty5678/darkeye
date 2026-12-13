<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="./docs/resources/logo-light.svg" />
      <img src="./resources/icons/logo.svg" alt="DarkEye" width="128" />
    </picture>
  </a>
  <h1>DarkEye</h1>
  <p>DVD 진열장에서 작품을 둘러보고 메타데이터를 편집하며 인물 관계를 탐색할 수 있는 로컬 미디어 관리 도구입니다.</p>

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

[**다운로드**](#download) · [사용 가이드](https://gty5678.github.io/darkeye/ko/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## 다운로드 및 사용

**Windows x64**와 **macOS ARM64(Apple Silicon)**를 지원합니다. [Releases][link-releases]에서 사용 중인 플랫폼에 맞는 설치판 또는 포터블 버전을 선택하세요.

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Windows%20x64%20%EC%84%A4%EC%B9%98%ED%8C%90-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="Windows x64 설치판 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Windows%20x64%20%ED%8F%AC%ED%84%B0%EB%B8%94%20%EB%B2%84%EC%A0%84-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="Windows x64 포터블 버전 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-macOS%20ARM64%20%EC%84%A4%EC%B9%98%ED%8C%90-black?style=for-the-badge&logo=apple" alt="macOS ARM64 설치판 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-macOS%20ARM64%20%ED%8F%AC%ED%84%B0%EB%B8%94%20%EB%B2%84%EC%A0%84-black?style=for-the-badge&logo=apple" alt="macOS ARM64 포터블 버전 다운로드" />
  </a>
</div>

[브라우저 확장 프로그램 설치](https://gty5678.github.io/darkeye/ko/usage/#_2) · [업데이트 및 이전](docs/ko/faq.md)

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/firefox_capture.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Firefox%20%EB%B8%8C%EB%9D%BC%EC%9A%B0%EC%A0%80%20%ED%99%95%EC%9E%A5%20%ED%94%84%EB%A1%9C%EA%B7%B8%EB%9E%A8-orange?style=for-the-badge&logo=firefoxbrowser" alt="Firefox 브라우저 확장 프로그램 다운로드" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/chrome_capture.zip">
    <img src="https://img.shields.io/badge/%EB%8B%A4%EC%9A%B4%EB%A1%9C%EB%93%9C-Chrome%20%2F%20Edge%20%EB%B8%8C%EB%9D%BC%EC%9A%B0%EC%A0%80%20%ED%99%95%EC%9E%A5%20%ED%94%84%EB%A1%9C%EA%B7%B8%EB%9E%A8-blue?style=for-the-badge&logo=googlechrome" alt="Chrome / Edge 브라우저 확장 프로그램 다운로드" />
  </a>
</div>

### 표지 이미지 초해상도 도구 설치

[SRkit 프로젝트](https://github.com/gty5678/SRkit) · [macOS 버전 다운로드](https://github.com/gty5678/darkeye/releases/download/v1.3.0/SRkit-MacOS)

다운로드한 파일이 있는 디렉터리에서 `chmod +x SRkit-MacOS`를 실행합니다. DarkEye의 「설정 → 외부 초해상도 서비스」에서 실행 파일을 선택하고 서비스를 시작합니다.

Windows 버전은 CUDA 종속성을 포함하면 `.exe` 파일이 너무 커지므로 소스 코드에서 실행합니다. 아래 문장을 Codex에 붙여 넣으세요.

> https://github.com/gty5678/SRkit 에서 프로젝트를 가져오고 모델 가중치를 다운로드한 다음, Windows에서 `uv`로 SRkit을 실행해 주세요.

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases" target="_blank">
    <img src="./docs/resources/show.jpg" alt="실물 DVD 진열장을 재현한 DarkEye 화면" width="100%" />
  </a>
</div>

<a id="features"></a>

## 주요 기능

- **실물처럼 꾸민 DVD 진열장**에서 소장 작품을 둘러볼 수 있습니다.
- **구성 가능한 작업 공간**에 탐색, 검색, 편집 화면을 자유롭게 배치할 수 있습니다.
- **작품과 인물의 관계 분석**에서는 관계 그래프와 통계 차트로 소장 자료를 탐색할 수 있습니다.
- **로컬 저장과 데이터 이동**을 지원하며 NFO 가져오기와 CSV 내보내기를 할 수 있습니다.

<a id="screenshots"></a>

![DVD 컬렉션 화면](docs/resources/dvd.jpg)

<a id="migration"></a>

## 이전 및 가져오기

- [mdcz NFO](https://gty5678.github.io/darkeye/ko/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/ko/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## 개인정보 및 데이터

데이터베이스는 로컬에 저장됩니다. 메타데이터 수집과 선택 기능인 번역 및 업데이트에는 인터넷 연결이 필요합니다.

합법적으로 소유하거나 사용 허가를 받았거나 적법하게 처리할 수 있는 데이터만 관리하세요. 데이터를 수집할 때는 관련 법률과 사이트 약관을 준수하고 접근 제어를 우회하지 마세요.

<a id="development"></a>

## 개발 및 기술

C++20, Qt 6, SQLite를 사용합니다. [개발 문서](docs/ko/development.md)

<a id="license"></a>

## 라이선스

이 프로젝트는 [GNU General Public License v3.0](LICENSE)에 따라 배포됩니다.

<a id="references"></a>

<details>
<summary>참고 프로젝트 및 기여자</summary>

- [mdcz](https://github.com/ShotHeadman/mdcz) (데이터 이전 호환성 참고)
- [Jvedio](https://github.com/hitchao/Jvedio) (데이터 이전 호환성 참고)
- [JavSP](https://github.com/Yuukiy/JavSP) (사이트별 연동 방식 참고)
- [JAV-JHS](https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs) (정보 정리 방식 참고)
- [JAV_MovieManager](https://github.com/4evergaeul/JAV_MovieManager) (미디어 관리 인터페이스 참고)
- [stash](https://github.com/stashapp/stash)
- [AMMDS](https://github.com/QYG2297248353/AMMDS-Docker)
- [mdc-ng](https://github.com/mdc-ng/mdc-ng)

<a href="https://github.com/gty5678/darkeye/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=gty5678/darkeye" alt="기여자" width="500" />
</a>

</details>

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
[badge-clang]: https://img.shields.io/badge/Apple%20Clang-arm64-black?logo=apple
[link-releases]: https://github.com/gty5678/darkeye/releases
[link-discord]: https://discord.gg/3thnEguWUk
