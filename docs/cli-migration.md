# DarkEye 命令行

`darkeye-cli` 在一次调用中完成一个命令，桌面端关闭时也能查询和修改标签。旧 MCP 服务、令牌、权限页和 stdio 程序已移除。使用旧客户端的自动化需要切换到下表中的命令。HTTP 服务仍由桌面端提供。

## 选库和权限

请先用桌面端初始化或升级数据库。CLI 默认沿用桌面端的路径规则，包括便携配置和 `DARKEYE_DATA_DIR`。多库环境建议每次传入 `--data-dir`，指向包含 `settings.ini` 的数据目录。公共库默认位于 `public/public.db`，可由该目录的配置覆盖。目录、文件或结构不符合要求时退出，不初始化、不升级。

CLI 继承当前操作系统账户的文件权限。原 MCP 只读授权不再约束 CLI。自动化工具只需查询时，应限制其文件写入权限。删除确认参数只防误操作。查询使用只读连接，默认省略详情和作品样本。

## 标签命令

| 原调用或操作 | 新入口 |
| --- | --- |
| `tag_list` | `tag list [--limit 20] [--cursor TOKEN] [--details]` |
| `tag_search` | `tag search 关键词 [--limit 20]`，在根标签和别名中搜索 |
| `tag_get_context` | `tag get ID [--details] [--samples 1]`，样本上限为 5 |
| `tag_list_redirects` | `tag redirects [--root ID] [--limit 20] [--cursor TOKEN]` |
| 新建和改名 | `tag create --name 名称`、`tag update ID --name 新名称` |
| 删除 | `tag delete ID --dry-run` 预览，再用 `--confirm` 执行 |
| 归并预览、申请和状态 | 桌面端「设置 → 标签归并 → 预览并归并标签」 |
| 历史和撤销 | 桌面端「设置 → 标签归并 → 归并历史与撤销」 |

```sh
darkeye-cli --data-dir "./data" tag list --limit 50 --json
darkeye-cli --data-dir "./data" tag search "制服" --json
darkeye-cli --data-dir "./data" tag get 123 --details --samples 2 --json
darkeye-cli --data-dir "./data" tag create --name "新标签" --json
darkeye-cli --data-dir "./data" tag update 123 --name "新名称" --json
darkeye-cli --data-dir "./data" tag delete 123 --dry-run --json
darkeye-cli --data-dir "./data" tag delete 123 --confirm --json
```

标准输出始终为一个 UTF-8 JSON 对象，`--json` 可省略。成功返回 0 和 `ok: true`，失败返回非零及 `ok: false`、`code`、`message`。ID 使用十进制字符串。列表返回 `items`、`total` 和 `next_cursor`，游标为空表示结束。下一页应沿用同一数据库和筛选条件。收到 `STALE_SNAPSHOT` 后从第一页重新读取。搜索返回 `truncated` 表示是否截断。

改名只写名称，空名称会被拒绝。别名、类型、语言、颜色和详情由桌面端编辑。删除预览返回 `works`、`aliases` 和 `blocked`。执行时在写事务中重新检查。受保护 ID、别名和存在关联的标签返回 `CONFLICT`。数据库忙等待超时返回 `DATABASE_BUSY`。路径或版本错误分别检查 `INVALID_PATH` 和 `INCOMPATIBLE_SCHEMA`。

## 桌面端并发编辑

桌面端激活时和每隔 5 秒检查公共库同一连接的 `PRAGMA data_version`。发现外部提交后刷新标签数据。保存或删除单个标签前，在写事务中重新核对原记录、别名和作品关联。冲突时保留草稿，先复制需保留的内容再重新加载。

归并和撤销都需人工确认，并校验数据库身份、快照和备份。为兼容旧记录，保留数据目录下的 `mcp/tag-merge-operations` 和原锁定标签配置。不要移动或清空日志目录。

## P4 共享采集队列

先退出旧版桌面程序，再用新版桌面端打开目标数据目录一次。桌面端负责将公库升级到 v4、私库升级到 v3。私库仍为 v2 时，采集命令返回 `QUEUE_NOT_READY`。确认桌面端已配置可用的采集服务。AI 可以直接调用以下命令，每次调用输出 JSON 后退出。

```sh
darkeye-cli crawl add ABC-123 --json
darkeye-cli crawl add DEF-456 --fields jp_title,cover --preview --json
darkeye-cli crawl list --limit 50 --json
darkeye-cli crawl status <task-id> --json
darkeye-cli crawl cancel <task-id> --json
```

- `add` 返回 `task_id` 和当前状态。提交成功只表示任务已存入私有库。自动化应保存 ID 并调用 `status` 查询结果。相同规范化番号、字段和预览方式的未完成任务复用 ID，范围或预览方式不同返回 `CONFLICT`。
- 省略 `--fields` 采集全部字段。可选字段为 `cover,fanart,jp_title,cn_title,jp_story,cn_story,director,release_date,runtime,actor,actress,tag,maker,label,series,hidden_info`。加上 `--preview` 后，桌面端会在写入前请求确认，拒绝后转为待复核。
- `list` 分别返回未完成任务 `pending` 和近期终态 `finished`。每组默认最多 50 条，`--limit` 取值 1～500。私有库只保留最近 500 条终态记录，找不到 ID 时返回 `UNKNOWN_TASK`。
- `queued` 表示排队，`running` 表示已领取，`retry` 等待重试，`review` 需要人工复核。终态为 `succeeded`、`failed` 和 `cancelled`。仅从未领取的排队任务允许 CLI 取消。

### 执行和恢复

只有桌面端执行采集。运行时约每 2 秒检查队列变化，按顺序在短事务内领取任务，网络请求间隔仍为 12～18 秒。CLI 提交不会解除暂停。关闭桌面端后仍可提交，带未完成任务启动时需要在收件箱点击「开始队列」。没有 `crawl run` 命令。

[共享任务仓储](../libs/database/src/database/repositories/CrawlTaskRepository.cpp) 按任务 ID 更新私有库，利用唯一索引避免并发重复提交。桌面端对同一私有库使用单执行器锁。[采集持久化服务](../libs/services/src/capture/CrawlerPersistenceService.cpp) 将任务回执和作品写入同一公共库事务。中断恢复时先核对回执和封面进度，已提交的元数据不会重写，无法安全判断的任务转入待复核。

公库 v4 的 `crawl_receipt` 每个任务只记录任务 ID、作品 ID、写入时的封面路径和封面是否待补。若公库已提交而私库尚未更新，重启后可据此跳过已完成的写入。已有的回执和私库 v3 的 `crawl_queue` 数据都会在升级时保留。

桌面端升级前为各库分别创建 `*-pre-migration-*.db` 备份。旧任务导入 `crawl_queue` 和删除 `crawl_task` 在同一事务内完成，失败时回滚。已使用早期 P4 版本的私有库会在备份后删除 `crawl_task` 视图及 `crawl_task_legacy` 表，不重复导入归档任务。采集范围不明确的历史任务需要人工复核。禁止混用新旧版本管理同一队列。回退前请关闭所有写入进程，恢复配套的公共库、私有库和文件备份。
