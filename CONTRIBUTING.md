# 参与 Tatum

Tatum 是 **HexMinds Corporation 的专有软件**。本文件是外部读者与内部
开发者的最短入口；完整入门材料在 [`docs/onboarding/`](docs/onboarding/)，
社区规则在 [`docs/community.md`](docs/community.md)。

## 1. 先读许可

根目录 [`LICENSE`](LICENSE) 是唯一授权依据。默认只允许阅读与备份一份；
不授予使用、复制、修改、分发、再许可或生产构建的权利。外部开发者若要
克隆、构建或运行，必须先取得版权持有人的**书面授权**。

**当前不接收外部代码贡献**：不接受 PR、补丁、生成物、语料或二进制。
仓库没有公开的 CLA、DCO 或 PR 流程；`LICENSE` §3 的贡献条款不构成
接收代码的承诺。未来若开放代码贡献，会先更新本文件并明确书面授权/CLA
方式；在那之前，请不要提交代码。

**不要**提交你无权授权的代码、文档、语料、二进制、生成物、密钥或
个人信息。安全问题不要公开披露，按 [`SECURITY.md`](SECURITY.md) 私密
报告。

## 2. 外部读者当前能做什么

欢迎：

- 报告可复现的 Bug（GitHub Issues）；
- 报告文档错别字、失效链接、命令过期（GitHub Issues）；
- 在 GitHub Discussions 提问、提设计想法、展示作品；
- 在授权范围内阅读、评估与反馈。

不接受：

- 代码 PR、补丁、生成物、语料、二进制；
- 要求维护者代为实现、代写测试或承诺路线图；
- 在公开渠道披露未修复的安全漏洞或他人敏感信息。

渠道与规则见 [`SUPPORT.md`](SUPPORT.md)、
[`docs/community.md`](docs/community.md) 与
[`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md)。「GitHub 能 Fork」不等于
许可允许贡献，也不等于项目接收外部代码。

## 3. 内部开发者

- 默认在 `master` 上工作，一批改动一个提交；需要对比实验才开
  `exp/<主题>-<变体>` 分支。
- 黄区及以上必须先有 `status: Confirmed` 的任务卡；L2/L3 先有 ADR。
- 正确性相关改动先写失败测试；提交前跑构建、测试与文档门禁。
- 提交/推送授权只来自用户当次明确要求或已批准计划；不得 `--no-verify`，
  `master` 永不 `push --force`。

## 4. 提交前检查（内部）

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
| 社区平台与规则 | [`docs/community.md`](docs/community.md) |
| 获取帮助 | [`SUPPORT.md`](SUPPORT.md) |
| 安全报告 | [`SECURITY.md`](SECURITY.md) |
| 行为准则 | [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) |
| 环境、构建、首次运行 | [`docs/onboarding/01-environment.md`](docs/onboarding/01-environment.md) |
| 变更分级、任务卡、TDD、评审 | [`docs/onboarding/02-workflow.md`](docs/onboarding/02-workflow.md) |
| 代码地图与流水线 | [`docs/onboarding/03-codebase-tour.md`](docs/onboarding/03-codebase-tour.md) |
| 30 天计划 | [`docs/onboarding/04-tutorial-30-days.md`](docs/onboarding/04-tutorial-30-days.md) |
| 角色与决策权 | [`docs/roles.md`](docs/roles.md) |
| 术语 | [`docs/02-glossary.md`](docs/02-glossary.md) |
| 测试与验证矩阵 | [`docs/testing.md`](docs/testing.md) |
| 构建与发布 | [`docs/09-operations.md`](docs/09-operations.md) |
