# DarkEye 命令行

`darkeye-cli` 在一次调用中完成一个命令，桌面端关闭时也能查询和修改公共库中的作品、人物和标签。采集任务由桌面端领取。

## 发现命令和接口

将 CLI 同目录的 [SKILL.md](SKILL.md) 提供给 Codex，可让它按当前版本的命令查询和修改数据。Windows 下该文件位于 `darkeye-cli.exe` 旁，macOS 应用包内的 `Contents/MacOS/SKILL.md` 是指向 `../Resources/docs/SKILL.md` 的相对链接。单独复制时请复制链接指向的文件内容。

下面的命令使用 CLI 内置资源，无需打开桌面端或初始化数据库。

| 命令 | 输出 |
| --- | --- |
| `darkeye-cli --help` | JSON 的 `help` 字段列出全局选项和命令 |
| `darkeye-cli tag merge --help` | 单条命令的参数、JSON 示例及确认方式。也可用 `work --help`、`person --help`、`tag --help` 或 `crawl --help` 查看整组命令 |
| `darkeye-cli --docs` | 本指南的 UTF-8 Markdown 原文。加 `--json` 后从 `docs` 字段读取 |
| `darkeye-cli --capabilities` | JSON 命令清单，包含用法、选项、示例、读写属性、预览和确认要求 |
| `darkeye-cli --version` | JSON 中的 `version` 表示软件版本，`api_version` 表示接口版本 |

自动化工具可先读取 `--capabilities` 的 `commands` 数组。只查询时选择 `read_only: true` 的命令。修改数据前，若 `supports_dry_run` 为真，先加 `--dry-run` 查看影响。批量归并需要用户在终端逐条选择并最终确认。

## 选库和权限

请先用桌面端初始化或升级数据库。CLI 默认沿用桌面端的路径规则，包括便携配置和 `DARKEYE_DATA_DIR`。多库环境建议每次传入 `--data-dir`，指向包含 `settings.ini` 的数据目录。公共库默认位于 `public/public.db`，可由该目录的配置覆盖。目录、文件或结构不符合要求时退出，不初始化、不升级。

CLI 继承当前操作系统账户的文件权限。原 MCP 只读授权不再约束 CLI。自动化工具只需查询时，应限制其文件写入权限。删除确认参数只防误操作。查询使用只读连接，默认省略详情和作品样本。

## 作品与人物

```sh
darkeye-cli work list --limit 20 --offset 0
darkeye-cli work search ABC-123
darkeye-cli work get 100
darkeye-cli work update 100 --title "新标题" --runtime 95 --dry-run
darkeye-cli person list --kind actor
darkeye-cli person search 山田
darkeye-cli person get 7 --kind actress
darkeye-cli person update 7 --kind actress --name "新名字" --birthday 1990-01-01 --dry-run
```

- `list` 和 `search` 返回 `items`、匹配总数 `total`、`limit`（默认 20，范围 1–100）和 `offset`（默认 0）。ID 为十进制字符串。用查询结果中的 ID 替换示例值。
- 作品按番号升序排列，搜索范围包括番号、多语言标题、导演和备注。已软删除的作品不可查询或修改。`work get` 的 `item` 包含标题、简介、标签、参演人物等。
- 人物可按姓名或别名搜索。省略 `--kind` 时先列出 actress，再列出 actor。两类人物的 ID 可能重复，查看或修改时必须传入查询结果中的 `--kind` 和 ID。`person get` 返回的 `item.names` 包含多语言姓名和别名，`work_count` 统计未删除的关联作品。
- `work update` 支持 `--title`、`--story`（简体中文）、`--jp-title`、`--jp-story`、`--director`、`--release-date`、`--runtime`（分钟）和 `--notes`。
- `person update` 支持 `--name`（中文主名）、`--jp-name`（日文主名）、`--birthday`、`--height`（厘米）、`--notes` 和 `--birthplace`（仅 actress）。姓名只修改已有主名行，保留别名。
- 一次可修改一个 ID 的多个字段。日期使用 YYYY-MM-DD，数字为正整数，姓名不能为空。缺少修改字段或参数不适用时返回 `INVALID_PARAMS`，记录不存在时返回 `NOT_FOUND`。

先用 `--dry-run` 核对 `before` 和 `after`，确认后将同一命令的 `--dry-run` 换成 `--confirm`。两者必须且只能选一个。预览不锁定后续写入，确认时会重新读取当前记录，在一个事务中只更新指定字段。未发生变化时 `changed` 为假，只有实际提交修改后 `applied` 才为真。操作不会自动备份。

