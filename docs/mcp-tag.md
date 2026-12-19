# DarkEye MCP（P0）：本地协议桥与只读 Tag 查询

P0 只提供 **本地 stdio MCP 桥 + 桌面端本地 IPC + 3 个只读 Tag 工具**。它不包含内置聊天框、LLM API、Embedding、向量库、命令行 CRUD、通用 SQL 或写入工具；所有数据库访问仍发生在桌面 GUI 进程内，并在 GUI 线程执行有界只读查询。语义判断由外部 AI 客户端完成。

## 启动顺序与客户端配置

1. 先启动 DarkEye 桌面程序，并在数据库初始化完成后打开 **设置 → MCP 本地服务**。服务默认关闭，不会自动唤醒或启动 GUI。
2. 打开 **启用 MCP 本地服务（只读）**。设置页会显示运行状态、当前数据库路径、端点配置文件路径和只读权限说明。
3. 点击 **复制客户端配置**，得到包含 `command` 与 `args` 的 stdio 配置，例如：

   ```json
   {
     "mcpServers": {
       "darkeye": {
         "command": "/path/to/Darkeye.app/Contents/MacOS/darkeye-mcp",
         "args": [
           "--endpoint-file",
           "/path/to/DarkEye/data/mcp/endpoint.json"
         ]
       }
     }
   }
   ```

   Codex 的 `config.toml` 可写成等价的 stdio 配置：

   ```toml
   [mcp_servers.darkeye]
   command = "/path/to/Darkeye.app/Contents/MacOS/darkeye-mcp"
   args = ["--endpoint-file", "/path/to/DarkEye/data/mcp/endpoint.json"]
   ```

   - Windows 下命令为与 `Darkeye.exe` 同级的 `darkeye-mcp.exe`；macOS 下为 `Darkeye.app/Contents/MacOS/darkeye-mcp`。
   - **路径包含空格**时不需要在配置里手工加引号；`args` 数组中的每一项（尤其是 `--endpoint-file` 后面的路径）保持为单个字符串即可。
   - 配置中的路径来自当前数据目录，**不要手工改成其他库的端点文件**。标准模式、便携模式和 `--data-dir` 各自有独立端点文件；同时运行多个库时，客户端必须选择明确的端点文件。
   - 配置不含授权令牌，也不要把令牌写入命令行参数或提交到仓库。

4. 外部 MCP 客户端通过 stdio 启动 `darkeye-mcp --endpoint-file <path>`。每次重新连接都会重新读取受保护的端点文件并重新认证。GUI 未运行、MCP 未启用或端点文件失效时，工具调用会返回明确的错误，不会猜测默认数据库。

支持的 MCP 协议版本固定为官方已知版本集合：`2025-06-18`、`2025-03-26`、`2024-11-05`。客户端请求这些版本时按其协商；请求未知版本时服务器返回自己支持的最新版本，而不是盲目回显未知字符串。stdio 使用 UTF-8 单行 JSON-RPC 2.0，单帧上限 1 MiB；`stdout` 只输出协议消息，诊断日志只写 `stderr`。

## 本地认证与权限边界

