# DarkEye MCP Tag P0 · 收尾执行报告

日期：2026-12-19
基线：`c0683767e632e2d7a992d3a226e4f3cc3c1bf4fa`（`feat: add P0 local MCP tag read-only bridge`）

本报告只记录本轮 F01–F07 收尾修改与当前平台实际验证；不把静态检查或合成辅助运行写成原生桌面/双平台/真实 Codex 验收。工作区原有无关改动（`docs/zh/CHANGELOG.md`、`libs/ui/layouts/myads/PaneWidget.{h,cpp}`、`libs/ui/layouts/myads/WorkspaceWidget.cpp`、`tests/unit/MyAdsTest.cpp`）未修改。

## 完成项

### TAG-F01｜分页快照感知真实业务变更与大 64 位 ID

- `TagQueryRepository.cpp` 的版本哈希改为按查询返回字段计算：
  - `tag_list` 按规范化筛选扫描相关根标签/直接别名元数据、根类型名称、以及逐标签 `usage_count` / `active_count`（`GROUP BY tag_id` + `COUNT(DISTINCT ...)`）。
  - `tag_list_redirects` 只扫描 `tag_id/redirect_tag_id` 目标映射和重定向别名元数据，不再为分页判定扫描工作关联。
  - 移除对 ID 的整数 `SUM`，改用计数哈希；合法大 ID `4611686018427387905` 正常按十进制字符串返回与计数，不再触发 SQLite 整数溢出。
- 逐标签 `active_count` 变化（即使全库总量相同）会使后续页返回 `STALE_SNAPSHOT`；没有变化的同一筛选连续翻页保持不重不漏。
- `getContext` 的标签查找把 `next()` 错误与真正无记录分开，SQL 错误仍为 `SQL_FAILURE` 并返回 `SQL_ERROR`。
- 测试新增：回收站状态交换导致逐标签 active 1/0→0/1 仍 stale；大 ID 列表与上下文计数/样本；大合成库（500 标签 / 3000 作品 / 9000 关系）调试构建全量 3 页扫描实测 `totalMs=112`，本地 Host 正常停服 `stopMs=0`。

### TAG-F02｜作品样本上限按一次工具调用共享

- `getContext` 维护调用级 `sampleRemaining = sampleLimit`；按请求/解析后的标签顺序稳定分配，每个标签只查询剩余额度，总额度耗尽后不再查询样本，但该标签的计数、类型、别名、共现标签仍完整返回。
- 样本 SQL 使用 `SELECT DISTINCT w.work_id, ...`，在 `LIMIT` 前按 `work_id` 去重。
- 设置页文案、`McpTools` schema/描述与 `docs/mcp-tag.md` 统一为“**一次调用所有标签合计最多 5 条**”。
- 测试新增：2 标签各 5 部作品，`sample_limit=0/1/5` 合计样本数严格为 0/1/5，且第二标签元数据/计数/别名不缺项。

### TAG-F03｜原生受保护端点发现配置与失败关闭

- `LocalMcpHost.cpp` 移除无返回值权限设置：
  - macOS/Unix：对 `mcp` 目录 `0700`、套接字/端点文件 `0600` 执行 `chmod` 后 `stat` 核验类型、UID 与权限位；拒绝符号链接；创建目录、提交文件前后都核验；失败即停止服务、移除端点文件并不发布可用端点。
  - Windows：新增原生 DACL 处理（Advapi32），用当前进程用户 SID 生成仅当前用户允许的受保护 DACL（目录 ACE 可继承，文件显式设置），核验 owner、`SE_DACL_PROTECTED` 与所有 ACE SID；拒绝符号链接/重解析点；端点目录或文件保护/写入/核验失败同样停止服务。
- `McpLocalHost::start` 提前拒绝 `mcp` 目录或 `endpoint.json` 为符号链接；Unix 本地套接字也做权限核验。
- 测试新增/加强：POSIX 检查端点文件精确 `0600`、目录精确 `0700`；`mcp` 目录为符号链接和 `endpoint.json` 为符号链接两种场景均启动失败、服务不监听、不创建/不覆盖目标文件。
- **未验证**：Windows 原生构建、实机 DACL/命名管道权限与标准/便携/自选路径验收；本机为 macOS，仅编译路径外实现，不能声称 Windows 已运行。

### TAG-F04｜授权撤回/停用落盘失败区分与重试

- `McpTagController` 引入可注入 `McpSettingsWriter` 与 `persistCurrent`：
  - 启停、撤回/授予 `detail`/样本权限先立即改变当前会话运行状态，再单独尝试持久化；返回结果反映持久化是否成功，并保存 `persistenceError()`。
  - 落盘失败时立即生效不变（特别是停用/撤回权限仍立即关闭端点或撤回当前会话权限），同时 `persistenceError()` 明确给出失败原因；`retryPersist()` 重试写入当前运行态并可恢复清除错误。
  - 启动读取配置失败（非普通文件/不可读/状态错误）采用保守默认：停用、`detail`/样本均关闭，并保留明确读取错误。
