---
title: 描述符类指令的 16 位操作数必须发射 0x66
adr_id: ADR-0011
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: true
---

# ADR-0011 描述符类指令的 16 位操作数必须发射 `0x66`

- **状态**：Accepted（2026-11-18 由 funnyddq 确认；实施见 TC-008）
- **日期**：2026-11-18
- **影响范围**：`src/lang_asm.c`（`enc_desc_rm`）、`tests/unit/test_lang_asm.c`、
  `tests/golden/`、`docs/syntax-v0.1.md` §9.6/§9.7、
  `docs/design-insn-tables.md` §5
- **相关**：BUG-012、ADR-0001（三层边界：本族留在手写第二层）、
  ADR-0009（16 位远指针，同属手写路径的宽度语义）

## 1. 背景与问题

`sldt`/`str`/`smsw` 三条指令有 16/32/64 三种操作数大小（`enc_desc_rm` 里
`allow_wide = true`），而该函数**只按 `w == 8` 发射 REX.W，从不为 16 位
操作数发射 `0x66`**。后果是 16 位与 32 位写法编出同一串字节：

| 源码（`bits 64`） | Tatum 现产物 | NASM 3.02 | iced-x86 1.22.0 解码 Tatum 字节 |
| --- | --- | --- | --- |
| `sldt ax` | `0F 00 C0` | `66 0F 00 C0` | `sldt eax`（写 EAX，RAX 高 48 位清零） |
| `str ax` | `0F 00 C8` | `66 0F 00 C8` | `str eax` |
| `smsw ax` | `0F 01 E0` | `0F 01 E0` | `smsw eax`（NASM 同样漏 `66`） |
| `sldt eax` | `0F 00 C0` | `0F 00 C0` | `sldt eax` ✓ |
| `sldt rax` | `48 0F 00 C0` | `0F 00 C0` | `sldt rax` ✓（NASM 丢 REX.W） |

同一函数在**反方向**还有两处静默错编（`bits 16`）：

| 源码（`bits 16`） | Tatum 现产物 | NASM 3.02 | iced-x86 16 位解码 Tatum 字节 |
| --- | --- | --- | --- |
| `sldt eax` | `0F 00 C0` | `66 0F 00 C0` | `sldt ax`（32 位目的被降成 16 位） |
| `smsw rax` | `0F 01 E0` | `error: instruction not supported in 16-bit mode` | `smsw ax`（64 位目的被降成 16 位） |

这两处不是「前缀多了/少了」的风格问题：**目标寄存器宽度被改变**，
调用方按 `sldt ax` 写的代码实际写的是 EAX，按 `smsw rax` 写的代码实际
只写 AX。BIOS 类代码里 `smsw ax` 用来在进入保护模式前取 CR0，字节错
一位就取不到 PE 位。

`lmsw`/`lldt`/`ltr`/`verr`/`verw` 只有 r/m16 一种操作数形式
（`allow_wide = false`），不需要 `66`，现状正确，不属于本次范围。

## 2. 决策

**（1）寄存器操作数按「操作数宽度是否等于当前模式的默认宽度」决定 `66`。**
默认宽度：`bits 16` 为 16 位，`bits 32`/`bits 64` 为 32 位。于是
`66` 恰好在 `(w == 2 && bits != 16)` 或 `(w == 4 && bits == 16)` 时发射
（`bits 32` 尚未实现，两条条件在现有两种模式下互斥，`bits 32` 落地后
无需再改）。

**（2）内存操作数永不发射 `66`。** `SLDT/STR/SMSW r/m16` 的内存访问宽度
由操作码固定为 16 位，`66` 只影响寄存器目的；`bits 64` 下
`sldt word [rax]` = `0F 00 00`（NASM 与 iced 一致）。加 `66` 不改语义
但会与 NASM 产生无谓字节差。

**（3）`smsw ax` 刻意与 NASM 3.02 不同：发 `66`。** NASM 对 `smsw ax`
漏发 `66`（编成 `smsw eax`），而 iced 对 `66 0F 01 E0` 解码为
`smsw ax`、对 `0F 01 E0` 解码为 `smsw eax`——NASM 在此是错的。本项目
的取舍是**字节必须表达源码写的操作数宽度**，与「NASM 丢 REX.W」
（`smsw rax`，Tatum 更正确）同一条原则。该差异记入
`syntax-v0.1.md` §9.7 的刻意偏离清单。

