---
title: APX 批次十五：8/16 位 EGPR 名字（r16w–r31w、r16b–r31b）
adr_id: ADR-0188
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0188 APX 批次十五：8/16 位 EGPR 名字（`r16w`–`r31w`、`r16b`–`r31b`）

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围取 [`development-status.md`](../development-status.md)「下一步」
  与 ADR-0187 D4 的既有留白 = 本 ADR D1–D4 与 TC-250）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/regs.dat`、`src/lang_cpu_tables.h`（重生成）、
  `src/lang_disasm.c`、`tests/`、`docs/`；**不改**汇编器
- **相关**：ADR-0187 D4（留白）、ADR-0172 D1（EGPR 名字）、
  ADR-0177 D5（REX2 触发与 `R2OK`）、
  ADR-0020 D1（`0x66` 判据）、ADR-0023（地址尺寸）、ADR-0002（行序）

## 1. 背景与问题

ADR-0187 注册了 32 位 EGPR 名字 `r16d`–`r31d`，
同时把 `r16w`/`r16b` 继续留白（D4）。当时给出的理由是「长模式没有 16 位寻址、
8/16 位寄存器操作数另批」——前者成立，后者正是本批要补的：
NASM 3.02 接受 `r16w`/`r16b` 作通用寄存器操作数，
而本仓把 `mov r16w, ax` 报成 `undefined symbol 'r16w'`。

当前表现（改动前实测）：

- `mov r16w, ax` 报 `AS105`（操作数类型不符）
  ——`r16w` 未被识别为寄存器，落成表达式后与 `mov` 的形式表对不上；
- 反汇编 `66 D5 10 89 C0` 解成 `{rex2} mov r16d, eax`：
  第一趟因 `render_reg_apx()` 只放行 `width == 8` / `4` 而失败，
  第二趟丢弃 `66` 后按 32 位渲染成功——文本重编回 `D5 10 89 C0`，
  **静默丢掉 `66` 字节**，往返判据被破坏（比退 `db` 更隐蔽；
  已登记 [BUG-051](../../.ai/bug-log.md)）；
- `D5 10 88 C0`（8 位）同样只能落到第二趟或 `db`。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/nasmprobe/*.asm`（不入库）。payload 位序：
`M0=0x80 | R4=0x40 | X4=0x20 | B4=0x10 | W=0x08 | R3=0x04 | X3=0x02 | B3=0x01`。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `mov r16w, ax` | `66 D5 10 89 C0` | `66` 在 `D5` 前；B4 来自 r/m |
| `mov ax, r16w` | `66 D5 40 89 C0` | R4 来自 reg 字段 |
| `mov r16w, 1` | `66 D5 10 B8 01 00` | `B8+rd iw`，W=0 |
| `mov r16w, 0x1234` | `66 D5 10 B8 34 12` | 同上 |
| `mov r16b, al` | `D5 10 88 C0` | 8 位无 `66` |
| `mov al, r16b` | `D5 40 88 C0` | R4 |
| `mov r16b, 1` | `D5 10 B0 01` | `B0+rb ib` |
| `mov r16b, 0xFF` | `D5 10 B0 FF` | 同上 |
| `add r16w, ax` | `66 D5 10 01 C0` | 算术 |
| `add ax, r16w` | `66 D5 40 01 C0` | 方向相反 |
| `add r16b, al` | `D5 10 00 C0` | 8 位算术 |
| `add r16w, 0x1234` | `66 D5 10 81 C0 34 12` | `81 /0 iw` |
| `add r16b, 1` | `D5 10 80 C0 01` | `80 /0 ib` |
| `inc r16w` | `66 D5 10 FF C0` | 一元 |
| `inc r16b` | `D5 10 FE C0` | 一元 8 位 |
| `mov [rax], r16w` | `66 D5 40 89 00` | 存储 |
| `mov r16w, [rax]` | `66 D5 40 8B 00` | 装载 |
| `mov [rax], r16b` | `D5 40 88 00` | 8 位存储 |
| `mov r16b, [rax]` | `D5 40 8A 00` | 8 位装载 |
| `mov r31w, ax` | `66 D5 11 89 C7` | B4+B3 |
| `mov ax, r31w` | `66 D5 44 89 F8` | R4+R3 |
| `mov r31b, al` | `D5 11 88 C7` | 同上（8 位） |
| `mov r16w, r17w` | `66 D5 50 89 C8` | R4+B4 |
| `mov r16w, [r16d+4]` | `67 66 D5 50 8B 40 04` | 32 位 EGPR 地址与 16 位数据共存 |
| `mov r16b, spl` | `D5 10 88 E0` | `force_rex` 名字仍可用 |
| `mov spl, r16b` | `D5 40 88 C4` | 同上 |
| `lea r16w, [rax]` | `66 D5 40 8D 00` | `lea` |
| `bt r16w, ax` | `66 D5 90 A3 C0` | M0=1（0F 映射） |
| `test r16b, al` | `D5 10 84 C0` | `test` |
| `cmp r16w, 0x7FFF` | `66 D5 10 81 F8 FF 7F` | 立即数 |
| `xchg r16w, ax` | `66 D5 10 90` | NASM 接受；本仓 `xchg` 行未标 `R2OK`，仍报 `AS269`（不在本批范围） |
| `shl r16w, 1` | `66 D5 10 D1 E0` | 隐式 1 |
| `push r16w` | `66 D5 10 50` | 传统 `push gpr16` 行可接 |
| `push r16` | `D5 10 50` | 对照组（无 `66`） |
| `mov ah, r16b` | 拒绝（`cannot use high byte register in this instruction`） | REX2 会夺走 ah |
| `mov r16b, ah` | 拒绝（同上） | 同上 |
| `mov eax, r16w` / `mov ax, r16b` | 拒绝（`invalid combination`） | 宽度不匹配 |
| `bits 32` 的 `mov r16w, ax` | 拒绝（`invalid operands in 32-bit mode`） | APX 只在长模式 |
| `mov [r16w], eax` | 拒绝（`impossible combination of address sizes`） | 长模式没有 16 位寻址 |
| `push2 r16w, r17w` / `pushp r16b` | 拒绝（`invalid combination`） | 栈族只收 r64 名字 |