## 标签命令

| 原调用或操作 | 新入口 |
| --- | --- |
| `tag_list` | `tag list [--details]` |
| `tag_search` | `tag search 关键词`，在根标签和别名中搜索 |
| `tag_get_context` | `tag get ID [--details] [--samples 1]`，样本上限为 5 |
| `tag_list_redirects` | `tag redirects [--root ID]` |
| 查询分类 | `tag types` |
| 修改分类 | `tag update ID --type-id ID`、`tag classify FILE [--dry-run]` |
| 新建和改名 | `tag create --name 名称`、`tag update ID --name 新名称` |
| 删除 | `tag delete ID --dry-run` 预览，再用 `--confirm` 执行 |
| 预览批量重定向 | `tag merge FILE --dry-run` |
| 逐条选择并确认 | `tag merge FILE` |

```sh
darkeye-cli --data-dir "./data" tag list --json
darkeye-cli --data-dir "./data" tag search "制服" --json
darkeye-cli --data-dir "./data" tag get 123 --details --samples 2 --json
darkeye-cli --data-dir "./data" tag create --name "新标签" --json
darkeye-cli --data-dir "./data" tag update 123 --name "新名称" --json
darkeye-cli --data-dir "./data" tag delete 123 --dry-run --json
darkeye-cli --data-dir "./data" tag delete 123 --confirm --json
```

标签和采集命令的标准输出为一个 UTF-8 JSON 对象，`--json` 可省略。成功返回 0 和 `ok: true`，失败返回非零及 `ok: false`、`code`、`message`。ID 使用十进制字符串。标签列表、重定向和搜索均返回 `items` 和 `total`。一次调用在同一个只读事务中读取全部结果。`list` 只列根标签，`redirects` 列出每条直接重定向，`--root ID` 只保留目标为该 ID 的关系。搜索按根标签去重，优先展示根名称命中，其次展示命中的别名。

改名只写名称，空名称会被拒绝。别名、语言、颜色和详情由桌面端编辑。删除预览返回 `works`、`aliases` 和 `blocked`。执行时在写事务中重新检查。受保护 ID、别名和存在关联的标签返回 `CONFLICT`。数据库忙等待超时返回 `DATABASE_BUSY`。路径或版本错误分别检查 `INVALID_PATH` 和 `INCOMPATIBLE_SCHEMA`。

## 修改标签分类

先运行 `darkeye-cli tag types` 查看分类的 `id`、`name` 和显示顺序 `order`。用 `tag list` 查根标签 ID 和当前分类。以下示例请换成实际 ID。

单条命令 `darkeye-cli tag update 101 --type-id 3` 立即修改分类，不能同时指定 `--name`。仅更新根标签的分类，保留名称、别名和详情。受保护标签和别名不能单独改分类。

批量操作使用 UTF-8 文件 `classify.json`，按目标分类分组。每批最多 100 个标签、1 MiB，ID 必须为正十进制字符串。重复标签或无效分类会使整批失败。

```json
{"classifications":[{"type_id":"3","tag_ids":["101","102"]},{"type_id":"4","tag_ids":["103"]}]}
```

```sh
darkeye-cli tag classify classify.json --dry-run
darkeye-cli tag classify classify.json
```

预览显示每个标签的新旧分类。执行时自动跳过分类未变的标签，其余逐条输入 y 选用、n 或回车跳过、q 取消整批。最后输入小写 yes，CLI 创建并校验公共库备份，再在同一事务内复核并提交所选项。成功写入返回 `backup_id` 和 `changed_count`。

## 在终端逐条确认批量重定向

将方案保存为 UTF-8 JSON 文件 `merges.json`。每项把一个或多个源标签转为同一目标的别名。ID 必须是正十进制字符串。每份文件最多 1 MiB，每批最多 100 个源标签。`reason` 可省略，最长 500 个字符。`relation` 可取 `equivalent`（默认）或 `ambiguous`。

```json
{
  "merges": [
    {"source_ids": ["101", "102"], "target_id": "100", "reason": "同一概念的不同写法"},
    {"source_ids": ["201"], "target_id": "200", "relation": "ambiguous"}
  ]
}
```

```sh
darkeye-cli --data-dir "./data" tag merge merges.json --dry-run
darkeye-cli --data-dir "./data" tag merge merges.json
```

