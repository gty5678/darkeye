# DarkEye CLI 迁移整改清单

- 审计分支：`main`
- 审计提交：[`e694c248`](https://github.com/gty5678/darkeye/commit/e694c248e4426bc496f154dd9264a36467100a7c)
- 迁移文档：[`docs/cli-migration.md`](https://github.com/gty5678/darkeye/blob/e694c248e4426bc496f154dd9264a36467100a7c/docs/cli-migration.md)
- 审计日期：2026-12-24
- 状态：静态审计，尚未执行编译及运行时验收。

## P1 — 核心整改

- [ ] **删除 CLI 分页机制**
  - [ ] 删除标签命令的 `--cursor`、分页用途的 `--limit`、`next_cursor` 和跨进程快照游标逻辑。
  - [ ] 清理 CLI 专用的游标解析及失效错误处理；共享仓储中仍有其他调用者的分页能力可以保留。
  - [ ] 不使用 CLI 内部循环分页替代全量查询。
- [ ] **实现标签与重定向关系的全量查询**
  - [ ] `tag list` 一次性返回所有根标签。
  - [ ] `tag redirects` 一次性返回所有重定向关系，保留按目标标签筛选能力。
  - [ ] 保留 `tag get`、`tag search` 等简单查询能力；搜索结果不得静默截断。
  - [ ] 保持 JSON 输出、字符串 ID、只读查询连接及一致性读取。
- [ ] **补齐 AI 标签重定向工作流**
  - [ ] 提供 CLI 批量提交 AI 生成的 `source_id → target_id` 归并方案的入口，例如 `tag merge`（命令名待定）。
  - [ ] GUI 能读取方案、预览影响并由用户确认或取消。
  - [ ] 复用 `TagMergeService`，保留保护标签检查、冲突校验、事务、备份、幂等、操作日志与撤销能力。
  - [ ] 不允许 CLI 绕过归并安全机制直接修改重定向字段。

## P2 — 收尾整改

- [ ] **修正采集任务列表截断**
  - [ ] `crawl list` 完整返回未完成任务，不使用分页。
  - [ ] 已完成任务可以保留近期历史记录数量限制，并明确告知调用者范围。
  - [ ] 保留 CLI 提交、查询、取消与 GUI 单执行器架构。
- [ ] **清理旧 MCP 残留**
  - [ ] 删除已不可调用的 `tag_merge_status` 等旧命令提示。
  - [ ] 检查并清理无用的旧工具分发结构；保留仍有价值的计划 ID、请求 ID 与幂等机制。
  - [ ] 保留历史兼容所需的 `mcp/tag-merge-operations` 和 `Mcp/LockedTagIds`，不得直接删除历史数据。
- [ ] **同步更新 `docs/cli-migration.md`**
  - [ ] 删除分页参数、游标示例及过期错误说明。
  - [ ] 补充全量标签查询、批量重定向提交与 GUI 确认流程。
  - [ ] 更新采集任务列表行为及 CLI / GUI 职责边界。
- [ ] **更新及补充回归测试**
  - [ ] 改写 `TagQueryTest::cliRoundTrip`，移除 CLI 分页相关断言。
  - [ ] 使用超过 200 个根标签及重定向关系的测试数据，验证一次调用完整返回、无遗漏或重复。
  - [ ] 验证 AI 批量归并方案的提交、确认、取消、冲突、重复提交与撤销。
  - [ ] 验证超过 500 个未完成采集任务时仍完整返回。
  - [ ] 保留已有数据库迁移、并发写入及采集崩溃恢复回归测试。
- [ ] **完成原生测试及打包验收**
  - [ ] Windows 原生构建及测试通过。
  - [ ] macOS 原生构建及测试通过。
  - [ ] 验证安装包包含可独立运行的 `darkeye-cli`。
  - [ ] 验证 GUI 关闭时的标签查询及采集任务提交。
  - [ ] 验证 GUI 开启时的外部修改刷新、草稿保护和共享队列行为。
  - [ ] 记录实际测试结果及对应提交，不以测试代码存在替代测试通过。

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
