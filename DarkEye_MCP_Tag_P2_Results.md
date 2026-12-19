# DarkEye MCP 标签 P2 执行报告

2026-12-20 · macOS arm64 · Qt 6.12.0 · Debug

**发布结论为 L1。** 默认关闭 MCP，开启后每次写入需要 GUI 确认，可切为 L0。L2 的发布闸门保持关闭。独立日志未验证断电持久性，跨平台部署与整组 GUI 稳定性尚未通过。没有更改实际收藏、提交、推送或触发远端 CI。

## 基线与改动

本地 origin 为 gty5678/darkeye，分支 main，开始时工作区干净。P0 收尾为 `a1178053f404b8a5dc711dfdcf879ea1d6967d93`，P1 主实现为 `ee54322a5b1049bb6333fec3a841537c9bf9387f`，P1 收尾及本轮 HEAD 为 `9b64273e9cfd64877a883ea64000320c1d2c61cc`。本轮在已有 P1 归并、通知、备份与独立 JSON 日志上扩展。WorkRepository 和 PersonRepository 的固定业务标签为 1、2、3。

| 文件 | 变化 |
| --- | --- |
| libs/database 下的 TagMergeService.h/.cpp | 复用原有归并和快照，新增整批撤销预检及 Immediate 写入，检查新增别名、原主键、额外外键、分类与完整关系集合。只修改有差异的重定向和关系，提交前逐行比对并检查外键，成功发一次 TagsChanged |
| apps/desktop 下的 McpTagController.h/.cpp、McpMergeGrant.h、MainWindow.cpp、CMakeLists.txt | 增加历史、本地审计、独立撤销确认、已撤销状态、用户锁定和会话授权判断，继续走原备份与提交链路 |
| libs/ui/pages/SettingsPage.h/.cpp | L0/L1 开关、锁定与授权、归并记录入口 |
| libs/bridge/include/mcp/McpTools.h、docs/mcp-tag.md | 扩展至九项工具，限制参数，补充全局候选扫描、证据及停止规则 |
| tests/integration 下的 McpStdioTest.cpp、McpTagMergeTest.cpp、MainWindowSmokeTest.cpp | 扩展已注册目标。数据质量测试先选“未完整信息”再核对作品，默认分类为“疑似重复人物” |

## 日志和恢复

公共库可分发，私人操作历史继续保存在受保护的独立目录，避免进入发布快照，无 schema、旧插件接口或整库恢复接口变更。v2 记录 SHA-256、操作序号、路径和文件创建时间、撤销引用、备份标识及双向完整快照。单条上限 32 MiB，写前检查磁盘余量。仅清除超过 90 天且不在最近 200 条内的拒绝或回滚记录。提交记录与撤销依赖保守保留，历史积累会增加本地空间和启动内存开销。v1 支持原有核对及状态查询，缺少顺序和文件身份，禁用精确撤销。

事务提交前持久化 prepared，提交后更新 committed。重启只接受唯一匹配的前态或后态，否则阻止写入。撤销作为新操作复用该协议，原记录是否已撤销由已提交的撤销记录推导。QSaveFile 原子替换与 SQLite 提交没有跨文件原子保证。校验和能检测损坏，不能抵御拥有本地写权限的人重新计算校验和。文件创建时间不能识别所有原地覆盖。不要删除日志来绕过阻断。

## 复现与验证

以下命令使用现有 macos-arm64-debug-tests 构建目录。macOS 另有 debug、release 和 release-tests 配置。所有业务验证均使用合成临时库。

```sh
cmake --list-presets
cmake --build build/macos-arm64-debug-tests -j5 --target Darkeye darkeye_database_tests darkeye_services_tests darkeye_local_api_tests darkeye_mcp_stdio_tests darkeye_mcp_ipc_tests darkeye_mcp_tag_query_tests darkeye_mcp_tag_merge_tests darkeye_ui_smoke_tests
ctest --test-dir build/macos-arm64-debug-tests --output-on-failure -R '^darkeye_((schema|schema_snapshot|database_fixture|database_backup|crawler_persistence|public_repository|local_api|mcp_.*)_tests|ui_smoke_tests_[012])$'
build/macos-arm64-debug-tests/tests/darkeye_mcp_tag_merge_tests exactUndoAndConflict workerExitRecovery largeFixture locksAndGrantLimits
git diff --check
```

