# DarkEye MCP · P1 执行报告（Tag 归并预览、批量事务与 GUI 联动）

日期：2026-12-20
基线提交：`a1178053f404b8a5dc711dfdcf879ea1d6967d93`（P1 开始前 HEAD；其中 `6383726e` 为 P0 收尾提交，本轮另将工作区既有 P0 第二轮收尾产物提交为 `a1178053`）
平台与工具：macOS arm64、Qt 6.12.0、Apple Clang、Ninja
P1 阶段边界：只允许“预览 → GUI 真实确认 → 备份校验 → 单一 Immediate 事务原子执行”；没有 L2 自动执行、精确撤销或 MCP 自动整库恢复。所有测试只使用临时数据库。

## 1. 工作原理与实现摘要

### 1.1 业务层与单一事务（P1-01）
- 新增 `libs/database/include/database/repositories/TagMergeService.h` 与 `libs/database/src/database/repositories/TagMergeService.cpp`。
- `ReferenceRepository::redirectTag` 保留原有公开语义/错误行为，改为调用唯一核心 `redirectTagCore(database, source, target, error)`（调用方持有事务）；批量路径在同一 `Transaction(db, Mode::Immediate)` 中复用同一核心 SQL，未复制两套 SQL，不删除 tag、不重分配 tag_id。
- 校验在锁内重新执行：空列表/超 100 源/超 10,000 源关联行拒绝；同源重复、自合并、目标同时为源（A→B/B→C 循环链）、未知/非根 ID、全局坏链（orphan/self/多跳/循环）、受保护固定 ID `1/2/3`（含相关源/目标/直接别名）、参数与 relation 枚举、reason 长度 500 上限均拒绝且不写库。
- 额外引用审查：扫描 `sqlite_master` 各表 `PRAGMA foreign_key_list`，发现除 `tag` 自引用与 `work_tag_relation` 之外引用 `tag` 的表即以 `UNSUPPORTED_TAG_REFERENCE` 阻断。
- 规范化按 `(target_id, source_id)` 排序；目标已有关系优先保留，多个源重复关联按顺序保留第一条 `work_tag_id`；源标签行、别名行名称/语言/元数据保持不变，仅更新 `redirect_tag_id`；全部 `work_tag_relation`（包括 `work.is_deleted=1` 软删除作品）迁移，保持一跳扁平重定向。目标 name/type/color/detail/name_language 不变。
- 预览/执行共享计算：输出跨类型、未分类、detail 差异、别名语言冲突、ambiguous relation 警告；`requires_explicit_confirmation=true`。稳定排序的完整相关标签/直接别名/分类/`work_tag_relation` 快照分别序列化为规范 JSON 并 SHA-256；规范快照不含连接局部 `data_version`/临时触发器会改变的 `schema_version`，避免 SQLite 故障注入 trigger 本身误判计划失效。
- `DatabaseChanges::record(TagsChanged)` 只在成功路径记录，由最外层事务提交后发出一次；失败/回滚/预览/无变化不发出通知。

