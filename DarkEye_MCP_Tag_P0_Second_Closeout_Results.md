# DarkEye MCP Tag P0 · 第二轮收尾执行报告

日期：2026-12-19
实施基线：`6383726e51cc9a226f8939b8f6b63c1d189f57fc`（实际开始时 `git rev-parse HEAD` 与任务书一致）
平台与工具：macOS arm64、Qt 6.12.0、Apple Clang；真实 Codex CLI `0.178.0-alpha.5`（`/Applications/ChatGPT.app/Contents/Resources/codex-cli/bin/codex`）。

本报告区分亲跑、静态实现、真实客户端/产物验证与未覆盖范围。工作区原有无关改动（`docs/zh/CHANGELOG.md`、`libs/ui/layouts/myads/PaneWidget.{h,cpp}`、`libs/ui/layouts/myads/WorkspaceWidget.cpp`、`tests/unit/MyAdsTest.cpp`）未修改。

## 结论

| 项目 | 状态 | 边界 |
| --- | --- | --- |
| P0-2A 消除续页重复全量统计 | **通过（macOS arm64 Debug/Release 亲跑）** | Windows 原生未运行；跨平台 SQLite/临时触发器逻辑同一实现 |
| P0-2B 单端到端截止时间与并发兼容 | **通过（macOS arm64 亲跑，合成 Host + 打包 helper + Release 测试）** | Windows 原生 stdio 管道未运行 |
| P0-2C 原生发布验收 | **部分完成** | macOS 打包产物、两真实 GUI、真实 Codex 三工具、权限/停用/双请求/取消重试已验证；**Windows x64 原生权限/stdio/产物未验证**；正式 Developer ID 签名/公证未执行（仅有项目默认 ad-hoc 签名）；未触碰真实标准用户目录 |

**因此本轮不宣布 P0 最终封板，也不进入 P1 写入阶段**：2C 的 Windows 原生与正式发布签名证据仍缺。

## P0-2A｜续页不重复全量统计

### 实现

- `TagQueryRepository` 为每个 QSqlDatabase 连接初始化连接本地临时表与临时触发器（仅在 `temp` schema，**不修改生产数据库 schema、不增加迁移、不写主库**）：
  - `tag` 插入/删除及相关返回列更新同时递增 `tag_epoch` 与 `redirect_epoch`；
  - `tag_type` 返回名称/ID、`work_tag_relation`、`work` 的 `is_deleted`/插入/删除递增 `tag_epoch`；
  - `redirects` 版本只使用 `redirect_epoch`，不受工作关联写入影响。
- 版本由「连接随机 nonce + 对应 epoch + SQLite `PRAGMA data_version`」组成，并在读取前用 `SELECT tag_id FROM tag LIMIT 1` 固定当前延迟读事务快照；覆盖连接内原始 SQL/仓库写入和其他连接提交，不依赖 TTL、文件时间戳或全库总数。
- 快照令牌升级为 v2：记录连接版本与分页 `total`；续页校验版本后直接复用 `total`，只查询当前页标签/别名及当前页需要的计数/重定向目标闭包，不再每页遍历全部匹配标签和关联。若连接因只读/缺表等原因无法建立临时版本层，则安全回退到精确完整哈希（不静默续错）。
- 旧 v1 游标明确返回 `STALE_SNAPSHOT`（`旧版本分页游标已失效，请重新扫描`）；连接关闭重开后旧游标因 nonce 变化返回 `STALE_SNAPSHOT`。`FILTER_MISMATCH` 与缩小 limit 的同筛选续页保持原有契约。
- 新增 `TagQueryMetrics::fullStatisticsQueries` 供测试断言全量统计调用数。
- 页面查询改为 CTE 物化当前页后一次性聚合当前页标签的计数，避免每行重复扫描关联表。

### 亲跑结果

- 三档合成库（固定页长 200、连续 3 页；Debug 与 Release 均运行同一用例）：

| 标签 / 关系 | 首页 | 续页最大 | 全量统计调用数 |
| --- | ---: | ---: | ---: |
| 500 / 9,000 | 1 ms | 1 ms | 0 |
| 5,000 / 90,000 | 2 ms | 2 ms | 0 |
| 20,000 / 360,000 | 7 ms | 6 ms | 0 |

- 以上为 Debug 输出；Release 同用例输出数字一致（500/9000 1/1，5000/90000 2/2，20000/360000 7/6，`fullStatisticsQueries=0`）。
- 断言内容：每档 3 页 `total` 正确、ID 连续升序无重无漏、续页前后 `fullStatisticsQueries` 不增加。
- 正确性回归：回收站状态交换（逐标签 active 1/0→0/1）stale；别名名称变化 stale；分类名称变化 stale；关系写入不使重定向续页 stale、别名变化使重定向续页 stale；旧 v1 游标明确要求重扫；关闭重开数据库连接后旧游标 stale；大 64 位 ID `4611686018427387905` 计数/样本仍通过；既有 `SQL_ERROR`、`FILTER_MISMATCH`、软删除/去重计数、样本调用级预算测试全部通过。

