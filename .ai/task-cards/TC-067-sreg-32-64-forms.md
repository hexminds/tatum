---
card_id: TC-067
title: 段寄存器传送的 32/64 位形式（ADR-0018 D3/D4 落地）
level: L2
status: Done
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0018]
related_task: [P8]
related_inv: [INV-01]
---

# TC-067 段寄存器传送的 32/64 位形式

> **L2**：动 `tools/insns.dat` + 生成器类型词表 + `src/lang_asm.c` 的
> `emit_gpr_form`（若需要）+ `src/lang_disasm.c`（数据表变化后自动生效，逐条核对）。
> 判据、落法与逐字节预期**已冻结**在 TC-018「推迟项」表（ADR-0018 D3/D4），
> 本卡不重新调研，直接取用。

## 背景

TC-018 / ADR-0018 当时把 `8C`（`MOV r/m, Sreg`）的 16 位写出宽度收口（D1/D2），
**D3/D4 被用户决定推迟**：`mov eax, es` / `mov rax, es` / `mov es, eax` /
`mov es, rax` 及其内存形式一律**报错**（不是静默错码）。推迟理由是「现状是报错，
不是错码」，可以等。用户 2026-11-20 决定本轮落地。

现状之所以是报错：数据表只登记了 `mov r16/m16,sreg` 与 `mov sreg,r16/m16`
两行，32/64 位写出形式**根本没有形式**可匹配。

## 目标（判据，全部 `bits 64`）

| 源码 | 现状 | 目标字节 |
| --- | --- | --- |
| `mov eax, es` | 报错 | `8C C0` |
| `mov rax, es` | 报错 | `48 8C C0` |
| `mov dword [rax], es` | 报错 | `8C 00` |
| `mov qword [rax], es` | 报错 | `48 8C 00` |
| `mov es, eax` | 报错 | `8E C0` |
| `mov es, rax` | 报错 | `8E C0` |

零变化项（**必须逐条复核**）：

- `bits 16` 全族零变化（`mov ax, es` = `8C C0`、`mov es, ax` = `8E C0`）；
- `bits 64` 的 16 位写出不变：`mov ax, es` = `66 8C C0`、`mov word [rax], es`
  = `66 8C 00`（TC-018 D1/D2 已落地）；
- `8E` 方向的 16 位源不变：`mov es, ax` = `8E C0`、`mov es, word [rax]` =
  `8E 00`（`N66`：位宽不改变编码）；
- 其余全部指令字节零变化（对拍矩阵 + golden 全绿）。

## 落法（取自 TC-018「推迟项」表，已核实）

1. 新增 `mov r32/m32,sreg  GPR.NONE:8C/s`、`mov r64/m64,sreg  GPR.NONE:8C/s`。
2. 新增 `mov sreg,r32/m16  GPR.N66.NONE:8E/r`。
3. 新增 `mov sreg,r64/m16  GPR.D64.N66.NONE:8E/r`——**需要给生成器
   `TYPE_WORDS` 追加 `r64/m16`**（`r32/m16` 已有）。`D64` 是必须的：`8E`
   只取低 16 位，64 位源**不发 `REX.W`**。
4. 行序：`r16/m16` 在 `r32/m32`、`r64/m64` 之前（裸内存 `mov [rax], es` 的
   宽度归属靠行序定，TC-018 提醒过）。
5. 类型词只**追加**到 `TYPE_WORDS` 末尾（声明顺序即枚举取值，不得重排）。

## 测试计划

- `test_lang_asm`：上表 6 条 + 零变化项（`bits 16` 的两条、`bits 64` 的
  `66 8C C0` 与 `66 8C 00`、`8E C0`/`8E 00`）各一条；`mov [rax], es` 的
  裸内存归属按实测结果定，若变成「需要宽度」则调整行序。
- `test_lang_disasm`：`8C C0`(64)=`mov eax, es`、`48 8C C0`=`mov rax, es`、
  `66 8C C0`=`mov ax, es`、`8E C0`=`mov es, ax|eax`（同字节，取表序第一行）、
  `48 8C 00`=`mov qword [rax], es`。
- 对拍：`tests/golden` 全量 + `nasm_diff.py` 抽这 6 条与 NASM 3.02 逐字节比对。
- 全量往返扫描（`temp/rt_all.py`）不得回退（当前 2692 / 12）。

## 验收

- [ ] 上表 6 条与零变化项逐条通过，Debug/Release ctest 全绿
- [ ] 五道文档门禁全绿（改 `insns.dat` 会重生成 `lang_insn_tables.h`，
      `check_insn_tables.py` 必须绿）
- [ ] 除本卡新增形式外，`tests/golden` 的字节零变化
- [ ] `ADR-0018` 补记 D3/D4 已落地；`syntax-v0.1.md` 若列了这几条的「不支持」
      要同步删改