### 1.2 MCP 契约与一致性（P1-02）
- `libs/bridge/include/mcp/McpTools.h` 新增 `tag_merge_preview`、`tag_merge_apply`、`tag_merge_status` schema、参数校验、工具描述与 annotations；`LocalMcpHost` 端点权限按是否启用归并工具标记 `tags:merge:request`、`write_requires_gui_confirmation`，无 L2 自动写入。
- `apps/desktop/McpTagController.{h,cpp}`：
  - 预览：一致读快照（Savepoint）、最多 100 源/100 合并项、不可预测随机 `plan_id`、`plan_hash`（规范化 merges + 快照哈希 + 数据库身份）、10 分钟默认 TTL（支持 `DARKEYE_MCP_TAG_MERGE_TTL_MS` / 测试设置覆盖）、最多 64 个缓存计划与过期清理；不写 DB、不建备份、不发提交事件。响应包含每组源/目标名称、ID、语言、分类、detail 差异、别名迁移数、源关联行数、目标已有/跨源重复丢弃数、受影响 work_id 去重数量、根标签数、警告；detail 文本仍受 `allowDetails` 权限遮蔽。
  - 应用：拒绝调用方 `confirmed` 等未知参数；按 `request_id` 幂等重放；同 request_id 不同计划 `REQUEST_ID_CONFLICT`；重复 plan_id 新请求 `PLAN_ALREADY_USED`；校验当前 `m_enabled`/监听状态、会话 ID、库身份、TTL、plan_hash；必须经 `setMergeConfirmationHandler` 或 `McpTagMergeDialog` 真实批准，无 handler/无父窗口默认 `DENIED`，取消 `CANCELLED`，关闭对话框不批准；确认后再次校验权限/会话/TTL/库/计划哈希。
  - 应用前用 `Paths::publicBackupDirectory()` + `DatabaseMaintenanceService::createBackup`（已补唯一文件名后缀）创建备份，并以只读 SQLite 连接校验：文件存在/非空/非符号链接、可读、`PRAGMA integrity_check=ok`、公共标签表齐全、`user_version` 一致，并记录备份标识与 SHA-256。
  - 应用过程：`TagMergeService::executeBatch` 在外层 Immediate 锁内重读快照比对（任何源/目标/别名/同数量关系变化 → `STALE_PLAN`）；全部 SQL 成功后、commit 前调用 hook 写本地 `prepared` 日志；hook 失败或核心/提交失败整批回滚且无提交事件；commit 成功更新日志为 `committed`；后置写失败返回 `status=unknown, database_committed=true` 并设置写阻断，要求核对/备份恢复。
  - 本地操作日志：`<data>/mcp/tag-merge-operations/<operation_id>.json`，目录 `0700`、文件 `0600`（Windows 使用当前用户 ACL），`QSaveFile` 原子替换；记录 operation/request/plan id、plan hash、库身份、会话、计划摘要、merges、scope tag IDs、完整操作前/后快照（标签/别名/关联/分类）、统计、备份标识/路径/SHA-256、状态与失败码；限制单记录 32 MiB、最多 200 个终态文件、90 天保留期（不删除 prepared/unknown）。
  - 重启恢复：`loadJournal` 读取全部日志；`prepared` 仅在库身份一致且当前完整 scope 快照精确等于 `before` 或 `after` 时分别判为 `rolled_back`/`committed`；不匹配、缺快照、库身份不符、破损记录/重复 ID/未知状态标记 `unknown` 或损坏阻断，设置 `writeBlocked`，后续 apply 返回 `WRITE_BLOCKED`；状态查询不暴露完整快照、不重放写入。
  - `tag_merge_status` 支持按 `operation_id`/`request_id` 查询，校验当前库身份，跨连接/重连可查；`localTagMergeHistory()` 给 GUI 提供本地摘要。
- `apps/desktop/McpTagMergeDialog.{h,cpp}`：模态确认对话框展示精确计划哈希、当前库路径、批次 ID、影响统计、警告、逐组源→目标/语言/分类/别名/原因/detail；提供“打开标签管理页核对”、确认/取消；关闭窗口或 Esc 不批准。`MainWindow` 构造时设置 controller 确认父窗口；`Application` 仍走同一 controller。
- 设置页说明更新为 P1 权限边界（只读工具 + 每次 GUI 确认的归并工具）。

### 1.3 GUI 刷新与编辑冲突（P1-04）
- `TagManagementWidget`：
  - 增加表单基线/脏检查；外部 `TagsChanged` 刷新时把旧 source 选中 ID 解析为 target；
  - 清洁表单自动载入最新别名/分类/字段；dirty 表单若当前标签被合并/变更进入显式冲突状态：不覆盖草稿、禁用保存、显示“重新加载最新数据”按钮；点击后载入目标最新数据，之后保存不会因旧 alias 集删除刚合并的别名；批选颜色场景不被误判冲突，未受影响草稿保留；
  - 新增 `hasEditConflict()`、`conflictTargetId()`、`reloadConflictedTag()` 供测试/调用。
