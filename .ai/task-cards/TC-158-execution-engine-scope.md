---
card_id: TC-158
title: 界定 tatum-dbg 机器码执行引擎的候选范围（仅方案，待 L3 批准）
level: L3
status: Completed
owner: funnyddq
created: 2026-11-29
related_adr: [ADR-0112]
related_task: [P17 后续候选]
related_inv: [INV-01, INV-08]
---

# TC-158 界定 `tatum-dbg` 机器码执行引擎的候选范围

## 目标

产出一份可执行范围界定：把「单步 / 查看寄存器 / 设置寄存器」的诉求拆成
可验收的组件清单与前置条件；**本卡只做方案，不实现任何执行功能**。

## 依据

- 规范条款：`docs/01-charter.md` §3 Non-goals 第 4 条；AGENTS.md §4/§5
- 设计章节：`docs/adr/0052` §4 D4、`docs/plan/roadmap.md` §12 P17
- ADR：ADR-0112（**Proposed，须 funnyddq 批准为 Accepted 后才可进入 Confirmed**）
- 上游计划项：只读探针 `docs/comparison/instruction-coverage-probe-2026-11.md` §2

## 变更级别与理由

L3：涉及撤销 Non-goal、推翻 Accepted ADR-0052 D4 的执行部分、改写 roadmap
P17 边界——属项目定位与非目标变更，需 funnyddq 批准 + Accepted ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：本轮只新建 `docs/adr/0112-execution-engine-scope.md`
   与本卡。若将来批准，另开实施卡，届时方案另写。
2. **取向**：先界定范围不写实现；执行引擎按独立模块规划，不塞进
   `tatum_core`；命令集候选 `T`/`R`/`G` 仅在 ADR 批准后进入实施卡。
3. **兼容性与影响面**：本轮零改动；将来实施须保证 `tatum` 的 CLI 契约、
   产物字节与既有 Golden 零变化（INV-07/INV-08）。
4. **被否决的方案与理由**：直接加命令（三处边界未撤销、无判据）；把执行塞进
   `tatum_core`（副作用破坏纯离线语义）；用反汇编文本驱动伪单步（无语义、
   无副作用）；JIT（撞 Non-goal、跨平台确定性不保）。逐条见 ADR-0112 §3。
5. **验证方式**：本轮验收为「ADR 与卡内边界、判据自洽」；实施阶段的判据须
   来自 SDM 表号或硬件实测，见 ADR-0112 §2 第 3 条。

## 允许改动的文件（白名单）

- `docs/adr/0112-execution-engine-scope.md`
- `.ai/task-cards/TC-158-execution-engine-scope.md`

## 明确禁止

- **不得写任何实现代码**；不得改 `src/`、`tests/`、`tools/`
- 不得把状态改为 Confirmed（须 funnyddq 先批准 ADR-0112）
- 不得在卡里把 Proposed ADR 当已授权依据

## 测试计划（先于实现填写）

- 新增/修改的测试：无（本卡不实现）
- 红阶段命令与预期失败：不适用
- 失败路径：不适用

## 验收

- [x] ADR-0112 列出三处边界与三条前置条件
- [x] 报告 §2 界定最小组件与「无 CLI 状态」事实
- [x] funnyddq 批准 ADR-0112（2026-11-29T19:26:47+08:00，选项卡片
  「启动执行引擎最小闭环」；ADR-0112 转 Accepted）

## 实际改动 / 偏离项

（本卡仅方案，无实现。）前置 1–2 已在同批落地：宪章 Non-goal 第 4 条改写、
ADR-0052 D4 标注取代、roadmap P17 边界改写并新增 P18、
`docs/design-execution-engine.md` 建成。实施转 TC-159。
