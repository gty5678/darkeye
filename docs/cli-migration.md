# DarkEye 标签命令行

`darkeye-cli` 在一次调用中完成一个命令，桌面端关闭时也能查询和修改标签。旧 MCP 服务、令牌、权限页和 stdio 程序已移除。使用旧客户端的自动化需要切换到下表中的命令。HTTP 服务仍由桌面端提供。

## 选库和权限

请先用桌面端初始化或升级数据库。CLI 默认沿用桌面端的路径规则，包括便携配置和 `DARKEYE_DATA_DIR`。多库环境建议每次传入 `--data-dir`，指向包含 `settings.ini` 的数据目录。公共库默认位于 `public/public.db`，可由该目录的配置覆盖。目录、文件或结构不符合要求时退出，不初始化、不升级。

CLI 继承当前操作系统账户的文件权限。原 MCP 只读授权不再约束 CLI。自动化工具只需查询时，应限制其文件写入权限。删除确认参数只防误操作。查询使用只读连接，默认省略详情和作品样本。

## 命令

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

## 后续可选工作

以下队列设计尚未启用。当前仅桌面进程执行采集，CLI 不接受 `crawl` 命令。

### 爬虫队列改造

### 当前风险

[CaptureCoordinator](../apps/desktop/CaptureCoordinator.cpp) 将私有库传给调度器，采集结果交给公共库的持久化服务。[CrawlerScheduler::saveTasks()](../libs/services/src/crawler/CrawlerScheduler.cpp) 会清空 `crawl_task`，再把内存中的未完成任务全部写回。GUI 运行时，下一次保存可能覆盖 CLI 新增的任务。

**在移除全表重写并完成兼容性验证之前，暂不开放 CLI 队列写入。** 标签 CRUD 可以先独立发布。

### 建议实施顺序

1. 在私有库增加共享任务仓储。迁移前备份，保留任务 ID、顺序、番号、采集字段、预览标志、已有结果、重试次数、封面进度和待复核原因。旧任务字段范围不明确时保留待复核状态。
2. 改为按任务 ID 插入和更新。按规范化番号检查未完成任务，完全重复的请求返回已有 ID，采集范围不同则报告冲突。用数据库约束防止并发重复提交。
3. 桌面调度器启动时恢复任务，运行中定期检查新增任务。沿用现有暂停行为和 12～18 秒请求间隔。队列发现频率与网络请求间隔分开设置。
4. 用短事务按顺序领取任务，仅当状态仍为排队中时更新为执行中，检查受影响行数。领取成功后再访问网络。CLI 首版只允许取消尚未领取的任务。
5. 公共库入库和私有库任务更新可能分别提交。崩溃恢复时先核对已写入的作品及封面进度，避免重复创建或覆盖人工修改。无法判断时转入待复核。
6. 新旧程序不得同时管理同一队列。迁移后验证旧版无法覆盖新队列，回退时关闭所有写入进程并恢复配套备份。

建议记录排队中、执行中、待复核、成功、失败、已取消等状态。保留近期终态以便 CLI 查询，完成记录与未完成队列分开展示。

```sh
darkeye-cli crawl add ABC-123 --json
darkeye-cli crawl list --json
darkeye-cli crawl status <task-id> --json
darkeye-cli crawl cancel <task-id> --json
```

提交成功只表示任务已持久化。GUI 已退出或调度暂停时，CLI 应返回排队状态。需要预览的任务必须等待用户确认。未来若增加 `crawl run`，先实现同一数据库的执行器互斥和异常退出恢复。
