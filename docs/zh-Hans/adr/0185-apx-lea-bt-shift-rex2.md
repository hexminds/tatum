---
title: APX 批次十二：lea 与 shld/shrd/bt 族的 REX2 扩面
adr_id: ADR-0185
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0185 APX 批次十二：`lea` 与 `shld`/`shrd`/`bt` 族的 REX2 扩面

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围取 [`development-status.md`](../development-status.md)「下一步」
  第 1–2 项的既有计划 = 本 ADR D1–D5 与 TC-247）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、
  `src/lang_insn_tables.h`（重生成）、`tests/`、`docs/`；**不改**汇编器与反汇编器
- **相关**：ADR-0184 D6（留白清单）、ADR-0183 D5、
  ADR-0182 D2/D3（M0=1 的 0F 映射）、ADR-0177 D2/D4（`R2OK` 与匹配过滤）、
  ADR-0002（行序）、ADR-0032 D2（`[reg*s]` 地址压缩）

## 1. 背景与问题

ADR-0184 D6 把 `lea`、`shld`/`shrd`、
`bt`/`bts`/`btr`/`btc` 的 EGPR 形式继续留白。
这批形式的操作数形状与已放开的 `mov`/`arith`/一元/移位不同，当前表现：

- `{rex2} lea rax, [rbx]` 报 `AS267`（`lea` 没有同操作数个数的 `R2OK` 形式）；
  `lea rax, [r16]` 报 `AS264`；
- `{rex2} bt rax, rax` 报 `AS267`；`bt qword [r16], rax` 报 `AS264`；
  `bt qword [rax], r16` 报 `AS269`（寄存器 EGPR 未命中 `R2OK` 行）；
- `{rex2} shld rax, rbx, cl` 报 `AS267`；`shld qword [r16], rax, cl`
  报 `AS264`；
- 反汇编遇到 `D5 18 8D 00`、`D5 98 A3 00` 一类字节只能退 `db`。

