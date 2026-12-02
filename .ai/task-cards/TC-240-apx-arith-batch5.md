---
card_id: TC-240
title: P21 批次五：`arith` 其余成员的 EVEX 形式与 REX2 扩面
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0178, ADR-0174, ADR-0175, ADR-0176, ADR-0177]
related_task: [P21 批次五]
related_inv: [INV-01, INV-02, INV-03, INV-04]
---

# TC-240 P21 批次五：`arith` 其余成员的 EVEX 形式与 REX2 扩面

## 状态

Confirmed（2026-12-02 用户确认开工；ADR-0178 已置 Accepted）。

## 目标

按 ADR-0178 D1–D9 为 `arith` 其余成员补齐 APX 支持：

- `or`/`and`/`sub`/`xor`/`adc`/`sbb` 六条获得与 `add` 同形的 30 条 EVEX
  形式；前四条带 `NFOK`，`adc`/`sbb` 不带。
- `cmp` 不新增 EVEX 形式，`cmp {evex}` / `cmp {nf}` 继续报 `AS266`。
- 七条 `arith` 的 11 条传统行加 `R2OK`，`{rex2}` 与 EGPR 自动选择
  从 `add` 扩到整族；`cmp {rex2} rax, rbx` = `d5 08 39 d8`。
- 既有 `add` 行、无装饰符源码与未标 `R2OK` 的指令族字节零变化。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04）
- 设计章节：`docs/design-insn-tables.md`（编码种类、行序、`R2OK`）、
  `docs/syntax-v0.1.md` §9（`{evex}`/`{nf}`/`{rex2}` 与偏离清单）
- ADR：ADR-0178（本批，须 Accepted）、ADR-0174（`NFOK`/`SEL`）、
  ADR-0175（NDD3/NDM/`NOOPT`）、ADR-0176（`ibs`/`iz`）、ADR-0177（`R2OK`）
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_b5*.asm`，不入库）

## 变更级别与理由

L2：新增用户可见的 EVEX 形式（`{evex}`/`{nf}`）与 REX2 自动选择
（`{rex2}`/EGPR），改变 `or`/`and`/`sub`/`xor`/`adc`/`sbb`/`cmp` 的可用
语法与字节；按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：把 `$group arith` 拆成 `$group arithnf`
     （`or`/`and`/`sub`/`xor`，41 条模板）与 `$group arithcc`
     （`adc`/`sbb`，41 条模板）；`cmp` 的 11 条传统行显式书写。
     六条 EVEX 各 30 行；七条传统 11 行加 `GPR.R2OK`。
   - `tools/xref_access.dat`：六条同时有 2/3 操作数形式，按 TC-236 先例
     拆成 `:2` 与 `:3` 两档（生成器硬输入，缺项拒绝生成）。
   - `src/lang_insn_tables.h`：由 `python tools/gen_insn_tables.py` 重生成，
     不手改。
   - `tests/unit/test_lang_asm.c`：新增 TC-240 字节用例（六条代表性
     2op/NDD3/NDM/立即数/`{nf}`/`{rex2}`）与负例。
   - `tests/unit/test_lang_disasm.c`：新增 EVEX/REX2 解码用例与往返表。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc240-*`，含
     `adc/sbb {nf}` 与 `cmp {evex}` 的 `nasm_err` 标签。
   - 文档：ADR-0178 / ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `development-status.md`、`development-log.md`、审计报告（若数字变化）、
     本卡与会话交接。
2. **取向**
   - 只改数据行：EVEX 路径复用 `SEL`/`NFOK`/`NOOPT`/role 4/5/`ibs`/`iz`；
     REX2 路径复用 ADR-0177 的 `R2OK` + `D5 payload`。
   - 组模板的 opcode 用 `{p}`/`{p+1}`/`{p+2}`/`{p+3}`，立即数组号用
     `{p//8:X}`，不写死 `/0`。
   - 同一助记符的形式必须连续：组 A 全部 41 行 → 组 B 全部 41 行 →
     `cmp` 11 行。
   - 预计不改 `src/lang_asm.c` / `src/lang_disasm.c`、不新增诊断码。
3. **兼容性与影响面**
   - 无装饰符、无 EGPR 的既有源码字节零变化；`add rax, rbx` 仍
     `48 01 d8`，`cmp rax, rbx` 仍 `48 39 d8`。
   - 形式数 3561 → 3741；生成表整体重写；助记符数与能力键数不变。
   - 审计模板若覆盖这些形状，统计会变化；报告必须重生成并 `--check`。
   - 受影响旧路径：`insn_db_lookup()` 的表序、反汇编候选顺序；靠
     同一助记符连续与逐字节对拍兜底。
4. **被否决的方案与理由**：见 ADR-0178 §4——单组模板无法表达逐成员
   `NFOK`；180 行显式数据重复；给 `cmp` 补 EVEX 无 NASM 字节契约；
   REX2 拆卡会留下同族不一致；给 `$group` 加能力位成本更高。
