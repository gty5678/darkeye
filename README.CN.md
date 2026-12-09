<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <img src="https://raw.githubusercontent.com/gty5678/darkeye/main/resources/icons/logo.svg" alt="DarkEye" width="128" />
  </a>
  <h1>DarkEye</h1>
  <p>本地媒体收藏与元数据管理工具，支持以 DVD 书架浏览作品、编辑资料和探索人物关系。</p>

[繁體中文](README.md) · 简体中文 · [日本語](README.ja.md) · [한국어](README.ko.md)

![GitHub release][badge-release]
![License][badge-license]

[**下载**](#download) · [使用文档](https://gty5678.github.io/darkeye/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## 下载与使用

支持 **Windows x64** 和 **macOS ARM64（Apple Silicon）**。请在 [Releases][link-releases] 中选择对应平台的安装版或便携版。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Windows%20x64%20%E5%AE%89%E8%A3%85%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下载 Windows x64 安装版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Windows%20x64%20%E4%BE%BF%E6%90%BA%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下载 Windows x64 便携版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-macOS%20ARM64%20%E5%AE%89%E8%A3%85%E7%89%88-black?style=for-the-badge&logo=apple" alt="下载 macOS ARM64 安装版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.2.6/Darkeye-1.2.6-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-macOS%20ARM64%20%E4%BE%BF%E6%90%BA%E7%89%88-black?style=for-the-badge&logo=apple" alt="下载 macOS ARM64 便携版" />
  </a>
</div>

[浏览器扩展安装](https://gty5678.github.io/darkeye/usage/#_2) · [更新与迁移](docs/zh/faq.md)

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases" target="_blank">
    <img src="./docs/resources/show.jpg" alt="DarkEye 拟物化 DVD 展示" width="100%" />
  </a>
</div>

<a id="features"></a>

## 核心功能

- **拟物化 DVD 收藏**：像翻阅实体 DVD 一样浏览作品。
- **可配置工作区**：自由组合浏览、搜索和编辑页面。
- **作品与人物关系分析**：用关系图和统计图表探索收藏。
- **本地数据与导入导出**：资料库存于本地，支持导入 NFO 和导出 CSV。

<a id="screenshots"></a>

![力导向图](docs/resources/directforceview.jpg)

<a id="migration"></a>

## 迁移与导入

- [mdcz NFO](https://gty5678.github.io/darkeye/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## 隐私与数据

资料库保存在本地。刮削和可选的翻译、更新等功能需要联网。

仅管理你依法拥有、获授权或可合法处理的数据。采集时请遵守适用法律和站点条款，勿绕过访问控制。 [数据存储与隐私说明](docs/zh/security.md)

<a id="development"></a>

## 开发与技术

基于 C++20、Qt 6 和 SQLite。 [开发文档](docs/zh/development.md)

<a id="license"></a>

## 许可证

本项目以 [GNU General Public License v3.0](LICENSE) 授权发布。

<a id="references"></a>

<details>
<summary>参考项目与贡献者</summary>

- [mdcz](https://github.com/ShotHeadman/mdcz)（迁移兼容参考）
- [Jvedio](https://github.com/hitchao/Jvedio)（迁移兼容参考）
- [JavSP](https://github.com/Yuukiy/JavSP)（站点适配思路参考）
- [JAV-JHS](https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs)（信息整理思路参考）
- [JAV_MovieManager](https://github.com/4evergaeul/JAV_MovieManager)（媒体管理交互参考）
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
