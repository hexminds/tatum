---
title: 80286 系统指令族：LAR / LSL / ARPL（其余 13 条已在手写路径）
adr_id: ADR-0026
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-18
source_of_truth: true
---

# ADR-0026 80286 系统指令族

- **状态**：Accepted（用户 2026-11-18 在「范围」卡片中选「整族 16 条」；
  实施期按实测更正为「补最后 3 条 + 修一处门控」，见 §6）
- **日期**：2026-11-18
- **影响范围**：`tools/insns.dat`（新增 4 条数据行）、
  `tools/gen_insn_tables.py`（新增类型词 `rm16s`）、
  `src/lang_insn_tables.h`（生成物）、`src/lang_asm.c`（`invlpg` 门控，
  BUG-022）、`tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md`（§9.7）、
  `docs/03-requirements.md`（FR-76）、`docs/07-traceability.md`、
  `docs/design-insn-tables.md`、`docs/development-{status,log}.md`、
  `docs/plan/roadmap.md`
- **前置**：ADR-0011（描述符类指令的操作数尺寸前缀，`N66` 的来历）、
  ADR-0018（`8C`/`8E` 的宽度语义）

## 1. 背景与问题

ADR-0024 §7.5 记过「`arpl`/`lar`/`lsl` 在任何模式下都是 `unsupported
instruction`」。按整族复核后确认：**这三条确实缺失，其余 13 条早已实现**
——`0F 00` 六条与 `smsw`/`lmsw` 走 `enc_desc_rm()`、`0F 01 /0../3` 与
`invlpg` 走 `enc_desc_mem()`，都在 `src/lang_asm.c` 里手写，不经过
`tools/insns.dat`。

| 操作码 | 助记符 | 引入 | 本仓现状（2026-11-18 实测） |
| --- | --- | --- | --- |
| `0F 00 /0../5` | `sldt` `str` `lldt` `ltr` `verr` `verw` | 80286 | 手写 `enc_desc_rm` |
| `0F 01 /0../3` | `sgdt` `sidt` `lgdt` `lidt` | 80286 | 手写 `enc_desc_mem` |
| `0F 01 /4`、`/6` | `smsw` `lmsw` | 80286 | 手写 `enc_desc_rm` |
| `0F 01 /7` | `invlpg` | 80386 | 手写 `enc_desc_mem`（门控缺 386，BUG-022） |
| `0F 02 /r`、`0F 03 /r` | `lar` `lsl` | 80286 | **缺失** |
| `63 /r` | `arpl` | 80286 | **缺失** |

手写路径的既有语义（本次不动的部分，供对照）：

1. `sldt`/`str`/`smsw`：寄存器目的宽度随寄存器（`bits 32` 的 `sldt ax`
   = `66 0F 00 C0`、`sldt eax` = `0F 00 C0`、`bits 64` 的 `sldt rax`
   = `48 0F 00 C0`），内存形式恒 r/m16 且不发 `66`。
2. `lldt`/`ltr`/`verr`/`verw`/`lmsw`：只收 16 位寄存器与 m16 内存
   （`lldt eax` 报错，NASM 3.02 反而接受并按 r/m16 编码）。
3. `sgdt`/`sidt`/`lgdt`/`lidt`：只收内存，宽度词写的是**结构字节数**
   ——`tword`（10 字节）合法，`word`/`dword` 报 `operand size mismatch`；
   `invlpg` 同形但只认 `byte`。
4. 四条与三条缺失项的宽度语义：
   - `lar`/`lsl`：`0F 02/03 /r`，**目的寄存器定宽度**（r16 发 `66`、
     r32 不发、r64 发 `REX.W`），**源恒 r/m16**；
   - `arpl`：`63 /s`，两个操作数都恒 16 位，任何模式都不发 `66`；
     而 `63` 在长模式是 `MOVSXD`。

## 2. 决策

### D1 只补三条，走数据表；13 条手写实现不迁移

新登记 `lar`/`lsl`/`arpl` 三条（4 条形式）到 `tools/insns.dat`：

```
lar         gprW,rm16s        GPR.0F:02/r              i286
lsl         gprW,rm16s        GPR.0F:03/r              i286
arpl        gprmW,gpr16       GPR.N64.N66.NONE:63/s    i286
```

**为什么不迁那 13 条**：手写路径的宽度词表达的是「结构字节数」
（`sgdt tword [bx]`、`invlpg byte [bx]`），数据表的宽度词只表达「发不发
`66`」并参与共享宽度，两者语义不同。迁移要先给数据表引入「结构宽度」
概念，属独立任务；且表查在 `insn_db_lookup()` 里**先于**手写分派，
重复登记会把旧路径整个遮蔽掉（本次实测踩过，见 §6）。

### D2 `lar`/`lsl` 的源用新类型词 `rm16s`

源的约束是「16 位寄存器或 16 位内存，**宽度词可省**、**不参与共享宽度**」：

| 写法 | 期望 | 用 `gprmW`（共享） | 用 `rm16`（固定源） | `rm16s` |
| --- | --- | --- | --- | --- |
| `lar eax, [eax]` | `0F 02 00` | 可编 | 报「需要宽度」 | 可编 |
| `lar eax, word [eax]` | `0F 02 00` | **报宽度冲突** | 可编 | 可编 |
| `lar eax, dword [eax]` | 报错 | **静默可编** | 报错 | 报错 |
| `lar eax, ebx` | 报错（源恒 16 位） | 可编 | 报错 | 报错 |

