---
title: APX 批次七：`mov`/`jmp`/`call` 的 REX2 扩面
adr_id: ADR-0180
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0180 APX 批次七：`mov`/`jmp`/`call` 的 REX2 扩面

- **状态**：Accepted（2026-12-02 起草并确认；授权范围 = D1–D5 与 TC-242）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`src/lang_asm.c`、
  `src/lang_disasm.c`、`src/lang_insn_tables.h`（重生成）、`tests/`、`docs/`
- **相关**：ADR-0177（`R2OK`、`{rex2}`、通用 REX2 解码）、
  ADR-0171/0172（REX2 payload 与 EGPR）、ADR-0176（`rN/mN!`）、
  ADR-0032（`mov r64, imm32` 零扩展短形式）、ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

批次四（ADR-0177）把 REX2 做成「同一传统形式的 REX 前缀替换」，
并用数据行标志 `R2OK` 限定哪些形式可达。批次五（ADR-0178）
把 `R2OK` 从 `add` 扩到七条 `arith`，共 77 条传统行；批次六（ADR-0179）
没有再动 REX2。此后 `mov`、`jmp`、`call` 的传统行仍未标 `R2OK`：

- `{rex2} mov rax, rbx` 报 `AS267`，`mov rax, r16` 报 `AS269`，
  而 NASM 3.02 分别编 `D5 08 89 D8`、`D5 48 89 C0`；
- `jmp r16` / `call r16` 同样报 `AS269`，NASM 编 `D5 10 FF E0` /
  `D5 10 FF D0`；
- 反汇编已经把通用 REX2 限定在 `r2ok` 形式，
  但只要这些行没有标，`D5` 字节只能退 `db`。

本批是 `development-status.md`「下一步」
第 1 条的按族扩面，不新增编码种类、不新增装饰符、不新增诊断码。

## 2. 决策

**D1 — 只加数据行标志 `R2OK`，不新增形式。
** `insns.dat` 的 14 条传统 GPR 行改写成 `GPR.R2OK...`：

| 行 | 编码 | 覆盖 |
| --- | --- | --- |
| `mov gprm8,gpr8` / `mov gprmW,gprW` | `88/s`、`89/s` | 寄存器与内存目的 |
| `mov gpr8,gprm8` / `mov gprW,gprmW` | `8A/r`、`8B/r` | 寄存器目的 |
| `mov gpr8,imm` / `gpr16,imm` / `gpr32,imm` | `B0/o+ib`、`B8/o+iw`、`B8/o+id` | 8/16/32 位立即数 |
| `mov gpr64,imm`（三条） | `B8/o+idz`、`C7/0+iz`、`B8/o+io` | 64 位立即数三档 |
| `mov gprm8,imm` / `gprmW,imm` | `C6/0+ib`、`C7/0+iz` | 内存目的立即数 |
| `jmp rm64` / `call rm64` | `FF/4`、`FF/2` | 近间接分支 |

形式数、助记符数、能力键数均不变。`mov` 的段/控制/调试寄存器行、`moffs` 行不进本批；
`jmp`/`call` 的 `imm`（`BR` 行）与 `far` 形式也不进。

**D2 — 编码继续复用 `emit_gpr_form()` 的 REX2 分支。
** `/o` 形式的寄存器号已在 `rmop` 里，payload 的 `B3/B4` 从它取；
`mov` 的 `idz` 形状维持「不发 `REX.W`」。
唯一需要新增判断的路径是 elf64 的 `mov r64, sym` 特例（`emit_gpr_form()`
在进入通用路径前直接发 `0x48|B, B8+rd, imm64 + 重定位`）：
当 `{rex2}` 或寄存器 `code >= 16` 时改发 `D5 <0x08|B3|B4>` +
`B8+rd` + 同一 8 字节字段与同一重定位类型（NASM 实测：`mov rax, sym` = `48 B8 …`、
`mov r16, sym` = `D5 18 B8 …`）。不改通用路径的字节。

**D3 — 反汇编补两处，通用 REX2 解码不改。**
1. `/o` 操作码寄存器的 bit4 目前只从 `rex_b()` 取（bit3），
   `D5 10 B8 …` 会被解成 `rax`；
   改为 `(opc & 7) | rex_b() |(rex2 ? payload & 0x10 : 0)`。
2. `idz` 零扩展形式（`B8+rd id`：W=0、64 位目的、值 0..0xFFFFFFFF）
   在 REX2 下允许解码：`imm_len(10) = 4`；
   `f->imm == 10` 且 `c->rex2` 时跳过 `width_ok(8)`，
   改判「无 `0x66` 且无 `REX.W`」，文本用 64 位寄存器名（EGPR 只注册了
   `r16`–`r31` 的 r64 名字）。重编落回同一条 `idz` 行，字节不变。
   非 REX2 的 `B8` 仍由 `gpr32,imm` 行先命中，`mov eax, 1` 的既有输出不变。