结论：8/16 位 EGPR 就是「同一传统形式 + 既有宽度前缀规则 + REX2 前缀」。
16 位由 `0x66` 承担（发在 `D5` 之前），
8 位没有额外前缀；两者 payload 的 W 位都是 0。
高 8 位寄存器与 REX2 互斥的既有判据（`AS166`）照旧生效。

本批只让这些名字在**已标 `R2OK`** 的传统行上可用；
`xchg` 一类未标 `R2OK` 的行仍由 `AS269`
拒收（与 ADR-0177 的既有接受面一致，不因注册名字而扩大）。

## 3. 决策

**D1 — `tools/regs.dat` 增加 `r16w`–`r31w` 与 `r16b`–`r31b`。
** 宽度分别 2 与 1、编码 16–31、cpu `apx`，共 32 行；
重新生成 `src/lang_cpu_tables.h`（寄存器 244→**276**），
C 源码不改。注释口径与 ADR-0187 的 `r16d` 段合并说明：
栈族（`push2`/`pushp`/`popp`）仍只收 r64 名字，由形式匹配兜底。

**D2 — 汇编器零改动。** 宽度前缀本来就由 `want_size_prefix()`（ADR-0020 D1）
按「宽度 ≠ 模式默认操作数尺寸」判定：宽度 2 在 `bits 64` 发 `0x66`，
宽度 1 不发。REX2 触发、`R2OK` 过滤、
payload 的 B3/B4/R3/R4 与低 3 位分工沿用 ADR-0177 / ADR-0187；
`emit_gpr_form()` 的 payload 只在 `width == 8` 时置 W，
8/16 位天然是 W=0。REX2 与高 8 位互斥的检查（`AS166`）
已在 `emit_gpr_form()` 与 `build_rex()` 两处存在，不需要新增。