`gprmW` 会让源的宽度与目的寄存器争同一个共享宽度，于是把 SDM 的正规写法
（`word`）判成冲突、把错误的 `dword` 放过去；`rm16` 属 `K_GPATH`，它的
`F_FIXED_SRC` 会强制内存必须写宽度前缀。新词 `rm16s` 取 `K_VPATH` +
`F_NOSHARE`：宽度只做校验、不进共享宽度，内存宽度词的省略由
`F_MEM_REQ` 缺省（未置）放行。生成器加一个词条即可，C 代码零改动。

### D3 `arpl` 用 `N64` + `N66`

`63` 在长模式是 `MOVSXD`，故 `N64`；两个操作数恒 16 位、任何模式都不发
`66`，故 `N66`。目的操作数写 `gprmW` 而非 `gpr16`：`/s` 要求第一操作数
「能落内存」，纯寄存器词会被生成器拒绝；代价是 `arpl dword [bx], cx` 的
宽度冲突报在操作数 2 上，文案仍明确要求 16 位寄存器。

### D4 `invlpg` 的门控修正（BUG-022）

`invlpg` 属 80386，但手写路径只判了 `CPU_FEAT_I286`——`cpu 286` 下会静默
编出 `0F 01 3F`。`enc_desc_mem()` 增加一个 `feat` 参数（0 表示无额外
要求），`invlpg` 传 `CPU_FEAT_I386`；仍先判 `I286`，8086 的文案保持
「0F-prefixed opcodes do not exist on the 8086」不变。

### D5 与 NASM 3.02 的刻意偏离

| 写法 | NASM 3.02 | tatum | 判据 |
| --- | --- | --- | --- |
| `bits 64` 的 `lar rax, bx` / `lar rax, [rax]` | `0F 02 C3` / `0F 02 00`（漏 `REX.W`） | `48 …` | SDM 的 `LAR r64, r/m16` 是 REX.W 形式 |
| `lar eax, ebx`（源写 32 位寄存器） | 接受，按 r/m16 编码 | 报错 | 源恒 r/m16；NASM 的产物解码回 `lar eax, bx`，与源码写法不一致 |
| `lar eax, dword [eax]` | 接受，静默忽略宽度词 | 报「operand size mismatch」 | 语言层不允许「写了宽度却不用」 |

判据与 ADR-0010 一致：**与 SDM 对齐 + 解码能还原源码写法**，不以「与
NASM 相同」为准。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 把 13 条手写实现一并迁到数据表 | 手写路径的宽度词语义是「结构字节数」（`tword`/`byte`），数据表表达不了；且要先解决「表查先于手写分派」的遮蔽问题，属独立任务 |
| `lar`/`lsl` 源用 `gprmW`（共享宽度） | 会把 `lar eax, word [eax]` 判成冲突、把 `lar eax, dword [eax]` 静默放过（D2 表） |
| `lar`/`lsl` 源用 `rm16`（固定源） | 强制 `lar eax, [eax]` 写宽度前缀，与 NASM 和用户习惯都不符 |
| `lar`/`lsl` 也写成手写编码器 | 数据表能表达的事不再加手写函数；本族的教训正是「手写路径容易被缺口统计漏掉」 |
| `arpl` 目的用 `gpr16` | `/s` 校验要求第一操作数能落内存，生成器直接拒绝 |

## 4. 后果

**正面**

- 80286 系统指令族 16 条全部可编，`cpu 286` 能编完整保护模式初始化序列；
- `rm16s` 补上「固定 16 位源、宽度可省」这一格，后续 `lldt` 一类若要
  迁移可以直接用；
- `invlpg` 的 80386 门控归位，`cpu 286` 不再静默发出 386 指令。

**负面**

- 同一族分居两处（13 条手写 + 3 条数据表），看代码时要先知道分派顺序；
  已在 `insns.dat` 该节头注释与 `docs/design-insn-tables.md` §5 写明
  「表查先于手写，**不要**重复登记」；
- `rm16s` 是新增类型词，词汇表从 76 增到 77。

## 5. 不覆盖

- 那 13 条手写实现的迁移（含 `sgdt tword`/`invlpg byte` 的结构宽度语义）。
- `0F 01 /5` 是未定义操作码，不登记。
- `verr`/`verw` 的 ZF 语义属运行时，与编码器无关。
- `arpl dword [bx], cx` 的报错位置（落在操作数 2）不影响正确性，不为此
  新增匹配期判据。

## 6. 修订记录

**0.2（2026-11-18，实施期更正）**

0.1 版的结论「16 条里只有 `clts` 已支持」是错的：缺口清单是照
`tools/insns.dat` 逐条查的，**没有核对手写分派表**（`lang_asm.c` 的
`enc_desc_mem`/`enc_desc_rm`），于是把 13 条既有实现全记成了缺口；
0.1 的 D1/D2 据此设计了 30 行数据行，实施后立刻被既有单测挡下
（`sgdt tword [rax]`、`invlpg byte [rax]`、`invlpg word [rax]` 三条断言
失败）——表查在手写分派之前，重复登记会把旧路径遮蔽。0.2 改为「只补
三条 + 修 `invlpg` 门控」，并新增 `rm16s` 类型词。

教训写进 `docs/design-insn-tables.md` §5 的遗留说明：**统计指令缺口要
同时查数据表与 `lang_asm.c` 的手写分派表**，且两处不得重复登记。