## P0-2B｜单端到端截止时间与 FIFO 并发

### 实现

- `LocalMcpClient` 改为 `QDeadlineTimer`（单调时钟）贯穿连接、认证、写入、响应头与响应体读取；`authenticate`/`callTool` 保留原有便捷重载。阶段不再各自重置计时。
- `StdioMcpServer`：
  - 每次工具调用在入队时创建唯一截止点，贯穿排队和执行；默认总时限 10 秒，支持 `setToolTimeoutMs` 与测试用环境变量 `DARKEYE_MCP_TOOL_TIMEOUT_MS`（钳制 50–60000ms）。
  - 单工具执行 + 有界 FIFO：最多 4 个等待请求（另有 1 个执行中）；正常并发按入队顺序依次完成；队列满立即返回带原请求 ID 的可重试 `BUSY` 工具错误。
  - 取消活跃请求取消等待并忽略旧结果；取消排队请求从队列移除且不响应；EOF 清理队列、取消 worker 并高优先级退出。
  - 超时以原请求 ID 返回 `isError:true` + `TIMEOUT`；`RESPONSE_TOO_LARGE` 原 ID/小页重试路径保持。
- 新增/扩展 `McpStdioTest` 的 `PhaseServer` 合成 IPC Host（分别延迟认证、响应头、响应体）与队列测试。

### 亲跑结果

- 端到端期限用例：`DARKEYE_MCP_TOOL_TIMEOUT_MS=450`，认证 200ms + 响应头 200ms + 响应体 200ms（合计 600ms）。Debug 观察 `observedMs=458`、Release `observedMs=459`；以原 ID `deadline-1` 返回 `TIMEOUT`，随后同 helper 正常小请求重试成功。证明不是分阶段各自计时。
- FIFO 并发：同一 helper 连续发送两个合法请求，按 `pair-1`、`pair-2` 顺序完成且均 `isError:false`；突发 6 个请求时前 5 个（1 执行 + 4 排队）按序成功，第 6 个立即返回原 ID 的 `BUSY`，队列清空后 `queue-retry` 重试成功。
- 既有取消/EOF/停服回归：慢查询取消后无旧结果回填、回调次数 2、重试成功；慢查询期间 EOF + 50 条积压请求退出 `exitMs=108`；正常停服后明确 `GUI_NOT_RUNNING`；`RESPONSE_TOO_LARGE` 原 ID 与小页重试通过。
- 真实打包 GUI 进程 helper 上也验证了两个并发请求按序完成，以及“请求 → `notifications/cancelled` → 重试”仅返回 `retry-me` 成功结果、不回填被取消响应。

## P0-2C｜原生发布验收

### 发现并修复的真实失败

首次解包本轮生成的 macOS Release 便携包/更新包后，从 `Darkeye.app/Contents/MacOS/darkeye-mcp` 启动失败：

```
dyld: Library not loaded: @rpath/QtNetwork.framework/Versions/A/QtNetwork
Reason: no LC_RPATH's found
```

**最小修补**：`apps/mcp/CMakeLists.txt` 为 Apple helper 设置 `BUILD_RPATH` 与 `INSTALL_RPATH` 为 `@executable_path/../Frameworks`。重新构建 Release helper 并重新生成打包产物后，`otool -l` 确认 LC_RPATH 存在，便携/更新/DMG 实物均可启动。

### 已亲跑证据（macOS arm64）

1. **原生 Debug/Release 测试预设**
   - `cmake --build --preset macos-arm64-debug-tests --parallel 4`：成功。
   - `cmake --build --preset macos-arm64-release-tests --parallel 4`：成功（含 `Darkeye`、`darkeye-mcp`）。
   - Debug：`ctest -R 'mcp|local_api|public_repository|darkeye_architecture_tests|darkeye_startup_(first_launch|early_close)$'`：**8/8 通过**。
   - Release：`ctest --test-dir build/macos-arm64-release-tests -R 'mcp|local_api|public_repository'`：**5/5 通过**（`public_repository`、`local_api`、`tag_query`、`ipc`、`stdio`）。
