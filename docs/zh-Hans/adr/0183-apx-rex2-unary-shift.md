---
title: APX 批次十：传统一元与移位指令的 REX2 扩面
adr_id: ADR-0183
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0183 APX 批次十：传统一元与移位指令的 REX2 扩面

- **状态**：Accepted（2026-12-02 用户确认「确认开工」；
  授权范围 = 本 ADR D1–D6 与 TC-245）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、
  `src/lang_insn_tables.h`（重生成）、`tests/`、`docs/`；
  预期不改 `src/lang_asm.c` / `src/lang_disasm.c`
- **相关**：ADR-0182 D6 / ADR-0181 D6 / ADR-0180 D5（留白清单）、
  ADR-0177（`R2OK` 与通用 REX2）、
  ADR-0179（同族 EVEX 形状）、ADR-0172（EGPR 与 `AS264`）、
  ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

ADR-0179 给 `inc`/`dec`/`neg`/`not` 与八条移位补了 EVEX（APX 整数提升）
形状，但它们的传统行一直没标 `R2OK`。因此：

- `{rex2} inc rax`、`{rex2} shl rax, cl` 报 `AS267`；
- `inc r16`、`shl r16, 2`、`not r16` 报 `AS269`；
- 反汇编遇到 `D5 08 FF C0` 一类字节只能退 `db`。