- `WorkRepository`：写 `work_tag_relation` 前统一解析旧别名 ID 到根标签并去重，未知/循环/过深拒绝，避免写入指向 alias 的关联；`WorkRepository` 搜索别名逻辑保持通过。
- 作品编辑器 `refreshAssociations` 已有当前/已加载 ID 解析复用，保留未保存标题草稿；过滤器 `refreshOptions` 解析已选/路线标签；`PageRegistry` tag 路线与 `ShelfPage` 刷新已由既有 `DatabaseChanges::committed → DataChangeNotifier` 路径联动，未新增重复广播或无条件整图重建（Graph 不依赖 Tag，测试确认不重建）。
- 抓取导入 `CrawlerPersistenceService::resolveTagNames` 使用 `listTags` 的根+直接别名，新导入旧名称解析到目标根；未更改默认初始化、导入规则、手工排序/颜色行为。

## 2. 测试与亲跑结果（macOS arm64）

### 构建命令
- Debug：`cmake --build build/macos-arm64-debug-tests --parallel 4 --target Darkeye darkeye-mcp darkeye_database_tests darkeye_services_tests darkeye_local_api_tests darkeye_mcp_tag_query_tests darkeye_mcp_ipc_tests darkeye_mcp_stdio_tests darkeye_mcp_tag_merge_tests darkeye_ui_smoke_tests darkeye_workspace_tests` —— 成功。
- Release：`cmake --build build/macos-arm64-release-tests --parallel 4 --target darkeye_mcp_tag_merge_tests darkeye_services_tests darkeye_mcp_stdio_tests darkeye_mcp_ipc_tests darkeye_mcp_tag_query_tests darkeye_local_api_tests darkeye_database_tests` —— 成功（含 `darkeye-mcp`、`darkeye_desktop_ui`）。

### Debug `ctest`（全部亲跑通过）
`ctest --test-dir build/macos-arm64-debug-tests -R 'public_repository|crawler_persistence|database_backup|local_api|mcp_tag_query|mcp_ipc|mcp_stdio|mcp_tag_merge|darkeye_database_backup_tests' --output-on-failure`：**8/8 通过**
- `darkeye_database_backup_tests`
- `darkeye_crawler_persistence_tests`（含 `matchesAliasesAndMultilingualNames`）
- `darkeye_public_repository_tests`（含原有 `managesTagTypesAliasesAndRedirectsAtomically`、`displaysTagNamesByLanguageAfterRedirect` 及新增 P1 三组用例）
- `darkeye_local_api_tests`
- `darkeye_mcp_tag_query_tests`
- `darkeye_mcp_ipc_tests`
- `darkeye_mcp_stdio_tests`（更新工具列表为 6 个：3 只读 + preview/status 只读 + apply `readOnlyHint=false,destructiveHint=true`）
- `darkeye_mcp_tag_merge_tests`（新增，5 个用例）

### Release `ctest`（全部亲跑通过）
`ctest --test-dir build/macos-arm64-release-tests -R 'public_repository|mcp_tag_merge|mcp_stdio|mcp_ipc|mcp_tag_query|database_backup|local_api' --output-on-failure`：**7/7 通过**。

### 原生 macOS Cocoa 定向 UI smoke（亲跑通过）
命令：`./build/macos-arm64-debug-tests/tests/darkeye_ui_smoke_tests mcpTagMergeRefreshesTagManagementAndPreservesDrafts tagManagementSwitchesBetweenEditingAndBatchColor openWorkEditorKeepsMergedAssociations workspaceChangesRefreshAllShelvesAndGraph backgroundChangesRefreshOpenPages tagManagementWorkspaceRestoresDockedPanels`
结果：**6 个槽 + init/cleanup 全通过**（3.0s，实际 Metal/QRhi 初始化输出）。新增 `mcpTagMergeRefreshesTagManagementAndPreservesDrafts` 通过实际 `McpTagController` + `LocalMcpClient` 入口完成预览/确认/应用，验证：
- Tag 管理延迟打开后读到最新别名；
- 清洁目标表单外部合并后 alias 更新；
- dirty 表单冲突保留草稿、禁保存、重新加载后恢复并保存保留新别名；
- 作品编辑器保留未保存标题并保存到新根标签；
- 过滤器选中旧源解析到目标、`tag/<旧源>` 书架路线仍显示作品、提交一次广播联动。

