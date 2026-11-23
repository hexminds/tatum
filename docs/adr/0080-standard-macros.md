---
title: 标准宏（`__?…?__` 内置宏族、`struc NAME, base`、`alignb`、`sectalign`）
adr_id: ADR-0080
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-23
source_of_truth: true
---

# ADR-0080 标准宏

- **状态**：Accepted（funnyddq 2026-11-23 在「下一张卡」选项上选定
  **TC-116 标准宏**；判据沿用 ADR-0074 的「与 nasm 3.02 逐字节相同」）
- **日期**：2026-11-23（TC-116）
- **影响范围**：`src/preproc.c`（内置宏族与 `section` 跟踪）、`src/macro.h`
  （`Macro.stdmac`）、`src/lang_asm.c`（`struc` 第二参数、`alignb`、
  `sectalign`）、`src/diag_codes.def`（`AS248`）
- **相关**：ADR-0074（NASM 方言判据、`struc` 一族）、ADR-0078（能力类内置
  回答的口径）、ADR-0054（取证判据层级）、ADR-0056（诊断码）

## 1. 背景

`nasm_macro_matrix` 6.x 共 17 条用例，只有 1 条 `same`：13 条
`__?…?__` 内置宏全部缺失（`%ifdef` 为假，两侧字节差 1 字节），
另有 3 条 `gap`（`struc NAME, base`、`alignb`、`sectalign`）。这是 P16 里
**唯一一整节都是 `diff`** 的地方——`diff` 比 `gap` 危险，因为它对用户
静默发生。

建档时的描述（`docs/comparison/nasm-macro-gap-2026-11.md` §5.7）只列了
13 个名字，本卡实测后确认实际存在的是 **24 个**（13 个 + `DATE_NUM`、
`TIME_NUM`、`POSIX_TIME`、4 个 UTC 变体、`PTR`、`LIST_OPTIONS_DEFAULT`、
`NASM_MINOR`/`SUBMINOR`/`PATCHLEVEL`/`VERSION_ID`）；`__?DEBUG_FORMAT?__`、
`__?NASM_SNAPSHOT?__`、`__?ENDIAN?__` 在 3.02 下**自身也未定义**，不补。

## 2. 实测事实（nasm 3.02）

命令都在 `temp/tc115/` 下跑过；`nasm -v` = `NASM version 3.02 compiled on
Jun 28 2026`。

### 2.1 值、类型与「能不能直接进 `db`」

| 宏 | 值（示例） | 记号形态 |
| --- | --- | --- |
| `__?FILE?__` | `'b2.asm'` | **引号串**（单引号）；`db` 出来是文件名字节 |
| `__?LINE?__` | 当前行号 | 数值 |
| `__?BITS?__` | 16 / 32 / 64 | 数值 |
| `__?PTR?__` | `word` / `dword` / `qword` | **裸标识符**，`db __?PTR?__` 什么都不发 |
| `__?PASS?__` | 1（准备趟）/ 2（终趟）/ 3（`-E`）/ 0（`-M`） | 数值 |
| `__?OUTPUT_FORMAT?__` | `bin` | **裸标识符**（不是引号串！`db __?OUTPUT_FORMAT?__` 报 `symbol 'bin' not defined`） |
| `__?SECT?__` | `[section .text]` | **指令记号序列**，不是字符串 |
| `__?DEFAULT?__` | `abs,fs:abs,gs:abs,nobnd` | 记号序列 |
| `__?LIST_OPTIONS?__` | `''` | 空引号串 |
| `__?LIST_OPTIONS_DEFAULT?__` | `''` | 空引号串 |
| `__?NASM_LIMITS?__` | `'passes','stalled-passes',…` | 逗号分隔的**引号串**序列（9 个） |
| `__?NASM_VER?__` | `"3.02"` | 引号串（双引号） |
| `__?NASM_MAJOR?__` | 3 | 数值 |
| `__?NASM_MINOR?__` | 2 | 数值 |
| `__?NASM_SUBMINOR?__` | 0 | 数值 |
| `__?NASM_PATCHLEVEL?__` | 0 | 数值 |
| `__?NASM_VERSION_ID?__` | 0x03020000 | 数值 |
| `__?DATE?__` | `"2026-11-23"` | 引号串（双引号），本地时间 |
| `__?DATE_NUM?__` | 20261123 | 数值（`YYYYMMDD`） |
| `__?TIME?__` | `"17:12:38"` | 引号串，本地时间 |
| `__?TIME_NUM?__` | 171238 | 数值（`HHMMSS`，**不是**秒数） |
| `__?POSIX_TIME?__` | 1795425158 | 数值（epoch 秒） |
| `__?UTC_DATE?__` 等 4 个 | 同上，UTC | 同上 |

