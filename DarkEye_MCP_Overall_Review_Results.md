# DarkEye MCP 整体审核任务执行报告

2026-12-20 · macOS arm64 · Qt 6.12.0 · Debug 与 Release 定向测试

本轮按 `DarkEye_MCP_整体审核与改进任务书.md` 执行 P0-01、P0-02、P0-03、P1-01 与 P1-02，仅修改仓库源码、测试和 `docs/mcp-tag.md`；未修改真实收藏，未提交、推送或触发 CI。工作区原有已删除的架构/清理报告文件保持未动。

## 1. P0-01 · 三档真实权限与保守升级

- 在 `libs/bridge/include/mcp/McpTools.h` 建立单一能力清单 `toolNamesForTier` / `accessTierId` / `parseAccessTier`：
  - `停用`：无工具。
  - `只读查询`：`tag_list`、`tag_list_redirects`、`tag_get_context` 及 P1-02 新增的 `tag_search`；不含任何归并/撤销工具。
  - `允许申请归并（每批仍需 GUI 确认）`：只读工具 + 预览/应用/状态/历史/撤销预览/撤销应用；两类 `apply` 的元信息明确 `readOnlyHint=false`、`destructiveHint=true`。
- `McpTagController` 持久化 `Mcp/AccessTier`；旧配置只有 `Mcp/Enabled=true`（包括旧 `ReadOnly=false`）时迁移为 `read_only`，不自动扩张为归并档位。每个数据目录/数据库独立保存档位，重启保持；设置写失败仍走已有“尚未保存/重试保存”路径。
- `LocalMcpHost` 端点文件、认证回包与 Host 服务端授权均使用同一清单：端点写入 `access_tier` / `allowed_tools` / `permissions`；只读档位直接调用归并工具得到稳定 `PERMISSION_DENIED` 和“切换档位并重新连接客户端”的下一步提示，不依赖客户端自称权限。
- helper 在进程内快照当前端点的档位与工具目录，`initialize` 指令按档位说明真实能力，`tools/list` 只返回允许项；切换档位会清空计划/授权、取消未批准异步申请、重启本地服务并生成新会话/令牌，旧会话必须显式重连。`capabilities.tools.listChanged` 保持 `false`，不会在同一会话中偷偷改变目录。
- 设置页替换为三档下拉框（`mcpAccessTier`），运行状态、当前库名称/路径、权限范围文本和工具说明与实际一致；`detail` 与作品样本仍为独立开关。
- 测试覆盖：旧配置升级→只读工具目录且无归并工具；显式升档→完整归并目录和审批提示；不同 DB 独立档位与重启恢复；降档/停用取消缓存计划且只读查询继续；异步待审核期间降档立即取消未批准批次且不写库；端点/握手/Host 服务端权限一致。

## 2. P0-02 · 只读扫描重开与超大别名分页

- `TagQueryRepository` 的 TEMP 版本层缓存现在按物理连接代次核验：复用同一 Qt 连接名重开同库或切换到另一合成库时，若 TEMP 状态表不存在或 nonce 不匹配则重新初始化；TEMP 层真正不可用时仍保留既有全量版本哈希回退，SQL 故障继续返回 `SQL_ERROR`，不伪装空列表。
- 同一 `SqliteConnection` wrapper 关闭重开后，新第一页正常；旧游标明确返回 `STALE_SNAPSHOT`，不同合成库/不同连接不串页。测试前置建立至少两个根标签确保首屏产生续页游标。
- `tag_list` 新增显式兼容参数 `alias_preview_limit`（0–50）：省略时保持旧版完整别名；设置后每根只返回按 ID 排序的前 N 个直接别名，并始终返回 `alias_count` 与 `aliases_truncated`。
- `tag_list_redirects` 新增可选 `root_id` 过滤（十进制字符串/null），游标绑定筛选值；可按根分页补取完整别名，切换根筛选返回 `FILTER_MISMATCH`，不会静默丢别名、提高 1 MiB 帧上限或默认增加作品样本。Host 超限提示也补充 `alias_preview_limit` 与 `root_id` 的下一步。
- 性能采样（Debug，合成库，200 条/页，续页 3 页，`fullStatisticsQueries=0`）：
  - 500 标签 / 9,000 关联：首屏 2 ms，最大续页 1 ms；
  - 5,000 标签 / 90,000 关联：首屏 2 ms，最大续页 2 ms；
  - 20,000 标签 / 360,000 关联：首屏 7 ms，最大续页 6 ms。
  未测百万行、长期分位数或整组 GUI 稳定性；未搬线程或改变 P0 总时限/FIFO/连接隔离语义。

