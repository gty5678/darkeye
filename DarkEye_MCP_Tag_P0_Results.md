# DarkEye MCP · P0 执行报告（本地协议桥与 Tag 只读查询）

日期：2026-12-19

## 0. 基线核查

- 仓库 `origin`：`git@github.com:gty5678/darkeye.git`，与任务书指定的可访问目标一致。
- 起始 `HEAD`：`cd88976e247073b122215ce0d8487d0323f6b277`，`CMakeLists.txt` 项目版本 `1.3.1`，Qt 6.12.0 桌面工程。
- 当前只执行 P0，不包含 P1/P2 写入能力、内置聊天框、LLM API、Embedding、向量库、CLI CRUD、通用 SQL 或 HTTP/SSE MCP。
- 工作区另有执行期间出现的无关改动（`docs/zh/CHANGELOG.md`、`libs/ui/layouts/myads/PaneWidget.{h,cpp}`、`libs/ui/layouts/myads/WorkspaceWidget.cpp`、`tests/unit/MyAdsTest.cpp`），本任务未修改、未回退这些文件。
- 受保护标签硬编码补查：`git grep` 仅发现 `PersonRepository.cpp:588`、`WorkRepository.cpp:561`、`WorkRepository.cpp:670` 三处固定 `tag_id IN (1,2,3)`；`TagQueryRepository` 对 1/2/3 返回 `protected: true`，未发现其他硬编码标签 ID 查询。

## 1. 完成内容

### P0-01 — MCP stdio 可执行程序与协议

新增：

- `apps/mcp/CMakeLists.txt`、`main.cpp`、`StdioMcpServer.{h,cpp}`
- `libs/bridge/include/mcp/LocalMcpClient.h`、`libs/bridge/src/mcp/LocalMcpClient.cpp`、`LocalMcpHost.{h,cpp}`、`McpTools.h`
- `apps/desktop/McpTagController.{h,cpp}`

实现：

- 控制台目标 `darkeye-mcp`（`WIN32_EXECUTABLE FALSE`、`MACOSX_BUNDLE FALSE`），只链接 `darkeye::mcp`（Qt Core/Network），不链接 DB、UI 或桌面启动路径。
- UTF-8 单行 JSON-RPC 2.0 stdio，固定兼容版本集合 `2025-06-18` / `2025-03-26` / `2024-11-05`，未知版本返回支持的最新版本而非盲目回显。
- 支持 `initialize`、`notifications/initialized`、`ping`、`tools/list`、`tools/call`；无 ID notification 不回复；协议错误与工具 `isError` 分离。
- 单行上限 1 MiB，分段写入、多帧同读、超长行丢弃并返回错误、EOF 正常退出；阻塞 stdin 读取在独立 reader 线程（POSIX `poll`；Windows 管道 `PeekNamedPipe/ReadFile` + 二进制模式）。
- `stdout` 只输出协议帧，启动/诊断信息只写 `stderr`；支持 `--endpoint-file` 或环境变量 `DARKEYE_MCP_ENDPOINT_FILE`，令牌不进入命令行或配置文本。

### P0-02 — Qt 本地 IPC + 明确授权

实现：

