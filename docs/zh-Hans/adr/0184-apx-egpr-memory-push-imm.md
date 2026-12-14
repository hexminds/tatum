---
title: APX 批次十一：EGPR 内存基址/变址与 push 立即数
adr_id: ADR-0184
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0184 APX 批次十一：EGPR 内存基址/变址与 push 立即数

- **状态**：Accepted（2026-12-02 用户要求「继续按 ADR-0183 D5 推进
  EGPR 内存基址和 push/pop 立即数支持」；授权范围 = 本 ADR D1–D6 与 TC-246）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`src/lang_insn_tables.h`（重生成）、
  `src/lang_asm.c`、`src/lang_disasm.c`、
  `tests/`、`docs/`；改动汇编器与反汇编器（与 TC-245 的纯数据行不同）
- **相关**：ADR-0183 D5（留白清单）、ADR-0177（通用 REX2）、
  ADR-0172 D7（`AS264` 的旧限制）、ADR-0180 D3/D4、ADR-0002（行序）、
  ADR-0032 D2（`[reg*s]` 地址压缩）、ADR-0054（取证层级）

## 1. 背景与问题

ADR-0172 D7 规定 EGPR（r16–r31）不能作内存基址/变址，
编码入口以 `AS264` 统一拒绝；ADR-0181 D6 / ADR-0182 D6 / ADR-0183
D5 把「EGPR 内存基址/变址」与「`push`/`pop` 立即数」继续留白。当前表现：

- `{rex2} mov rax, [r16]`、`inc qword [r16]`、`shl qword [r16], 1`
  报 `AS264`；
- `{rex2} push 1` 报 `AS105`（无匹配形式）；
- 反汇编遇到 `D5 18 8B 00` 一类字节只能退 `db`。