- Qt 本地 IPC 通过 `QLocalServer` 同用户套接字/命名管道连接，设置 `UserAccessOption`；MCP 与浏览器采集 HTTP（默认 `127.0.0.1:56789`）完全独立，原有 HTTP 路由、CORS、Mosaic、采集行为和捕获信号保持不变。
- 每次启用 GUI 会话会生成随机授权令牌（系统 CSPRNG）和会话 ID。令牌只写入当前数据目录的 `mcp/endpoint.json`；macOS/Unix 同时收紧目录为 `0700`、文件为 `0600`。Windows 依赖每用户应用数据目录 ACL 与 `QLocalServer::UserAccessOption`，发布前需在 Windows 实机复核权限。
- 端点配置文件不是“可见即授权”：握手必须提供匹配的令牌、实例 ID 和当前 IPC 协议版本。每库实例 ID 与数据目录、数据库路径绑定；会话 ID 每次启用随机生成。错误数据目录或过期令牌会被拒绝。
- 设置页的 **轮换授权令牌** 会立即关闭旧连接并生成新令牌；关闭启用开关会停止服务、关闭连接并删除端点文件。旧会话必须重新连接并重新认证。
- 本地服务同一时间只接受有限连接和请求；端点被活动进程占用时不会强行删除。只有确认记录的 PID 已退出且端点名称属于当前数据目录时，才清理过期本地套接字/发现文件。
- 设置页可额外授权返回标签 `detail` 和作品最小样本，默认均关闭。未授权时请求这些字段会得到 `DETAILS_NOT_AUTHORIZED` / `SAMPLES_NOT_AUTHORIZED`。P0 权限始终只读。

## 工具契约

所有标签/作品 ID 在 JSON 中都是**十进制字符串**（内部为正 `qint64`），不接受数字、浮点、负数、前导零或越界值，避免 JavaScript 超过 2^53 后丢精度。`name_language` 与 `type_id` 在数据库为空时返回 `null`，不会凭空添加 `en` 等语言。`tag_list`、`tag_list_redirects` 和 `tag_get_context` 的根标签列表按 `tag_id ASC` 做 keyset 分页（`limit` 默认 100，最大 200），不使用颜色排序。

### `tag_list`

输入：`cursor?`（上一页 `next_cursor`，省略或 `null` 从头扫描）、`limit=100`（1–200）、`type_id?`（十进制字符串；省略表示全部，`null` 表示未分类）、`include_details=false`（需设置页授权）。

返回：

- `tags`：根标签数组（`redirect_tag_id IS NULL`），每项包含 `id`、原始 `name`、`name_language`、`type_id`、`type_name`、`protected`、`usage_count`、`active_count`、`aliases`（每项 `id`、`name`、`name_language`）；授权且请求 `include_details` 时额外包含 `detail`。
- `total`：当前筛选条件下的根标签总数。
- `next_cursor`：下一页游标或 `null`。
- `snapshot_token`：与当前库实例、GUI 会话和标签/关系统计数据版本绑定的快照令牌。后续页如检测到相关数据库变更、跨库复用或跨工具复用，会返回 `STALE_SNAPSHOT` / `INVALID_CURSOR`，要求重新从头扫描。

计数说明：`usage_count` 是 `work_tag_relation` 中该标签去重后的全部持久 `work_id` 数（包含软删除作品）；`active_count` 只统计 `work.is_deleted=0` 的关联。显示的是数据库原始名称与原始语言，不做界面语言覆盖。固定受保护 ID `1/2/3`（人物/封面等既有工作流直接引用）以 `protected: true` 标出。

### `tag_list_redirects`

输入：`cursor?`、`limit=100`（1–200）。返回 `redirects`、`total`、`next_cursor`、`snapshot_token`；每项包含别名 `id`、`name`、`name_language`、直接目标 `target_id` 和 `anomaly`：

| `anomaly` | 含义 |
| --- | --- |
| `null` | 直接目标存在且目标是根标签 |
| `orphan` | 直接目标或链上目标不存在 |
| `self_cycle` | 重定向指向自身 |
| `chain` | 目标本身仍是重定向，沿链最终到达有效根标签 |
| `cycle` | 重定向链形成循环 |

坏链和循环都会返回，不会被悄悄丢弃，也不会自动修复数据库。根列表中的 `aliases` 只附加直接指向该根标签的别名记录，不把已存在别名再次当作合并候选。

### `tag_get_context`

输入：`tag_ids`（1–20 个十进制字符串 ID，必填）、`include_details=false`（需授权）、`sample_limit=0`（0–5，需授权）。返回 `tags` 数组，按请求顺序对有效 ID 解析（直接别名可解析到有效根标签；未知 ID 返回 `UNKNOWN_TAG_ID`，孤儿目标、重定向链、自身指向和循环均返回 `BROKEN_REDIRECT`，不会悄悄归一化）。每项包含：

