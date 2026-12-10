# 安全策略（Security Policy）

本项目 **DarkEye** 是一款本地运行的影片元数据管理与分析软件，强调隐私与本地控制。本文件说明本项目的数据存放位置、安全考虑，以及如何报告安全问题。

## 数据存储与目录结构



### 1.1.2之前
- 公共数据存放在 `resources/public` 目录，包括但不限于：
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 私有数据（如更敏感的用户自定义信息）存放在 `resources/private` 目录。
- 日志 `log`
- 配置文件`settings.ini`
请根据实际需要妥善备份与保护上述目录，避免将这些目录直接暴露到公共共享盘或未经授权的同步服务中。

### 1.1.2-1.2.4
- 公共数据存放在 `data/public` 目录，包括但不限于：
  - `public.db`
  - `workcovers/`
  - `actressimages/`
  - `actorimages/`
- 私有数据（如更敏感的用户自定义信息）存放在 `data/private` 目录。
`data`文件夹下面还有
- `settings.ini` 设置
- `shortcuts.json`用户自定义快捷键
- `crawler_nav_buttons.json`json驱动的外链，用户可以自行编辑网站

请根据实际需要妥善备份与保护上述目录，避免将这些目录直接暴露到公共共享盘或未经授权的同步服务中。


### 1.2.5及以后
数据仍分为公共库和私有库，主要变化是**程序安装目录与运行数据目录分离**。下文用 `<数据目录>` 表示当前实际使用的数据根目录，它不一定是程序旁名为 `data` 的文件夹。

#### 数据具体放在哪里

打开 **设置 → 常规**，查看页面中的 **数据目录（data-dir）**，即可确认本次运行实际使用的位置。

**标准模式（没有便携标记，也没有显式指定数据目录）**使用系统当前用户的数据目录，由 Qt 的 `AppLocalDataLocation` 确定。当前组织名和应用名均为 `Darkeye`，通常位置如下：

| 系统 | 默认数据目录 |
| --- | --- |
| Windows | `%LOCALAPPDATA%\Darkeye\Darkeye` |
| macOS | `~/Library/Application Support/Darkeye/Darkeye` |

这些目录属于当前系统用户，移动程序文件不会改变数据的位置。

**便携模式**由 `portable.ini` 指定数据目录，官方便携包的布局为：

| 系统 | 便携标记位置 | 标记中的配置 | 实际数据位置 |
| --- | --- | --- | --- |
| Windows | `DarkEye/app-<版本>/portable.ini` | `DataDirectory=../data` | `DarkEye/data/` |
| macOS | `DarkEye/portable.ini`，与 `Darkeye.app` 同级 | `DataDirectory=data` | `DarkEye/data/` |

配置写在 `[Portable]` 分组中。相对路径以 **`portable.ini` 所在目录**为基准，不以启动时的工作目录为基准。macOS 的数据位于 `.app` 外；便携包需要放在可写目录中运行。

高级用法可以通过 `--data-dir` 指定另一套数据目录。完整优先级是：**`--data-dir` → `DARKEYE_DATA_DIR` 环境变量 → `portable.ini` → 系统用户数据目录**。命令行相对路径以启动时的工作目录为基准，环境变量相对路径以程序可执行文件所在目录为基准。切换目录意味着使用另一套数据，不会自动把原目录内容搬过去；便携配置损坏或数据目录不可写时会报错，不会静默切换到其他数据库。

#### 数据怎么存

默认目录结构如下；部分文件在使用相应功能后才生成，数据库、图片和备份位置也可以通过路径配置单独修改：

```text
<数据目录>/
├── public/
│   ├── public.db                  # 公共 SQLite 数据库
│   ├── workcovers/                # 作品封面
│   ├── fanart/                    # 作品剧照
│   ├── actressimages/             # 女优图片
│   ├── actorimages/               # 男优图片
│   └── public_backup/             # 公共库备份
├── private/
│   ├── private.db                 # 私有 SQLite 数据库
│   └── private_backup/            # 私有库备份
├── settings.ini                   # 用户设置及路径配置
├── shortcuts.json                 # 自定义快捷键
├── crawler_nav_buttons.json       # 作品外链配置
├── actress_nav_buttons.json       # 女优外链配置
├── actor_nav_buttons.json         # 男优外链配置
├── add_work_workspace_layout.json # 添加作品工作区布局
├── tag_management_workspace_layout.json # 标签管理工作区布局
├── logs/darkeye.log               # 运行日志
├── cache/                        # 图片、图谱、翻译等缓存
└── temp/                         # 临时文件
```