### 新增自动测试覆盖点
- `PublicRepositoryTest::mergesTagsInSingleAtomicBatchWithPreviewParity`：A/B/C→D，别名+语言、跨类型/未分类/detail/语言冲突警告、重叠/软删除作品、9 源行/2 目标已有丢弃/3 跨源丢弃/4 迁移/3 别名/D 字段不变、最终关系主键集合、一跳重定向、FK check、预览计数=执行计数、提交信号 1 次。
- `PublicRepositoryTest::rollsBackTagBatchOnFaultInjectionAndBusyDatabase`：SQLite trigger 在第二个源更新 `RAISE(ABORT)` → 全表 tag/relation 逐行一致、QSignalSpy=0、错误含注入信息；移除 trigger 重试成功、commits=1；第二连接 `BEGIN IMMEDIATE` 锁住 → `SQL_BUSY` 全表一致无信号，解锁后成功。
- `PublicRepositoryTest::rejectsInvalidTagMergesWithoutWrites`：空/自合并/未知/重复源/目标也是源/受保护 ID/relation/reason 超长/101 源/10,001 关联行/已有坏链/额外 FK 表/源字段变化 `STALE_PLAN` 全部拒绝且状态与基线一致。
- `McpTagMergeTest::previewsAppliesReplaysAndPersistsJournalAndBackup`：真实 Local IPC 预览/应用、确认一次、备份唯一可验、日志 0700/0600 与 prepared→committed、状态按 op/request 查询、新连接重放、同请求改计划冲突、已用计划拒绝、`confirmed=true` 拒绝、controller 重启后凭 journal 重放旧状态且无新写入/备份/确认。
- `McpTagMergeTest::rejectsInvalidStaleDeniedCancelledExpiredAndCrossSession`：无 handler 默认 DENIED、取消 CANCELLED、TTL 过期 PLAN_EXPIRED、rotateToken 后跨 session PLAN_SESSION_MISMATCH、源/目标/别名/同数量关系变化均 STALE_PLAN 无写入、超限 LIMIT_EXCEEDED、受保护/未知/缺失状态查询。
- `McpTagMergeTest::failsClosedOnBackupAndJournalWriteFailures`：备份目录失败 BACKUP_FAILED 不改库；journal hook 写失败 JOURNAL_WRITE_FAILED 回滚无提交信号且备份已生成保留。
- `McpTagMergeTest::recoversPreparedJournalAndBlocksUnknownOrCorrupt`：手工恢复前/后模板快照；重启 `prepared` 匹配 before→rolled_back、匹配 after→committed、都不匹配→unknown 并 `WRITE_BLOCKED`/状态 `requires_review`；损坏 journal→阻断且原因含“破损”。
- `McpTagMergeTest::concurrentApplyWhileConfirmingFailsSafelyWithoutDoubleWrite`：确认期间第二个并发 apply 得可重试 `BUSY`，无第二次备份/日志/提交；重试因快照变化 `STALE_PLAN`，无双写。
- `McpTagMergeTest::simulatesPostCommitJournalFailureAndRecovers`：通过测试注入开关让 commit 后的日志后置写失败一次，验证返回 `status=unknown` + `database_committed=true` + 写阻断、数据库已提交、磁盘仍为 `prepared`、后续 apply 被 `WRITE_BLOCKED`；重启后 prepared 与 after 快照匹配自动恢复为 `committed` 且不重放写入。
- `MainWindowSmokeTest::mcpTagMergeRefreshesTagManagementAndPreservesDrafts`：上述真实 MCP + 业务入口 GUI 联动。
- `MainWindowSmokeTest::mcpTagMergeDialogRequiresExplicitConfirmation`：直接实例化真实 `McpTagMergeDialog`，验证计划哈希/库路径/源目标明细展示、确认/取消按钮均非默认按钮、取消与关闭窗口不批准、点击确认才返回 Accepted。

### 故障注入证据
- Debug `darkeye_public_repository_tests` 中 `rollsBackTagBatchOnFaultInjectionAndBusyDatabase` 亲跑通过：trigger 注入失败时错误码 `SQL_ERROR`、消息包含 `injected second source failure`、`QSignalSpy=0`、失败前后 tag/relation dump 相等；删除 trigger 后同计划成功且提交信号 1。
- 并发锁注入：第二连接持 `BEGIN IMMEDIATE`，第一批 50ms busy_timeout 后返回 `SQL_BUSY`、全表一致、提交信号不变；`ROLLBACK` 后重试成功。

## 3. 改动清单