**（4）`bits 16` 下 64 位寄存器一律拒绝。** `w == 8 && bits != 64` 时
报 `64-bit operand is not available in 16-bit mode`（沿用
`lang_asm.c` 通用引擎的既有文案）。64 位模式下不存在「16 位寄存器
不能进 16 位模式」的反向问题，`bits 32` 落地时同一守卫直接适用。

## 3. 备选方案与否决理由

- **（A）迁移 E2 族到数据表，用 `GPR.N66.0F:00/N` 表达**：实测
  （`design-insn-tables.md` §E2 评估）行能解析，但 `N66` 是**抑制**开关、
  没有**强制**发射开关，`sldt ax` 迁移后仍是 `gw=0` 不发 `66`；
  且 `r16/m16` 的内存分支会给 `gw` 记 2（反而多发），寄存器分支又不置
  `gw`——迁移目标本身做不到「寄存器发、内存不发」。要做得先给通用引擎
  加「强制 `66`」标志与「宽度来源」二分，属 ADR-0001 三层边界的扩展。
  否决：成本远大于收益，且手写文案（`'smsw' requires a 16-bit register
  or memory operand`）会退化为通用格式，违反 INV-01 对诊断的既有承诺。
- **（B）按 NASM 对齐，`smsw ax` 保持 `0F 01 E0`**：等于承认「源码写 16 位、
  实际编 32 位」可以接受。否决：与项目目标（产出的字节在目标 CPU 上
  可执行）直接冲突，且同一函数里 `smsw rax` 已经比 NASM 正确，
  自相矛盾。
- **（C）在 `emit_gpr_form`/通用路径上实现「非默认宽度即发 66」的通用规则**：
  方向正确（`in`/`out` 已经各自实现了一遍），但会同时影响
  `push`/`pop`/`jmp`/`call`/`les` 等所有走 `emit_gpr_form` 的形式，
  而它们已用 `D16`/`B16`/`NO66` 精确表达过宽度来源；一次性统一属
  独立重构（L2，需单独立项）。否决：本次只修 BUG-012，不做顺带重构。
- **（D）只发 `66`，不加 64 位寄存器守卫**：`bits 16` 的 `smsw rax` 仍会
  静默降成 16 位。否决：留着一条「不报错但语义错」的路径，下一次
  仍要开卡。
- **（E）`bits 16` 的 `sldt eax` 改为报错（对齐 `in`/`out` 的既有取舍）**：
  会收窄既有可接受面，且 `66 0F 00 C0` 在 16 位模式下确实合法
  （NASM 照编）。否决：改成报错等于把一个能正确表达的形式封掉。

## 4. 负面后果

- `bits 64` 下 `sldt ax`/`str ax` 的字节变更（+1 字节 `66`），
  依赖旧字节的 Golden 或外部脚本会失效。这是**修 bug 的必然代价**。
- `smsw ax` 与 NASM 出现字节差，跨汇编器比对脚本需要在偏离清单里
  特判这一条（现有偏离清单已有多条同类项）。
- `enc_desc_rm` 里出现模式判断（`a->bits`），手写路径与数据层的
  「宽度来源」规则进一步分叉；将来若统一到通用引擎，这段要随迁移一并删掉。

## 5. 复审触发条件

- 有人为 `bits 16` 的 32 位操作数开卡（G4）并统一「非默认宽度发 `66`」
  的通用规则时，本 ADR 的决策（1）应并入该规则，本 ADR 转 `Superseded`。
- E2 族重新评估迁移到数据表（`design-insn-tables.md` §E2）时，若通用引擎
  获得了「强制 `66`」与「宽度来源」两个概念，本 ADR 的决策（1）（2）
  应改写为数据行。
- NASM 若修复 `smsw ax` 的漏 `66`（发布说明或实测），决策（3）的
  「刻意偏离」记录需删除。

## 6. 依据

- SDM Vol.2：`0F 00 /0 SLDT r/m16`、`0F 00 /1 STR r/m16`、
  `0F 01 /4 SMSW r/m16`，64 位模式下 `REX.W + 0F 00 /0` 为 `SLDT r64/m16`；
  操作数大小前缀 `66` 使寄存器目的取 16 位。
- 实测（2026-11-18，commit `da336ce`，Debug 构建 `temp/build-v2`）：
  NASM 3.02 字节表与 iced-x86 1.22.0 反汇编，见 TC-008 卡的
  「实测字节」两表。
- `.ai/bug-log.md` **BUG-012**（现象、根因、候选方案）。
- `docs/design-insn-tables.md` §E2 评估第 2 条（`N66` 无法强制发射）。
