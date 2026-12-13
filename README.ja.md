<div align="center">
  <a href="https://gty5678.github.io/darkeye-webpage/" target="_blank">
    <picture>
      <source media="(prefers-color-scheme: dark)" srcset="./docs/resources/logo-light.svg" />
      <img src="./resources/icons/logo.svg" alt="DarkEye" width="128" />
    </picture>
  </a>
  <h1>DarkEye</h1>
  <p>DVD 棚で作品を眺め、メタデータを編集し、人物とのつながりをたどれるローカルメディア管理ツールです。</p>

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

[**ダウンロード**](#download) · [使い方](https://gty5678.github.io/darkeye/ja/usage/) · [Discord][link-discord]

</div>

<a id="download"></a>

## ダウンロードと利用

**Windows x64** と **macOS ARM64（Apple Silicon）** に対応しています。[Releases][link-releases] から、お使いのプラットフォーム用のインストーラー版またはポータブル版を選んでください。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-setup.exe">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-Windows%20x64%20%E3%82%A4%E3%83%B3%E3%82%B9%E3%83%88%E3%83%BC%E3%83%A9%E3%83%BC%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="ダウンロード Windows x64 インストーラー版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-windows-x64-portable.7z">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-Windows%20x64%20%E3%83%9D%E3%83%BC%E3%82%BF%E3%83%96%E3%83%AB%E7%89%88-blue?style=for-the-badge&logo=data%3Aimage%2Fsvg%2Bxml%3Bbase64%2CPHN2ZyB4bWxucz0iaHR0cDovL3d3dy53My5vcmcvMjAwMC9zdmciIHZpZXdCb3g9IjAgMCAyNCAyNCI%2BPHBhdGggZmlsbD0id2hpdGUiIGQ9Ik0wIDBoMTF2MTFIMHptMTMgMGgxMXYxMUgxM3pNMCAxM2gxMXYxMUgwem0xMyAwaDExdjExSDEzeiIvPjwvc3ZnPg%3D%3D" alt="ダウンロード Windows x64 ポータブル版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-setup.dmg">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-macOS%20ARM64%20%E3%82%A4%E3%83%B3%E3%82%B9%E3%83%88%E3%83%BC%E3%83%A9%E3%83%BC%E7%89%88-black?style=for-the-badge&logo=apple" alt="ダウンロード macOS ARM64 インストーラー版" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/Darkeye-1.3.0-macos-arm64-portable.zip">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-macOS%20ARM64%20%E3%83%9D%E3%83%BC%E3%82%BF%E3%83%96%E3%83%AB%E7%89%88-black?style=for-the-badge&logo=apple" alt="ダウンロード macOS ARM64 ポータブル版" />
  </a>
</div>

[ブラウザ拡張のインストール](https://gty5678.github.io/darkeye/ja/usage/#_2) · [更新と移行](docs/ja/faq.md)

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/firefox_capture.zip">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-Firefox%20%E3%83%96%E3%83%A9%E3%82%A6%E3%82%B6%E6%8B%A1%E5%BC%B5-orange?style=for-the-badge&logo=firefoxbrowser" alt="ダウンロード Firefox ブラウザ拡張" />
  </a>
  <a href="https://github.com/gty5678/darkeye/releases/download/v1.3.0/chrome_capture.zip">
    <img src="https://img.shields.io/badge/%E3%83%80%E3%82%A6%E3%83%B3%E3%83%AD%E3%83%BC%E3%83%89-Chrome%20%2F%20Edge%20%E3%83%96%E3%83%A9%E3%82%A6%E3%82%B6%E6%8B%A1%E5%BC%B5-blue?style=for-the-badge&logo=googlechrome" alt="ダウンロード Chrome / Edge ブラウザ拡張" />
  </a>
</div>

### カバー画像の超解像ツールをインストール

[SRkit プロジェクト](https://github.com/gty5678/SRkit) · [macOS 版をダウンロード](https://github.com/gty5678/darkeye/releases/download/v1.3.0/SRkit-MacOS)

ダウンロード先のディレクトリで `chmod +x SRkit-MacOS` を実行します。DarkEye の「設定 → 外部超解像サービス」で実行ファイルを選択し、サービスを起動します。

Windows 版は CUDA の依存関係を含めると `.exe` が大きくなりすぎるため、ソースコードから実行します。次の文を Codex に貼り付けてください。

> https://github.com/gty5678/SRkit からプロジェクトを取得し、モデルの重みをダウンロードして、Windows で `uv` を使って SRkit を起動してください。

<div align="center">
  <a href="https://github.com/gty5678/darkeye/releases" target="_blank">
    <img src="./docs/resources/show.jpg" alt="DarkEye 実物風 DVD の展示" width="100%" />
  </a>
</div>

<a id="features"></a>

## 主な機能

- **実物風の DVD 棚**で、ディスクを手に取るように作品を閲覧できます。
- **設定可能なワークスペース**で、閲覧・検索・編集画面を自由に組み合わせられます。
- **作品と人物の関係分析**では、関係グラフや統計チャートを使ってコレクションを探索できます。
- **ローカル保存とデータ移行**に対応し、NFO のインポートや CSV のエクスポートができます。

<a id="screenshots"></a>

![DVD コレクション画面](docs/resources/dvd.jpg)

<a id="migration"></a>

## 移行とインポート

- [mdcz NFO](https://gty5678.github.io/darkeye/ja/usage/#mdcz-nfo)
- [Jvedio NFO](https://gty5678.github.io/darkeye/ja/usage/#jvedio)

<a id="compliance"></a>
<a id="privacy"></a>

## プライバシーとデータ

データベースはローカルに保存されます。メタデータの取得や、任意で使う翻訳・更新機能にはインターネット接続が必要です。

適法に保有しているデータや、許諾を得たデータ、その他適法に処理できるデータに限ってご利用ください。収集時は適用される法令とサイトの利用規約を守り、アクセス制御の回避は行わないでください。

<a id="development"></a>

## 開発と技術

C++20、Qt 6、SQLite を使用しています。 [開発ドキュメント](docs/ja/development.md)

<a id="license"></a>

## ライセンス

本プロジェクトは [GNU General Public License v3.0](LICENSE) の下で提供されます。

<a id="references"></a>

<details>
<summary>参考プロジェクトとコントリビューター</summary>

- [mdcz](https://github.com/ShotHeadman/mdcz)（移行互換の参考）
- [Jvedio](https://github.com/hitchao/Jvedio)（移行互換の参考）
- [JavSP](https://github.com/Yuukiy/JavSP)（サイト対応の参考）
- [JAV-JHS](https://sleazyfork.org/zh-CN/scripts/558525-jav-jhs)（情報整理の参考）
- [JAV_MovieManager](https://github.com/4evergaeul/JAV_MovieManager)（メディア管理の操作性の参考）
- [stash](https://github.com/stashapp/stash)
- [AMMDS](https://github.com/QYG2297248353/AMMDS-Docker)
- [mdc-ng](https://github.com/mdc-ng/mdc-ng)

<a href="https://github.com/gty5678/darkeye/graphs/contributors">
  <img src="https://contrib.rocks/image?repo=gty5678/darkeye" alt="Contributors" width="500" />
</a>

</details>

[badge-readme-zh-CN]: https://img.shields.io/badge/README%20%C2%B7%20%E7%AE%80%E4%BD%93%E4%B8%AD%E6%96%87-555555?style=for-the-badge
[badge-readme-zh-TW]: https://img.shields.io/badge/README%20%C2%B7%20%E7%B9%81%E9%AB%94%E4%B8%AD%E6%96%87-555555?style=for-the-badge
[badge-readme-ja]: https://img.shields.io/badge/README%20%C2%B7%20%E6%97%A5%E6%9C%AC%E8%AA%9E-2ea44f?style=for-the-badge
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
