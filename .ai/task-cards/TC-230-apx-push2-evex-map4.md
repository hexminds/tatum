---
card_id: TC-230
title: P20 第四十七批（首批）：APX PUSH2/POP2 的 EVEX map4 四形式
level: L3
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0170]
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-230 APX PUSH2/POP2 首批：EVEX map4 四形式

## 状态

Confirmed（2026-12-02T00:27:19+08:00 用户经选项卡片选定「APX push2
前置方案」，2026-12-02T00:51:35+08:00 确认「按方案开工」；ADR-0170
已置 Accepted，可以写实现代码）
Completed（2026-12-02T01:27:37+08:00 用户授权提交推送，提交 `bfb642a`，
`origin/master...HEAD` = 0/0；卡内实现与验证均已收口）

## 目标

按 ADR-0170 D1/D2 补 `push2` / `push2p` / `pop2` / `pop2p` 四条 EVEX map4
形式（仅 R0–R15），放行生成器与反汇编的 map4 路径，新增 `apx` 能力键；
`pushp` / `popp`（REX2）与 EGPR R16–R31 留后续批次。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03）
- 设计章节：`docs/design-insn-tables.md`（VEX/EVEX 形式、NDD 角色、map 表）、
  `docs/syntax-v0.1.md` §9
- ADR：ADR-0170（本批，须 Accepted）；ADR-0115（审计 D5）、ADR-0054
  （取证层级）、ADR-0003（生成物）、ADR-0133（EVEX map5/6）、ADR-0153
  （新 kind 的拆批先例）、ADR-0143（NASM 显式前缀）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_apx_push.py`、
  `temp/probe_apx_push2.py`）

## 变更级别与理由

L3：新增编码映射（`M4`）、反汇编 map 放行与 `apx` 能力键，涉及
`tools/gen_insn_tables.py`、`src/lang_disasm.c` 与生成物契约；按
`change-control.md` §1 必须有 Accepted 的 ADR。编码器主体
`emit_evex_prefix()` 已有 map/扩展位支持，不改。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾新增 `apx APX x86-64 ortho 64`，
     不挂现有 CPU 型号。
   - `tools/insns.dat`：新增四行（NDD + 固定组，`r64,r64`）：
     `EVEX.NDD.NP.M4:FF/6`、`EVEX.NDD.W.NP.M4:FF/6`、
     `EVEX.NDD.NP.M4:8F/0`、`EVEX.NDD.W.NP.M4:8F/0`，均挂 `apx`。
   - `tools/xref_access.dat`：纯寄存器形式，无需显式行（生成器自动 `- -`）。
   - `tools/gen_insn_tables.py`：`MAP` 增 `M4: 4`，`ENC_EVEX_RE` 映射
     alternatives 增 `M4`。
   - `src/lang_disasm.c`：`parse_evex()` 放行 `mm == 4`；`BUCKET_MAPS`
     仍为 11（map4 已在范围内）。
   - 生成物：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h` 由生成器重写。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py` 新增 `tc230-*` 正负例。
   - 文档：ADR-0170 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     覆盖审计报告、交接记录。
2. **取向**
   - 先做 R0–R15；vvvv 取首操作数（NDD），ModRM.rm 取次操作数。
   - `push2p`/`pop2p` 只用 `W` 标志区分 P1 的 W 位，不新增编码种类。
   - 不改 `emit_evex_prefix()`；不引入 map12；不支持冒号别名与显式前缀。
3. **兼容性与影响面**
   - 纯增量：四条由 `AS121` 转为可编，既有字节零变化（新助记符）。
   - 预期能力键 102→103、形式 3523→3527、助记符 1707→1711；
     审计候选 20→16、两侧成功 1258→1262、未定 599 不变。
   - `pushp`/`popp` 仍报 `AS121`，不得被 EVEX 行误命中。
4. **被否决的方案与理由**：见 ADR-0170 §4——六条一次补完、只改数据表、
   用 `FIXED` 表达 REX2、EGPR 名字不挂能力键。
5. **验证方式**
   - 期望字节：`push2 rax,rbx` `62 f4 7c 18 ff f3`、`push2p` `62 f4 fc 18 ff f3`、
     `pop2` `62 f4 7c 18 8f c3`、`pop2p` `62 f4 fc 18 8f c3`；
     交叉 `rbx,rax` 为 `62 f4 64 18 {ff f0,8f c0}`。
   - 负例：内存/立即数/单操作数/32 位寄存器/`bits 32`/`pushp`/`popp`。
   - 红→绿、审计 `--check`、Debug/Release CTest 284/284、0 warning、
     三判据不退化、文档门禁与 `git diff --check` 全绿。

## 白名单（允许改动的文件）

- `tools/cpus.dat` / `tools/insns.dat` / `tools/xref_access.dat`
- `tools/gen_insn_tables.py` / `src/lang_disasm.c`
- `src/lang_insn_tables.h` / `src/lang_cpu_tables.h`（生成物）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `docs/adr/0170-apx-push2-pop2-prelude.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` / `docs/plan/roadmap.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-230-apx-push2-evex-map4.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T01:04:33+08:00）：
  - `tools/cpus.dat`：`[isa]` 末尾新增 `apx`（父级 `x86-64`，不挂型号）。
  - `tools/insns.dat`：新增四行 `push2`/`push2p`/`pop2`/`pop2p`，规格
    `EVEX.LIG.NDD.B1.[W.]NP.M4:<FF/6|8F/0>`，挂 `apx`。
  - `tools/gen_insn_tables.py`：`MAP` 与 `ENC_EVEX_RE` 放行 `M4`；新增
    `B1` 标志与 `InsnForm.evexb` 字段（仅 B1 行输出该字段，生成表 diff 小）。
  - `src/lang_asm.c`：EVEX.b 由 `f->evexb` 固定置 1；`src/lang_disasm.c`：
    `parse_evex()` 放行 map4，B1 形式不渲染 `{sae}`。
  - 生成物重跑：1711 助记符 / 3527 形式 / 103 能力键，`insns.dat` 4300 行。
  - 测试：`test_lang_asm` 12881、`test_lang_disasm` 7865；
    矩阵新增 6 条 `tc230-*`，全量 1313（1289 same、不符 0）。
  - 文档：ADR-0170 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
    `roadmap.md`、`development-status.md`、`development-log.md`、
    覆盖审计报告与交接记录同步。
- 验证：红阶段 8 项汇编失败、6 项反汇编失败、矩阵 6 条不符；绿阶段
  Debug/Release 各 **284/284**、0 warning；审计 1262 / 16 / 599 且
  `--check` 一致；文档门禁与生成物 `--check` 全绿。
- 偏离项：ADR-0170 草案未预见 `B1` 与 `LIG`，实现期按 NASM 字节与
  `cpu apx` 门控需要补出，已回写 ADR 与语法文档（非未记录偏离）。
  `pushp`/`popp` 的 REX2 路径、EGPR R16–R31 与冒号别名仍留后续批次。
