---
title: 角色与职责
doc_id: ROLES
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: true
---

# 角色与职责

> 本文件定义项目**内部**的读者/贡献者角色，回答三件事：谁负责什么、
> 谁有什么决策权、进入项目先读什么。角色是「帽子」不是编制：按
> [`process/ai-workflow.md`](./process/ai-workflow.md) §1，当前由 funnyddq
> 与 AI 协作承担，一个人可以同时戴多顶帽子。
>
> 术语定义见 [`02-glossary.md`](./02-glossary.md) §5；权限分级见
> [`../AGENTS.md`](../AGENTS.md) §4；外部用户角色见
> [`03-requirements.md`](./03-requirements.md) §3，不要与本文件混用。

## 1. 角色总表

| 代号 | 角色 | 核心职责 | 决策 / 批准权 |
| --- | --- | --- | --- |
| `OWNER` | 项目负责人 / 批准人 | 范围、优先级、发布与 L3 决策；维护 `01-charter.md`、`plan/roadmap.md`、`development-status.md` | 批准 L2/L3、红区动作、发布与回滚；ADR 的最终接受 |
| `A` | AI Agent | 按任务卡与权限区执行实现、测试、文档与验证 | 绿区自主；黄区限任务卡范围；红区只起草，不自行批准 |
| `ARCH` | 架构设计师 | 维护 `05-high-level-design.md` 与 06 组设计文档；评审跨模块设计、架构不变量与 ADR | 架构方案建议与设计评审；不能单独把 L3 标为 `Accepted` |
| `D` | 开发者 | 实现、补测试、同步文档；按 DoR/DoD 与验证矩阵交付 | L0/L1 在任务卡范围内自主；L2/L3 需 ADR 与确认 |
| `T` | 测试人员 | 测试策略、用例设计、Golden/对拍、缺陷复现与回归 | 判定测试是否充分；门禁失败时可阻断发布建议 |
| `REV` | 评审者 | 代码/文档评审、一致性与可追溯性检查 | 提评审意见；不代替 `OWNER` 做范围决策 |
| `SEC` | 安全评审者 | 威胁模型、资源上限、文件系统边界、ASan/fuzz 结论 | 安全缺陷可阻断发布建议 |
| `DOC` | 文档维护者 | `00-index.md`、术语表、版本与门禁、文档中心结构 | 文档框架提案；L2/L3 仍需 ADR 与 `OWNER` 批准 |
| `REL` | 发布 / 维护负责人 | 分支、提交、版本、构建、部署、回滚与备份 | 发布就绪判断；回滚执行 |
| `CONTRIB` | 新贡献者 | 按上手指南完成首个 L0/L1 任务，逐步进入对应角色 | 无单独决策权，按所戴角色行使 |
| `PERF` | 性能 / 基准负责人（按需） | 性能基线、基准脚本与回归解释；可并入 `REL`/`ARCH` | 性能回归的判断建议 |
| `OPS` | 运维（按需） | 服务器、站点、部署环境与证书；可并入 `REL` | 运维变更建议 |

`PERF`、`OPS` 当前不单列人员，职责由 `REL`/`ARCH` 兼任；只有在出现
独立负责人或跨环境运维需求时再拆开，避免角色表膨胀。

## 2. 阅读路径与首个任务