- `__?PASS?__` 的 `-f bin` 终趟值是 **2**（不是 1）；`-E` 下是 3。
- `__?TIME_NUM?__` = `HH*10000 + MM*100 + SS`。按「秒数」「`HHMMSS` 十进制」
  猜都会错，只能实测（`17:12:38` → 171238）。
- **`SOURCE_DATE_EPOCH` 不生效**：`SOURCE_DATE_EPOCH=1000000000 nasm` 仍
  给出当天日期，所以 tatum 不做可复现时间（做了反而与 NASM 不同）。

### 2.2 `__?LINE?__` 在宏体里是**定义处**行号

```
%macro m 0
db __?LINE?__     ; 第 3 行
%endmacro
db __?LINE?__     ; 第 5 行 → 5
m                 ; 第 6 行 → 展开出 3
```

`__?LINE?__` 与 tatum 既有的 `__LINE__` 是**两条不同语义**：`__LINE__` 取
调用点行号（`pp->cur_line`），`__?LINE?__` 取记号所在的源行。两者不能共用
一个 builtin。

### 2.3 `-E` 下 `__?BITS?__` 恒 16

`-E` 只跑预处理器，`[bits 32]` 不会被「执行」，于是 `globl.bits` 保持 16：

```
bits 32
db __?BITS?__      ; nasm -E → 16；nasm -f bin → 32
```

tatum 的预处理器**一直**跟踪 `[bits]`（`track_bits()`，`%selbits()` 要用，
ADR-0077 D7），所以 tatum 的 `-E` 会报 32。`-f bin` 下两者一致——判据是字节，
不受影响；`-E` 文本差异记为已知偏离。

### 2.4 `__?SECT?__` 只被**裸** `section` 宏更新

standard.mac 里 `section`/`segment`/`absolute` 都是宏，宏体里 `%define
__?SECT?__ [section %1]`；**方括号形式 `[section .rodata]` 不更新它**：

```
%ifidn __?SECT?__, [section .text]   ; 初始为真
section .data
%ifidn __?SECT?__, [section .data]   ; 真
[section .rodata]
%ifidn __?SECT?__, [section .rodata] ; 假——还是 .data
```

### 2.5 其余

- `alignb N` = `resb` 补齐（填 0）；`db 1 / alignb 4 / db 2` → `01 00 00 00 02`。
- `sectalign 3` / `sectalign 0` → `error: segment alignment '3' is not power of
  two`；`sectalign on|off` 由宏吃掉；单节 `-f bin` 下 `sectalign 16` 不改字节。
- `struc pt, -40` → `[absolute -40]` + `pt:`；`.x resd 1`/`.y resd 1` →
  `pt`/`pt.x` = -40、`pt.y` = -36、`pt_size` = 8。

## 3. 决策

### D1 `__?…?__` 一律实现为**无参内置宏**，与 `__FILE__` 并列

复用 `MacroKind = MK_BUILTIN`，新增 `Macro.stdmac`（借用静态名）区分具体
是哪一个。这样 `%ifdef`/`%undef`/`%aliases` 一类的既有机制**自动**成立，
不必在条件求值里特判。名字**大小写敏感**（实测 `%ifdef __?file?__` 为假）。

### D2 `__?LINE?__` 与 `__LINE__` 分开实现

`__?LINE?__` 取**记号自带的行号**（`calltok->line`），宏体记号沿用定义处行
（`tok_clone` 已保留）。`__LINE?__` 不复用 `BUILTIN_LINE`。

### D3 版本族报**方言兼容级别 3.02**，不报 tatum 自身版本