- `QLocalServer`（`UserAccessOption`）与 `QLocalSocket`，4 字节大端长度前缀 JSON 帧，最大 1 MiB；与浏览器 HTTP `56789` 完全独立，未修改 `LocalApiServer.cpp` 及原有 CORS/采集行为。
- 每 GUI 会话生成随机令牌（Qt 系统 CSPRNG）、每连接会话 ID、每库实例 ID（数据目录 + 数据库路径哈希）；端点发现文件固定在当前数据目录 `mcp/endpoint.json`，macOS/Unix 设置目录 `0700`、文件 `0600`。
- 握手校验 IPC 协议版本、实例 ID、令牌；拒绝未认证请求、错误会话、超大帧、错误实例；重连重新读取端点文件并重新认证。
- 设置页新增 **MCP 本地服务** 区块：启停开关（默认关闭并持久化 `Mcp/Enabled`）、运行状态、当前数据库路径、端点文件路径、权限说明、复制客户端 stdio 配置、轮换授权令牌、detail/最小样本额外授权开关（默认关闭，持久化 `Mcp/AllowDetails`/`Mcp/AllowSamples`）。
- `Application` 在 GUI 数据库打开且 schema ready 后、后台服务阶段按已保存设置启动；默认关闭；退出时先停止 MCP、关闭连接并清空回调，再销毁主窗口/运行时/控制器，最后才关闭数据库成员。`McpTagController` 数据库查询全部在 GUI 线程执行。
- 端点占用先探测是否有活动监听者并读取发现文件 PID；只有确认过期且属当前数据目录/当前用户的旧端点才清理，不无条件 `removeServer`。轮换/关闭立即断开所有旧会话并使旧令牌失效。
- 便携版/多数据目录各自使用自己的端点文件与实例 ID，不猜测默认库；两个 GUI 独立数据目录互不串库。

### P0-03 — Tag 查询契约

新增 `libs/database/include/database/repositories/TagQueryRepository.h` 与 `libs/database/src/database/repositories/TagQueryRepository.cpp`，复用既有表和 `ReferenceRepository` 读写契约而不新增别名表/重复 CRUD。

- 三个只读工具：`tag_list`、`tag_list_redirects`、`tag_get_context`，含严格 `inputSchema`、`additionalProperties: false` 和只读注解。
- ID 全部以十进制字符串输出/校验，拒绝数字、浮点、负数、前导零、越界和未知工具/参数。
- `tag_list`：按 `tag_id ASC` keyset 分页（默认 100、最大 200），`type_id` 支持省略/指定/`null` 未分类；返回 `total`、`next_cursor`、`snapshot_token`、`protected`、原始名称/语言/类型/直接别名；`detail` 需授权且请求；`usage_count` 为全部持久去重 `work_id` 数，`active_count` 为 `is_deleted=0`。
- `tag_list_redirects`：返回全部重定向别名及直接目标，显式标记 `orphan`、`self_cycle`、`chain`、`cycle`，不丢坏链、不自动修复；根列表不把别名再次作为合并候选。
- `tag_get_context`：最多 20 个 ID，返回计数、类型、别名、每标签最多 15 个共现标签；直接别名可解析到有效根标签，孤儿/链/循环返回 `BROKEN_REDIRECT`；授权且 `sample_limit>0` 时返回最多 5 条最小样本（仅 `work_id`/`serial_number`/`title`/`release_date`，不含私有 notes、路径、图片、人物身份信息）。
- 每页在短读事务内完成，不跨请求持有事务；快照令牌绑定库实例 + GUI 会话 + 标签/分类/关系统计修订哈希，后续页相关数据变化或跨库/跨工具复用返回 `STALE_SNAPSHOT`/`INVALID_CURSOR`；SQL 失败返回 `SQL_ERROR` 而非空结果；空库正常返回空页。
- 受保护标签 ID 1/2/3 在列表和上下文中标记 `protected: true`。

### P0-04 — 打包、测试、文档

- `apps/mcp` 注册到 `apps/CMakeLists.txt`；`libs/bridge/CMakeLists.txt` 拆分轻量 `darkeye::mcp` 静态目标并保留原 `darkeye::bridge`。
- `cmake/Packaging.cmake` 新增 `darkeye_configure_mcp_helper`：Windows 安装到 `CMAKE_INSTALL_BINDIR`（主 exe 同级），macOS 安装到 `Darkeye.app/Contents/MacOS`，并在构建树复制到主程序旁。`tools/package.py` 校验 Windows `darkeye-mcp.exe` / `Qt6Network.dll`、macOS `Contents/MacOS/darkeye-mcp` 存在；便携/安装/更新包通过整目录打包自然包含 helper。
- 新增测试：`tests/integration/McpStdioTest.cpp`、`McpLocalIpcTest.cpp`、`McpTagQueryTest.cpp`，CMake 目标 `darkeye_mcp_stdio_tests` / `darkeye_mcp_ipc_tests` / `darkeye_mcp_tag_query_tests`，均使用隔离临时数据库和真实子进程/本地 IPC。
- 新增 `docs/mcp-tag.md`，补充 `docs/zh/development.md` 的 MCP 开发与验证说明（GUI 先启动、复制配置、含空格路径、认证/权限/错误/隐私/便携多库端点）。

