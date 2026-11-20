---
card_id: TC-069
title: 宽度唯一的内存操作数放开显式标注（setcc 与 fldcw/fnstcw）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0054]
related_task: [P8]
related_inv: [INV-01]
---

# TC-069 宽度唯一的内存操作数放开显式标注

> **L2**：新增一个类型词 + 改 `tools/insns.dat` 三行 + 生成器白名单加一项。
> 不改匹配器逻辑——`match_vp_desc` 对 `reg_w > 0 && mem_w > 0` 的裸内存
> 已经会 `*gw = mem_w`，只是这些形式当年声明成了「共享宽度」或「必须写宽度」。
> `src/*.c` 零改动。

## 背景

ADR-0054 **D7** 已定的口径是：**真多解必须报错，宽度唯一不强制标注**。但落地时
只改了 `8C` 的宽度真值，没动「宽度唯一却仍要求写前缀」的形状。实测枚举（黑盒，
`temp/mem_width_survey.py`）：`mn [rax]` 报 `operand size required` 的助记符共
**50 个**，其中

- **32 个宽度唯一**：30 条 `setcc`（`seto`…`setnle`）+ `fldcw` + `fnstcw`；
- **18 个真多解**：`inc`/`dec`/`neg`/`not`/`imul`/`mul`/`div`/`idiv`、
  `fiadd`/`fild`/`fist`/`fistp`/`fisttp`/`fimul`/`fisub`/`fisubr`/`fidiv`/`fidivr`。

多操作数场景没有这个缺口：`cmovz eax, [rax]` 靠共享宽度已能编，`movzx eax, [rax]`
报错是正确的（源可为 byte 或 word，确实多解）。

## 判据

### 语义（判据层级的最上层：手册形式表）

`setcc` 的 r/m 只能是 8 位（`0F 90+cc /0`，操作数无尺寸档）；`fldcw`/`fnstcw`
的 m 只能是 16 位（x87 控制字）。两者都不是「多解」，与 `inc` 有 byte/word/dword/
qword 四档本质不同。

### 参考实现（第二意见，不构成标准）

| 写法 | tatum 现状 | NASM 3.02 | MASM 14.51 |
| --- | --- | --- | --- |
| `setz [rax]` | 报错 | `0F 94 00` | `A2023` 拒收 |
| `fldcw [rax]` | 报错 | `D9 28` | `D9 28` 接受 |
| `fnstcw [rax]` | 报错 | `D9 38` | `D9 38` 接受 |
| `inc [rax]` | 报错 | `FE 00`（静默取最窄） | `A2023` 拒收 |
| `movzx eax, [rax]` | 报错 | 报错 | `A2070` 拒收 |

MASM 收 `fldcw` 却拒 `setz`，两者在硬件上都是唯一宽度——差别只在它的表里
`fldcw` 登记了单一尺寸、`setcc` 没登记。这说明 MASM 的判据是「表里登记了几个
尺寸」而非「宽度是否可推断」，正是 D7 要纠的偏差。`inc [rax]` 三家分歧最大
（NASM 悄悄取最窄，等于替用户做了未声明的选择），tatum 保持报错。

## 目标

| 源码（`bits 64`） | 现状 | 目标 |
| --- | --- | --- |
| `setz [rax]` | 报错 | `0F 94 00` |
| `setb [rax]` / `setnle [rax]` | 报错 | `0F 92 00` / `0F 9F 00` |
| `setz byte [rax]` | `0F 94 00` | 不变 |
| `setz word [rax]` | 报错 | 不变（仍报错） |
| `setz eax` | 报错 | 不变（仍报错：寄存器必须 8 位） |
| `fldcw [rax]` / `fnstcw [rax]` | 报错 | `D9 28` / `D9 38` |
| `fldcw word [rax]` | `D9 28` | 不变 |
| `fldcw dword [rax]` | 报错 | 不变（仍报错） |
| `inc [rax]` / `mul [rax]` / `test [rax], 5` | 报错 | 不变（真多解） |

## 落法

1. `tools/gen_insn_tables.py`：类型词表加 `r8/m8`（`K_VPATH, 0, 1, 0, 1`，
   与 `r32/m8`/`r64/m8` 同族，只是 `reg_w = 1`）。类型词数 83 → 84。
2. `tools/gen_insn_tables.py`：`X87_MEM_TYPES` 白名单加 `"m16"`——`fldcw`/
   `fnstcw` 改用 `m16` 后要过 `X87 /m` 形式的校验。
3. `tools/insns.dat`：`$setcc gprm8` → `$setcc r8/m8`；`fldcw`/`fnstcw` 的
   `m16!` → `m16`；头注释同步（`gprm8` 那条说「内存前缀可省略」的说明留给
   `r8/m8` 的注释，改数据行注释而不是词条）。
4. 单测：`setcc` 族补见证用例（裸内存三条 + 负例两条）；`fldcw`/`fnstcw` 补
   正负例。
5. 反汇编：**零改动**。`0F 94 00` 现在输出 `sete byte [rax]`，重编回原字节；
   放开后渲染仍带宽度的显式标注，往返不变。用全量往返确认。