NASM 3.02 对这些形状全部接受。
本批是 `development-status.md`「下一步」
第 1 条的按族扩面，不新增编码种类、不新增形式、不新增诊断码。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_unary_shift_rex2*.asm`，产物 `*.bin`/`*.lst`
（不入库）。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `{rex2} inc rax` / `{rex2} inc ax` / `{rex2} inc al` | `D5 08 FF C0` / `66 D5 00 FF C0` / `D5 00 FE C0` | `FF /0`、`FE /0` |
| `{rex2} inc qword [rax]` | `D5 08 FF 00` | 内存目的 |
| `inc r16` / `dec r16` | `D5 18 FF C0` / `D5 18 FF C8` | B4 自动选择 |
| `{rex2} dec eax` | `D5 00 FF C8` | W=0 |
| `{rex2} neg rax` / `{rex2} neg ax` / `{rex2} neg al` | `D5 08 F7 D8` / `66 D5 00 F7 D8` / `D5 00 F6 D8` | `F7/3`、`F6/3` |
| `{rex2} not rax` / `{rex2} not al` | `D5 08 F7 D0` / `D5 00 F6 D0` | `F7/2`、`F6/2` |
| `neg r16` / `not r16` | `D5 18 F7 D8` / `D5 18 F7 D0` | B4 |
| `{rex2} shl rax, cl` | `D5 08 D3 E0` | `D3 /4` |
| `{rex2} shl rax, 1` | `D5 08 D1 E0` | 隐式 1 走 `D1` |
| `{rex2} shl rax, 2` | `D5 08 C1 E0 02` | `C1 /4+ibu` |
| `{rex2} shl ax, cl` / `{rex2} shl al, 1` | `66 D5 00 D3 E0` / `D5 00 D0 E0` | 16/8 位 |
| `{rex2} shl qword [rax], 2` | `D5 08 C1 20 02` | 内存目的 |
| `{rex2} shr word [rax], 1` | `66 D5 00 D1 28` | `D1 /5` |
| `{rex2} sar dword [rax], cl` | `D5 00 D3 38` | `D3 /7` |
| `shl r16, cl` / `shl r16, 1` / `shr r16, 3` / `sar r16, cl` | `D5 18 D3 E0` / `D5 18 D1 E0` / `D5 18 C1 E8 03` / `D5 18 D3 F8` | EGPR 自动选择 |
| `sal r16, 2` | `D5 18 C1 E0 02` | `sal` 与 `shl` 同编码 |
| `{rex2} rol eax, 2` / `{rex2} ror al, 3` | `D5 00 C1 C0 02` / `D5 00 C0 C8 03` | `C1 /0`、`C0 /1` |
| `{rex2} rcl rax, 1` / `{rex2} rcr ax, cl` | `D5 08 D1 D0` / `66 D5 00 D3 D8` | `D1 /2`、`D3 /3` |
| `{rex2} rcl qword [rax+8], 1` | `D5 08 D1 50 08` | disp8 原样 |
| `{rex2} inc byte [rsp]` | `D5 00 FE 04 24` | SIB |
| `{rex2} dec word [r12]` | `66 D5 01 FF 0C 24` | B3 |

由此确认：这些族与 `add`/`mov` 同为「同一传统形式只换前缀」，
`0x66` 仍在 `D5` 之前；隐式 1 的 `D0`/`D1` 在 REX2 下不变。

## 3. 决策

**D1 — 给 56 条既有传统行加 `R2OK`，不新增形式。**

| 族 | 行数 | 行 |
| --- | --- | --- |
| `inc`/`dec` | 4 | `gprm8`、`gprmW` 各 2（`FE /0`、`FE /1`、`FF /0`、`FF /1`） |
| `neg`/`not` | 4 | `gprm8`、`gprmW` 各 2（`F6 /3`、`F7 /3`、`F6 /2`、`F7 /2`） |
| `shl`/`shr`/`sar` | 18 | 每条 6 行：`cl`（`D2`/`D3`）、隐式 1（`D0`/`D1`）、imm8（`C0`/`C1+ibu`） |
| `sal` | 6 | 同 `shl` 的 6 行 |
| `rol`/`ror`/`rcl`/`rcr` | 24 | 每条 6 行，同上三档 |

形式数、助记符数、能力键数均不变；`r2ok` 置 1 的形式 130→186。

**D2 — 编码器零改动。** `emit_gpr_form()` 的通用
REX2 分支已按 `width` 发 W、
按 `reg_field`/`rmop` 发 R3/R4/B3/B4；
这三族的操作码都是 map0，`/X` 组号（`incdec` 0/1、移位 4–7、
循环移位 0–3）小于 8，不产生扩展位；`n1` 不进立即数字节，`ibu` 走既有立即数路径。
`src/lang_asm.c` 预期零改动；若红阶段证明需要改，先停下补方案。

**D3 — 反汇编零改动。** 这些字节全是 `M0=0` 的 map0 REX2，
`parse_rex2()` 的通用路径已能解码；候选过滤按 `r2ok` 生效，
渲染沿用 `render_reg_apx()` 与 `{rex2}` 前缀。
`D0`/`D1` 的隐式 1 与 `cl` 文本由既有渲染路径给出。

**D4 — `inc`/`dec` 的 `40+r` 短形式不标。
** `$incdec gpr16` / `gpr32` 是 `N64`（`40` 在长模式是 REX 前缀），
64 位模式不可达，而 REX2 只在 64 位模式存在；
长模式 `inc ax` 走 `FF /0`（`66 D5 00 FF C0`）。

**D5 — 留白。** `shld`/`shrd`（`0F A4/A5`）、
`bt`/`bts`/`btr`/`btc` 的 0F 映射行、
`push`/`pop` 的立即数与段寄存器、EGPR 作内存基址/变址（`AS264`）、
`{rex2}` 与 `{vex}` 的组合。以上均另开 ADR/TC。

**D6 — 诊断零新增。** `{rex2} inc ah` 仍报 `AS166`；
`shift qword [r16], 1` 仍报 `AS264`；
`bits 32` 的 `{rex2}` 仍报 `AS270`；`{rex2} {evex} shl` 仍报 `AS268`；
`cpu x86-64` 下显式 `{rex2}` 仍报能力缺口。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只为 `inc`/`dec`/`neg`/`not` 的 8 行打标，移位另批 | 移位与一元族共用同一条 REX2 前缀路径，拆批只会让矩阵与文档反复改动，且 `shl`/`sal` 同编码，最难解释「为什么 `inc` 可以、`shl` 不行」。 |
| 只标 `cl` 或只标 imm8 形状 | 同一助记符会出现「部分形状可用」的行级例外，矩阵要按形状拆标签；NASM 全形状可用，`R2OK` 是行级标志，标全更简单。 |
| 给 `inc`/`dec` 的 `40+r` 短形式也标 `R2OK` | 这两行是 `N64`，64 位模式不可达；标了没有可编路径，只会增加生成物噪音。 |
| 用 EVEX 形式接住 `{rex2}` | `{rex2}` 与 `{evex}` 互斥（`AS268`），且字节是两种前缀，语义上不能互相替代。 |
| 本批连 `shld`/`shrd` 或 `bt` 族一起做 | `shld`/`shrd` 有 `cl` 与 imm8 两个尾操作数、`bt` 族是 0F 映射且另有 APX 形状，混批会让红阶段的失败层无法定位。 |
| 为这些族复制一套 REX2 数据行 | 与 ADR-0177 D1 同理：同操作码、同 ModRM，只差前缀；复制会改形式数与生成物 diff，并让行序/宽度规则失去自动复用。 |

## 5. 后果

**正面**

- `inc`/`dec`/`neg`/`not` 与八条移位（`cl`、隐式 1、imm8 × 8/16/32/64 位）
  全部接受 `{rex2}` 与 EGPR 自动选择，`inc r16`、`shl r16, 2` 不再报错。
- 改动集中在 56 个数据行标志位，编码器与反汇编零改动。
- 反汇编把 `D5` 的这些 map0 字节解成可重编文本，与 NASM 字节一致。

**负面**

- `InsnForm` 的 `r2ok` 形式从 130 增加到 186，生成表 diff 扩大。
- 移位族出现「隐式 1 走 `D0`/`D1`」的行序依赖；
  后续若调整行序会改变 `{rex2} shl rax, 1` 的择优结果（字节仍等价但会多 1 字节）。
- `sal` 与 `shl` 同编码、各标一次，后续扩张时要同步两条模板。

## 6. 复审触发条件

- SDM / NASM 后续版本改变移位隐式 1 的编码（`D0`/`D1` 与 `C0`/`C1` 的择优）
  或 REX2 的 W 语义。
- `shld`/`shrd` 或 `bt` 族另开批次（届时更新 D5 的留白清单）。
- EGPR 内存基址（`AS264`）放开时，本族内存形式的 REX2 字节判据需重定。
- `inc`/`dec` 的 `40+r` 在长模式获得新的编码路径。

## 7. 依据

- 现状与留白：ADR-0182 D6、ADR-0181 D6、ADR-0180 D5、
  ADR-0177 D6/D8、`docs/development-status.md`「下一步」第 1 条。
- 既有机制：`tools/insns.dat` 的 `R2OK`、`src/lang_asm.c` 的
  `emit_gpr_form()`、`src/lang_disasm.c` 的 `parse_rex2()` /
  `render_reg_apx()`。
- 同族 EVEX 形状：ADR-0179（TC-241）。
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_unary_shift_rex2*.asm`，
  不入库）。