NASM 3.02 全部接受。本批按 ADR-0183 D5 的留白清单，
放开**已标 `R2OK` 的传统 GPR 形式**的 EGPR 基址/变址，
并给 `push imm` 两行加 `R2OK`；不新增形式、不新增编码种类、不新增诊断码。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/egpr_probe_*.asm`（不入库）。payload 位序：
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `{rex2} mov rax, [r16]` | `D5 18 8B 00` | B4=1 |
| `{rex2} mov rax, [r17]` | `D5 18 8B 01` | B3=1 |
| `{rex2} mov rax, [r20]` | `D5 18 8B 04 24` | 基址低 3 位=4，SIB |
| `{rex2} mov rax, [r21]` | `D5 18 8B 45 00` | 基址低 3 位=5，强制 disp8=0 |
| `{rex2} mov rax, [r16+8]` | `D5 18 8B 40 08` | disp8 |
| `{rex2} mov rax, [r16+r17*2]` | `D5 38 8B 04 48` | B4+X4 |
| `{rex2} mov rax, [r16+r20*2]` | `D5 38 8B 04 60` | 变址低 3 位=4 + X4 |
| `{rex2} mov rax, [rbx+r16*2]` | `D5 28 8B 04 43` | 仅 X4 |
| `{rex2} mov rax, [r16+r21*4+0x1234]` | `D5 38 8B 84 A8 34 12 00 00` | disp32 |
| `{rex2} mov [r16], rax` | `D5 18 89 00` | 存储 |
| `{rex2} mov qword [r16], 1` | `D5 18 C7 00 01 00 00 00` | 内存立即数 |
| `{rex2} inc qword [r16]` | `D5 18 FF 00` | TC-245 族 |
| `{rex2} shl qword [r16], 1` | `D5 18 D1 20` | 隐式 1 |
| `{rex2} push qword [r16]` | `D5 10 FF 30` | D64：W=0 |
| `{rex2} pop qword [r16]` | `D5 10 8F 00` | D64 |
| `{rex2} imul rax, [r16]` | `D5 98 AF 00` | M0=1 0F 映射 + B4 |
| `{rex2} test [r16], rax` | `D5 18 85 00` | map0 |
| `{rex2} mov rax, [r16*2]` | `D5 38 8B 04 00` | `[reg*2]` 压缩成 base+index |
| `{rex2} mov rax, [r16*4]` | `D5 28 8B 04 85 00 00 00 00` | 无基址 SIB + disp32 |
| `{rex2} mov rax, [r31]` | `D5 19 8B 07` | B3+B4 |
| `{rex2} push 1` / `push {rex2} 1` | `D5 00 6A 01` | W=0 |
| `{rex2} push 0x7f` | `D5 00 6A 7F` | ibs |
| `{rex2} push 0x80` | `D5 00 68 80 00 00 00` | iz |
| `{rex2} push 0x1234` | `D5 00 68 34 12 00 00` | iz |
| `{rex2} push 0xffffffff` | `D5 00 6A FF` | ibs（符号扩展能还原） |
| `lea rax, [r16]` | `D5 18 8D 00` | **本批留白**（lea 未标 R2OK） |

结论：EGPR 基址/变址就是「同一传统形式换 REX2 前缀」，
低 3 位仍在 ModRM/SIB，bit4 进 payload；
`[reg*2]` 的既有地址压缩（ADR-0032 D2）与基址低 3 位=5 的 disp8 强制规则原样复用。

## 3. 决策

**D1 — EGPR 内存基址/变址只对 `R2OK` 传统 GPR 形式放开。
** 不改数据行；`AS264` 的入口拦截删除，改由匹配阶段的 `r2ok` 过滤兜底。
内存 EGPR 在形式级仍按 `AS264` 拒收（该形式没有承载 bit4 的 B4/X4），
寄存器 EGPR 未命中 `R2OK` 形式按 `AS269`。`lea`、
`shld`/`shrd`、`bt` 族等未标 `R2OK` 的形式继续拒收。

**D2 — 编码：B4/X4 进 payload。
** `mem_analyze()` 的 `rex_b`/`rex_x` 仍只表示 bit3；
payload 追加 `0x10`（基址 bit4）与 `0x20`（变址 bit4）。
ModRM/SIB 只写低 3 位，`emit_modrm()` 不变。r20/r28（低 3 位=4）
可作变址：`code == 4` 的拒绝只针对 rsp/r12，沿用既有判据。

**D3 — 触发条件扩到内存基址/变址。** `{rex2}` 或任一操作数为 EGPR 寄存器，
或内存基址/变址为 EGPR 时走 REX2。匹配阶段对内存 EGPR 只放行「kind 4（GPR）
且 `r2ok`」的形式；EVEX/VEX/SSE 形式没有 EGPR 基址编码位，
必须跳过而不是静默截断。
EGPR 内存的 APX 能力门控复用 `reg_cpu_allows()`（`AS085`）。

**D4 — `push imm` 两行加 `R2OK`。
** `push imm GPR.NONE:6A/n+ibs` 与 `push imm GPR.NONE:68/n+iz`。
W=0：`ibs` 行宽度推导为 0，`iz` 行按 `imm_target_width()` 得 4（bits 64），
都不触发 REX.W。`pop` 没有立即数形式，不改；段寄存器行继续留白。

**D5 — 反汇编解 B4/X4。** `parse_rex2()` 把
payload bit4 记为内存基址 bit4、bit5 记为变址 bit4；
`decode_modrm()` 在 SIB/无 SIB 基址与变址上补这两位，
变址字段低 3 位=4 时按 X4 判定是否为 EGPR 变址。
`render_mem()` 在 REX2 上下文用 `render_reg_apx()` 渲染 r16–r31。
非 `r2ok` 形式仍由候选过滤退 `db`；
`mod=00 rm=101 + B4` 与 SIB base=101 + B4 直接拒解，避免丢掉无法重编的位。

**D6 — 留白。** `lea`、`shld`/`shrd`、
`bt`/`bts`/`btr`/`btc` 的 EGPR 内存形式；
`push`/`pop` 的段寄存器与 `pop` 立即数（不存在）；
`0x67` 下的 32 位 EGPR 地址（数据表没有 `r16d` 一类名字）；
`{rex2}` 与 `{vex}`/`{evex}` 的组合。以上另开 ADR/TC。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只支持 EGPR 基址、不支持变址 | NASM 两者同一套 B4/X4 位；拆开会让 `[r16+r17*2]` 报错而 `[r16]` 可用，矩阵要按位拆标签。 |
| 用 EVEX 接住 EGPR 内存 | EVEX 内存基址只有 3 位（VSIB 的 V' 只扩向量变址），无法表达 GPR 的 bit4。 |
| 给 `lea` 也标 `R2OK` | `lea` 的 REX2 支持属独立取舍（ADR-0180 D4），且会扩大本批的验证面；本批只做 D5 点名的两类。 |
| `push imm` 新增 REX2 专用数据行 | 与 ADR-0177 D1 同理：同操作码、同立即数，只差前缀；复制会改形式数并失去行序复用。 |
| 反汇编继续对 B4/X4 退 `db` | 汇编器已能发出这些字节，解码退 `db` 会破坏「产物可重编」的往返判据。 |

## 5. 后果

**正面**

- `mov`/arith/`test`/`imul`/一元与移位/`push`/`pop`
  等已标 `R2OK` 的族全部接受 EGPR 基址/变址与 `{rex2} push imm`；
- 汇编器只多两条 payload 位与一处 EGPR 检测，
  反汇编只多两位与一处渲染分派；
- 反汇编把 `D5` 的 EGPR 内存字节解成可重编文本。

**负面**

- 「EGPR 内存只对 R2OK 形式可用」是行级口径，
  `lea rax, [r16]` 仍报 `AS269`，需要按族继续扩面；
- `AS264` 不再由入口发出，
  改为在形式级拒收内存 EGPR（`lea rax, [r16]` 等），诊断语义不变；
- 反汇编需要额外拒解 `mod=00 rm=101 + B4` 一类无法重编的组合。

## 6. 复审触发条件

- SDM/NASM 后续版本改变 REX2 的 B4/X4 语义或 EGPR 变址规则；
- `lea`/`shld`/`shrd`/`bt` 族另开批次；
- `0x67` 的 32 位 EGPR 地址获得寄存器名支持；
- `AS264` 的语义或发出位置再次变化；

## 7. 依据

- 留白：ADR-0183 D5、ADR-0182 D6、ADR-0181 D6、ADR-0177 D8。
- 旧限制：ADR-0172 D7（`AS264`）。
- 机制：`src/lang_asm.c` 的 `mem_analyze()` / `emit_gpr_form()`，
  `src/lang_disasm.c` 的 `parse_rex2()` / `decode_modrm()` /
  `render_mem()`。
- 地址压缩：ADR-0032 D2。
- 取证：NASM 3.02 `-f bin` 实测（`temp/egpr_probe_*.asm`，不入库）。