- 桌面程序及测试目标成功构建。SchemaManager、SchemaSnapshot、DatabaseFixture、DatabaseBackupService、CrawlerPersistence、PublicRepository、LocalApiServer、四组 MCP 测试和 fixture 准备共 12 项通过。新增测试在最后调整后再次通过。
- A(W1,W2)、B(W2,W3)、C(W1,W3) 合入 C 后保留三条，撤销后六条关系及原主键、标签、别名、分类快照完全相等。新增 W4、复用原主键均拒绝，独立关系保留，重启重试没有重复通知。校验和篡改会阻断。已有回滚、备份、日志故障和并发测试继续通过。
- 隔离 QProcess 子进程在提交前写入合成 v1 prepared 后以 std::_Exit(71) 退出，提交后在实际 v2 日志终态更新前以 std::_Exit(72) 退出。重启分别恢复为 rolled_back 和 committed。这是进程异常退出，未模拟设备断电。
- 临时 Qt GUI 测试宿主使用真实控制器和两个真实对话框，Qt 定时器自动点击确认。独立临时 CODEX_HOME 通过 codex-cli 0.178.0-alpha.5 app-server 的 mcpServer/tool/call 调用构建出的 stdio helper。7 页 tag_list 后依次 preview、apply、status、undo_preview、undo_apply 成功，原重定向恢复。关闭宿主后 tag_list 返回 GUI_NOT_RUNNING。该次联调在最后权限与摘要调整前执行，未保留临时宿主，不代表安装版真人验收。
- 确定性 SQL 生成额外 10,000 个标签（其中 1,000 个重定向）、10,000 个作品、100,000 条关系。一次 Debug 采样首 100 条 13 ms、单源预览 25 ms、含备份应用 81 ms。workerExitRecovery 与 largeFixture 合跑进程最大驻留 48,316,416 字节。未测百万行、全量 GUI 刷新或长期分位数。

## 授权和剩余验收项

- L0 禁止归并和撤销写入。L1 走每次独立确认。锁定 ID 保存在当前数据目录配置，直接别名也参与判断。外部历史最多返回 50 条，撤销预览标签摘要最多 100 条。GUI 详情包含本地隐私数据，请勿复制到外部模型。
- 已实现内存授权、单分类限制、无警告 equivalent 条件、30 分钟期限、每批 30 源和 2,000 源关联、会话 100 源和 10,000 源关联的判断。授权只适用于归并。锁定设置保存、服务停止、轮换、只读切换及写入异常会撤销授权。上线闸门为代码中的 releaseApproved=false，无法通过 IPC 或设置绕过。授权条件做了逻辑测试，完整无人值守流程未验收，阈值未做可调 UI。
- 未验证 Windows x64、双实例打包矩阵、安装包/便携包、签名和异常断电。未新增多语言译文、自动整库恢复或模型评测。文档中的语义对照只作人工指引，未取得模型误合并或漏合并率。
- UI 数据质量旧断言已纠正。全组曾出现图谱节点、搜索框可见性、演员搜索结果断言失败，以及导航和短窗口用例停滞后被手动终止。两个 MCP UI 槽、数据质量、图谱、工作区搜索、演员详情、导航共七个槽独立进程复跑全部通过。单跑结果不能证明所有组合稳定。
- 最终按组复跑（关闭 qt.qpa.keymapper 警告）第 0、2 组通过，第 1 组侧栏焦点断言失败。单独重跑第 1 组时侧栏通过，actressDetailOpenModes 的搜索框可见性断言失败。第 1 组此前有整组通过记录，但仍视为不稳定，未更改这些交互断言。