后续收尾增量（基于用户提交 `7c2f5c2a` 后工作区）：
- `McpTagController` 增加测试用 post-commit 日志失败注入开关；`McpTagMergeTest` 新增后置写失败/重启恢复用例；`MainWindowSmokeTest` 新增真实确认对话框交互用例；补跑 Release/UI smoke 与全组结果记录。

修改：
- `apps/desktop/CMakeLists.txt`、`apps/desktop/MainWindow.cpp`
- `apps/desktop/McpTagController.h`、`apps/desktop/McpTagController.cpp`
- `libs/bridge/include/mcp/McpTools.h`、`libs/bridge/src/mcp/LocalMcpHost.cpp`
- `libs/database/src/database/DatabaseMaintenanceService.cpp`
- `libs/database/src/database/repositories/ReferenceRepository.cpp`
- `libs/database/src/database/repositories/WorkRepository.cpp`
- `libs/ui/pages/TagManagementWidget.h`、`libs/ui/pages/TagManagementWidget.cpp`
- `libs/ui/pages/SettingsPage.cpp`
- `tests/CMakeLists.txt`、`tests/integration/PublicRepositoryTest.cpp`、`tests/integration/McpStdioTest.cpp`、`tests/integration/McpTagMergeTest.cpp`、`tests/integration/MainWindowSmokeTest.cpp`
- `docs/mcp-tag.md`

新增：
- `apps/desktop/McpTagMergeDialog.h`、`apps/desktop/McpTagMergeDialog.cpp`
- `libs/database/include/database/repositories/TagMergeService.h`
- `libs/database/src/database/repositories/TagMergeService.cpp`
- `tests/integration/McpTagMergeTest.cpp`
- `DarkEye_MCP_Tag_P1_Results.md`

工作区原有与本次任务无关的改动（`docs/zh/CHANGELOG.md`、`libs/ui/layouts/myads/PaneWidget.{h,cpp}`、`libs/ui/layouts/myads/WorkspaceWidget.cpp`、`tests/unit/MyAdsTest.cpp`）未修改、未纳入 P1 提交。

## 4. 未验证与剩余边界

1. **Windows x64 原生**：未在 Windows/MSVC/Qt 环境构建或运行；`protectPrivatePath` 的 Windows ACL 分支为对称实现但未实机验证，Windows 命名管道 stdio/原生 UI smoke/打包未跑。
2. **正式发布签名/公证与打包验收**：本轮未重跑 `tools/package.py`、Codex CLI 真实双 GUI 或 DMG/更新包验证；此前 P0 报告已记录 macOS ad-hoc 签名及 Windows 原生缺口。
3. **UI smoke 分组结果**：后续收尾亲跑 `ctest --test-dir build/macos-arm64-debug-tests -R '^darkeye_ui_smoke_tests_'`：`darkeye_ui_smoke_tests_0`（29.6s）与 `darkeye_ui_smoke_tests_2`（15.6s）通过；`darkeye_ui_smoke_tests_1` 在 `restoredTabsDeferInitialization()` 的 `qualityTable->rowCount()` 断言失败（期望 1 实际 0，DataQuality 异步刷新时序；该组未包含本轮新增槽，单独重跑未在 120s 内完成并已终止，未定位/未修复）。相关 P1 定向 UI smoke 槽与新增真实对话框按钮测试在 Cocoa 下均通过；仍无真人手动点击截图验收。
4. **应用提交后 journal 后置写失败注入**：后续收尾新增 `setJournalPostCommitFailureForTesting(true)` 测试开关与 `simulatesPostCommitJournalFailureAndRecovers`，已确定性覆盖 commit 后日志写失败→`unknown`+`database_committed=true`+写阻断→重启按 after 快照恢复 committed；真实磁盘故障注入仍未做。
5. **并发确认**：同一 GUI 线程在确认弹窗期间重入的第二个 apply 仍返回可重试 `BUSY`（已测试确认期间 BUSY、无第二次写入、重试 STALE_PLAN），而非排队后自动串联执行；普通并发请求由既有单工具 FIFO 串行处理。
6. **P1 明确不包含**：L2 无人值守自动执行、精确逆向恢复、MCP 自动整库 restore；仍等待 P2 完成恢复能力后再开放。
