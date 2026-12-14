---
adr_id: ADR-0204
title: 形式级审计剩余 reject 的口径修正
version: 1.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: true
---

# ADR-0204 形式级审计剩余 reject 的口径修正

## 状态

Accepted（2026-12-03，用户在「按 §4.2 补 7 条」
与「按 §11 全补 29 条」之间选定前者）。

## 背景

- `docs/comparison/insn-form-gap-audit-2026-12.md` §4.2 已判定：
  32 位模式接受 AMX/TMM 这类 64 位形式属 NASM 宽松（tatum 的 `AS234` 正确），
  `pop cs` 属 NASM 接受 8086 形态、超范围。
- TC-288 后重跑 `tools/probes/insn_form_census.py`，
  117 条 `gap_reject` 中 §11 写作「64 宽松 + 24 非目标 + 29 后续卡」。
- 实测分组为：64 条宽松（不含 `pop cs`）、24 条非目标、29 条剩余。
  后者实际是 4 条 APX ND 别名 + 3 条 MSR imm32 + 21 条 AMX
  32 位 `AS234` + 1 条 `pop cs`。§11 的宽松清单写了 `pop cs` 但计数未含它，
  又把已被 §4.2 判为宽松的 AMX 21 条列进后续卡，形成内部冲突。

## 决策

1. **以 §4.2 的既有判定为准**：AMX 21 条 32 位 `AS234` 与
   `pop cs` 继续视为 NASM 宽松/超范围，不补码、不改 AMX 的 `B64` 门控。
2. **本轮真实缺口只有 7 条**：`push`/`pushp`/`pop`/`popp`
   的 `reg64,reg64` ND 别名 4 条，
   以及 `rdmsr`/`urdmsr`/`uwrmsr` 的 imm32 形式 3 条。
3. **修正审计 §11**：分类改为「86 宽松（64 + AMX 21 + `pop cs` 1）
   + 24 非目标 + 7 后续卡」，并把 §11 的不一致写法改为与 §4.2 一致；
     在审计中保留发现过程，便于复核计数来源。
4. **不改 ADR-0196**：该 ADR 已更正过 XED 的 map7 误记，
   本轮 MAP7 支持仅用于 MSR imm32，与 APX `ccmp`/`ctest` 的 map4 无关。

## 备选方案与否决理由

- **按 §11 字面全补 29 条**：需要给 AMX 去掉 `B64` 门控并补 `pop cs`，
  直接推翻 §4.2 与「AMX 仅 64 位」的既有结论，
  且无新证据证明 AMX 在 32 位模式可执行。否决。
- **保留 §11 原样、只在任务卡里说明**：会让受控文档内部数字互相矛盾，
  违反 INV-01（规范、实现、测试描述一致）。否决。
- **先裁决 AMX 32 位合法性再动**：
  用户已明确选择按 §4.2 口径收口，本轮不再另起只读调查。否决。

## 负面后果

- 原计划的 29 条缩为 7 条；若将来要补 AMX 32 位或 `pop cs`，
  必须先立新 ADR 改判 §4.2，不能借本轮直接落地。
- 审计 §11 的计数被改写，旧会话/交接里引用的「29」
  将成为历史说法；由本 ADR 与编年说明来路。

## 复审触发条件

- 出现 AMX 在 32 位模式可执行的硬件实测或 SDM 明文；
- `pop cs` 在 32 位模式的合法性被重新立为需求；
- 形式审计再次复跑后剩余 `gap_reject` 的分类与本节数字不符。

## 出处

- `docs/comparison/insn-form-gap-audit-2026-12.md` §4.2、§11。
- `tools/probes/insn_form_census.py` 重跑结果：
  `temp/probes/insn_form_census_current.json`（same 10753 / reject 117 /
  diff 20）。
- `AGENTS.md` §10（发现不一致先停、记录、等决策）。
