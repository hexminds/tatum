---
id: TC-188
title: P20 第十二批：VEX 修约（vroundss/sd、vroundps/pd）与 EVEX 无符号转换（vcvt{t,}{ss,sd}2usi）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0132
---

# TC-188 VEX 修约与 EVEX 无符号转换补口

## 状态

Confirmed（2026-11-30，用户在方案确认卡片上选定「确认并开始实现」）

## 目标

补 8 个助记符、12 条数据行：

- VEX 修约：`vroundss`/`vroundsd`（`NDS`、四操作数、`avx`）、
  `vroundps`/`vroundpd`（xmm/ymm、三操作数、`avx`）；
- EVEX 无符号转换：`vcvtss2usi`/`vcvtsd2usi`（`ER`、操作码 `79`）、
  `vcvttss2usi`/`vcvttsd2usi`（`SAE`、操作码 `78`），全部 `LIG`、
  `NM`、`T4`/`T8`、`avx512f`。

编码机制零改动：只用既有 VEX 的 `NDS`/`+ib`/`L_AUTO` 与 EVEX 的
`LIG`/`NM`/`ER`/`SAE`/`T4`/`T8`，以及既有类型词。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-06 诊断带位置）
- 设计章节：`docs/design-insn-tables.md`（VEX/EVEX 规格、元组、`NM`）
- ADR：ADR-0132（本批，Proposed）、ADR-0131 D7（本批范围）、
  ADR-0115 D5（补码须另开 ADR/TC）、ADR-0074 D3
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 8 个语言可见的助记符并改变生成物内容；按
`change-control.md` §1 与 ADR-0115 D5「补码须另开 ADR/TC」，须有
Accepted ADR。BUG-038 是第三方工具的缺陷记录（L0 文档项），随本卡记录。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾按 mnemonic 连续追加 12 行（ADR-0132 D1）。
   - `tools/xref_access.dat`：8 条访存分类（ADR-0132 D2）。
   - `src/lang_insn_tables.h`：重新生成（形式 2588 → 2600、助记符
     1296 → 1304）；不手改。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 20 条 `same`
     （只收无装饰符写法，见 D4/BUG-038）。
   - `tests/unit/test_lang_asm.c`：12 行逐字节、`disp8×4/8`、双宽度、
     高位寄存器、`{er}`/`{sae}` 字节、失败路径与门控负例。
   - `tests/unit/test_lang_disasm.c`：12 条形式的渲染断言 + 整段往返。
   - `.ai/bug-log.md`：追加 BUG-038。
   - 文档：ADR-0132 与索引、`design-insn-tables.md` 批次记录、
     `docs/reference/sources.md`、`development-status.md`、
     `development-log.md`、roadmap、本卡、交接记录。
2. **取向**：全部行为由数据行驱动，不在 C 代码里特判助记符；
   `vroundss/sd` 用四操作数 `NDS`，`vroundps/pd` 用 `vx` 一行覆盖
   128/256；`vcvt*2usi` 用 `r32`/`r64` + `xmm/m32|m64` + `NM` +
   `ER`/`SAE` + `T4`/`T8`。生成器、编码器、反汇编器均不改。
3. **兼容性与影响面**：既有 2588 个形式的字节零变化；新增行只增长
   生成表；不新增扩展键，CPU 表与位序不变；不改诊断码、CLI 与语法。
   审计计数按 ADR-0132 D5 变为 1023/255/599。
4. **被否决的方案与理由**：见 ADR-0132 §3——在 SSE 行上加 VEX、
   `vroundps/pd` 用 `vzx`、给 `vcvt*2usi` 加掩码/广播、截断形式用
   `ER`、复用 `vcvt*2si` 的行、同批做 map 5、用 NASM 装饰符判据、
   扩展审计模板。
5. **验证方式**：NASM 3.02 与 iced-x86 实测字节（ADR-0132 §1 表）；
   矩阵约 20 条逐字节相同；单测覆盖 12 行与五条口径；反汇编整段往返；
   装饰符字节由 iced 判责（BUG-038）；审计 `--check` 为 1023/255/599；
   `check_insn_tables.py` 通过；Debug/Release CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0132-vround-and-unsigned-convert.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-188-vround-unsigned-convert.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `.ai/bug-log.md`
