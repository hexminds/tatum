# 参与 Tatum

Tatum 是 **Hexminds Corporation 的专有软件**。本文件是外部合作者与内部
开发者的最短入口；完整入门材料在 [`docs/onboarding/`](docs/onboarding/)。

## 1. 先读许可

根目录 [`LICENSE`](LICENSE) 是唯一授权依据。默认只允许阅读与备份一份；
不授予使用、复制、修改、分发、再许可或生产构建的权利。外部开发者若要
克隆、构建、运行或提交，必须先取得版权持有人的**书面授权**。

`LICENSE` §3 规定：主动提交的贡献按该文件条款处理，并授予版权持有人
使用、修改、分发与再许可的权利。仓库当前没有公开的 CLA、DCO、Issue
模板或 PR 流程；授权范围、分支与评审方式由双方书面约定。

**不要**提交你无权授权的代码、文档、语料、二进制、生成物、密钥或
个人信息。安全问题不要公开披露，先私下联系版权持有人。

## 2. 外部合作者的最短路径

1. 通过 Hexminds Corporation 公布的联系方式申请授权，说明你想做什么、
   涉及哪些文件、预计如何验证。
2. 获得书面授权后，按约定获取仓库与分支；不要直接向 `master` 推送。
3. 读 [`docs/onboarding/README.md`](docs/onboarding/README.md) 与
   [`docs/onboarding/02-workflow.md`](docs/onboarding/02-workflow.md)。
4. 按变更级别开任务卡；L2/L3 先有 `Accepted` ADR 与 `OWNER` 批准。
5. 实现后跑验证矩阵，提交给约定评审人。

未获授权时，合法路径只有：阅读文档、在授权范围内提问、报告文档错别字
（不附代码）。「GitHub 能 Fork」不等于许可允许贡献。

## 3. 内部开发者

- 默认在 `master` 上工作，一批改动一个提交；需要对比实验才开
  `exp/<主题>-<变体>` 分支。
- 黄区及以上必须先有 `status: Confirmed` 的任务卡；L2/L3 先有 ADR。
- 正确性相关改动先写失败测试；提交前跑构建、测试与文档门禁。
- 提交/推送授权只来自用户当次明确要求或已批准计划；不得 `--no-verify`，
  `master` 永不 `push --force`。

## 4. 提交前检查

- [ ] 改动在任务卡白名单内，`git diff` 无无关文件；
- [ ] 红阶段失败原因正确，绿阶段通过；
- [ ] 生成物只从源头生成，对应 `--check` 通过；
- [ ] 受控文档已升版，`doc_version.py --check` 通过；
- [ ] 新增/修改 CTest 已同步 `tests/test-cases.cmake` 并重生成
      `docs/test-cases.md`；
- [ ] `development-status.md`、`development-log.md`、交接记录已更新；
- [ ] 提交信息符合 `<type>(<scope>): <编号锚点> <描述>`。

## 5. 报告问题

请给最小信息：

```text
版本 / 提交：
平台：
命令：
最小输入：
期望：
实际：
退出码 / stdout / stderr：
是否稳定复现：
```

没有最小输入与期望输出，维护者无法判断是缺陷、用法问题还是环境问题。

## 6. 去哪里读

| 想知道 | 读哪里 |
| --- | --- |
| 环境、构建、首次运行 | [`docs/onboarding/01-environment.md`](docs/onboarding/01-environment.md) |
| 变更分级、任务卡、TDD、评审 | [`docs/onboarding/02-workflow.md`](docs/onboarding/02-workflow.md) |
| 代码地图与流水线 | [`docs/onboarding/03-codebase-tour.md`](docs/onboarding/03-codebase-tour.md) |
| 30 天计划 | [`docs/onboarding/04-tutorial-30-days.md`](docs/onboarding/04-tutorial-30-days.md) |
| 角色与决策权 | [`docs/roles.md`](docs/roles.md) |
| 术语 | [`docs/02-glossary.md`](docs/02-glossary.md) |
| 测试与验证矩阵 | [`docs/testing.md`](docs/testing.md) |
| 构建与发布 | [`docs/09-operations.md`](docs/09-operations.md) |
