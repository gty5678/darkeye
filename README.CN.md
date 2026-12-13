<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="./docs/resources/logo-light.svg" />
      <img src="./resources/icons/logo.svg" alt="DarkEye" width="128" />
    </picture>
  </a>
  <h1>DarkEye</h1>
  <p>本地媒体收藏与元数据管理工具，支持以 DVD 书架浏览作品、编辑资料和探索人物关系。</p>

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

[**下载**](#download) · [使用文档](https://gty5678.github.io/darkeye/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## 下载与使用

支持 **Windows x64** 和 **macOS ARM64（Apple Silicon）**。请在 [Releases][link-releases] 中选择对应平台的安装版或便携版。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Windows%20x64%20%E5%AE%89%E8%A3%85%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下载 Windows x64 安装版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Windows%20x64%20%E4%BE%BF%E6%90%BA%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="下载 Windows x64 便携版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-macOS%20ARM64%20%E5%AE%89%E8%A3%85%E7%89%88-black?style=for-the-badge&logo=apple" alt="下载 macOS ARM64 安装版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-macOS%20ARM64%20%E4%BE%BF%E6%90%BA%E7%89%88-black?style=for-the-badge&logo=apple" alt="下载 macOS ARM64 便携版" />
  </a>
</div>

[浏览器扩展安装](https://gty5678.github.io/darkeye/usage/#_2) · [更新与迁移](docs/zh/faq.md)

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/firefox_capture.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Firefox%20%E6%B5%8F%E8%A7%88%E5%99%A8%E6%89%A9%E5%B1%95-orange?style=for-the-badge&logo=firefoxbrowser" alt="下载 Firefox 浏览器扩展" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/chrome_capture.zip">
    <img src="https://img.shields.io/badge/%E4%B8%8B%E8%BD%BD-Chrome%20%2F%20Edge%20%E6%B5%8F%E8%A7%88%E5%99%A8%E6%89%A9%E5%B1%95-blue?style=for-the-badge&logo=googlechrome" alt="下载 Chrome / Edge 浏览器扩展" />
  </a>
</div>

### 安装封面超分器

[SRkit 项目](https://github.com/gty5678/SRkit) · [下载 macOS 版](https://github.com/gty5678/darkeye/releases/download/v1.3.0/SRkit-MacOS)

下载后，在文件所在目录运行 `chmod +x SRkit-MacOS`。在 DarkEye 的「设置 → 外部超分服务」中选择该可执行文件，然后点击「启动」。

Windows 版的 CUDA 依赖会使 `.exe` 打包体积过大，因此通过源码运行。把下面这句话复制给 Codex 即可。

> 请帮我从 https://github.com/gty5678/SRkit 获取项目，下载模型权重，并用 `uv` 在 Windows 上运行 SRkit。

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

![DVD 收藏界面](docs/resources/dvd.jpg)

<a id="migration"></a>

## 迁移与导入

- [mdcz NFO](https://gty5678.github.io/darkeye/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## 隐私与数据

资料库保存在本地。刮削和可选的翻译、更新等功能需要联网。

仅管理你依法拥有、获授权或可合法处理的数据。采集时请遵守适用法律和站点条款，勿绕过访问控制。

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

[badge-readme-zh-CN]: https://img.shields.io/badge/README%20%C2%B7%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-2ea44f?style=for-the-badge
[badge-readme-zh-TW]: https://img.shields.io/badge/README%20%C2%B7%20%E7%B9%81%E9%AB%94%E4%B8%AD%E6%96%87-555555?style=for-the-badge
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
