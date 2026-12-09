<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <img src="https://raw.githubusercontent.com/gty5678/darkeye/main/resources/icons/logo.svg" alt="DarkEye" width="128" />
  </a>
  <h1>DarkEye</h1>
  <p>本機媒體收藏與中繼資料管理工具，支援以 DVD 書架瀏覽作品、編輯資料和探索人物關係。</p>

繁體中文 · [简体中文](README.CN.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

![GitHub release][badge-release]
![License][badge-license]

[**下載**](#download) · [使用文件](https://gty5678.github.io/darkeye/zh-TW/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## 下載與使用

支援 **Windows x64** 和 **macOS ARM64（Apple Silicon）**。請在 [Releases][link-releases] 中選擇對應平台的安裝版或便攜版。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Windows%20x64%20%E5%AE%89%E8%A3%9D%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下載 Windows x64 安裝版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-Windows%20x64%20%E4%BE%BF%E6%94%9C%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下載 Windows x64 便攜版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-macOS%20ARM64%20%E5%AE%89%E8%A3%9D%E7%89%88-black?style=for-the-badge&logo=apple" alt="下載 macOS ARM64 安裝版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BC%89-macOS%20ARM64%20%E4%BE%BF%E6%94%9C%E7%89%88-black?style=for-the-badge&logo=apple" alt="下載 macOS ARM64 便攜版" />
  </a>
</div>

[瀏覽器擴充功能安裝](https://gty5678.github.io/darkeye/zh-TW/usage/#_2) · [更新與移轉](docs/zh-TW/faq.md)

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

![力導向圖](docs/resources/directforceview.jpg)

<a id="migration"></a>

## 遷移與匯入

- [mdcz NFO](https://gty5678.github.io/darkeye/zh-TW/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/zh-TW/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## 隱私與資料

資料庫儲存在本機。刮削與選用的翻譯、更新等功能需要連線。

僅管理你依法擁有、獲授權或可合法處理的資料。擷取時請遵守適用法律和網站條款，勿繞過存取控制。 [資料儲存與隱私說明](docs/zh-TW/security.md)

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

[badge-license]: https://img.shields.io/github/license/gty5678/darkeye
[badge-release]: https://img.shields.io/github/v/release/gty5678/darkeye
[link-releases]: https://github.com/gty5678/darkeye/releases
[link-discord]: https://discord.gg/3thnEguWUk