`__?NASM_VER?__` = `"3.02"`、`MAJOR` = 3、`MINOR` = 2、`SUBMINOR` = 0、
`PATCHLEVEL` = 0、`VERSION_ID` = 0x03020000。

理由：`__?NASM_MAJOR?__` 会被真实源码用来**选分支**（`%if __?NASM_MAJOR?__ >= 2`）。
报 tatum 自身的 0 会让这类源码静默走旧分支、产出与 NASM 不同的字节——这正是
本项目最怕的失败模式；报 3.02 则要么一致，要么在用到未实现的特性时**响亮**
失败。这与 ADR-0078 D2（`%ifdirective` 答「本实现能力」）不矛盾：那边问的是
「有没有这条指令」，这边问的是「按哪个方言版本解释」。

tatum 自身版本仍由 `--version` 给出。

### D4 `__?NASM_LIMITS?__` 报**tatum 自己的**极限名

`'rep','macro-levels','include'`——与 `%limit` 的 `PP_LIMITS[]` **同源**，
不照抄 NASM 的九个名字。照抄的话 `%limit('passes')` 会答 0（能力谎报），
与 D3 的「响亮失败」相反。

### D5 `__?SECT?__` 只在**裸** `section NAME` 更新，默认 `[section .text]`

与 NASM 的宏实现等价，包括「`[section x]` 不更新」这条怪癖。tatum 没有
`segment`/`absolute` 指令，故只有 `section` 一个更新源。tatum 的 `section`
是真指令（不是宏），跟踪点放在预处理器里（与 `track_bits()` 并列）。

### D6 `struc NAME, base`：第二参数是表达式，缺省 0

`struc NAME` / `struc NAME, <expr>` 两种；`struc NAME <expr>`（无逗号）仍拒。
成员偏移 = `base + 累加`，`NAME_size` = `off - base`，`istruc`/`at` 使用
已有的 `istruc_base`（它取 `NAME` 的值，本来就是 base）。第二参数不是常量
时报 `AS244`。

### D7 `alignb` 与 `sectalign` 按「不生成额外字节」实现

- `alignb N[, fill]`：与 `align` 同一套校验，填充字节为 0；`struc` 上下文里
  只推进绝对偏移（等价 NASM 的 `resb` 形态）。
- `sectalign N`：只更新当前节的对齐（**单调增长**），`on`/`off` 只切标志。
  单节 `-f bin` 下不改字节；多节对齐填充仍未做（`docs/comparison` 已登记的
  `diff`），本卡不动。
- 非法对齐（非 2 的幂）报新码 `AS248`，文案照 NASM 的
  `segment alignment 'N' is not power of two`。

### D8 诊断码 `AS248`

| 码 | 级别 | 含义 |
| --- | --- | --- |
| `AS248` | error | `sectalign` 的对齐值不是 2 的正幂（含缺失/非常量） |

`alignb` 复用 `align` 的 `AS132`–`AS135`（它就是 align 的填零形态，
文案里的 "align" 不歧义）。

## 4. 后果

- 6.x 的 13 条 `diff` 与 3 条 `gap` 全部转 `same`，矩阵 **172 条
  146/13/11/2 → 176 条 166 same / 0 diff / 8 gap / 2 nasm_err**（新增 4 条
  钉口径的用例）——**`diff` 清零**，只剩 5.7 的 `%ifusable` 两条与 7.x 的
  六条宏包用例（都归 TC-117）。
- 已知偏离（都记进 `docs/macro-system.md` 与对比报告）：
  1. `-E` 下 `__?BITS?__`/`__?PTR?__` 反映 `[bits]`，NASM 恒 16；
  2. `__?FILE?__` 用反引号串（`db` 字节相同，`%defstr` 文本不同）；
  3. tatum 不支持 `[default]`，`__?DEFAULT?__` 恒为默认串；
  4. `__?NASM_VER?__` 是方言兼容级别，不是 tatum 自身版本；
  5. `struct` 的 `align`（非 `alignb`）不像 NASM 那样顺带 `sectalign`，
     多节 `-f bin` 对齐填充仍未做。
- 新增 1 个诊断码 → 码总数 472 → 473。