## 2. 实际验证结果（macOS arm64）

- 基线 `cmake --list-presets` 确认原生测试预设：`macos-arm64-debug-tests`。
- `cmake --build --preset macos-arm64-debug-tests --parallel 4`：成功（含 `Darkeye`、`darkeye-mcp`、全部测试目标）。
- 构建产物检查：`Darkeye.app/Contents/MacOS/darkeye-mcp` 与 `apps/mcp/darkeye-mcp` 内容哈希一致；`otool -L` 仅见 `QtNetwork`、`QtCore` 及系统库，无 Qt SQL/Widgets。
- `cmake --install build/macos-arm64-debug-tests --prefix <临时目录>`：返回 0；确认安装产物同时包含 `Darkeye.app/Contents/MacOS/Darkeye`、`darkeye-mcp`、`updater` 及 `Contents/Frameworks/QtCore.framework`、`QtNetwork.framework`（测试后清理临时目录）。
- `ctest --test-dir build/macos-arm64-debug-tests --output-on-failure -R 'mcp|local_api|public_repository|darkeye_architecture_tests'`：6/6 通过：
  - `darkeye_architecture_tests`
  - `darkeye_public_repository_tests`
  - `darkeye_local_api_tests`（原有 HTTP 回归）
  - `darkeye_mcp_tag_query_tests`
  - `darkeye_mcp_ipc_tests`
  - `darkeye_mcp_stdio_tests`
- 另行运行 `ctest ... -R 'darkeye_(architecture|desktop_runtime)_tests'`：2/2 通过。
- `.venv/bin/python -m unittest discover -s tools -p 'test_packaging.py' -v`：15/15 通过。
- 未使用真实收藏数据；测试全部基于合成临时库。

## 3. 未验证项（不伪造）

- **Windows x64**：未在本机执行构建、测试、打包或权限实测；`LocalMcpHost` Windows 分支（NamedPipe/`UserAccessOption`、`PeekNamedPipe/ReadFile`、权限依赖用户目录 ACL）需在 Windows 实机验证。
- **真实 Codex 本地客户端**：本环境 `codex` 命令不存在（`codex not found`），仅按官方 MCP stdio/JSON-RPC 规范与真实子进程集成测试验证，未完成真实 Codex 客户端端到端握手验证。
- **完整 Release 打包流程**（`tools/package.py` 实际生成便携 ZIP/DMG/更新包、arm64 裁剪、签名/公证）：未执行；仅完成 Debug 测试预设构建、CMake install 暂存检查、helper 位置与链接检查及打包脚本单元测试。

## 4. P1 依赖交接

- P1 写入工具应继续只通过 `LocalMcpHost` 已认证会话和 `McpTagController` 回调进入 GUI 进程；在 `LocalMcpHostConfig::allowedTools` 与 `McpToolController` 分发处显式逐工具放行，不扩展到任意 SQL/文件/命令。
- 对所有受保护 ID（当前硬编码 `1/2/3`）及经重定向链的源/目标/间接别名，P1 写入前必须默认拒绝；P0 已在列表中提供 `protected` 标记。
- P0 的 `snapshotScope` 已绑定实例 ID + GUI 会话；P1 写入后应继续推进标签/关系统计修订哈希，确保旧游标/快照失效。
- 令牌生成、会话轮换、端点文件 `0600` 与过期端点探测逻辑可复用；如 P1 增加工具参数权限，应沿用设置持久化与即时生效检查，不把令牌写入日志或返回。
