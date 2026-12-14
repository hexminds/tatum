---
title: APX 批次八：传统 `push`/`pop` 的 REX2 扩面
adr_id: ADR-0181
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: false
---

# ADR-0181 APX 批次八：传统 `push`/`pop` 的 REX2 扩面

- **状态**：Accepted（2026-12-02T12:55:44+08:00 用户确认「确认开工」；
  范围来自 ADR-0180 D5 留白清单第 4 项）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、
  `src/lang_insn_tables.h`（重生成）、`tests/`、`docs/`；
  预期不改 `src/lang_asm.c` /`src/lang_disasm.c`
- **相关**：ADR-0180 D5（留白清单）、ADR-0177（`R2OK` 与通用 REX2）、
  ADR-0171（`pushp`/`popp` 的 kind=12）、ADR-0172（EGPR 与 `AS264`）、
  ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

ADR-0180 D5 把「传统 `push`/`pop` 行的 REX2」列为留白：
NASM 3.02 的 `push r16` 编 `D5 10 50`、`{rex2} push rax` 编 `D5 00 50`，
而本仓这两条分别报 `AS269` 与 `AS267`；反汇编 `D5 00 50` / `D5 10 50` 退 `db`。

本仓已有 `pushp`/`popp`（ADR-0171 的 kind=12）走 `D5 <payload> 50+r`，
但它的 payload 恒为 W=1（`pushp rax` = `D5 08 50`、
`pushp r16` = `D5 18 50`），与 NASM 的传统 `push`（W=0）
是**不同的编码**。本批只把传统 `push`/`pop` 的既有数据行打开，不碰 `pushp`/`popp`。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_push_rex2*.asm`，产物 `temp/probe_push_rex2*.{bin,lst}`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `push rax` / `push r8` / `push r15` | `50` / `41 50` / `41 57` | 传统基线 |
| `push r16` / `push r24` | `D5 10 50` / `D5 11 50` | B4 / B3+B4 |
| `pop r16` | `D5 10 58` | |
| `{rex2} push rax` / `{rex2} pop rax` | `D5 00 50` / `D5 00 58` | W=0 |
| `{rex2} push ax` / `{rex2} pop ax` | `66 D5 00 50` / `66 D5 00 58` | D16 |
| `{rex2} push r8` / `{rex2} pop r8` | `D5 01 50` / `D5 01 58` | B3 |
| `{rex2} push r15` / `{rex2} pop r15` | `D5 01 57` / `D5 01 5F` | B3 |
| `{rex2} push qword [rax]` | `D5 00 FF 30` | `FF /6` |
| `{rex2} pop qword [rax]` | `D5 00 8F 00` | `8F /0` |
| `{rex2} push word [rax]` | `66 D5 00 FF 30` | D16 |
| `{rex2} pop word [rax]` | `66 D5 00 8F 00` | D16 |
| `pushp rax` / `pushp r16` | `D5 08 50` / `D5 18 50` | kind=12，W=1 |

由此确认：

- 传统 `push`/`pop` 的 REX2 payload **W 恒 0**（D64/D16 使然），
  寄存器号 bit3/bit4 分别进 payload 的 B3/B4；
  `/o` 的操作码低 3 位仍取寄存器号低 3 位。
- 与 `pushp`/`popp` 的分界就是 payload bit3（W）：
  W=0 是传统 `push`/`pop`，W=1 是 `pushp`/`popp`；两套字节空间不重叠。
- 内存形式 `FF /6` 与 `8F /0` 的 payload 只随基址/变址变化；
  EGPR 基址（`push qword [r16]` = `D5 10 FF 30`）仍触发现有 `AS264`。
- 立即数形式不在本批：`{rex2} push 1` = `D5 00 6A 01`、
  `{rex2} push word 1` = `66 D5 00 6A 01`。

## 3. 决策

**D1 — 只给 8 条传统行加 `R2OK`，不新增形式。**

| 行 | 编码 |
| --- | --- |
| `push gpr16` | `GPR.R2OK.NONE:50/o` |
| `push gpr64` | `GPR.R2OK.D64.NONE:50/o` |
| `push m16` | `GPR.R2OK.D16.NONE:FF/6` |
| `push m64` | `GPR.R2OK.D64.B64.NONE:FF/6` |
| `pop gpr16` | `GPR.R2OK.NONE:58/o` |
| `pop gpr64` | `GPR.R2OK.D64.NONE:58/o` |
| `pop m16` | `GPR.R2OK.D16.NONE:8F/0` |
| `pop m64` | `GPR.R2OK.D64.B64.NONE:8F/0` |

`push gpr32`/`m32` 与 `pop gpr32`/`m32` 是 `N64`（只在非 64 位模式可达），
而 REX2 只在 64 位模式存在，故不标。段寄存器的 `FIXED` 行、
立即数行也不标。形式数、助记符数、能力键数均不变。

**D2 — 编码继续复用 `emit_gpr_form()` 的通用 REX2 分支。
** payload 的 W 位由 `width == 8 && !f->d64` 给出：
这 8 行都带 `D64` 或 `D16`，因此 W=0 与 NASM 一致。
`/o` 的寄存器号已进操作码低 3 位，B3/B4 从 `reg->code` 取；
内存行按 `/6`、`/0` 走既有 `emit_modrm()`。
预期零 C 改动；若红阶段发现通用路径缺分支，按任务卡约定停下补方案，不得直接改 C。

**D3 — 反汇编复用通用 REX2 路径，不新增分支。
** `parse_rex2()` 已把 payload 合成为 REX 字段；
非 kind12 的 `D5` 走 class 0 的传统桶，并已有「通用 REX2 只放行 `f->r2ok`」
的门禁（ADR-0177 D6）。`/o` 的 payload.B4（ADR-0180 D3）
与 `width_ok()` 的 D64/D16 规则已经就绪，
因此 `D5 00 50` → `{rex2} push rax`、`D5 10 50` → `{rex2} push r16`、
`66 D5 00 FF 30` → `{rex2} push word [rax]`。
kind12 的 W=1 判定保持不变，`D5 08/09` 仍归 `pushp`/`popp`。

**D4 — 与 `pushp`/`popp` 的边界写死为 payload bit3。
** 传统 `push`/`pop` 的 REX2 一律 W=0；
`pushp`/`popp` 一律 W=1。本批不修改 kind=12 的识别条件，也不把两者合并成一条数据行。

**D5 — 诊断零新增。** `push r16`/`pop r16` 由 `AS269` 转正；
`push qword [r16]` 仍报 `AS264`（EGPR 内存基址留白）；
`{rex2} push 1` 在 8 行转正后不再报 `AS267`，
落到形状不符的既有多匹配诊断（按实测登记矩阵 `gap`）。

**D6 — 留白。** `push`/`pop` 的立即数形式（含既有 `push word 1` 的 `0x66` 缺口）、
段寄存器行、EGPR 内存基址/变址（`AS264`）、32 位模式下的 REX2（硬件不存在）、
`{rex2}` 与 `{vex}` 的组合。以上均另开 ADR/TC。
2026-12-10 补：`push imm` 的 `0x66` 缺口已由 TC-302
/ ADR-0214 关闭**汇编侧**；反汇编仍不渲染 `push imm` 的操作数尺寸，
往返缺口保留。**2026-12-10 再补**：
往返缺口已由 ADR-0215 / TC-303 关闭——默认方言接受 `push word/dword`，
`strict word/qword` 在 `push` 上放开，
反汇编对带 `0x66` 的 `6A/68` 输出尺寸词，`66 6A/68` 可逐字节重编。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 为 REX2 复制一套 `push`/`pop` 数据行 | 与 ADR-0180 §3 同理：同操作码、同立即数形状，复制行会改形式数与生成物 diff，且失去行序/宽度规则的自动复用。 |
| 把传统 `push`/`pop` 并进 `pushp`/`popp` 的 kind=12 | 两者 payload 的 W 位语义相反（传统 W=0、`pushp` W=1），合并后无法同时表达；kind=12 的严格 payload 校验也会被放宽。 |
| 本批连 `push`/`pop` 立即数一起做 | `push word 1` 的 `0x66` 本仓尚未发出且反汇编不渲 `word`，属既有往返缺口；混进来会让本批的失败层无法定位。 |
| 给 `gpr32`/`m32` 也标 `R2OK` | 这些行是 `N64`，在 64 位模式不可达，而 REX2 只在 64 位模式存在，标了也没有可编路径。 |
| 本批把段寄存器与 EGPR 内存基址一起放开 | 需要先决定 `FIXED` 行如何携带 REX2 前缀、以及 `AS264` 的放宽口径，属独立决策。 |

## 5. 后果

**正面**

- `push`/`pop` 的寄存器（16/64 位）与内存（16/64 位）
  形式接受 `{rex2}` 与 EGPR 自动选择，`push r16` 不再报错。
- 改动集中在数据行的 8 个标志位；生成表 diff 可逐行核对。
- 反汇编把 `D5 00/01/10/11 … 50–5F` 与
  `D5 00 FF/8F` 解成可重编文本，与 NASM 字节一致。

**负面**

- `InsnForm` 的 `r2ok` 置 1 的形式从 102 增加到 110，生成表 diff 扩大。
- 通用 REX2 解码会接受一些非规范 payload（如 `/o` 形式里无意义的 X3/R3 位），
  重编回的是规范字节；这与既有 `mov` 的 `/o` 行为一致，
  但本批把该口径扩大到 16 个操作码。
- `push`/`pop` 的立即数、段寄存器与 EGPR 内存基址仍与 NASM 有差异，
  需在 `syntax-v0.1.md` §9.7 与矩阵标签中登记。

## 6. 复审触发条件

- SDM / NASM 后续版本改变传统 `push`/`pop` 的 REX2 编码（届时改 D1/D2）。
- `push`/`pop` 立即数形式或 `push word 1` 的
  `0x66` 缺口被单独修复（届时从 D6 移出并更新矩阵标签）。
  **2026-12-10：汇编侧已由 TC-302 / ADR-0214 关闭；
  反汇编渲染已由 ADR-0215 / TC-303 关闭，该条复审触发已满足。**
- EGPR 内存基址（`AS264`）放开时，`push [r16]` 类字节的判据需要重定。

## 7. 依据

- 现状与留白：ADR-0180 D5、ADR-0177 D6/D8、
  `docs/development-status.md`「下一步」第 1 条。
- 既有机制：`tools/insns.dat` 的 `R2OK`、`src/lang_asm.c` 的
  `emit_gpr_form()`、`src/lang_disasm.c` 的 `parse_rex2()` /
  `render_kind4()`。
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_push_rex2*.asm`，不入库）。