## 3. P0-03 · 受监督写入闭环

- 异步人工审核：真实 GUI 中 `tag_merge_apply` 先持久化 `pending` 操作日志并立即返回 `status=pending` / `pending=true` / `operation_id`，同时打开非模态 `McpTagMergeDialog`。客户端断线后可重新连接用 `tag_merge_status` 查询；批准后才备份并执行原单事务 SQL，取消/关闭窗口/降档/停用/轮换令牌写入终态 `rejected`（`CANCELLED` / `DENIED`）且不改库。测试用宿主确认回调仍保持同步完成同一状态机。
- 失败终态与状态真实性：保留 `prepared` 单事务恢复；`pending` 重启时若数据库仍等于操作前快照则转为终态 `rejected`（`RECOVERED_PENDING`），不会停在 pending；`prepared` 前后快照双向匹配明确判定 `unknown` / `RECOVERY_AMBIGUOUS` 并阻断，不再误报 committed；失败写终态日志失败会阻断写入；状态响应补充待确认/未知的 `next_step`。
- 同路径库代次：新增 `TagMergeService::databaseFileGeneration`（POSIX dev/inode，Windows 卷序列号+文件索引）；v2 日志 `file_stamp` 包含代次。同路径替换数据库文件后重启，旧日志标为 `unknown`（`DATABASE_GENERATION_MISMATCH`）并阻止继续写入；快照语义身份仍保持路径身份以兼容既有恢复核对。
- 旧别名关系异常：`buildPlan` 在预览及 `executeBatch` 的 IMMEDIATE 锁内重跑时检测作用域内别名上的 `work_tag_relation`，以 `ALIAS_RELATION_ANOMALY` 拒绝；测试覆盖预览拒绝、预览后注入异常在锁内拒绝且无提交/无写入、修复后可正常归并。
- 保留 ACID 主事务、一次正式通知、人工备份恢复、日志权限/保留、撤销与跨库隔离等既有实现和测试。

## 4. P1-01 · 协议契约与设置易用性

- helper 按会话保存协商版本及 `initialize` / `notifications/initialized` 生命周期；`initialize` 之前请求返回 `-32600`，通知无响应。`2025-06-18` 响应保留文本与 `structuredContent`，并为 `tag_list`、`tag_list_redirects`、`tag_get_context`、`tag_search`、`tag_merge_status` 提供最小 `outputSchema`；`2025-03-26` / `2024-11-05` 保持文本回退且不输出新版本结构化字段。每个支持版本使用独立 helper 进程测试 `initialize→通知→tools/list→call→EOF`。
- 参数校验统一返回稳定子码 `INVALID_PARAMS` / `LIMIT_EXCEEDED`，不再按本地化文案分类；修复 `tag_merge_status` schema（`minLength` + `anyOf` 至少一个 ID）与 Host 校验一致；未知工具与档位未授权工具区分 `UNKNOWN_TOOL` / `PERMISSION_DENIED`。
- `tag_merge_preview` 新增显式 `include_details`：即使设置页已授权，也需每次调用显式请求才返回 `detail`；本地确认窗口仍展示用户自己的必要字段。
- 设置页新增 **复制通用 JSON**、**复制 Codex TOML**、**测试连接**；TOML/JSON 使用当前端点路径且不含令牌。测试连接通过实际 helper 子进程完成 `initialize → notifications/initialized → tools/list → tag_list(limit=1)` 往返，只读且不改库，并核对工具数与当前档位一致。
- 错误提示覆盖只读档位、过期计划、待确认、未知状态与选错库的下一步说明。

## 5. P1-02 · 受限只读 `tag_search`

