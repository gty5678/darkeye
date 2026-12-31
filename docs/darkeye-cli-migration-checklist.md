# DarkEye CLI 迁移整改清单

- 审计分支：`main`
- 审计提交：[`e694c248`](https://github.com/gty5678/darkeye/commit/e694c248e4426bc496f154dd9264a36467100a7c)
- 迁移文档：[`docs/cli-migration.md`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/docs/cli-migration.md)
- 审计日期：2026-12-24
- 状态：已落实代码与回归测试，原生验收记录见下。macOS 待验收。

## 本次修复验证

- 验证基线为 `93aeb3941a6c1dcec518ef988782808df64e8177` 加本地未提交修改，平台为 Windows x64、MSVC 2022、Qt 6.12.0、Release。
- 最终版本的 CLI 迁移与架构检查共 30 项 CTest 通过，覆盖数据库迁移、采集恢复、共享队列、外部刷新、草稿保护和桌面端启动。归并测试 16 项通过，覆盖 CLI 批量提交、取消、冲突、重复提交和确认。查询测试 18 项通过，含 2 万个根标签和 36 万条作品关联的搜索统计核对。
- 额外使用独立临时库插入 4 万个根标签和 4 万条重定向，逐个核对列表、重定向和别名搜索返回的 ID，未发现遗漏或重复。采集测试在 501 个排队任务及待复核任务共存时核对所有任务 ID。
- Windows 打包使用 `tools/package.py`。检查安装包构建日志并从便携包解压，在不依赖开发环境 PATH 的条件下运行 CLI。未在用户系统安装或覆盖已有程序。
- Windows 全套 CTest 首轮 73/76 通过。工作区动画、图谱渲染和 DVD 场景 1.5 倍缩放三个测试组以相同配置串行重跑，3/3 通过。保留首轮失败记录，尚未定位波动原因。
- macOS 尚未原生编译、测试或打包。

## P1 — 核心整改

- [x] **删除 CLI 分页机制**
  - [x] 删除标签命令的 `--cursor`、分页用途的 `--limit`、`next_cursor` 和跨进程快照游标逻辑。
  - [x] 清理 CLI 专用的游标解析及失效错误处理；共享仓储中仍有其他调用者的分页能力可以保留。
  - [x] 不使用 CLI 内部循环分页替代全量查询。
- [x] **实现标签与重定向关系的全量查询**
  - [x] `tag list` 一次性返回所有根标签。
  - [x] `tag redirects` 一次性返回所有重定向关系，保留按目标标签筛选能力。
  - [x] 保留 `tag get`、`tag search` 等简单查询能力；搜索结果不得静默截断。
  - [x] 保持 JSON 输出、字符串 ID、只读查询连接及一致性读取。
- [x] **补齐 AI 标签重定向工作流**
  - [x] 提供 CLI 批量提交 AI 生成的 `source_id → target_id` 归并方案的入口，使用 `tag merge FILE`。
  - [x] CLI 读取方案、逐条预览并选择，最终确认或取消整批操作。
  - [x] 复用 `TagMergeService`，保留保护标签检查、冲突校验、事务、备份、幂等、操作日志。
  - [x] 不允许 CLI 绕过归并安全机制直接修改重定向字段。

## P2 — 收尾整改

- [x] **修正采集任务列表截断**
  - [x] `crawl list` 完整返回未完成任务，不使用分页。
  - [x] 已完成任务可以保留近期历史记录数量限制，并明确告知调用者范围。
  - [x] 保留 CLI 提交、查询、取消与 GUI 单执行器架构。
- [x] **清理旧 MCP 残留**
  - [x] 删除已不可调用的 `tag_merge_status` 等旧命令提示。
  - [x] 检查并清理无用的旧工具分发结构；保留仍有价值的计划 ID、请求 ID 与幂等机制。
  - [x] 保留历史兼容所需的 `mcp/tag-merge-operations` 和 `Mcp/LockedTagIds`，不得直接删除历史数据。
- [x] **同步更新 `docs/cli-migration.md`**
  - [x] 删除分页参数、游标示例及过期错误说明。
  - [x] 补充全量标签查询、批量重定向与 CLI 确认流程。
  - [x] 更新采集任务列表行为及 CLI / GUI 职责边界。
- [x] **更新及补充回归测试**
  - [x] 改写 `TagQueryTest::cliRoundTrip`，移除 CLI 分页相关断言。
  - [x] 使用超过 200 个根标签及重定向关系的测试数据，验证一次调用完整返回、无遗漏或重复。
  - [x] 验证 AI 批量归并方案的提交、确认、取消、冲突、重复提交及已移除命令的拒绝行为。
  - [x] 验证超过 500 个未完成采集任务时仍完整返回。
  - [x] 保留已有数据库迁移、并发写入及采集崩溃恢复回归测试。
- [ ] **完成原生测试及打包验收**
  - [x] Windows 原生构建及测试通过。
  - [ ] macOS 原生构建及测试通过。
  - [x] 验证安装包包含可独立运行的 `darkeye-cli`。
  - [x] 验证 GUI 关闭时的标签查询及采集任务提交。
  - [x] 验证 GUI 开启时的外部修改刷新、草稿保护和共享队列行为。
  - [x] 记录实际测试结果、基线提交及本地修改状态。

## 架构约束

- CLI 面向 AI 和自动化，只保留必要的查询、修改和任务提交入口。
- GUI 的复杂查询、筛选、统计和可视化直接调用 Repository / Service，不经过 CLI。
- CLI 不承担数据库初始化升级或实际采集执行工作。
- 不恢复 MCP 服务，不引入新的跨进程分页协议。

## 重点代码位置

- [`apps/cli/main.cpp`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/apps/cli/main.cpp#L62-L134)
- [`TagQueryRepository.cpp`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/libs/database/src/database/repositories/TagQueryRepository.cpp#L690-L1008)
- [`TagMergeController.cpp`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/apps/desktop/TagMergeController.cpp#L1119-L1167)
- [`CrawlTaskRepository.cpp`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/libs/database/src/database/repositories/CrawlTaskRepository.cpp#L150-L170)
- [`TagQueryTest.cpp`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/tests/integration/TagQueryTest.cpp#L111-L170)

## 验收标准

以上整改全部完成，且原生测试与打包验收通过后，方可认定 CLI 迁移收尾完成。无需推倒重做现有主体架构。