NASM 3.02 全部接受，且字节就是「同一传统形式换 REX2 前缀」。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/egpr_probe_bt*.asm`（不入库）。payload 位序：
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `{rex2} lea rax, [rbx]` | `D5 08 8D 03` | W=1，无扩展位 |
| `{rex2} lea eax, [rbx]` | `D5 00 8D 03` | W=0 |
| `{rex2} lea rax, [r16]` | `D5 18 8D 00` | B4 |
| `lea rax, [r16+r17*2+8]` | `D5 38 8D 44 48 08` | B4+X4+disp8 |
| `{rex2} lea r16, [rax]` | `D5 48 8D 00` | R4 |
| `lea r16, [r31]` | `D5 59 8D 07` | R4+B4+B3 |
| `{rex2} lea r16, [r16]` | `D5 58 8D 00` | R4+B4 |
| `lea r31, [r16]` | `D5 5C 8D 38` | R4+R3+B4 |
| `lea eax, [r16]` | `D5 10 8D 00` | W=0 + B4 |
| `lea ax, [r16]` | `66 D5 10 8D 00` | `66` 在 `D5` 之前 |
| `{rex2} bt rax, rbx` | `D5 88 A3 D8` | M0+W |
| `{rex2} bt rax, r16` | `D5 C8 A3 C0` | M0+R4+W |
| `bt r16, rax` | `D5 98 A3 C0` | M0+B4+W |
| `{rex2} bt r16, rbx` | `D5 98 A3 D8` | B4 |
| `bt r16, 3` | `D5 98 BA E0 03` | `BA/4+ib`，B4 |
| `bt qword [r16], 3` | `D5 98 BA 20 03` | `BA/4+ib`，内存 B4 |
| `bt qword [r16], rax` | `D5 98 A3 00` | `A3/s`，内存 B4 |
| `bt qword [rax], r16` | `D5 C8 A3 00` | `A3/s`，寄存器 R4 |
| `bt word [r16], ax` | `66 D5 90 A3 00` | `66` + B4，W=0 |
| `bt dword [r16], eax` | `D5 90 A3 00` | B4，W=0 |
| `bt qword [r16+r17*2], rax` | `D5 B8 A3 04 48` | B4+X4 |
| `bts qword [r16], rax` | `D5 98 AB 00` | `AB/s` |
| `bts qword [rbx+r16*2], r16` | `D5 E8 AB 04 43` | R4+X4 |
| `btr qword [rax], r16` | `D5 C8 B3 00` | `B3/s`，寄存器 R4 |
| `btr r16, r16` | `D5 D8 B3 C0` | R4+B4 |
| `btc qword [r16], r16` | `D5 D8 BB 00` | R4+B4 |
| `btc r16, 3` | `D5 98 BA F8 03` | `BA/7+ib` |
| `{rex2} shld rax, rbx, cl` | `D5 88 A5 D8` | `A5/s` |
| `shld rax, r16, cl` | `D5 C8 A5 C0` | 源 R4 |
| `shld r16, rax, cl` | `D5 98 A5 C0` | 目的 B4 |
| `shld qword [r16], rax, cl` | `D5 98 A5 00` | 内存目的 B4 |
| `shld qword [r16], rax, 3` | `D5 98 A4 00 03` | `A4/s+ib` |
| `shld rax, r16, 3` | `D5 C8 A4 C0 03` | 源 R4 |
| `shld r16, rax, 3` | `D5 98 A4 C0 03` | 目的 B4 |
| `{rex2} shld ax, bx, 3` | `66 D5 80 A4 D8 03` | `66` + W=0 |
| `{rex2} shrd rax, rbx, 3` | `D5 88 AC D8 03` | `AC/s+ib` |
| `shrd r16, rax, cl` | `D5 98 AD C0` | `AD/s` |
| `shrd qword [rax], r16, cl` | `D5 C8 AD 00` | 源 R4 |
| `shrd qword [r16], rax, 3` | `D5 98 AC 00 03` | 内存目的 B4 |
| `shrd rax, r16, 3` | `D5 C8 AC C0 03` | 源 R4 |

结论：四族都是 kind 4（GPR）/map0 或 map1 的既有形式，
`/s`、`/r`、`/4`–`/7`、`cl` 与 imm8 的既有契约原样成立；
EGPR 只把编号的 bit4 放进 payload 的 R4/B4/X4。

## 3. 决策

**D1 — 给 13 行加 `R2OK`。** `lea gprW,memg`（1 行）、
`bt`/`bts`/`btr`/`btc` 各 2 行（`0F A3/AB/B3/BB`
与 `0F BA/4..7+ib`，共 8 行）、
`shld`/`shrd` 各 2 行（`0F A5/AD` 与 `0F A4/AC+ib`，共 4 行）。
`R2OK` 形式数 188→**201**，形式总数 3853 不变，助记符 1713 不变。

**D2 — 编码器零改动。** 这四族都是 `kind == 4` 的传统 GPR 形式，
走 `emit_gpr_form()` 的通用 REX2 分支：
`mem_egpr_reg()` 已识别内存基址/变址的 EGPR（ADR-0184 D2），
payload 按 `code & 8` / `code & 16` 发 R3/B3/R4/B4，
网上已经有 `/s`、`/r`、`/4`–`/7`、`imm8` 与 `cl` 的发射路径。
匹配阶段的「内存 EGPR 只放行 kind 4 且 `r2ok`」过滤（ADR-0184 D3）
对本批同样成立；寄存器 EGPR 由 ADR-0177 D4 的 `r2ok` 过滤放行。

**D3 — 反汇编零改动。** `parse_rex2()`/`decode_modrm()`
已解 M0=0/1 与 B4/X4（ADR-0182、ADR-0184）；
候选过滤只要求 `f->r2ok`。`bt` 族的 `/4`–`/7` 与 `shld`/`shrd`
的 `cl`/imm 分支都在 `render_kind4()` 的既有路径里，
`lea` 的 `memg` 宽度共享也照旧（`lea rax, qword [rbx]` 本来就能重编）。

**D4 — 语义口径不变。** REX2 只替换前缀：`66` 仍在 `D5` 之前，
W 由操作数宽度决定（EGPR 只有 64 位名字，寄存器 EGPR 恒 W=1），
低 3 位仍在 ModRM/SIB，
`[reg*s]` 压缩与基址低 3 位=5 的 disp8 强制原样复用（ADR-0032 D2）。
`shld`/`shrd` 的 `cl` 与立即数不进 ModRM 的既有契约不变。

**D5 — 留白。** `push`/`pop` 的段寄存器；
`bt` 族的 APX EVEX/NF 形状；
`0x67` 下的 32 位 EGPR 地址（数据表没有 `r16d` 一类名字）；
`{rex2}` 与 `{vex}`/`{evex}` 的组合。以上另开 ADR/TC。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只做内存 EGPR、不做寄存器 EGPR | `R2OK` 是行级旗标，同一行同时承载寄存器与内存形式；拆开需要新增机制，而 NASM 两者本就是同一套前缀。 |
| 同批做 `bt` 族的 APX EVEX/NF 形状 | NF 涉及标志抑制语义与新编码种类，属独立取舍；混批会让红阶段失败层难定位。 |
| 同批做段寄存器 `push`/`pop` | 操作数是 `FIXED` 形状、受模式门控（长模式只剩 fs/gs），与 GPR 行不是同一路径。 |
| 给四族复制 REX2 专用数据行 | 同操作码、同操作数，只差前缀；复制会改形式数并失去行序复用（ADR-0177 D1 同理）。 |
| 反汇编继续对这批字节退 `db` | 汇编器已能发出这些字节，退 `db` 会破坏「产物可重编」的往返判据。 |

## 5. 后果

**正面**

- `lea`、`bt`/`bts`/`btr`/`btc`、
  `shld`/`shrd` 全部接受 `{rex2}` 与 EGPR（寄存器与内存基址/变址）；NASM 写法可直接汇编；
- 编码器与反汇编器零改动，风险面只在数据行与测试；
- 反汇编把 `D5` 的这批字节解成可重编文本。

**负面**

- `R2OK` 行级口径较粗：`{rex2} lea rax, [rbx]`
  这类不带 EGPR 的写法也一并放开（与 NASM 一致，但扩大了接受面）；
- 反汇编覆盖扩大后，原先按 `db` 输出的 `D5 0F A3/A4/A5/AC/AD/BA` 与 `D5 8D` 字节会变成指令文本，
  既有 Golden/测试若登记过这些 `db` 需同步；
- `bt` 族仍没有 APX EVEX/NF 形状，与 APX 手册的完整覆盖面有差距。

## 6. 复审触发条件

- SDM/NASM 后续版本改变 REX2 的 B4/X4 语义或 `bt` 族编码；
- `bt` 族 APX EVEX/NF 形状另开批次；
- `0x67` 的 32 位 EGPR 地址获得寄存器名支持；
- 段寄存器 `push`/`pop` 另开批次；
- 反汇编对上述字节的候选过滤或渲染规则变化。

## 7. 依据

- 留白：ADR-0184 D6、ADR-0183 D5、ADR-0177 D8。
- 机制：`tools/insns.dat` 的 GPR 规格旗标与 `R2OK`；
  `src/lang_asm.c` 的 `mem_egpr_reg()` / `emit_gpr_form()`；
  `src/lang_disasm.c` 的 `parse_rex2()` / `decode_modrm()` /
  `render_kind4()`。
- 地址压缩：ADR-0032 D2；M0=1 的 0F 映射：ADR-0182 D2/D3。
- 取证：NASM 3.02 `-f bin` 实测（`temp/egpr_probe_bt*.asm`，不入库）。