| 角色 | 进入项目先读 | 首个任务 |
| --- | --- | --- |
| `OWNER` | `AGENTS.md` §1/§4/§5/§9 → `01-charter.md` → `development-status.md` → `plan/roadmap.md` → `adr/README.md` | 审一张 L2 卡，确认范围、ADR 与验收是否闭合 |
| `A` | `AGENTS.md` → `00-index.md` → `development-status.md` → `.ai/sessions/` 最新一份 → `process/ai-workflow.md` §3 | 在已 `Confirmed` 的卡内完成一个 L0/L1 批次 |
| `ARCH` | `01-charter.md` → `05-high-level-design.md` → 06 组设计文档 → `adr/README.md` → `07-traceability.md` | 评审一个 ADR 或跨模块设计，写出影响面与否决项 |
| `D` | `00-index.md` → 本文件 → `guide-onboarding.md` → `01`/`02`/`03` → `05` → 相关 06 文档 → `process/ai-workflow.md` | 完成一个 L0 文档修正，再按卡完成一个 L1 数据行/小批次 |
| `T` | 本文件 → `testing.md` → `test-cases.md` → `03-requirements.md` → `07-traceability.md` → `guide-add-instruction.md`（涉及时） | 跑一次双配置基线 CTest，为一个负例补断言 |
| `REV` | `AGENTS.md` §8 → `00-index.md` §1 → 本文件 → `07-traceability.md` → `adr/README.md` → `development-log.md` 对应批次 | 评审一次文档/代码改动，逐条核对红线与验证矩阵 |
| `SEC` | 本文件 → `08-security-privacy.md` §2/§8 → `09-operations.md` → `testing.md` | 按威胁模型 T-01～T-10 做一次边界复查 |
| `DOC` | 本文件 → `00-index.md` → `02-glossary.md` → `process/document-versioning.md` → `tests/check_docs.py` | 跑一轮文档门禁，修一个索引或术语缺口 |
| `REL` | 本文件 → `process/branching-strategy.md` → `process/document-versioning.md` → `09-operations.md` | 按发布清单做一次构建/回滚演练 |
| `CONTRIB` | `roles.md` → `guide-onboarding.md` → `00-index.md` → `development-status.md` | 完成上手指南里的 L0 练习，再领一张 L1 卡 |

## 3. 决策权边界

- **L0/L1**：`D`/`T`/`DOC` 在任务卡白名单内自主执行；`A` 按
  `AGENTS.md` §4 的绿区/黄区规则执行。
- **L2**：必须有 `Accepted` 的 ADR 与 `Confirmed` 的任务卡；`ARCH`
  负责架构评审，`OWNER` 批准，`A` 不得自行接受 ADR。
- **L3**：除 ADR 外还需 `OWNER` 明确批准；`ARCH` 只能给出建议，不能
  单独把 L3 标为 `Accepted`。
- **安全与发布**：`SEC`/`REL` 的意见是阻断建议，不是替代 `OWNER` 的
  最终决策；最终发布决定仍由 `OWNER` 做出。
- 角色冲突或边界不清时，按 `AGENTS.md` §4「判断不清按高一级处理」。

## 4. 与外部用户角色的区别

`03-requirements.md` §3 的三个角色是**产品使用者**：

| 外部角色 | 关注点 |
| --- | --- |
| 汇编器使用者 | `.asm` 诊断位置、输出字节与 NASM 一致 |
| 宏库作者 | 多行宏、条件汇编、局部标签与递归保护 |
| 工具链集成者 | CLI 契约、ELF64 输出与构建流程稳定性 |

它们不是项目贡献者角色，不需要读取 `process/`；项目内部角色也不应把
外部用户的期望直接当成实现约束，需求仍以 `03-requirements.md` 的
FR/NFR 为准。

## 5. 维护规则

1. 新增、删除或重命名角色属于 L2，必须有 `Accepted` 的 ADR，并同步
   本文件、`00-index.md` §2、`process/ai-workflow.md` §1 与
   `02-glossary.md` §5。
2. 角色职责调整但不改变决策权边界时，可走 L1 任务卡；一旦改变批准权
   或红线，按 L3 处理。
3. 本文件不绑定具体姓名；当前人员映射由 `development-status.md` 与
   `.ai/sessions/` 交接记录维护，人员变动不应导致本文件失效。
4. 发现角色描述与 `AGENTS.md` §4 或 `change-control.md` §1 冲突时，
   按 `AGENTS.md` §10 停手记录，不要自行统一。