5. **验证方式（用例名 + 期望值来源）**
   - 逐字节来源：ADR-0178 §2 的 NASM 3.02 实测表：
     `tc240-or-evex`（`62 f4 fc 08 0b c3`）、`tc240-and-evex`、
     `tc240-sub-evex`、`tc240-xor-evex`、`tc240-adc-evex`、
     `tc240-sbb-evex`；`tc240-*-ndd3`；`tc240-*-ndm`；
     `tc240-*-imm`；`tc240-*-nf`；`tc240-*-rex2`。
   - 负例：`adc {nf}` / `sbb {nf}`（`AS265`）、
     `cmp {evex}` / `cmp {nf}`（`AS266`）、`{rex2}`+`{evex}`（`AS268`）、
     `bits 32` 的 `{rex2}`（`AS270`）、`or {rex2} ah, al`（`AS166`）、
     `or rax, [r16]`（`AS264`）、`mov rax, r16`（`AS269`，本批不变）。
   - 往返：EVEX 文本重编字节不变（含 `{nf}`、NDD3、NDM、`strict`）；
     REX2 文本恒带 `{rex2}`；`cmp {rex2}` 往返。
   - 回归：完整 Debug/Release CTest、`nasm_syntax_matrix.py`、
     `iced_check.py`、审计 `--check`、`check_insn_tables.py`、
     `gen_insn_tables.py --check`、文档门禁、`git diff --check`。

## 白名单（允许改动的文件）

- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（生成物，只重生成）
- `tests/unit/test_lang_asm.c` / `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0178-apx-arith-batch5.md` / `docs/adr/README.md`
- `docs/syntax-v0.1.md` / `docs/design-insn-tables.md`
- `docs/development-status.md` / `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅数字变化时）
- `.ai/task-cards/TC-240-apx-arith-batch5.md` / `.ai/sessions/`

## 明确禁止

- 不手改 `src/lang_insn_tables.h`，只重生成。
- 不改 `add` 的既有行、不改 `cmp` 的传统字节、不给 `cmp` 增加 EVEX。
- 不新增诊断码；不改 `{evex}`/`{nf}`/`{rex2}` 的既有语义。
- 不扩大范围到 `test`、`inc`/`dec`/`neg`/`not`/`shl` 或 REX2 其它族。
- 如需改 `src/lang_asm.c` / `src/lang_disasm.c`，先改本卡与 ADR 方案，
  不得直接写入。
- 通用禁止项引用 AGENTS.md §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lang_asm.c` 的 TC-240 块、
  `tests/unit/test_lang_disasm.c` 的 TC-240 解码/往返块、
  `tests/compare_nasm/nasm_syntax_matrix.py` 的 `tc240-*`。
- 红阶段命令与预期失败：
  - `or {evex} rax, rbx`、`adc {evex} rax, rbx`、`cmp {evex} rax, rbx`
    → `AS266`。
  - `or {nf} rax, rbx` → `AS266`。
  - `or {rex2} rax, rbx`、`cmp {rex2} rax, rbx` → `AS267`。
  - 单元用例按上述现状断言失败，记录失败数。
- 失败路径：`adc/sbb {nf}` → `AS265`；`cmp {evex}` / `cmp {nf}` →
  `AS266`；`{rex2}`+`{evex}` → `AS268`；`bits 32` 的 `{rex2}` →
  `AS270`；`or {rex2} ah, al` → `AS166`；`or rax, [r16]` → `AS264`；
  `mov rax, r16` → `AS269`。

## 验收

- [x] 红阶段：先写测试并看到失败（记录命令 + 失败数）
- [x] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行完整验证：
      重生成 + `check_insn_tables.py` + NASM/iced 逐字节核对 +
      完整 Debug/Release ctest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`（沿用 TC-239 已做的一轮升版，
      按 AGENTS §8 未提交前不二次升版）
- [ ] 提交信息含 type 前缀与编号锚点（等提交授权）
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/adr/README.md`（ADR-0178 行）
- [x] `docs/syntax-v0.1.md` §9（六条 EVEX、七条 REX2、`cmp` 留白）
- [x] `docs/design-insn-tables.md`（组拆分与行序记录）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（审计 `--check`
      一致，数字无变化，未改）
- [x] `docs/development-status.md`（快照）
- [x] `docs/development-log.md`（编年条目）
- [ ] `.ai/sessions/`（交接）

## 实际改动 / 偏离项（完成后填写）

**红阶段**：`cmake --build build --config Debug` 后
`test_lang_asm` 41 项失败、`test_lang_disasm` 28 项失败（全部为本卡新增
用例）。

**绿阶段**：改 `tools/insns.dat` 与 `tools/xref_access.dat`、重生成
`src/lang_insn_tables.h`（3741 形式）后，`test_lang_asm` **13307**、
`test_lang_disasm` **8641** 全绿；矩阵 **1470** 条、与 EXPECT 不符 0；
iced 276 例 0 mismatch；Debug/Release 各 **284/284**、0 warning。

**偏离项**：白名单原缺 `tools/xref_access.dat`。该文件是生成器的硬输入，
六条助记符出现 3 操作数形式后必须按 TC-236 先例拆档，否则
`gen_insn_tables.py` 直接拒绝生成。已把该文件补进白名单，未改动其它
范围。`src/lang_asm.c` / `src/lang_disasm.c` 未改，诊断码零新增，符合
ADR-0178 D6–D8 的预期。