1. 用 `--dry-run` 查看分组、别名、关联数量和警告。省略该选项进入交互模式。传入原始 `merges.json`，旧版生成的 `cli-*.json` 包装文件不能直接使用。
2. CLI 按目标及源 ID 排序，逐条显示源标签、目标、理由和影响。输入 `y` 选用，`n` 或回车跳过，`q` 取消整批。多对一方案中的每个源标签可独立选择。
3. 核对最终清单和警告，输入小写 `yes` 后 CLI 校验备份并在同一事务中写入。其他输入、输入流结束或全部跳过均取消写入。提示写入标准错误，标准输出仅返回 JSON。成功时保留 `operation_id`。

## 桌面端并发编辑

桌面端激活时和每隔 5 秒检查公共库同一连接的 `PRAGMA data_version`。发现外部提交后刷新标签数据。保存或删除单个标签前，在写事务中重新核对原记录、别名和作品关联。冲突时保留草稿，先复制需保留的内容再重新加载。

归并需人工确认，并校验数据库身份、快照和备份。为兼容旧记录，保留数据目录下的 `mcp/tag-merge-operations` 和原锁定标签配置。不要移动或清空日志目录。

## 共享采集队列

先退出旧版桌面程序，再用新版桌面端打开目标数据目录一次。桌面端负责将公库升级到 v4、私库升级到 v3。私库仍为 v2 时，采集命令返回 `QUEUE_NOT_READY`。确认桌面端已配置可用的采集服务。AI 可以直接调用以下命令，每次调用输出 JSON 后退出。

```sh
darkeye-cli crawl add ABC-123 --json
darkeye-cli crawl add DEF-456 --fields jp_title,cover --preview --json
darkeye-cli crawl list --json
darkeye-cli crawl status <task-id> --json
darkeye-cli crawl cancel <task-id> --json
```

- `add` 返回 `task_id` 和当前状态。提交成功只表示任务已存入私有库。自动化应保存 ID 并调用 `status` 查询结果。相同规范化番号、字段和预览方式的未完成任务复用 ID，范围或预览方式不同返回 `CONFLICT`。
- 省略 `--fields` 采集全部字段。可选字段为 `cover,fanart,jp_title,cn_title,jp_story,cn_story,director,release_date,runtime,actor,actress,tag,maker,label,series,hidden_info`。加上 `--preview` 后，桌面端会在写入前请求确认，拒绝后转为待复核。
- `list` 分别返回未完成任务 `pending` 和近期终态 `finished`。`pending` 包含全部未完成任务，`finished` 按更新时间从新到旧最多返回 50 条，`finished_limit` 返回该上限。私有库只保留最近 500 条终态记录，找不到 ID 时返回 `UNKNOWN_TASK`。
- `queued` 表示排队，`running` 表示已领取，`retry` 等待重试，`review` 需要人工复核。终态为 `succeeded`、`failed` 和 `cancelled`。仅从未领取的排队任务允许 CLI 取消。

### 执行和恢复

只有桌面端执行采集。运行时约每 2 秒检查队列变化，按顺序在短事务内领取任务，网络请求间隔仍为 12～18 秒。CLI 提交不会解除暂停。关闭桌面端后仍可提交，带未完成任务启动时需要在收件箱点击「开始队列」。没有 `crawl run` 命令。

共享任务仓储 按任务 ID 更新私有库，利用唯一索引避免并发重复提交。桌面端对同一私有库使用单执行器锁。采集持久化服务 将任务回执和作品写入同一公共库事务。中断恢复时先核对回执和封面进度，已提交的元数据不会重写，无法安全判断的任务转入待复核。

公库 v4 的 `crawl_receipt` 每个任务只记录任务 ID、作品 ID、写入时的封面路径和封面是否待补。若公库已提交而私库尚未更新，重启后可据此跳过已完成的写入。已有的回执和私库 v3 的 `crawl_queue` 数据都会在升级时保留。

桌面端升级前为各库分别创建 `*-pre-migration-*.db` 备份。旧任务导入 `crawl_queue` 和删除 `crawl_task` 在同一事务内完成，失败时回滚。已使用早期 P4 版本的私有库会在备份后删除 `crawl_task` 视图及 `crawl_task_legacy` 表，不重复导入归档任务。采集范围不明确的历史任务需要人工复核。禁止混用新旧版本管理同一队列。回退前请关闭所有写入进程，恢复配套的公共库、私有库和文件备份。
