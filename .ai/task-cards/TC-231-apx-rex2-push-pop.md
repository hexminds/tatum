---
card_id: TC-231
title: P20 第四十七批（批次二）：APX PUSH/POP 的 REX2 两形式
level: L3
status: Completed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0171, ADR-0170]
related_task: [P20 §12]
related_inv: [INV-01, INV-02, INV-03]
---

# TC-231 REX2 PUSH/POP 两条：ADR-0170 批次二

## 状态

Confirmed（2026-12-02T01:30:17+08:00 用户经选项卡片选定
「REX2 pushp/popp」，2026-12-02T01:32:14+08:00 确认「按方案开工」；
ADR-0171 已置 Accepted，可以写实现代码）
Completed（2026-12-02T01:44:47+08:00 红→绿与全量验证完成，文档已收口；
2026-12-02T01:47:41+08:00 用户授权提交推送，提交 `9b3d056`，
`origin/master...HEAD` = 0/0）

## 目标

按 ADR-0171 D1–D5 补 `pushp r64` 与 `popp r64` 两条单操作数 REX2 形式
（R0–R15），新增 `kind=12` 并让反汇编识别 `D5` 前缀；EGPR R16–R31 与
冒号/双操作数别名留后续批次。预期审计候选 16→14。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03）
- 设计章节：`docs/design-insn-tables.md`（编码种类、生成表契约）、
  `docs/syntax-v0.1.md` §9
- ADR：ADR-0171（本批，须 Accepted）、ADR-0170（三批边界与 D5）、
  ADR-0153（新 kind 拆批先例）、ADR-0054（取证层级）、ADR-0115（D5）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_rex2.py`、
  `temp/probe-rex2/`）

## 变更级别与理由

L3：新增编码种类（kind=12）和两个前端的 `D5` 路径，涉及
`tools/gen_insn_tables.py`、`src/lang_asm.c`、`src/lang_disasm.c` 与
生成物契约；按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：新增两行 `pushp r64 REX2.50/r apx`、
     `popp r64 REX2.58/r apx`。
   - `tools/gen_insn_tables.py`：新增 `ENC_REX2_RE`，解析 `REX2.<base>/r`
     为 `kind=12`、`opc=<base>`；生成 `InsnForm` 的 kind 字段。
   - `src/lang_asm.c`：新增 `emit_rex2_form()`，按
     `D5, 0x08 | R, (f->opc | (reg & 7))` 顺序发射；仅 64 位模式、`code < 16`。
     在 `encode_insn()` 的形式分派里接 `kind == 12`。
   - `src/lang_disasm.c`：64 位模式识别 `D5`；严格校验 payload 仅
     `08`/`09`，按操作码 `50`/`58` 分派 kind=12；新增 `render_kind12()`
     并登记到 `render_form()` 的 switch。
   - 生成物：`src/lang_insn_tables.h` 由生成器重写（能力键数不变）。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py` 新增 `tc231-*` 用例。
   - 文档：ADR-0171 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     覆盖审计报告与会话交接。
2. **取向**
   - 只做 R0–R15，单操作数；`pushp rax, rbx` 是 NASM 的 `push2p` 改名，
     本卡拒绝，不引跨编码别名。
   - 不新增能力键，`cpu apx` 门控沿用 TC-230。
   - 反汇编对 payload bit4=1（R16–R31）按不可解码退回 `db`，不渲染寄存器名。
3. **兼容性与影响面**
   - 纯增量：两条由 `AS121` 转为可编；`push2`/`pop2` 四行既有字节零变化。
   - 预期助记符 1711→1713、形式 3527→3529；能力键 103 不变；
     审计两侧成功 1262→1264、候选 16→14、未定 599 不变。
   - `D5` 目前不是已识别前缀，需确认不与既有指令前缀冲突；见红阶段失败证据。
4. **被否决的方案与理由**：见 ADR-0171 §4——复用 `FIXED`、塞进 EVEX
   map4、本批顺带做 EGPR、接受双操作数别名。
5. **验证方式**
   - 期望字节：`pushp rax` `d5 08 50`、`pushp rbx` `d5 08 53`、
     `pushp r8` `d5 09 50`、`pushp r15` `d5 09 57`、`popp rax` `d5 08 58`、
     `popp r15` `d5 09 5f`。
   - 负例：32/16 位模式、`eax`/`ax`、内存、立即数、零/双操作数、
     `cpu apx` 之外的 `AS083`、`d5 18 50` 暂不解码。
   - 红→绿、审计 `--check`、Debug/Release CTest 284/284、0 warning、
     三判据不退化、文档门禁与 `git diff --check` 全绿。

## 白名单（允许改动的文件）

- `tools/insns.dat` / `tools/gen_insn_tables.py`
- `src/lang_asm.c` / `src/lang_disasm.c`
- `src/lang_insn_tables.h`（生成物；`lang_cpu_tables.h` 预期不变）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `docs/adr/0171-apx-rex2-push-pop.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md` / `docs/plan/roadmap.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/task-cards/TC-231-apx-rex2-push-pop.md` / `.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

- 实际改动（2026-12-02T01:44:47+08:00）：
  - `tools/insns.dat` 新增两行 `pushp r64 REX2.50/r apx`、
    `popp r64 REX2.58/r apx`；`tools/gen_insn_tables.py` 新增
    `ENC_REX2_RE`、kind=12 分支与「单行 r64」校验。
  - `src/lang_asm.c` 新增 `emit_rex2_form()`，按
    `D5, 08|reg[3], opc|reg[2:0]` 发射；仅 64 位模式、`code < 16`，
    并在匹配阶段排除非 64 位。
  - `src/lang_disasm.c` 新增 `parse_rex2()` 与 `render_kind12()`；
    `D5` 按 REX2 解析、payload 只收 08/09、`c->opc` 归一为基操作码；
    `BUCKET_CLASSES` 4→5，kind=12 独占 class 4 避开 50/58 的 push/pop 冲突。
  - 生成物重跑：1713 助记符 / 3529 形式 / 103 能力键（键数不变），
    `insns.dat` 4302 行，生成表 diff 仅两行。
  - 测试：`test_lang_asm` 12911、`test_lang_disasm` 7923；矩阵新增
    6 条 `tc231-*`，全量 1319（1295 same、不符 0）。
  - 文档：ADR-0171 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
    `roadmap.md`、`development-status.md`、`development-log.md`、
    覆盖审计报告与会话交接同步。
- 验证：红阶段 8 项汇编失败、6 项反汇编失败、矩阵 6 条不符；绿阶段
  Debug/Release 各 **284/284**、0 warning；审计 1264 / 14 / 599 且
  `--check` 一致；文档门禁与生成物 `--check` 全绿。
- 偏离项：NASM 的双操作数 `pushp rax,rbx` 实为 `push2p` 改名，本卡按
  ADR-0171 D6 拒收（不在审计模板内，登记为已知偏离）；R16–R31 的
  payload bit4=1 暂按不可解码退回 `db`，留 ADR-0170 D6 批次。