- 新增 `tag_search`（只读档位可用）：输入 `query`（1–64 字符）与 `limit`（1–50），仅按根标签原名与直接别名名查找候选，每个根最多一条结果，返回根 ID、命中字段 `root_name`/`alias_name`、命中名称/别名 ID、类型、计数、`alias_count`、`truncated` 与 `candidate_only: true`。
- 不返回 `detail`、私有注释、原始路径或作品样本；明确标记候选不等于等价，下一步用 `tag_get_context` 与 `tag_merge_preview`。查询在只读事务中完成，转义 LIKE 通配符，不新增通用 SQL 或片商/厂牌写入入口。

## 6. 验证结果

执行的命令与结果（macOS arm64，Qt 6.12.0）：

```sh
cmake --build build/macos-arm64-debug-tests -j5 --target Darkeye darkeye-mcp \
  darkeye_mcp_tag_query_tests darkeye_mcp_ipc_tests darkeye_mcp_stdio_tests \
  darkeye_mcp_tag_merge_tests darkeye_ui_smoke_tests darkeye_services_tests darkeye_database_tests
ctest --test-dir build/macos-arm64-debug-tests --output-on-failure \
  -R '^darkeye_((schema|schema_snapshot|database_fixture|database_backup|crawler_persistence|public_repository|local_api|mcp_.*)_tests)$'
build/macos-arm64-debug-tests/tests/darkeye_ui_smoke_tests \
  mcpTagMergeRefreshesTagManagementAndPreservesDrafts \
  mcpTagMergeDialogRequiresExplicitConfirmation \
  mcpTagMergeAsyncDialogPendingCancelDisconnectAndDowngrade
cmake --build build/macos-arm64-release-tests -j5 --target darkeye-mcp \
  darkeye_mcp_tag_query_tests darkeye_mcp_ipc_tests darkeye_mcp_stdio_tests darkeye_mcp_tag_merge_tests
ctest --test-dir build/macos-arm64-release-tests --output-on-failure \
  -R '^darkeye_mcp_(tag_query|ipc|stdio|tag_merge)_tests$'
git diff --check
```

- 构建：Debug 目标与 Release MCP 目标成功；`git diff --check` 通过。
- Debug：schema/schema_snapshot/database_fixture/database_backup/crawler_persistence/public_repository/local_api/四组 MCP 与 fixture 准备共 **12/12 通过**。
- Release：四组 MCP 测试 **4/4 通过**。
- 原生 macOS 定向 UI smoke：`mcpTagMergeRefreshesTagManagementAndPreservesDrafts`、`mcpTagMergeDialogRequiresExplicitConfirmation` 与新增异步审核/断线/取消/降档/测试连接用例 **全部通过**。
- 新增自动测试覆盖：同连接重开/跨库代次、别名简略分页与按根 redirects、MCP 参数校验稳定码、每版本独立 helper 生命周期、结构化/文本回退、`tag_search`、旧配置只读迁移、显式升档、独立库档位与重启、预览 `include_details` 降档、异步 pending 取消/断线/批准/降档、旧别名关联预览与锁内拒绝、pending 恢复、双匹配 unknown、同路径文件代次阻断、TOML 配置不含令牌。

## 7. 未验证与边界

- 未在 Windows x64 原生环境构建或验证 ACL/命名管道/签名/安装包；Windows 文件代次分支为对称实现但未实机运行。
- 未执行正式打包、DMG/便携包/更新包安装、真实 Codex 客户端 P1 人工核对与真实收藏测试；`testConnection` 只验证当前本地 helper↔GUI 往返。此前报告中的正式安装包、真实客户端和 Windows 缺口仍不能由本轮替代。
- 未重跑整组 `darkeye_ui_smoke_tests_0/1/2` 全部槽，仅运行 MCP 相关定向槽；未新增多语言译文。
- 只读档位最终包含 P0 三个工具与 P1-02 的 `tag_search`（共 4 项），不包含任何归并/撤销/写入工具；仓库既有 P2 历史/撤销工具仍只在“允许申请归并”档位暴露。
- 日志断电持久性与 QSaveFile 与 SQLite 跨文件原子性限制仍与既有报告相同，未新增承诺。
