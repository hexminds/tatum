---
card_id: TC-295
title: 修正 roadmap 中 P18 的过时状态
level: L0
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0112, ADR-0113]
related_task: 继续开发时发现的文档漂移
related_inv: [INV-01]
---

# TC-295 修正 roadmap 中 P18 的过时状态

## 目标

`docs/plan/roadmap.md` §12 仍把 P18 写成「待实施」并把 TC-160 写成「后续」，
但 TC-160/161/162 卡均为 Completed、`docs/development-status.md` 已把 P18
列为「已完成」、`docs/design-execution-engine.md` §6.2 已描述落地行为。
本轮只把 roadmap 的 P18 陈述改到与这三处一致，不改代码。

## 依据

- 规范条款：`docs/development-status.md`「已完成」段、`docs/01-charter.md` INV-01
- 设计/决策：ADR-0112（执行引擎授权）、ADR-0113（条件断点与观察点）
- 上游：TC-160/TC-161/TC-162（status: Completed）

## 变更级别与理由

L0：文档措辞修正，符合既有定义，不触发 ADR 或语言行为变化。

## 设计方案（编码前必填）

1. **改动点与文件**：`docs/plan/roadmap.md` §12 的 P18 条目——状态改为
   「已完成」，补 TC-160/161/162 的交付内容；`docs/development-log.md`
   追加编年；交接记录与本卡。
2. **取向**：以 TC 卡的 `status`、`development-status.md` 与
   `design-execution-engine.md` §6.2 三处为事实源，roadmap 只做同步，
   不改 P17/P19/P20 的既有描述。
3. **兼容性与影响面**：不改任何代码、字节、CLI、诊断或生成物；
   只影响 roadmap 的当前状态陈述。
4. **被否决的方案与理由**：
   - **改 status/design 去迎合 roadmap**：那两处与三张 Completed 卡一致，
     roadmap 是唯一落后的一方。
   - **顺手重排 §12 所有「在办」条目**：超出本轮范围，且 P19/P20 的
     实际状态需要逐卡核对，不能按印象改写。
5. **验证方式**：`check_docs.py`、`doc_version.py --check`、
   `gen_test_docs.py --check`、`check_context_budget.py`；人工核对
   roadmap 的 P18 行与三张已完成卡一致。

## 允许改动的文件（白名单）

- `docs/plan/roadmap.md`
- `docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 改任何 `src/`、`tests/`、`tools/` 文件或生成物。
- 改 P17/P19/P20 的既有陈述。
- 修改 TC-160/161/162 卡或 status 的历史记录。

## 测试计划（先于实现填写）

- 文档修正类，无红阶段；以三处事实源人工核对为判据。
- 失败路径：门禁脚本报版本或索引不一致。

## 验收

- [x] roadmap 的 P18 标为已完成，并列出 TC-159/160/161/162 的交付
- [x] 与 status、design §6.2、三张 Completed 卡口径一致
- [x] 文档门禁通过
- [x] 未提交 git（未获授权）

## 需要同步的文档

- [x] `docs/development-log.md`
- [x] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `docs/plan/roadmap.md` §12：P18 由「待实施」改为「已完成」，补
  TC-160（32/64 位 + `G`，DB013）、TC-161（`E`/`P`/`F` 与 `D` 数据源）、
  TC-162（条件断点与观察点，ADR-0113）。
- 升版：roadmap 0.161→0.162、development-log 0.384→0.385。
- 偏离：无。`development-status.md` 与 design 已正确，未改。