2. **打包与产物检查**
   - `.venv/bin/python tools/package.py --skip-build --build-dir build/macos-arm64-release-tests --format both` 成功生成便携 ZIP、DMG、更新 tar.zst、latest.json。
   - 解包便携 ZIP 到含空格临时路径：helper 为 `arm64`，`codesign --verify --deep --strict` 通过；`--help` 正常；真实 helper 通过合成 IPC Host 完成 `initialize` 与 `tools/call tag_list`，返回 `PackagedTag` 且退出码 0。
   - 解包更新 `update.tar.zst`：helper 同样为 `arm64`、codesign 通过、`--help` 与协议初始化/工具列表正常；helper SHA-256 与便携包一致（`62fccdb8e41da2d3a4ae2bb2eef3df1b27f5ac3cb9e52b262e63340854ea0906`）。
   - DMG：`hdiutil verify` VALID；挂载后 `Darkeye.app/Contents/MacOS/darkeye-mcp` 存在、`arm64`、codesign 通过、`--help` 正常。
   - 更新清单 `latest.json` 的 SHA-256 与生成的更新包实测一致（`bc5b4ef6edf93ce09589fe23c9f429862236a71318ddcefd2608946dfab23d6b`）。
   - 本地打包为项目默认 **ad-hoc 签名**（`codesign --sign -`），未配置 Developer ID 公证证书；这是完整性/签名边界，不冒充正式签名。
3. **标准/便携/自选数据目录与权限**
   - 自选目录：打包 App 以 `--data-dir` 指向临时合成库，实际端点文件权限 `0600`、目录 `0700`，数据库为 `data/public/public.db`。
   - 便携目录：解包后的便携 App（`portable.ini` + `DataDirectory=data`）无参数启动，端点落在便携 `data/mcp/endpoint.json`，权限实测 `0600/0700`；将合成配置改为 `Mcp/Enabled=false` 重启后不发布端点且 GUI 正常运行。
   - 标准目录：既有 `AppPathsTest` 覆盖标准路径解析；为避免触碰本机真实标准用户数据，未在该真实标准目录启动打包 GUI；此项实际桌面验收留作未覆盖说明。
   - 设置落盘失败/重试与停用/重启覆盖见 `McpLocalIpcTest::reportsPersistenceFailuresAndSupportsRetry`（Debug/Release 通过），仍为合成设置 writer。
4. **两个真实桌面 GUI + 真实 Codex CLI**
   - 使用解包便携包的真实 `Darkeye` 可执行文件启动两个独立进程，分别以 `--data-dir` 指向含独立合成库的路径（库 A 标签 `LibraryATag`/别名 `LibraryAAlias` id 101/102；库 B `LibraryBTag`/`LibraryBAlias` id 201/202）。
   - 实测两进程端点文件与目录权限均 `0600/0700`，`instance_id` 与端点名不同。
   - 使用真实 Codex CLI（`--ignore-user-config --ephemeral --sandbox read-only -m gpt-6.3-astra --json` + `-c mcp_servers.darkeye.command/args` 注册各自打包 helper）分别调用：
     - 库 A：`tag_list`、`tag_list_redirects`、`tag_get_context` 均成功，返回 `LibraryATag` / `LibraryAAlias` → target `101` / `LibraryATag`，`contextHasSamples=false`、`contextHasDetail=false`。
     - 库 B：同样三工具均成功，返回 `LibraryBTag` / `LibraryBAlias` → target `201` / `LibraryBTag`，默认无 samples/detail。
     - 两进程 Stopping A 后 B 进程仍存活且真实 helper 调用仍返回 `LibraryBTag`；被停掉的 A helper 返回 `GUI_NOT_RUNNING`。
   - 直接打包 helper 对两库各验证双请求顺序完成；另在真实 A GUI 上验证取消通知后仅重试请求返回成功。
5. **未改动/回归**
   - 未修改 `LocalApiServer`、HTTP 路由、Mosaic、浏览器插件；`darkeye_local_api_tests` 在 Debug/Release 均通过；采集/HTTP/GUI 初始化与退出启动测试 2/2 通过。

## 未覆盖与剩余人工步骤

1. **Windows x64 原生门禁（未验证）**：在 Windows x64 + MSVC 2022 + Qt 6.12.0 环境运行 `cmake --preset windows-msvc-release-tests` / 构建测试预设；实测标准/便携/自选目录下 DACL 仅当前用户、命名管道 stdio 的取消/EOF/双请求/超时、Release 安装包与 7z 便携/更新包。
2. **正式签名/公证（未验证）**：macOS 需用 Developer ID Application 重新运行 `tools/package.py --mac-sign-identity ...` 并完成 notarytool 公证；当前只有 ad-hoc 签名与 codesign/hdiutil 完整性验证。
3. **标准数据目录打包 GUI 实机（未验证）**：本机已存在真实 `~/Library/Application Support/Darkeye`，为不触碰生产用户数据未用无 `--data-dir` 的打包 GUI 验收；应在干净测试账户或隔离标准目录环境补跑。
4. **Windows 真实 Codex/双 GUI（未验证）**：本轮真实 Codex 与双 GUI 仅在 macOS arm64 实机执行并留证。
