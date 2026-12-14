---
title: APX 批次十四：32 位 EGPR 地址（r16d–r31d 与 0x67）
adr_id: ADR-0187
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0187 APX 批次十四：32 位 EGPR 地址（`r16d`–`r31d` 与 `0x67`）

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围取 [`development-status.md`](../development-status.md)「下一步」
  第 1 项与 ADR-0186 §5–§6 的既有留白 = 本 ADR D1–D4 与 TC-249）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/regs.dat`、`src/lang_cpu_tables.h`（重生成）、
  `src/lang_disasm.c`、`tests/`、`docs/`；**不改**汇编器
- **相关**：ADR-0186 §5（留白清单）、ADR-0185 D5、ADR-0184 D2/D6、
  ADR-0023（地址尺寸由操作数决定）、ADR-0177 D5（REX2 触发与 `R2OK`）、
  ADR-0172 D1（EGPR 名字）、ADR-0002（行序）

## 1. 背景与问题

ADR-0184 D6、ADR-0185 D5、
ADR-0186 §5 把「`0x67` 下的 32 位 EGPR 地址」连续留白，
理由一直是 `tools/regs.dat` 没有 `r16d` 一类名字。
而该文件里的注释称「NASM 在本族拒收 `r16d`/`r16w`/`r16b`」
——这句在 NASM 3.02 上不成立（见 §2）：NASM 接受 `r16d` 作通用寄存器，也接受它作 32 位地址寄存器。

当前表现：

- `mov eax, [r16d]` 报 `AS012`（`r16d` 被当成未定义符号）；
- 反汇编 `67 D5 10 8B 00` 只能退 `db`；
  `render_reg_apx()` 只放行 `width == 8`，32 位地址的 EGPR 基址/变址渲染不出来。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_addr*.asm`（不入库）。payload 位序：
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `mov eax, [r16d]` | `67 D5 10 8B 00` | `0x67` 在 `D5` 之前；B4 |
| `mov rax, [r16d]` | `67 D5 18 8B 00` | 地址 32 位、数据 64 位（W=1） |
| `mov eax, [r17d]` | `67 D5 10 8B 01` | B4 + 低 3 位=1 |
| `mov eax, [r20d]` | `67 D5 10 8B 04 24` | 低 3 位=4，SIB |
| `mov eax, [r21d]` | `67 D5 10 8B 45 00` | 低 3 位=5，强制 disp8=0 |
| `mov eax, [r16d+8]` | `67 D5 10 8B 40 08` | disp8 |
| `mov eax, [r16d+r17d*2]` | `67 D5 30 8B 04 48` | B4+X4 |
| `mov eax, [r16d+r20d*2]` | `67 D5 30 8B 04 60` | 变址低 3 位=4 + X4 |
| `mov eax, [r31d]` | `67 D5 11 8B 07` | B4+B3 |
| `mov eax, [r16d*4]` | `67 D5 20 8B 04 85 00 00 00 00` | 无基址 SIB + disp32 |
| `mov [r16d], eax` | `67 D5 10 89 00` | 存储 |
| `mov qword [r16d], 1` | `67 D5 18 C7 00 01 00 00 00` | 内存立即数 |
| `inc dword [r16d]` | `67 D5 10 FF 00` | 一元 |
| `shl dword [r16d], 1` | `67 D5 10 D1 20` | 隐式 1 |
| `lea eax, [r16d]` | `67 D5 10 8D 00` | `lea` |
| `test dword [r16d], 1` | `67 D5 10 F7 00 01 00 00 00` | 立即数 |
| `mov r16d, eax` | `D5 10 89 C0` | 寄存器操作数（无 `0x67`） |
| `mov eax, r16d` | `D5 40 89 C0` | R4 |
| `add r16d, eax` | `D5 10 01 C0` | 算术 |
| `mov r16d, 1` | `D5 10 B8 01 00 00 00` | `B8+rd id`，W=0 |
| `mov r16d, [r16d]` | `67 D5 50 8B 00` | R4 + B4 + `0x67` |
| `lea r16d, [r16d]` | `67 D5 50 8D 00` | 同上 |
| `{rex2} mov eax, [ebx]` | `67 D5 00 8B 03` | 显式 `{rex2}` + 32 位地址 |
| `bits 32` 的 `mov eax, [r16d]` | 拒绝（invalid operands in 32-bit mode） | APX 只在长模式；本仓报 `AS270` |
| `mov eax, [r16w]` | 拒绝（impossible combination of address sizes） | 长模式没有 16 位寻址 |
| `push2 r16d, r17d` / `pushp r16d` | 拒绝（invalid combination） | 栈族只收 r64 名字（ADR-0172 D1） |
| `mov r16w, ax` / `mov r16b, al` | 接受 | 本批不引入这两个名字 |

结论：32 位 EGPR 地址就是「同一传统形式 + `0x67` + REX2 前缀」，
B4/X4 与低 3 位的分工、`[reg*s]` 压缩、
基址低 3 位=5 的 disp8 强制全部原样复用；
地址尺寸由基址/变址的宽度（4 字节）给出，与数据宽度无关。