## 验收结果

- [x] 上表 6 条与零变化项逐条通过，Debug/Release ctest 全绿
- [x] 五道文档门禁全绿（改 `insns.dat` 会重生成 `lang_insn_tables.h`，
      `check_insn_tables.py` 必须绿）
- [x] 除本卡新增形式外，`tests/golden` 的字节零变化
- [x] `ADR-0018` 补记 D3/D4 已落地；`syntax-v0.1.md` 若列了这几条的「不支持」
      要同步删改

**实测（`--frontend lang -f bin`，2026-11-20）**

| 源码 | 字节 | 备注 |
| --- | --- | --- |
| `bits 64` `mov eax, es` | `8C C0` | NASM 3.02 同 |
| `bits 64` `mov rax, es` | `48 8C C0` | NASM 漏 `REX.W`（BUG-015 家族）；iced `MOV_rm64_Sreg`(289) |
| `bits 64` `mov dword [rax], es` | `8C 00` | NASM 报 `invalid operand sizes` |
| `bits 64` `mov qword [rax], es` | `48 8C 00` | NASM 同上 |
| `bits 64` `mov es, eax` | `8E C0` | NASM 同 |
| `bits 64` `mov es, rax` | `8E C0` | `D64` 抑制 `REX.W`，NASM 同 |
| 零变化 `bits 64` `mov ax, es` | `66 8C C0` | TC-018 D1 的成果，未受影响 |
| 零变化 `bits 64` `mov word [rax], es` | `66 8C 00` | 同上 |
| 零变化 `bits 64` `mov [rax], es` | `66 8C 00` | 裸内存仍归 `r16/m16`（行序在前） |
| 零变化 `bits 64` `mov es, ax` / `mov es, word [rax]` | `8E C0` / `8E 00` | `N66`：位宽不改变编码 |
| 零变化 `bits 16` `mov ax, es` / `mov es, ax` | `8C C0` / `8E C0` | `bits 16` 全族零变化 |
| `bits 16` `mov eax, es` | `66 8C C0` | 见偏离项 ④ |
| `bits 16` `mov rax, es` | 报错 | `64-bit operand is not available in 16-bit mode` |

**计数**：类型词 82 → **83**（`r64/m16`）、形式 2458 → **2462**、助记符 1204
不变；`test_lang_asm` 8525 → **8530**、`test_lang_disasm` 1455 → **1500**；
Debug/Release ctest 均 **245/245**；五道门禁全绿；全量往返 `ok` 2692 → **2701**、
`bad` 仍 **12**（零回退）。

## 偏离项

1. **`66 8E C0` 退成 `db`**（原方案未预见）。`8E` 的 `r64/m16` 行配 `D64`
   不发 `REX.W`，于是 `66 8E C0` 一度被解成 `mov es, rax`、重编却吐 `8E C0`
   ——违反 `assemble(disasm(x)) == x`。修法两处：`width_ok()` 的 `w == 8`
   分支加「`0x66` 与 64 位操作数互斥」；全局扫描第二趟加「`pass == 1` 时
   `66` 不与 `N66` 形式匹配」。现在按 `db 0x66, 0x8E` 输出。
2. **C 侧改动超出「纯数据表」预期**。原以为只加四行 + 一个类型词，实际还改了
   `match_insn_op` 的 `OPK_SREG`（共享宽度从「强制 2」改成「回填不覆盖」）
   与 `emit_gpr_form` 的一处宽度派生（按 rm 侧类型词重定 `width`）。
   原因：`8C` 的写出宽度由 r/m 决定，而段寄存器只提供 2。
3. **NASM 3.02 拒收 `mov dword [rax], es` / `mov qword [rax], es`**
   （`invalid operand sizes`），本仓接受。按「SDM 优先、宁宽勿窄」的既有口径
   （ADR-0012 §5、BUG-015）判本仓正确，不做对拍例外。
4. **`bits 16` 下 `mov eax, es` 实测成功**（`66 8C C0`），与 ADR-0018 §3
   「不放开 `bits 16` 的 32 位操作数」的表述冲突。核对后确认 §3 那条描述的
   是 TC-020 之前的状态——`bits 16` 的 32 位操作数在 TC-020 之后本就合法
   （`mov eax, ebx` = `66 89 D8`），故 ADR-0018 §3 已就地加订正注。
   64 位仍按 16 位模式拒收。
5. **裸内存不变**：`mov [rax], es` 仍走 `r16/m16`（`66 8C 00`），不因新增
   `r32/m32` 行改变；要写 32 位必须显式 `dword`。与 `mov [rax], ax` =
   `66 89 00` 的既有惯例一致。