- **结构化数据**保存在本地 SQLite 文件中。公共库存作品、人物等元数据，私有库存收藏和个人记录。两份库的表和跨库关系见下文。
- **封面、剧照和人物图片**作为独立文件保存在图片目录中，数据库保存相关记录。仅复制 `.db` 文件不包含这些图片。
- **设置和界面配置**分别使用 INI、JSON 文件保存。如果配置了翻译 API 密钥，`settings.ini` 会在 `Translation` 分组的 `ApiKey` 项保存该密钥。
- **私有库并不等于加密库**：当前数据库使用普通 SQLite 存储，INI、JSON、图片和日志也是本地普通文件，不能仅靠目录名称保护隐私。WebDAV 密码由系统凭据存储保存，通常不随便携目录迁移，换机器可能需要重新输入。

#### 公共库 `public/public.db`（结构版本 3） { #public-database }

| 表 | 保存的数据 | 字段 |
| --- | --- | --- |
| `work` | 作品元数据。`serial_number` 是唯一番号，`is_deleted` 标记软删除 | `work_id`, `serial_number`, `director`, `runtime`, `notes`, `release_date`, `image_url`, `video_url`, `cn_title`, `jp_title`, `cn_story`, `jp_story`, `maker_id`, `label_id`, `series_id`, `create_time`, `update_time`, `is_deleted`, `javtxt_id`, `on_dan`, `zh_tw_title`, `zh_tw_story`, `ko_title`, `ko_story`, `image2_url`, `fanza_video_id`, `fanza_dvd_id`, `duga_id`, `mgs_id` |
| `work_cover_source` | 封面来源网址，以 `work_id` 和 `url` 为联合主键 | `work_id`, `url` |
| `work_fanart` | 作品剧照的来源网址、本地文件名和展示顺序，每张剧照一条 | `fanart_id`, `work_id`, `position`, `url`, `local_file` |
| `actor` | 男优资料、备注和头像 | `actor_id`, `birthday`, `height`, `handsome`, `fat`, `notes`, `need_update`, `create_time`, `image_url`, `avatar_locked` |
| `actor_name` | 男优的主名、别名及多语种写法 | `actor_name_id`, `actor_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `zh_tw`, `ko` |
| `actress` | 女优资料、备注、图片和来源网址 | `actress_id`, `birthday`, `height`, `bust`, `waist`, `hip`, `cup`, `debut_date`, `notes`, `need_update`, `create_time`, `update_time`, `image_urlA`, `image_urlB`, `minnano_url`, `birthplace`, `avatar_locked` |
| `actress_name` | 女优的主名、别名及多语种写法，支持姓名重定向 | `actress_name_id`, `actress_id`, `name_type`, `cn`, `jp`, `en`, `kana`, `redirect_actress_name_id`, `zh_tw`, `ko` |
| `maker` | 片商名称、别名、说明和标志网址 | `maker_id`, `jp_name`, `aliases`, `detail`, `logo_url` |
| `label` | 厂牌名称、别名和说明 | `label_id`, `jp_name`, `aliases`, `detail` |
| `series` | 系列名称、别名、说明及相关系列 ID | `series_id`, `cn_name`, `jp_name`, `aliases`, `detail`, `related_series` |
| `prefix_maker_relation` | 番号前缀与片商的对应关系 | `prefix_maker_relation_id`, `prefix`, `maker_id` |
| `tag` | 标签、类型、颜色、语言、说明和重定向 | `tag_id`, `tag_name`, `tag_type_id`, `color`, `redirect_tag_id`, `detail`, `name_language` |
| `tag_type` | 标签分类、排序和多语种名称 | `tag_type_id`, `tag_type_name`, `tag_order`, `name_ja`, `name_zh_tw`, `name_ko` |
| `work_actor_relation` | 作品与男优的多对多关联 | `work_actor_relation_id`, `work_id`, `actor_id` |
| `work_actress_relation` | 作品与女优的多对多关联，以及该作品中的角色属性 | `work_actress_relation_id`, `work_id`, `actress_id`, `job`, `age`, `married`, `state` |
| `work_tag_relation` | 作品与标签的多对多关联，作品和标签的组合唯一 | `work_tag_id`, `work_id`, `tag_id` |
| `db_version` | 公共库的结构版本和迁移记录 | `id`, `version`, `applied_at`, `description` |

每部作品可分别关联一个片商、一个厂牌和一个系列，也可关联多个演员、标签和封面来源。演员的多条姓名记录通过 `actor_id` 或 `actress_id` 归属到对应人物。`redirect_actress_name_id` 和 `redirect_tag_id` 分别引用所在表中的另一条记录。`work_fanart` 通过 `work_id` 关联作品，`local_file` 保存剧照目录下的文件名。

#### 私有库 `private/private.db`（结构版本 2） { #private-database }

| 表 | 保存的数据 | 字段 |
| --- | --- | --- |
| `favorite_work` | 作品收藏、用于恢复关联的番号及收藏时间 | `favorite_work_id`, `work_id`, `serial_number`, `added_time` |
| `favorite_actress` | 女优收藏、用于恢复关联的日文名及收藏时间 | `favorite_actress_id`, `actress_id`, `jp_name`, `added_time` |
| `love_making` | 性生活记录，含发生时间、评分和备注 | `love_making_id`, `event_time`, `rating`, `comment`, `create_time`, `update_time` |
| `masturbation` | 自慰记录，含可选的关联作品、开始时间、用品、评分和备注 | `masturbation_id`, `work_id`, `serial_number`, `start_time`, `tool_name`, `rating`, `comment`, `create_time`, `update_time` |
| `sexual_arousal` | 晨勃记录，含发生时间和备注 | `sexual_arousal_id`, `arousal_time`, `comment`, `create_time`, `update_time` |

跨库关联由应用维护。`favorite_work.work_id` 和 `masturbation.work_id` 对应公共库的 `work.work_id`，`favorite_actress.actress_id` 对应 `actress.actress_id`。替换公共库后，应用可用私有库保存的番号匹配 `work.serial_number`，用保存的日文名匹配 `actress_name.jp`，以重建这些关联。建库和迁移入口见[数据库导读](SCHEMA.md)。

#### 旧数据迁移与备份

从 1.1.2–1.2.4 升级时，先退出旧程序并备份旧 `<程序目录>/data/`，再将其**整体复制**到准备使用的新数据目录，确保最终是 `<数据目录>/public/public.db`，不要多套一层 `data/data/`。便携版复制到上表中的 `DarkEye/data/`；标准模式可先从设置中确认实际目录，退出程序后再迁移。已有数据目录应先备份，不要直接混合覆盖。

旧 `settings.ini` 的路径配置会在启动时转换为新的 `Paths/Version=2` 规则：原来的 `data/` 前缀被移除，新相对路径以数据目录为根；绝对路径保持不变。其他旧自定义相对路径会转为基于程序目录的绝对路径，**这一步只调整配置，不移动外部文件**，因此从旧目录搬迁前应检查自定义路径。数据库兼容性以具体版本为准，回退程序前也应备份。

搬迁前先退出应用。SQLite 写入时可能生成 `.db-wal` 和 `.db-shm`，此时应使用应用内备份。备份范围见[备份与恢复](#backup-restore)。

便携版升级时保留 `data/` 和已有 `portable.ini`，只替换程序部分；不要同时运行多个版本访问同一套数据。更多布局与升级说明见[双平台编译与打包](cross-platform-packaging.md)。

## 备份与恢复 { #backup-restore }

在「设置 → 数据库」按需要选择备份范围：

| 备份类型 | 内容与恢复入口 |
| --- | --- |
| 全量备份公共数据库 | 包含公库及封面、剧照和人物图片。全量还原时选择快照的 `meta.json` |
| 精简备份公共数据库 | 仅公库。精简还原时选择备份的 `.db` |
| 备份私有数据库 | 仅私库。还原私有数据库时选择备份的 `.db` |

完整搬迁请在退出应用后复制整个数据目录，并另行备份路径配置指向的外部数据库和图片。运行时 SQLite 可能还有 WAL 等配套文件，此时请用应用内备份。替换公库后如果出现收藏等关联异常，可用「重建私有库与公共库的关联」。

### WebDAV 云备份 { #webdav-backup }

在同一设置页启用 WebDAV，填写 `Profile`、`Base URL` 和 `Remote Root`，保存凭据后测试连接。可开启「备份后自动上传」，也可上传最近一次本地备份。可以浏览远端备份，「从云端下载并恢复」会覆盖当前公共数据库。

用户名和密码保存在系统凭据服务中，Windows 使用凭据管理器，macOS 使用钥匙串。钥匙串可能要求授予访问权限。复制数据目录或换机器后，如目标系统没有对应凭据，请重新保存。

## 数据与隐私（Data & Privacy）

- DarkEye 默认在本地运行，不会主动将数据库内容或封面图片等数据上传到开发者控制的服务器。
- 程序运行产生的日志、缓存等文件中，可能包含：
  - 访问的站点 URL
  - 本地文件路径
  - 元数据字段（如作品标题、演员名等）
- 在共享日志或截图前，请自行检查是否包含个人隐私或敏感信息。

## 文件与网络访问

- 程序会读写以下类型的本地资源：
  - 当前数据目录下 `public/` 与 `private/` 中的数据文件与图片，以及路径配置指定的外部位置；
  - 配置文件与缓存目录（如 `settings.ini`、日志文件等）。
- 桌面端通过 Qt HTTP Server 在本机接收浏览器扩展的采集请求，默认监听 `127.0.0.1:56789`。外部采集桥接器默认位于 `127.0.0.1:56790`。见[采集 HTTP 接口](http-api.md)。
