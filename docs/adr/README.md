---
title: 架构决策记录（ADR）索引与规则
doc_id: ADR-INDEX
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: false
---

# 架构决策记录（ADR）

ADR 记录**为什么这样设计**，而不是「设计了什么」。设计内容在
`design-insn-tables.md`、`05-high-level-design.md`、`syntax-v0.1.md`；
规则在 `../AGENTS.md`。ADR 只负责决策与理由。

## 1. 何时必须新开 ADR

按 `../process/change-control.md` 的分级，**L2 / L3 变更一律需要 ADR**。
本项目的具体触发条件：

- 语言可见行为变化：`syntax-v0.1.md` 中的规范性条款、语法或语义调整，
  新增/删除助记符的**语义**（纯数据补行不算）。
- 公共契约变化：`include/tatum/tatum.h` 的 API、诊断格式
  （`file:line:col: error|warning|note:`）、CLI 选项、stdout/stderr 分工、
  退出码语义。
- 指令表三层边界变化：新增编码种类（需要改 `lang_asm.c`）、
  类型词语义调整、寄存器类扩展机制变化。
- 生成物契约变化：新增生成物、改变生成器与检查脚本的对应关系、
  允许手改生成物。
- 验证与门禁策略变化：验证矩阵（`../testing.md` §1.1）、跳过语义
  （如 Node 缺失 → SKIP 77）、外部核对工具引入或版本要求。
- 构建与跨平台策略变化：构建系统、编译器选项基线、平台抽象层边界、
  换行/编码策略。
- 引入新的**运行时**依赖（测试期/生成期工具不算，但必须在
  `testing.md` 登记版本与缺失时的跳过语义）。

**不需要 ADR**：修 bug、第一层纯数据补行（只改 `insns.dat`）、
补测试、文档措辞、不改变契约的内部重构（L0/L1）。

> 判断不清时开 ADR。写一份被否决的 ADR 几乎没有成本；漏记一个决策
> 造成的漂移很难回收。

## 2. 状态机

```
Proposed ──▶ Accepted ──▶ Superseded（由新 ADR 明确指向）
    │              └────▶ Deprecated（不再适用，但无替代）
    └──────▶ Rejected（记录否决理由，编号不回收）
```

- 只有 `Accepted` 的 ADR 具有约束力。
- `Superseded` / `Deprecated` 的 ADR **不删除**，正文顶部必须写明替代者。
- 编号四位递增、全局唯一、**永不复用**；被否决的提案也保留编号。
- 修改 `Accepted` ADR 的实质内容应新开 ADR 并把旧的标为 `Superseded`，
  而不是原地改写。

## 3. 索引

| 编号 | 标题 | 状态 | 影响范围 |
| --- | --- | --- | --- |
| ADR-0001 | 指令表采用三层数据驱动边界 | Accepted | 指令表 / 编码器 / 生成器 |
| ADR-0002 | 指令匹配采用首匹配，用数据行序表达优先级 | Accepted | 编码器 / `insns.dat` |
| ADR-0003 | 生成物必须由生成器产出且逐字节一致 | Accepted | 生成器 / 测试 / 提交 |
| ADR-0004 | 宏实参按 depth/brace 规则分解，在语法层之前完成 | Accepted | 预处理器 / 宏系统 |
| ADR-0005 | 纯文档改动免于重跑构建，仅跑文档检查 | Accepted | 验证矩阵 / 流程 |
| ADR-0006 | 预处理器与汇编器共用一个可执行程序、两个前端 | Accepted | CLI / 架构 |
| ADR-0007 | 契约瘦身以章节编号不变为前提 | Superseded | 文档 / 流程 |
| ADR-0008 | AGENTS.md 改为契约摘要形态，并引入任务卡门禁 | Accepted | 文档 / 流程 / 任务卡 |
| ADR-0009 | 16 位段超越与远指针的语法与编码边界 | Accepted | 语言行为 / 编码器 / 指令表 |
| ADR-0010 | 8086 目标的编码正确性：能力边界与隐式 1 形式 | Accepted | 语言行为 / 编码器 / 指令表 / CPU 表 |

> 0001 ~ 0006 为 2026-11-15 **回溯型 ADR**：记录的是既有实现中已经生效
> 的决策，出处见各文件「依据」节。回溯型 ADR 不改变任何行为，只把
> 分散在设计与规范文档中的理由集中留痕。此后的新决策走
> `Proposed → Accepted` 流程。

## 4. 编写规则

1. **必须写备选方案与否决理由**。没有备选的 ADR 只是通知，不是决策记录。
2. **必须写负面后果**。只列好处的 ADR 会让后来者无法判断何时该推翻它。
3. **必须写复审触发条件**（可观测、可判定），不能写「必要时」。
4. **必须引用出处**：设计文档章节、`AGENTS.md` 条款或提交哈希。
5. 结论要可证伪：写「因为 X 所以选 A」，而不是「A 是业界最佳实践」。
6. frontmatter 字段齐全；`status` 属于 §2 状态机中的合法值。

## 5. 与其他文档的关系

```
规范/需求(syntax-v0.1) ──产生──▶ ADR(本目录) ──约束──▶ 设计(architecture /
                                                         design-*) ──落地──▶ 代码
                                     │                                    │
                                     └──────── development-log 记录批次 ───┘
```

`tests/check_docs.py` 会验证：ADR 编号连续、frontmatter 完整、状态合法、
索引与实际文件一致、正文引用的 `ADR-NNNN` 都能在索引中找到。