**D3 — 反汇编只放宽 APX 渲染宽度。** `render_reg_apx()` 在 `bits == 64`、
`code 16–31` 时再接受 `width == 2` 与 `width == 1`，
分别渲染 `r<code>w` 与 `r<code>b`（既有 `width == 8` → `r<code>`、
`width == 4` → `r<code>d`）。寄存器操作数的宽度来自形式声明，
`0x66` 的 16 位路径与 8 位路径共用这一分支。

**D4 — 留白。** `bt` 族的 APX EVEX/NF 形状；
`{rex2}` 与 `{vex}`/`{evex}` 的组合。以上另开 ADR/TC。
地址寄存器仍不接受 8/16 位 EGPR（长模式没有 16 位寻址；`AS040`/`AS041` 不变）。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 只注册 `r16w`，不注册 `r16b` | 8 位是同一套 REX2 机制；只补一半会让 NASM 对拍矩阵留下无理由的差异面，且反汇编需要同时处理两种宽度才能保证往返。 |
| 同批把 `r16w`/`r16b` 作地址寄存器放开 | 长模式没有 16 位寻址、8 位从来不是地址寄存器；放开会让 `[r16w]` 落进错误的地址尺寸路径。 |
| 给 8/16 位 EGPR 单开数据行或新编码种类 | 同操作码、同操作数，只差 `66` 与寄存器名；复制会改形式数并破坏行序复用（ADR-0177 D1 同理）。 |
| 在 `render_reg_apx()` 里按 `c->has66` 猜宽度 | 8 位与 16 位操作数的宽度由形式声明给出；按前缀猜会把 `push r16w` 之外的 `66` 场景（如 16 位地址）混进来。 |
| 反汇编继续对这批字节退 `db` | 汇编器已能发出这些字节，退 `db` 会破坏「产物可重编」的往返判据。 |

## 5. 后果

**正面**

- `r16w`–`r31w` 与 `r16b`–`r31b` 在所有 `R2OK` 传统行上可用，
  与 NASM 3.02 逐字节一致；
- 汇编器零改动，风险面只在寄存器数据与一处渲染分支；
- 反汇编把带 8/16 位 EGPR 的 REX2 字节解成可重编文本。

**负面**

- 接受面扩大：`mov r16w, ax` 一类写法从「未定义符号」变为合法，
  同时把 `AS166`（高 8 位 + REX2）的触发面扩到更多源码组合；
- `regs.dat` 的寄存器条目增至 276，生成表体积略增；
- 地址寄存器仍拒绝 16 位 EGPR，`[r16w]` 与 NASM 一样报错，
  但文案是 `AS040`（「16-bit addressing is not
  available in 64-bit mode」），不是「未定义符号」。

## 6. 复审触发条件

- SDM/NASM 后续版本改变 8/16 位 EGPR 的名字、
  `0x66` 与 REX2 的位次，或 W 位口径；
- 需要把 8/16 位 EGPR 用作地址寄存器（会与长模式寻址规则冲突）；
- 反汇编对 8/16 位 REX2 的候选过滤或渲染规则变化；
- `bt` 族的 APX EVEX/NF 形状另开批次。

## 7. 依据

- 留白：ADR-0187 D4。
- 机制：`tools/regs.dat` 与 `tools/gen_cpu_tables.py`（寄存器表）、
  `src/lang_asm.c` 的 `want_size_prefix()` / `emit_gpr_form()` /
  `build_rex()`、`src/lang_disasm.c` 的 `render_reg_apx()` /
  `render_kind4()`。
- 宽度前缀：ADR-0020 D1；REX2：ADR-0171、ADR-0177 D2/D5、
  ADR-0184 D2、ADR-0187 D2。
- 取证：NASM 3.02 `-f bin` 实测（`temp/nasmprobe/*.asm`，不入库）。
