<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="./docs/resources/logo-light.svg" />
      <img src="./resources/icons/logo.svg" alt="DarkEye" width="128" />
    </picture>
  </a>
  <h1>DarkEye</h1>
  <p>本機媒體收藏與中繼資料管理工具，支援以 DVD 書架瀏覽作品、編輯資料和探索人物關係。</p>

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

[**下載**](#download) · [使用文件](https://gty5678.github.io/darkeye/zh-TW/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## 下載與使用

支援 **Windows x64** 和 **macOS ARM64（Apple Silicon）**。請在 [Releases][link-releases] 中選擇對應平台的安裝版或便攜版。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Windows%20x64%20%E5%AE%89%E8%A3%9D%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下載 Windows x64 安裝版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Windows%20x64%20%E4%BE%BF%E6%94%9C%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下載 Windows x64 便攜版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-macOS%20ARM64%20%E5%AE%89%E8%A3%9D%E7%89%88-black?style=for-the-badge&logo=apple" alt="下載 macOS ARM64 安裝版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-macOS%20ARM64%20%E4%BE%BF%E6%94%9C%E7%89%88-black?style=for-the-badge&logo=apple" alt="下載 macOS ARM64 便攜版" />
  </a>
</div>

[瀏覽器擴充功能安裝](https://gty5678.github.io/darkeye/zh-TW/usage/#_2) · [更新與移轉](docs/zh-TW/faq.md)

<div align="center">

  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/firefox_capture.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Firefox%20%E7%80%8F%E8%A6%BD%E5%99%A8%E6%93%B4%E5%85%85%E5%8A%9F%E8%83%BD-orange?style=for-the-badge&logo=firefoxbrowser" alt="下載 Firefox 瀏覽器擴充功能" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/chrome_capture.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Chrome%20%2F%20Edge%20%E7%80%8F%E8%A6%BD%E5%99%A8%E6%93%B4%E5%85%85%E5%8A%9F%E8%83%BD-blue?style=for-the-badge&logo=googlechrome" alt="下載 Chrome / Edge 瀏覽器擴充功能" />
  </a>
</div>

### 安裝封面超解析度工具

[SRkit 專案](https://github.com/gty5678/SRkit) · [下載 macOS 版](https://github.com/gty5678/darkeye/releases/download/v1.3.0/SRkit-MacOS)

下載後，在檔案所在的目錄執行 `chmod +x SRkit-MacOS`。在 DarkEye 的「設定 → 外部超解析度服務」選取該執行檔，然後按「啟動」。

Windows 版的 CUDA 相依套件會讓 `.exe` 封裝過大，因此從原始碼執行。將下面這句話複製給 Codex 即可。

> 請幫我從 https://github.com/gty5678/SRkit 取得專案、下載模型權重，並用 `uv` 在 Windows 上執行 SRkit。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases" target="_blank">
    <img src="./docs/resources/show.jpg" alt="DarkEye 擬物化 DVD 展示" width="100%" />
  </a>
</div>

<a id="features"></a>

## 核心功能

- **擬物化 DVD 收藏**：像翻閱實體 DVD 一樣瀏覽作品。
- **可配置工作區**：自由組合瀏覽、搜尋和編輯頁面。
- **作品與人物關係分析**：運用關係圖和統計圖表探索收藏。
- **本機資料與匯入匯出**：資料庫儲存在本機，支援匯入 NFO 和匯出 CSV。

<a id="screenshots"></a>

![DVD 收藏介面](docs/resources/dvd.jpg)

<a id="migration"></a>

## 遷移與匯入

- [mdcz NFO](https://gty5678.github.io/darkeye/zh-TW/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/zh-TW/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## 隱私與資料

資料庫儲存在本機。刮削與選用的翻譯、更新等功能需要連線。

僅管理你依法擁有、獲授權或可合法處理的資料。擷取時請遵守適用法律和網站條款，勿繞過存取控制。

<a id="development"></a>

## 開發與技術

採用 C++20、Qt 6 和 SQLite。 [開發文件](docs/zh-TW/development.md)

<a id="license"></a>

## 授權

本專案依 [GNU General Public License v3.0](LICENSE) 授權釋出。

<a id="references"></a>

<details>
<summary>參考專案與貢獻者</summary>

- [mdcz](https://github.com/ShotHeadman/mdcz)（遷移相容參考）
- [Jvedio](https://github.com/hitchao/Jvedio)（遷移相容參考）
- [JavSP](https://github.com/Yuukiy/JavSP)（站點適配思路參考）
- [JAV-JHS](https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs)（資訊整理思路參考）
- [JAV_MovieManager](https://github.com/4evergaeul/JAV_MovieManager)（媒體管理互動參考）
- [stash](https://github.com/stashapp/stash)
- [AMMDS](https://github.com/QYG2297248353/AMMDS-Docker)
- [mdc-ng](https://github.com/mdc-ng/mdc-ng)

<a href="https://github.com/gty5678/darkeye/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=gty5678/darkeye" alt="Contributors" width="500" />
</a>

</details>

[badge-readme-zh-CN]: https://img.shields.io/badge/README%20%C2%B7%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-555555?style=for-the-badge
[badge-readme-zh-TW]: https://img.shields.io/badge/README%20%C2%B7%20%E7%B9%81%E9%AB%94%E4%B8%AD%E6%96%87-2ea44f?style=for-the-badge
[badge-readme-ja]: https://img.shields.io/badge/README%20%C2%B7%20%E6%97%A5%E6%9C%AC%E8%AA%9E-555555?style=for-the-badge
[badge-readme-ko]: https://img.shields.io/badge/README%20%C2%B7%20%ED%95%9C%EA%B5%AD%EC%96%B4-555555?style=for-the-badge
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