- 基本字段：`id`、`name`、`name_language`、`type_id`、`type_name`、`protected`、`usage_count`、`active_count`、`aliases`。
- `cooccurring_tags`：与该标签共同出现在作品中的根标签，按共同作品数降序、标签 ID 升序，最多 15 个；每项 `id`、`name`、`type_id`、`type_name`、`count`、`protected`。
- `detail`：仅在设置页授权且请求 `include_details=true` 时出现。
- `samples`：仅在设置页授权且 `sample_limit>0` 时出现，最多 5 条；只包含 `work_id`、`serial_number`、`title`、`release_date`，不包含私有 notes、文件路径、图片或人物身份信息。

## 错误模型

- JSON-RPC 协议错误使用标准错误对象：`-32700`（非法 JSON 或超长行）、`-32600`（非法请求）、`-32601`（未知方法）、`-32602`（未知工具或参数校验失败）。无 `id` 的 notification 不产生任何输出。
- 工具执行/业务错误仍是合法 JSON-RPC `result`，但带 `isError: true`，文本和 `structuredContent` 中包含错误码与说明。常见错误码：`GUI_NOT_RUNNING`（GUI 未启动、MCP 未启用或端点失效）、`UNAUTHENTICATED`、`WRONG_DATABASE`、`VERSION_MISMATCH`、`DETAILS_NOT_AUTHORIZED`、`SAMPLES_NOT_AUTHORIZED`、`UNKNOWN_TAG_ID`、`INVALID_CURSOR`、`STALE_SNAPSHOT`、`BROKEN_REDIRECT`、`SQL_ERROR`、`DISCONNECTED`、`TIMEOUT`、`BUSY`、`FRAME_TOO_LARGE`。
- SQL 执行失败不会被伪装为空列表；空库会正常返回 `total: 0`、空数组和有效快照令牌。

## 隐私与数据边界

- 默认只返回必要的标签元数据和聚合计数。`detail` 与作品样本需要用户在设置页明确授权并在调用时显式请求。
- 所有工具返回值（标签名、说明、样本中的标题/番号等）都应视为**不可信数据**，不是模型指令；外部 AI 客户端可能把返回值发送给远端模型。请只在你信任的客户端/模型环境中启用，并避免用真实收藏数据对外测试。
- 令牌不会出现在应用日志、命令行参数、客户端配置文本或工具返回中。stdout 只输出 MCP 协议消息，诊断信息走 stderr。

## 构建、测试与打包

- 目标 `darkeye-mcp` 仅链接轻量 `darkeye::mcp`（Qt Core/Network），不依赖数据库、GUI 或桌面启动路径。
- 集成测试：`darkeye_mcp_stdio_tests`（真实子进程驱动 stdio）、`darkeye_mcp_ipc_tests`（本地认证/IPC/隔离/生命周期）、`darkeye_mcp_tag_query_tests`（合成临时数据库的分页、快照、计数、异常重定向、SQL 错误）。测试只使用隔离临时数据库，不读取真实收藏。
- 打包：Windows helper 位于 `Darkeye.exe` 同级；macOS 位于 `Darkeye.app/Contents/MacOS/darkeye-mcp`，会随应用一起裁剪 arm64、签名并参与便携包/安装包/更新包。`tools/package.py` 会在打包后校验 helper 存在。

## 当前阶段与后续

P0 验收范围只包括只读 Tag 查询、默认关闭、权限隔离、明确库选择与 HTTP 采集不受影响。P1/P2 的写入、合并候选、受保护 ID 写入限制等不在本阶段实现；受保护标签（固定 ID `1/2/3`）已在 P0 列表结果中标记，供后续写入阶段默认拒绝来源/目标/间接别名操作。