- 设置页 `McpSettingsPage` 新增持久化状态提示 `mcpPersistStatus` 与 `mcpRetryPersist` “重试保存设置”按钮；启停/权限操作失败时不再把开关错误回滚成“已保存”，而是同步当前会话实际状态并提示未落盘、允许重试。
- 测试新增：注入模拟 `AccessError` 的 writer 覆盖启用、授予、撤回、停用四类失败，验证本会话立即生效、读取旧配置仍为旧值、重试后重开得到新值；另测设置路径不可读时保守默认。

### TAG-F05｜分类筛选与游标绑定（P1）

- 快照令牌新增规范化筛选字段 `f`：`all` / `null` / `id:<type_id>`；游标引用该令牌，续页时若 `type_id` 未指定/显式 null/具体分类发生变化，返回新增 `TagQueryError::FilterMismatch`，对外工具错误码 `FILTER_MISMATCH` 与明确重新查询提示。
- 同筛选续页可缩小 `limit`；未指定、显式 null、具体分类三组用例分别验证正常遍历与变更筛选拒绝，未引入排序重写。
- 测试新增：不同分类/交错 ID、显式 null 与未指定筛选变更均返回 `FILTER_MISMATCH` 且不返回残缺结果；同筛选缩小 limit 正常续页。

### TAG-F06｜超大响应保留请求 ID 与可重试错误（P1）

- `LocalMcpHost::handleRequest` 写帧前检查响应 JSON 大小；超过 1 MiB 时替换为小型 `type:"response"`、原 `id`、`ok:false`、`error.code:"RESPONSE_TOO_LARGE"` 和减小 limit/关闭 detail 的重试提示，不放宽帧上限或 ID 校验。
- 测试新增：原始 IPC 请求 ID `"big-req-7"` 与数字 ID 同一连接先大后小均正确对应，`RESPONSE_TOO_LARGE` 后小请求成功；真实 `darkeye-mcp` 子进程下大 `detail` 请求返回原 ID、`isError:true`、`RESPONSE_TOO_LARGE`，随后小页 `tag_list` 成功。

### TAG-F07｜取消、EOF 与正常停服（P1）

- `LocalMcpClient` 的认证/读写/等待循环支持取消标志（100ms 粒度轮询，取消返回 `CANCELLED`），调用保持 10 秒明确总时限。
- `StdioMcpServer` 将工具调用移到可取消 worker，主线程事件循环保持响应：
  - 显式处理 `notifications/cancelled`（匹配当前 `requestId` 时设置取消标志、作废当前序列、不发送旧响应；后续重试正常开始）；普通无 ID notification 仍不响应。
  - 请求/EOF 改为自定义事件，EOF 使用 `Qt::HighEventPriority` 优先清理；退出时取消并回收 worker，忽略未开始队列与过时结果。
- 测试新增：真实子进程慢查询→取消→正常重试通过，旧 `slow-1` 结果未回填，回调次数=2；GUI Host 正常停服后下一调用明确 `GUI_NOT_RUNNING`；慢查询期间 EOF + 50 条积压请求，退出实测 `exitMs=108`（断言 <700ms），无 `slow-eof` 响应，退出码 0。

## 实际验证（macOS arm64 / Qt 6.12.0 Debug 测试预设）

- `cmake --build --preset macos-arm64-debug-tests --parallel 4`：成功（含 `Darkeye`、`darkeye-mcp` 和全部测试目标）。
- `ctest --test-dir build/macos-arm64-debug-tests --output-on-failure -R 'mcp|local_api|public_repository|darkeye_architecture_tests'`：**6/6 通过**：
  - `darkeye_architecture_tests`
  - `darkeye_public_repository_tests`
  - `darkeye_local_api_tests`
  - `darkeye_mcp_tag_query_tests`（含新增 F01/F02/F05/大库用例）
  - `darkeye_mcp_ipc_tests`（含新增 F03/F04/F06 用例）
  - `darkeye_mcp_stdio_tests`（含新增 F06/F07 真实子进程用例）
- `ctest ... -R 'darkeye_startup_(first_launch|early_close)$'`：2/2 通过（GUI 正常初始化/退出回归）。
- `.venv/bin/python -m unittest discover -s tools -p 'test_packaging.py'`：15/15 通过。
- 关键实测输出：大合成库全量扫描 `totalMs=112`；Host 停服 `stopMs=0`；取消后重试 `callbackCount=2` 且旧结果未回填；慢查询期间 EOF `exitMs=108`。

## 仍未验证 / 边界

- **Windows x64**：本轮未在 Windows 原生构建/运行，F03 Windows DACL 与命名管道权限仅静态实现，需实机验证；Windows stdio 管道取消/EOF 也未原生验证。
- **F08 原生发布门禁**：未执行双桌面 GUI 独立库真机进程、未生成/解包 Arm64 Release 安装/便携/更新产物并签名验证；真实 Codex 客户端本机不存在，仍只按官方 stdio 规范与真实子进程覆盖，未标记为实机通过。
- 原采集 HTTP、Mosaic、插件协议代码未修改；原有 `darkeye_local_api_tests` 回归通过。未触碰真实收藏数据库或将其发送外部模型。
- 未新增写工具、任意 SQL/文件/命令入口，未改数据库 schema 或生产迁移。