## 必须避开的坑

**不能改 `gprm8` 的语义。** 它还被 `$incdec`（inc/dec）、`$negnot`（neg/not）、
`imul`/`mul`/`div`/`idiv` 共用，那 8 条都是真多解（各自还有 `gprmW` 的
16/32/64 档）。把 `gprm8` 的裸内存改成「默认 8 位」会让 `inc [rax]` 静默编成
`FE 00`，与 BUG-023 同一类错误（写出的字节与标注声称的语义不符，而且不报错）。
必须新增类型词，只给 `setcc` 用。

## 测试计划

- `test_lang_asm`：`setz [rax]`/`setb [rax]`/`setnle [rax]` 三条字节；负例
  `setz word [rax]`/`setz eax`；`fldcw [rax]`/`fnstcw [rax]` 两条；
  负例 `fldcw dword [rax]`；护栏 `inc [rax]`/`mul [rax]`/`add [rax], 1`
  仍报错（防止 `gprm8` 被顺手改坏）。
- `test_lang_disasm`：`0F 94 00` / `D9 28` / `D9 38` 三条期望文本与往返。
- `nasm_diff`：`setz [rax]`、`fldcw [rax]` 现在与 NASM 字节一致，可加入对拍集。
- 全量往返 `bad` 不高于 12；ctest Debug / Release 全绿；五道文档门禁全绿。

## 验收

- [ ] `setz [rax]` 等 30 条 setcc 的裸内存编出 `0F 9x 00`
- [ ] `fldcw [rax]` / `fnstcw [rax]` 编出 `D9 28` / `D9 38`
- [ ] 显式宽度仍可用、错宽度仍报错
- [ ] `inc [rax]` 等 18 条真多解零变化（仍报错）
- [ ] 全量往返 `bad` 不高于 12
- [ ] ADR-0054 §9 的落地状态表补「D7 已落地」

## 验收结果

- [x] `setz [rax]` 等 30 条 setcc 的裸内存编出 `0F 9x 00`
- [x] `fldcw [rax]` / `fnstcw [rax]` 编出 `D9 28` / `D9 38`
- [x] 显式宽度仍可用、错宽度仍报错
- [x] `inc [rax]` 等真多解零变化（仍报错）
- [x] 全量往返 `bad` 不高于 12
- [x] ADR-0054 §9 的落地状态表补「D7 已落地」

**实测（`--frontend lang -f bin`，2026-11-20T15:30:00+08:00）**

| 源码（`bits 64`） | 字节 / 诊断 |
| --- | --- |
| `setz [rax]` / `setb [rax]` / `setnle [rax]` | `0F 94 00` / `0F 92 00` / `0F 9F 00` |
| `setz [rbx + 1]` | `0F 94 43 01` |
| `setz al` / `setne r8b` / `setz spl` | `0F 94 C0` / `41 0F 95 C0` / `40 0F 94 C4` |
| `setz word [rax]` | `operand 1 of 'setz' must be a 1-byte memory operand (explicit size is 2 bytes)` |
| `setz eax` | `operand 1 of 'setz' must be a 8-bit general register` |
| `fldcw [rax]` / `fnstcw [rax]` | `D9 28` / `D9 38` |
| `fnstsw [rax]` / `fstsw [rax]` | `DD 38` / `9B DD 38` |
| `fldcw dword [rax]` | `operand 1 of 'fldcw' must be a 2-byte memory operand (explicit size is 4 bytes)` |
| `inc [rax]` / `mul [rax]` / `add [rax], 1` / `movzx eax, [rax]` | 仍报 `operand size required` |

**计数**：类型词 83 → **84**；形式 2462、助记符 1204 不变；
`test_lang_asm` 8546 → **8564**、`test_lang_disasm` 1512 → **1524**。

## 偏离项

1. **x87 是四条不是两条**。枚举首版只筛 `operand size required`，漏了
   `fnstsw`/`fstsw`——它们报的是「`operand 1 of 'fnstsw' must be 'ax'`」
   （`ax` 形式在同一位置先失配，抢走了诊断）。换成「裸内存失败即收」的
   宽口径后补上，一并放开。
2. **`r8/m8` 的 kind 必须是 GPATH**，卡里写的 `K_VPATH` 跑不通：VPATH 的
   寄存器分支只校验、不写共享宽度，`setz al` 匹配通过但发射时
   `width == 0`，报 `operand size required`（既有 5 条 setcc 寄存器用例
   全红）。改走 GPATH，并在其裸内存分支补
   `if (d->mem_w > 0) *gw = d->mem_w;`——现有 GPATH 类型词的 `mem_w` 全是
   0，该分支只服务新词。
3. **`err_width` 取 `E_GPR`**。同族的 `r32/m8` 用 `E_VEC`，会把 `setz eax`
   报成「must be a xmm register」；新词不跟这个错，`r32/m8` 那几个的同类
   瑕疵记为遗留（不影响正确性，只是文案）。