## 3. 决策

**D1 — `tools/regs.dat` 增加 `r16d`–`r31d`（宽度 4、
编码 16–31、cpu `apx`）。** 重新生成 `src/lang_cpu_tables.h`，
C 源码不改。注释同步改写：NASM 3.02 接受这些名字作通用寄存器；
栈族（`push2`/`pushp`/`popp`）仍拒收，由形式匹配（只收 r64）
兜底，不需要额外代码。`r16w`/`r16b` 本批不加：
长模式没有 16 位寻址、8/16 位寄存器操作数不是本批目标，留白见 D4。

**D2 — 汇编器零改动。** 地址尺寸本来就由操作数宽度决定（`mem_addr_bits()`，
ADR-0023）：基址/变址是 4 字节寄存器时 `want_addr_prefix()` 为真，
语句级 `emit_addr_prefix()` 在段前缀之后、
`66`/`D5` 之前发 `0x67`；匹配阶段把 `r16d` 认成 `code >= 16` 的 GPR，
自动走 `R2OK` 过滤与 `D5` 发射，
B4/X4 取 `code & 16`。因此只改数据，不动 `lang_asm.c`。

**D3 — 反汇编只放宽 APX 渲染宽度。** `render_reg_apx()` 在 `bits == 64`、
`code 16–31` 时接受 `width == 4` 并渲染 `r<code>d`（既有
`width == 8` 渲染 `r<code>`）。
基址/变址的宽度来自 `adsz / 8`（`0x67` 时为 4），寄存器操作数宽度来自形式声明，
两者共用这一分支。`mod=00 rm=101`/SIB `base=101` 上的
B4 仍拒解——32 位地址里那是绝对 `disp32`，没有基址可承载这一位。

**D4 — 留白。** `bt` 族的 APX EVEX/NF 形状；
`{rex2}` 与 `{vex}`/`{evex}` 的组合；
`r16w`/`r16b` 名字与 8/16 位 EGPR 操作数。以上另开 ADR/TC。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只教汇编器识别 `[r16d]`、不注册寄存器名 | 词法与操作数解析共用寄存器表；不注册就只能把 `r16d` 当符号，地址求值会与符号位移混淆。 |
| 同批注册 `r16w`/`r16b` | 长模式没有 16 位寻址；8/16 位寄存器操作数会扩大字节与诊断面（高 8 位冲突、`66` 位次），与本批「32 位地址」目标无关。 |
| 给 32 位 EGPR 地址单开数据行 | 同操作码、同操作数，只差前缀；复制会改形式数并失去行序复用（ADR-0177 D1 同理）。 |
| 反汇编继续对这批字节退 `db` | 汇编器已能发出这些字节，退 `db` 会破坏「产物可重编」的往返判据。 |
| 在 `render_reg_apx()` 里按 `adsz` 而不是宽度渲染 | 寄存器操作数与地址共用该函数，宽度已经是两条路径各自的正确输入；按模式猜反而会漏掉 `lea r16d, [r16d]` 这类同条指令两种宽度的情况。 |

## 5. 后果

**正面**

- `[r16d]`–`[r31d]` 与 `r16d`–`r31d` 寄存器操作数在全部 `R2OK` 行上可用，
  与 NASM 3.02 逐字节一致；
- 汇编器零改动，风险面只在寄存器数据与一处渲染分支；
- 反汇编把 `67 D5 …` 的 EGPR 地址解成可重编文本，
  `0x67` 由 `r16d` 名字隐含表达。

**负面**

- `regs.dat` 的旧注释（「NASM 拒收 r16d」）作废，需要同步改写；
- `r16d` 一注册，
  32 位 EGPR 寄存器操作数自动放开（`mov r16d, eax` 等），
  接受面比「只做地址」更大——但这是 NASM 的既有行为，且走同一条 REX2 路径；
- `r16w`/`r16b` 仍缺，
  `mov r16w, ax` 一类写法继续报未定义符号，与 NASM 有可见差距。

## 6. 复审触发条件

- SDM/NASM 后续版本改变 APX 32
  位寄存器的名字或 `0x67` 与 REX2 的位次；
- 需要引入 `r16w`/`r16b` 或 8/16 位 EGPR 操作数；
- 反汇编对 `67 D5 …` 的候选过滤或渲染规则变化；
- `bt` 族的 APX EVEX/NF 形状另开批次。

## 7. 依据

- 留白：ADR-0186 §5、ADR-0185 D5、ADR-0184 D6。
- 机制：`tools/regs.dat` 与 `tools/gen_cpu_tables.py`（寄存器表）、
  `src/lang_asm.c` 的 `mem_addr_bits()` / `emit_addr_prefix()` /
  `emit_gpr_form()`、`src/lang_disasm.c` 的 `render_reg_apx()` /
  `render_mem()` / `parse_rex2()`。
- 地址尺寸：ADR-0023 D1/D2。
- REX2：ADR-0171、ADR-0177 D2/D5、ADR-0184 D2。
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_addr*.asm`，不入库）。