- `docs/reference/sources.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-28.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改 `src/lang_asm.c`、`src/lang_disasm.c`、`tools/gen_insn_tables.py`、
  `tools/cpus.dat`、`src/lang_cpu_tables.h`。
- 不得改既有形式的字节。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：12 行各至少一条寄存器 + 一条 `disp8`
    内存（`ss`/`ps`：`[rax+4]`→`01`、`[rax+64]`→`10`；`sd`/`pd`：
    `[rax+8]`→`01`、`[rax+64]`→`08`）；`vroundps` 的 xmm/ymm 双宽度；
    高位寄存器（VEX 用 `xmm15`，EVEX 用 `xmm16/31`）；`vcvtsd2usi`
    的 `{rn-sae}` 与 `vcvttsd2usi` 的 `{sae}` 字节。
  - `tests/unit/test_lang_disasm.c`：12 行 DecCase + 整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 20 条默认 `same`；
    装饰符写法**不入矩阵**（NASM 3.02 拒收，BUG-038）。
- 红阶段命令与预期失败：先加矩阵与单测用例，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`
  预期新增助记符报 `AS121` 而失败。
- 失败路径：
  - `vroundss xmm0, xmm1, xmm2`（缺 `imm8`）；
  - `vroundps zmm0, zmm1, 3`（无 EVEX 形态）；
  - `vroundps xmm0, ymm1, 3`（同一形式内 `vx` 必须等宽）；
  - `vcvtss2usi ax, xmm0`（目的须 32/64 位）；
  - `vcvtsd2usi eax, dword [rax]`（`sd` 源须 64 位内存）；
  - `vcvtss2usi rax{k1}, xmm0`（GPR 目的不支持掩码）；
  - `cpu sse41` 下 `vroundps`、`cpu avx512f` 下 `vcvtsd2usi` 的
    能力缺口负例。

## 验收

- [x] 红阶段：先写测试并看到失败（`ctest -C Debug -R
      "test_lang_asm|test_lang_disasm|nasm_syntax_matrix"`：三者均失败，
      新增助记符报 `AS121`、矩阵命中不符）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 9652、
      `test_lang_disasm` 2513、`nasm_syntax_matrix` 439 条 / 逐字节
      相同 417 / 不符 0）
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest（各 284/284）
- [x] 生成物已重新生成并通过检查脚本（2600 形式 / 1304 助记符）
- [x] 受控文档已升版且本卡只做一轮 `+0.1`：
      `docs/adr/README.md` 1.54→1.55、`docs/design-insn-tables.md`
      0.63→0.64、`docs/plan/roadmap.md` 0.117→0.118、
      `docs/development-status.md` 2.85→2.86、
      `docs/development-log.md` 0.267→0.268、
      `docs/reference/sources.md` 0.4→0.5、审计报告 1.1→1.2
- [x] BUG-038 已记入 `.ai/bug-log.md`，`sources.md` 有指针
- [ ] 提交信息含 type 前缀与编号锚点（TC-188 / ADR-0132 / BUG-038）
      —— 待用户授权后执行
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）

## 需要同步的文档

- [x] `docs/development-status.md`（快照与关键数字：199 份 / 3843 处 ID /
      132 条 ADR）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/design-insn-tables.md`（批次记录与 VEX/EVEX 口径）
- [x] `docs/adr/README.md`（索引加 0132）
- [x] `docs/plan/roadmap.md`（P20 第十二批）
- [x] `docs/reference/sources.md`（NASM 缺陷 S-02 指针）
- [x] `.ai/bug-log.md`（BUG-038）

## 实际改动 / 偏离项（完成后填写）

- `tools/insns.dat`：追加 12 行（4 个 `vround*` + 8 条 `vcvt*2usi`）。
- `tools/xref_access.dat`：追加 8 条访存分类。
- `src/lang_insn_tables.h`：重新生成，2588→2600 形式、1296→1304 助记符；
  类型词与 CPU 表不变。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 25 条（414→439）；
  装饰符写法按设计不入矩阵。
- `tests/unit/test_lang_asm.c`：9652 checks；覆盖 12 行、`disp8×4/8`、
  双宽度、高位寄存器、ER/SAE 字节与 9 条负例。
- `tests/unit/test_lang_disasm.c`：2513 checks；13 条 DecCase + 1 组往返
  （含 `{sae}`/`{rn-sae}`）。
- `.ai/bug-log.md`：BUG-038。
- 文档：ADR-0132（Accepted）与索引、`design-insn-tables.md`、
  `roadmap.md`、`development-status.md`、`development-log.md`、
  `reference/sources.md`、审计报告（1023/255/599）。
- **偏离项**：无。审计报告重新生成时脚本回写 `version: 0.1`，按
  `doc_version` 口径手工恢复为 `1.2`（`--check` 不比较 front-matter，
  逐字节正文一致）。