**D4 — 诊断零新增。** `mov rax, [r16]` 仍 `AS264`（EGPR 作内存基址/变址留白）；
`mov r16, ds`、`mov ds, r16` 分别报 `AS106`/`AS105`（操作数形状类；
NASM 接受，见 D5）；`{rex2} jmp rel` 因 `jmp`
现在有同操作数个数的 `r2ok` 形式，不再报 `AS267`，
落到形状不符的既有多匹配诊断（实测 `AS105`），矩阵登记 `gap`。

**D5 — 留白。** `M0=1` 的 0F 映射
REX2（`test`/`imul`/`mul`/`div`/`idiv`、`mov cr/dr`）；
EGPR 作内存基址/变址（`AS264`）；`mov` 的段寄存器（`mov ds, r16`）
与 `moffs` 行；传统 `push`/`pop` 行的 REX2（NASM 的
`push r16` = `D5 10 50` 与本仓 `pushp` 的 `D5 18 50` 不同，
另批）；`{rex2}` 与 `{vex}` 的组合。以上都按族另开 ADR/TC。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 为 `mov`/`jmp`/`call` 复制一套 REX2 数据行 | REX2 与 REX 同操作码、同立即数形状，复制行会让形式数、审计与生成物 diff 全部变化，且 14 条 × 宽度的形状要再对齐一次；前缀替换让行序与择优规则自动复用。 |
| 不给反汇编补 `idz`，让 `mov r16, 1` 走 `C7/iz` | 本仓会发 `D5 10 B8 …`（与 NASM 相同），但自己发出的字节解不回可重编文本，破坏 ADR-0174 D6 的往返约束；改用 `C7` 则每条多 3 字节且与 NASM 字节不同。 |
| 给 EGPR 注册 `r16b`/`r16w`/`r16d` 名字来解 `idz` | `tools/regs.dat` 明确拒收这三个名字，加入会让其它指令误收高位 GPR；本批只解 `idz` 这一种「文本写 r16、字节写 32 位目的」的形状。 |
| 本批把段寄存器行也标 `R2OK` | NASM 接受 `mov ds, r16` / `mov r16, ds`，但 `r64/m16` 的共享宽度与 `mov r16, ds` 的可表达性需要单独定口径，混进来会让本批同时改匹配与宽度规则。 |
| 本批连 `push`/`pop` 一起做 | NASM 的传统 `push`/`pop` REX2（`D5 10 50`）与本仓 `pushp`/`popp`（`D5 18 50`，W=1）形状不同，要先决定两条路径的关系，属独立决策。 |

## 4. 后果

**正面**

- `mov`（寄存器/内存/全部立即数形状）、`jmp`、
  `call` 与 `arith` 一样接受 `{rex2}` 与 EGPR 自动选择，`mov rax, r16` 不再报错或静默截断。
- 数据行是主要改动，编码器只多一处 movabs 特例，
  反汇编只多两处定位/宽度判断。
- `mov r16, 1` 与 NASM 逐字节相同（`D5 10 B8 01 00 00 00`）。

**负面**

- `InsnForm` 的 `r2ok` 置 1 的形式从 88 增加到 102（本批 +14），
  生成表 diff 扩大；ADR-0178 里「共 77 行」
  的口径漏计了 `add` 的 11 行，实际基线是 88，本批以生成表实测数为准。
- 反汇编多一条 `idz` 专用宽度路径，宽度判定从「一条 `width_ok`」
  变成两处口径，后续改 `idz` 时必须同步。
- `mov r16, ds`、`mov [r16], rax`、`{rex2} jmp rel` 与 NASM 仍有差异，
  需在 `syntax-v0.1.md` §9.7 与矩阵标签中登记。

## 5. 复审触发条件

- SDM / NASM 后续版本改变 `mov r64, imm32`
  零扩展形式或 REX2 `idz` 的编码（届时改 D2/D3 与矩阵标签）。
- 段寄存器或 `push`/`pop` 的 REX2 口径确定（届时从 D5 移出另开卡）。
- 反汇编 `idz` 路径与 `r16b/w/d` 名字的取舍发生变化。

## 6. 依据

- 现状与留白：`docs/adr/0177-apx-rex2-egpr-auto.md` D6–D8、
  `docs/development-status.md`「下一步」第 1 条。
- 既有机制：`src/lang_asm.c` `emit_gpr_form()`（REX2 前缀分支与
  movabs 特例）、`src/lang_disasm.c` `parse_rex2()` / `render_kind4()`。
- 取证：NASM 3.02 `-f bin` / `-f elf64` 实测（`temp/probe_rex2_mov*.py`，
  不入库）；字节表见 TC-242。
