---
card_id: TC-296
title: 修正 roadmap 中 P19/P20 的过时状态
level: L0
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0115]
related_task: TC-295 后续清理
related_inv: [INV-01]
---

# TC-296 修正 roadmap 中 P19/P20 的过时状态

## 目标

`docs/plan/roadmap.md` §12 仍把 P19/P20 写成「在办」，但
`docs/development-status.md` 已把两者列入「已完成」，并注明 P20 剩余
候选 10 条已由 TC-252 定性；审计报告
`docs/comparison/nasm-insn-coverage-audit-2026-11.md` 已入库。
本轮只同步 roadmap 的状态词，不改正文与代码。

## 依据

- `docs/development-status.md`「已完成」段与「P20 剩余候选 10 条已定性」
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（2026-12-03 入库）
- ADR-0115（审计授权）、ADR-0116…ADR-0189（P20 各批决策）

## 变更级别与理由

L0：文档状态词修正，不触发 ADR 或行为变化。

## 设计方案（编码前必填）

1. **改动点与文件**：`docs/plan/roadmap.md` §12 的 P19、P20 条目开头
   状态由「在办」改为「已完成」；`docs/development-log.md` 追加编年；
   交接记录与本卡。
2. **取向**：只改状态词，保留两条目的全部历史正文（批次、ADR、
   TC 编号）；不重写、不删减。
3. **兼容性与影响面**：不改代码、字节、CLI、诊断或生成物。
4. **被否决的方案与理由**：
   - **改 status 去迎合 roadmap**：status 与审计报告一致，roadmap 落后。
   - **顺手把 TC-163 卡改成 Done**：该卡验证清单仍未勾选，缺过程证据；
     只登记偏离，不代改。
   - **连带清理 P17**：status 未把 P17 列入已完成，部分卡仍为
     Confirmed，证据不足，保持原状。
5. **验证方式**：`check_docs.py`、`doc_version.py --check`、
   `gen_test_docs.py --check`、`check_context_budget.py`；人工核对
   roadmap 状态词与 status「已完成」段一致。

## 允许改动的文件（白名单）

- `docs/plan/roadmap.md`
- `docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 改任何 `src/`、`tests/`、`tools/` 或生成物。
- 改 P17 或 P9–P16 的既有陈述。
- 修改 TC-163 或其他任务卡的状态与验证清单。

## 测试计划（先于实现填写）

- 文档修正类，无红阶段；以 status 与报告人工核对为判据。

## 验收

- [x] roadmap P19/P20 标为已完成
- [x] 与 status「已完成」段、审计报告口径一致
- [x] TC-163 的元数据偏离已登记，未代改
- [x] 文档门禁通过
- [x] 未提交 git（未获授权）

## 实际改动 / 偏离项（完成后填写）

- `docs/plan/roadmap.md` §12：P19、P20 的「在办」改为「已完成」，
  正文未动。
- 升版：roadmap 0.162→0.163、development-log 0.385→0.386。
- 偏离：TC-163 卡仍为 `status: Confirmed` 且验证清单未勾，与 status
  的「P19 已完成」不一致；本轮不擅自改卡，已记入交接记录。
- 未处理：P17 仍保持「在办」，因 status 未列其完成且部分 TC 卡为
  Confirmed。
