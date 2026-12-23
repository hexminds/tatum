---
title: 输出、CLI 与方言
doc_id: DESIGN-FRONTENDS
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-23
category: design
source_of_truth: true
---

# 输出、CLI 与方言

> **受众**：开发者、测试者与维护者；AI 智能体按需（`AGENTS.md` 中的强制性约束）。
>
> 本文档是 tatum 如何被驱动以及它输出什么内容的规范性契约：方言驱动的流水线、输出/CLI 表面，以及两种清单格式。它只陈述既定事实与决策；逐选项参考见 `keywords.md` §7，方言细节引用其 ADR。

## 1. 方言架构

Tatum 只有一条绑定到 `--syntax` 的执行流水线（ADR-0260）：`--syntax` 同时选择汇编方言与其宏/展开阶段。`--frontend`、`-a` 与 `--assemble` 已移除，传入任一项都报未识别选项（`CL011`，退出码 2）。流水线的形态由 `TatumOptions.mode` 控制：`TATUM_MODE_ASSEMBLE`（0，默认，汇编出产物）、`TATUM_MODE_PREPROCESS`（1，`-E`，停在宏/展开阶段并输出文本）、`TATUM_MODE_ASSEMBLE_NO_PREPROC`（2，`--no-preprocess`，对三个文本预处理方言直接汇编已展开输入）。

| `--syntax` | 目标源 | 宏/展开阶段 | 默认流水线 | `-E` 输出 | `-M` 依赖 |
| --- | --- | --- | --- | --- | --- |
| `tatum`（默认） | 原生 tatum（`.ttm`） | 卫生 `#` 展开（`#macro`、`#const`、`#var`、`#if`、`#for`、`#while`、`#include`、`#import`） | `#` 展开 → 汇编 | 展开后的纯汇编文本 | `#include` / `#import` |
| `nasm` | NASM 3.02 兼容（`.asm`） | NASM `%` 文本预处理器（`%define`、`%macro`、`%rep`、`%include`、…） | `%` 预处理 → 内存中汇编 | `%` 展开文本 | `%include` |
| `masm` | MASM 兼容（`.asm`） | MASM 文本预处理器（`MACRO`、`REPT`、`IF`、`INCLUDE`、…） | MASM 预处理 → 内存中汇编 | MASM 展开文本 | `INCLUDE` |
| `asm86` | IBM PC 5150 BIOS / ASM86（`.asm`） | MASM 文本预处理器（`masm` 与 `asm86` 均启用 `pp_set_masm`） | MASM 预处理 → 内存中汇编 | MASM 展开文本 | `INCLUDE` |

**严格宏隔离**：`--syntax=tatum` 下 `%` 前缀指令报 `AS165`（消息指向原生 `#` 指令或 `--syntax=nasm`）；`--syntax=nasm`、`--syntax=masm`、`--syntax=asm86` 下词法层关闭 tatum 原生 `#` 元指令（`meta_enabled = 0`，`#` 按该方言的普通词法规则处理，不执行卫生元编程）。`%line` 位置标记在文本预处理方言下仍可供汇编器使用。

### 1.1 入口与分派

`tatum_run_file()` 与 `tatum_run_stream()` 是唯一的库入口。二者先锁存输入，再在 `src/preproc.c`（`dispatch_run()`）中按 `opt->mode` 与 `opt->syntax` 分派：

- `syntax == TATUM_SYNTAX_TATUM`：`TATUM_MODE_PREPROCESS` → `lang_run_stream()` 加 IR 文本渲染（`-E`）；`TATUM_MODE_ASSEMBLE` → `lang_run_stream()`。
- `syntax == NASM | MASM | ASM86`：`TATUM_MODE_PREPROCESS` → `run_stream()`（`MASM` 与 `ASM86` 启用 MASM 预处理器）；`TATUM_MODE_ASSEMBLE` → `run_pipeline()`（内存中 `run_stream_into()` → `lang_run_text()`）；`TATUM_MODE_ASSEMBLE_NO_PREPROC` → `lang_run_stream()`。
- `-M`/`--dependencies` 对三个文本方言走文本预处理路径（依赖跟踪），对 `tatum` 走 `lang_run_stream()` 路径。

### 1.2 文本预处理流水线

`run_pipeline()` 为 `nasm`/`masm`/`asm86` 通过内存 `SBuf` 串联两个阶段——没有中间文件（ADR-0071 D3，由 ADR-0260 保留）：

1. **预处理**：在 `TATUM_MODE_PREPROCESS` 下强制开启行标记（`emit_line_markers = 1`，ADR-0071 D4），使后续的汇编清单与符号表保留源码行号。此阶段清空清单、依赖、`--emit-asm` 与 `--dump-tokens` 输出。
2. **汇编**：用 `lang_run_text()` 汇编展开文本，传入原始输入名，使诊断与清单表头保持用户视角的命名。

`%pragma` 状态（ADR-0094 D6）通过栈上的 `TatumPragmas` 跨越两个阶段——两阶段在同一进程内运行，因此无需全局量。

### 1.3 默认值

零值初始化的 `TatumOptions`（`mode = 0`，`syntax = 0`）表示“汇编原生 tatum 源”：库默认与 CLI 默认一致（`--syntax=tatum`，汇编模式）。`TATUM_MODE_*` 常量取代原先的 `TATUM_FRONTEND_*` 常量。

## 2. 输出与 CLI

- 原生 tatum（`--syntax=tatum`，默认）默认把程序汇编为 flat binary（`-o` 指定输出文件；无 `-o` 时产物名由输入名派生，见 `keywords.md` §7）。`-D NAME[=VAL]` 在原生 tatum 下绑定顶层 `#const`（仅 `-D NAME` 绑定 1，后写覆盖先写，非法名/值报 `CL002`）。`-E/--preprocess` 输出卫生展开后的纯汇编文本（与 `--emit-asm` 同一 IR 渲染器，无 `#` 指令残留）。文本预处理方言（`nasm`/`masm`/`asm86`）在一条命令中先预处理再汇编；`-E` 输出其展开文本，`--no-preprocess` 直接汇编已展开输入（`tatum` 下报 `CL007`，与 `-E` 或 `-M` 组合报 `CL006`）。
- `-f, --format <bin|elf64|win64|macho64|elf32|win32|macho32|omf>`：会汇编的前端（`lang` 与 `asm`）的输出格式，默认 bin。`bin` 之外的七个都产出可重定位目标文件（ELF64 `ET_REL` / COFF AMD64 / Mach-O x86-64 `MH_OBJECT`，i386 的 ELF32 / COFF / Mach-O，
  以及 16 位 OMF，分别见 ADR-0024、ADR-0045、ADR-0047、ADR-0048、ADR-0223），都要求会汇编的模式（与 `-E` 组合报 `tatum: --format=<格式名> and --preprocess (-E) are mutually exclusive`），且与 `--emit-asm` 互斥（报
  `tatum: --format=<格式名> and --emit-asmare mutually exclusive`）；非法值报 `tatum: invalid format '<值>' (expected 'bin', 'elf64', 'win64', 'macho64', 'elf32', 'win32', 'macho32' or 'omf')`。目标文件同样经 `-o` 或标准输出写出（Windows 下为二进制模式）。
- `-O<n>`：编码择优档位（ADR-0213 / ADR-0091），与 `--syntax` 正交。三档：`-O0` 不缩符号扩展 imm8（显式 `byte`/`strict` 除外）、`mov r64` 只走 movabs、`jmp` 恒近而 `jcc` 仍按 rel8 是否放得下选短/近；`-O1` 缩 imm8、`mov r64` 仍只走 movabs、`jmp` 与 `jcc` 都恒近；`-O2`/`-O3`/`-O10`/`-Ox`（以及前导零、`+` 号与溢出的十进制值）与不带 `-O` 逐字节相同。显式 `byte`/`short`/`near` 优先于档位；`--branch-relax none` 对三档都强制全近。仅「取值非法」（非数字、负数、空值、大写 `X`、`-Oz`）报 `tatum: error[CL022]: ...` 并以退出码 2 结束。重复出现时最后生效；`-O` 只有短选项形式，没有长选项别名，也不进配置文件。
- `-g, --debug-info`：输出调试信息，对所有对象格式生效（ADR-0099 / ADR-0101）：
  - `-f elf32`/`-f elf64`：**DWARF 3**，追加 `.debug_info`、`.debug_abbrev`、`.debug_line`、`.debug_aranges` 四节与对应重定位节；`.debug_aranges` 的 `low_pc` 挂重定位、`high_pc` 写常量，表头之后补齐到 16 字节使首项落在 8 字节边界（32 位也一样，ADR-0102）；
  - `-f macho32`/`-f macho64`：**DWARF 2**（TC-138），`__DWARF` 段的 `__debug_abbrev`/`__debug_info`/`__debug_line`/`__debug_str` 四节，字符串用 `DW_FORM_strp`、地址写节内偏移不挂重定位、节 flags `0x02000000`（NASM 3.02 实测，无 `__debug_aranges`）；
  - `-f win32`/`-f win64`：**CodeView 8**（TC-139 / TC-141），`.debug$S`（sig=4，子节 f3 STRTAB / f4 FILECHKSMS / f2 LINES / f1 SYMBOLS，每个子节后补 0–3 字节对齐到 4 字节边界）与 `.debug$T`（sig=4，`LF_ARGLIST` + `LF_PROCEDURE`，后者 12 字节数据、arglist 索引 `0x1000`），节 flags `0x42100040`；f2 用 C13 line block（`NameIndex` + `BlockSize`
    + 首项绝对地址、其余项段内增量），地址字段用 `SECREL`、段号字段用 `SECTION`；COFF 符号表首条在 `-g` 时为 `.file`（class 103）+ aux，无 `-g` 也**不再有全零首符号**（ADR-0102）。CU/compiland 记录源文件与代码地址范围，行表把每条产生字节的语句映射到源行（坐标来自 `LangAsmSpans` + `LangSrcMap`，无 `%line` 时直接用输入行）；验证是语义对拍而非逐字节（producer/绝对路径不同）。真实消费者已验证（ADR-0102 §6）：`llvm-symbolizer` 对 ELF32/ELF64 与 win32/win64 链接产物都能给出源码行，win 的链接由 MSVC `link.exe /DEBUG` rc=0 完成。无 `-g` 时对象字节零变化（win 只有「去全零首符号」这一处必要变化）；配置文件键同名为 `debug-info`（布尔，命令行覆盖配置）。与 `-f bin` 及 `-E`/`--emit-asm`/`--dump-tokens` 组合报 `tatum: error[CL006]: ...`。局部变量/类型 DIE、`.debug_frame` 不在范围内。
- `-Werror` / `-w+error`：把所有 `warning` 提升为 `error`（退出码 1、不产出），`-Wno-error` / `-w-error` 取消提升（ADR-0100 / TC-137）。`-Werror=<码或前缀>` / `-w+error=<码或前缀>` 只提升指定规格，`-Wno-error=<码或前缀>` / `-w-error=<码或前缀>` 取消；精确码覆盖两位前缀，同级后写覆盖前写。`-Wno-<码或前缀>` / `-w-<码或前缀>` 是 `--suppress` 的别名，仍走三来源并集。只支持短选项拼写（无长别名）。Tatum 没有默认关闭的 warning，纯 enable（`-WPP072`、`-w+PP072`）报 `tatum: error[CL023]: ...` 并以退出码 2 结束；未登记规格、只指向 error/note 的规格同样报 `CL023`。与 NASM 的语义类（`user`、`pp-*` …）不同，规格只用 11 个两位前缀或五位码；提升层只有 CLI 与公共 `TatumOptions` 字段，没有配置键，也不作用于 `--disasm`（组合报 `CL006`）。
- `--syntax <tatum|nasm|asm86|masm>`：汇编语言**方言**及其宏/展开阶段，默认 `tatum`（ADR-0074、ADR-0162、ADR-0217、ADR-0260）：`--syntax=nasm -E` 取 `%` 展开文本，`--syntax=nasm` 表示「`%` 宏展开 + NASM 语法汇编」，`--syntax=masm|asm86` 先跑 MASM 文本预处理再汇编。非法值报 `tatum: error[CL001]: invalid syntax '<值>' (expected 'tatum', 'nasm', 'asm86' or 'masm')`。取值差异见 §2.3、§2.4。
- `--emit-asm` 仍是诊断转储：输出规范化语句 IR 文本，不生成二进制。
- `-l, --list <file>`：把清单（listing）写入 `<file>`，`-` 表示标准输出。内容分两类：汇编模式是**汇编清单**（§2.1），`-E`（`nasm`/`masm`/`asm86`）是**预处理清单**（§2.2；`tatum` 下 `-l` 与 `-E` 组合报 `CL006`）。与 `--emit-asm` / `--dump-tokens` / `-M` 互斥（分别报 `tatum: --list and --emit-asm aremutually exclusive`
  / `... --dump-tokens ...` / `... --dependencies ...`），清单与 `-o` 不能指向同一文件（报 `tatum: --list and --output must be differentfiles`，
  目标文件尚不存在时同样拒绝），两者也不能同为标准输出（报 `tatum: listing and output cannot both go to stdout`）。清单写出在二进制之后；二进制写出失败时不写清单。

### 2.1 清单（listing）格式

清单是纯文本，行尾随平台（Windows 为 CRLF），UTF-8，内容由表头、段标记、逐语句记录，以及末尾的符号表与交叉引用两节组成：

```text
; tatum listing for <输入文件名> (source <源文件名>)
; format <bin|elf64|win64|macho64|elf32|win32|macho32|omf>
; source <源文件名>
; section <节名>
<行号>  <地址>  <机器码字节>        <源码>  ; <- %<宏名>

; symbols (<n>)
name              value  sec    line
<符号名>           <地址>  <节名>  <定义行>

; xref (<m>)
symbol            refs
<符号名>           <引用位置 + 访问标记，升序去重、逗号分隔>
```

- **表头**两行：输入文件名与输出格式。文件名取命令行给出的路径原文。输入带 `%line` 源位置标记时（见下文），表头在第一行追加 ` (source <源文件名>)`；多源（`%include`）时点第一个并在后文用 `; source <文件名>` 标出切换点。**流水线模式**（`--frontend=asm`）下喂给汇编阶段的输入名就是源文件本身，此时 `(source ...)` 与 `for ...` 会重复同一路径，后缀省略（ADR-0071 D8）。
- **段标记** `; section <名>` 在该语句的当前节发生变化时输出；`org`、`cpu`、`bits` 一类尚未进入任何节的语句之前不输出。
- **行号列**为该语句在源文件中的起始行号，右对齐占 5 列。输入不带 `%line` 标记时，这个「源文件」就是**前端的输入**（两段式流程里是预处理产物 `.pp`），行号即该文件的行号。
- **地址列** = `org` 基址 + 文件拼接偏移（flat binary）或 0（elf64，地址为节内偏移）+ 段内偏移；列宽取文件末尾的位宽（`bits 16` 为 4 位十六进制，`bits 64` 为 8 位），超出时自然变宽。同一份清单内列宽一致。
- **机器码列**为两位大写的十六进制字节、以单空格分隔（`BA 0C 01`），每行最多 8 个；超过 8 个字节的语句续行输出，续行的行号列与地址列留空，字节从同一列继续。`nobits` 节的 `res*` 语句不产生字节，该列留空。
- **源码列**由该语句的记号以单空格连接而成（与 `--emit-asm` 的规范化文本同源），但逗号、冒号、点号、`)`、`]` 前不留空格，`(`、`[`、点号后不留空格：`mov dx, msg`、`section .text`、`[bp+si]`。
- 空行与注释不产生记录；宏展开产生的语句按展开顺序逐条记录，行号取该语句在源文件中的位置。来自宏体或 `%rep` 的语句在**源码列之后**追加 `  ; <- <展开链>`（ADR-0063 / ADR-0064），不参与列对齐：`; <- %m <- @2 <- %outer` 读作「来自 `m`，它在 `outer` 的第 2 轮里」。链**由内向外**，`@<n>` 是 `%rep` 的轮次；行号取最外层调用点。链深上限 8，超出以 `...` 结尾。
- **输入里的 `%line <行> "<文件>" ["<宏名>"...]` 是位置指令**：它不产生语句、不计入统计，只把此后的语句位置改报到所指的源行（列）。这正是 preproc 的 `--line-markers` 产物形态，因此**该产物可以直接喂给 `--frontend=lang`**；形态不对报 `AS240`（尾随字段要么是宏名、要么是 `"@<轮次>"`，轮次从 1 起）。  要看**同时**带源行号、展开链与地址/字节的清单，先用 `--line-markers` 出中间产物再汇编：`tatum --line-markers -o x.pp a.asm && tatum --frontend lang -l x.lst x.pp`；只需要行号与展开链时，直接给传统前端加 `-l` 即可（§2.2）。
- **符号表**（`; symbols (<n>)`，ADR-0028）按**定义顺序**列出本文件的符号，局部标签以完整名出现（`main.loop`）；`value` 与语句行的地址列**同一算法、同一宽度**（`org` + 段拼接偏移 + 段内偏移），`sec` 为所在节名，`line` 为定义行号。elf64 下跳过 NULL 符号与节符号。名字列宽取「最长名」与 16 的较大者。
- **交叉引用**（`; xref (<m>)`）只列**被引用过**的符号，按首次引用的位置排序，位置升序去重；定义行不算引用。每个位置写作 `行:列`（列取标识符的起始列），后面跟一个**访问标记**（ADR-0065）：`R` 读、`W` 写、`RW` 读改写、`A` 只取地址不访存：`msg 5:14 R, 6:10 W, 7:15 RW, 8:13 A`。引用落在宏体内时**只写行、不写列**——列是展开文本里的列，没有源意义（`msg 9 R`）；同一个调用点行上若有不同访问的两处引用，两条都列。位置按**映射后的源坐标**升序（ADR-0064 D6，无列按列 0），同一位置上按 `R` < `W` < `RW` < `A`，所以宏内的行 9 排在宏外的行 5 之后：`msg 5:8 A, 9 R`。两节分开而不是并成一列，是因为引用条数不定长，会破坏固定列宽的对齐。
- **访问标记的口径**（ADR-0065 D2/D6）：标记描述的是**源码里出现的那个符号**在这次使用中的角色，不是隐式操作数——字符串指令的 `[rsi]`/ `[rdi]`、栈、`mul`/`div` 的 `rdx:rax`、x87 栈顶都不在表内。`W` 只给「指令不读这个值」的目的（`mov [m], r`、`pop [m]`、`setcc [m]`）；算术/逻辑/移位/位测的目的读旧值，是 `RW`（`add [m], 1`）。`lea rax, [m]` 与立即数里的符号（`mov eax, m`、`dq m`）、分支与调用目标都是 `A`：它们取地址，不访存。
- 两节在**语句记录之后**输出，各自以空行开头；空表只打印 `; symbols (0)` / `; xref (0)` 一行计数，不打空表头。

### 2.2 预处理清单格式

文本预处理方言（`--syntax=nasm|masm|asm86 -E`）下的 `-l` 输出**预处理清单**（ADR-0070）。它只描述预处理阶段的事实：**没有段内地址、没有机器码字节、没有符号与交叉引用**——那些要等汇编阶段才有，编不出来就不假装给。

```text
; tatum preprocessed listing for <输入文件名>
; text preprocessor
; file <当前文件>
<行号>  <展开后语句>  ; <展开链>
```

- **表头两行**：`; tatum preprocessed listing for <输入文件名>` 与 `; text preprocessor`。第二行是区分两类清单的唯一标识（§2.1 是汇编清单，`; format ...`），下游脚本按它分流，不要按文件名猜。
- **文件标记** `; file <路径>` 在来源文件变化时输出：`%include` 之后行号从 1 重新开始，只有行号列会分不清是哪份文件。进 `%include` 与退回主文件各打一次，与 `--line-markers` 的 `%line ... "<文件>"` 同源。
- **行号列**为该语句在**来源文件**中的行号，右对齐占 5 列；与前导空白之间隔两个空格。
- **语句列**是**已经按 `--whitespace` / `--empty-ws` 渲染完**的展开后文本，原样保留其前导空白，清单不再二次规范化。
- **展开链**只在该语句处于宏或 `%rep` 展开中时追加：`  ; "m" "@2"`，与 `--line-markers` 的行尾字段同形态（最内层在前，`@<n>` 是轮次，§2.1 末尾的形态说明同样适用）。**清单不去重**——`%rep` 同一行的两轮在清单里是两行（`@1` / `@2`），而 `--line-markers` 会按「文件 + 行 + 整条链」去重，两者分工不同。
- **空行不进清单**：清单列的是语句。因此行号可以跳跃，也会因展开而重复出现；重复是正确行为。
- 清单**没有** `; symbols` / `; xref` / `; stats` 节，也不留空节。

要看带地址与字节的清单，省略 `-E` 即可（§2.1）；若源码本身是预处理产物，运行 `tatum --syntax=nasm --no-preprocess -l x.lst x.pp`。

### 2.3 方言开关 `--syntax=nasm`

nasm 方言的目标是让**未经修改的 NASM 源码**直接汇编，判据是产物与 `nasm -f bin|elf32|elf64` **逐字节相同**，不是「能编过」（ADR-0074 D4）。默认方言 `tatum` 的**语言层**行为一字不改。**`%` 预处理器归属 `--syntax=nasm`**（ADR-0260 D2）：它在 `--syntax=tatum` 下不运行（默认方言没有 `%` 指令，报 `AS165`），在 `masm`/`asm86` 下也不运行（二者使用 MASM 文本预处理器），因此 TC-111 把单行宏机制与字符串指令整体对齐 NASM（`%[...]`、`%?`/`%??`/`%*?`/`%*??`、`%,`、`%defalias` 家族、`%clear`、`%idefstr`/`%ideftok`、`%strcat`/`%substr` 的实参切分与长度口径、`=`/`<>` 比较）均在 `--syntax=nasm` 下可观察（破坏性部分记在 ADR-0075 §4）。TC-113 又补齐了手册 5.5 的 26 个预处理器函数与 `%is*()` 谓词族（口径见 [`macro-system.md`](macro-system.md) §3.10），以及 `%define` 的形参声明修饰符 `&`/`&&`/`!` 与贪婪 `a+`（ADR-0077）。

| 项 | Tatum（默认） | nasm |
| --- | --- | --- |
| `;` | 同行语句分隔符 | 行注释到行尾 |
| 注释 | `;`、`//`、`/* */` | `;`、`//`、`/* */`（后两者是刻意超集） |
| 标识符 | `[A-Za-z_][A-Za-z0-9_]*` | 追加 `.` `@` `?` `$` `#` `~` 与非 ASCII 字节 |
| 数字 | `0x` / `0b` / `0o` 前缀 | 前缀 `0<字母>`、`$` 前缀、后缀字母、`_` 分隔符（`readnum` 口径） |
| 本地标签 | 必须有前置非局部标签（`AS003`） | 允许孤立 `.name`（挂到合成归属基） |
| 裸内存 | 必须写宽度前缀 | 默认 byte；`push`/`jmp` 一类按模式默认宽度 |
| 立即数宽度声明 | 只认 `strict` 一族；`push imm` 例外，裸宽度是**操作数尺寸**（ADR-0215） | `byte`/`word`/… 只约束形式选择（`add eax, dword 1` 仍发 `83 C0 01`）；`push imm` 的声明同样是**操作数尺寸**（ADR-0214/ADR-0215） |
| 分支距离 | 自动松弛 | 另认 `short`/`near` 强制距离（`near` 不参与松弛） |
| 整型数据伪指令 | 浮点字面量报 `AS011` | `db`/`dw`/`dd`/`dq` 接受浮点字面量并按该宽度写浮点位模式（`dd 1.5` → `00 00 C0 3F`） |
| `align` 填充 | 第二参数缺省报错 | 缺省 `0x90`（NASM 的 `ALIGN` 宏默认 `nop`） |

nasm 方言下 `equ`、`section .name align=N`、括号只作分组（`[(eax) + 8]`、`(eax - 1) * 1` 与去括号写法等价）都按 NASM 语义处理；寄存器被乘过比例（哪怕 `* 1`）时按 NASM 的 NOTBASE 规则让出基址位，`[eax*1 + esi]` 因此编成 base=esi、index=eax。括号内的 `dword` 是**地址尺寸**声明（`[dword rdi - 2]` 强制 disp32），与操作数宽度无关。段超越也可以写在方括号内（`[es:di]` 与 `es:[di]` 同字节，ADR-0084）；段寄存器必须位于方括号内首位，整条指令最多一个段超越。

`struc`/`endstruc`/`istruc`/`at`/`iend` 按 NASM 的标准宏语义实现：成员是绝对偏移（`NAME.member`）、`endstruc` 定义 `NAME_size` 并回到**进入时具名的节**、`istruc`/`at`/`iend` 按成员偏移补零。这些名字不进符号表（Tatum 没有绝对段，用 `equ` 常量承载），节字节不受影响；`struc` 只收一个名字、不支持嵌套（`AS246`），理由见 ADR-0074 §4.4。

宏层（手册第 5 章）的对齐现状不在本表：`%substr` 取 NASM 口径后，`%[...]`/ 自名/条件逗号/别名族均与 NASM 逐字节相同（`tests/compare_nasm/nasm_macro_matrix.py` 的 5.3、5.4 两节）；多行宏参数的 `MIN+` 贪婪、`MIN-*` 无上界、`%{A:B}` 范围、`%+N`/`%-N` 条件码与 `%unimacro` 也已对齐（5.6 节，ADR-0076），仍缺的按 ADR-0075 §6 与 roadmap §12 P16 分卡推进。

NASM 方言下 `db`/`dw` 接受浮点字面量（TC-123 / ADR-0087；TC-124 / ADR-0088）：`db` 用 exp4/mant3（bias 7）、`dw` 用 exp5/mant10（bias 15）写位模式，溢出饱和到 Inf；默认方言仍报 `AS011`。舍入用 round-half-even（ties-to-even，保留位奇才进位）；上界中点（如 `dw 65520.0`）不进位、clamp 到最大有限值，只有严格超过才写 Inf。中点值与 NASM 逐字节相同。

NASM 方言下 `incbin "file"[, skip[, count]]` 把外部文件的字节原样写入当前节（TC-121 / ADR-0085）：skip/count 必须在布局期可求值且非负，count 夹到文件剩余长度；路径先按字面找、再查 `-I` 目录。默认方言仍报 `AS121`。嵌入的文件不进 `-M` 依赖列表（已登记偏离）。

NASM 方言的 `-f bin` 下，`global` / `extern` 后接裸符号名列表（可为空）被接受且不产生字节（TC-122 / ADR-0086）；带 `:function` 一类特殊符号类型报 `AS253`。默认方言不变。

NASM 能识别、tatum 指令表尚未实现的助记符不再被当成无冒号标签静默吞掉（TC-273）：`fptan`、`encls`、`xtest` 这类无操作数写法会带源位置报 `AS121`，与带操作数的未实现指令走同一路径。带冒号的定义（`fptan:`）、普通标签与 `name equ expr` 不受影响。保留表由 `tools/gen_nasm_unimplemented.py` 从 NASM `x86/insns.dat` 与 `tools/insns.dat` 求差集生成（`src/lang_asm_reserved.h` 与 `tools/nasm_unimplemented.dat`），随 NASM 源更新重新生成；缺 NASM 源时对应 CTest 跳过。

NASM 方言的对象格式下，`global` / `extern` 的符号列表允许每项写成 `name:type`，逗号或空白分隔，末尾空冒号按无类型（TC-125 / ADR-0089）：

- ELF32/ELF64 接受 `function` / `data` / `object` / `notype`，分别落 `STT_FUNC` / `STT_OBJECT` / `STT_NOTYPE`；`data` 与 `object` 同义。
- COFF win32/win64 只接受 `function`，写 `Type = 0x0020`；其余类型词报 `AS255`，与 NASM 的拒收一致。
- Mach-O 只接受 `private_extern`（置已定义符号的 `N_PEXT`），其余词报 `AS255`。
- 与 Tatum 的 `type NAME KIND`（§2）共用同一类型声明路径；同符号两次不同类型仍报 `AS160`，同类型幂等。默认方言仍报 `AS156`。

同一 `name:特殊词` 位置还接受符号绑定与可见性（TC-129 / ADR-0093），一个符号只允许一个特殊词：

- ELF32/ELF64：`weak` → `STB_WEAK`（类型仍 NOTYPE）；`hidden` / `protected` / `internal` / `default` → `st_other` 可见性 2/3/1/0；`gnu_ifunc` → `STT_GNU_IFUNC`（`st_info=0x1A`）。`extern bar:weak` 同样落弱未定义符号（`st_shndx=0`）。
- Mach-O：`private_extern` 只对**已定义**符号置 `N_PEXT`（`n_type=0x1F`）；未定义的 `extern bar:private_extern` 仍是 `N_UNDF|N_EXT`（`0x01`），复刻 NASM 3.02 实测。
- 同一个符号声明两个不同特殊词（含类型词与 bind/visibility 交叉）报 `AS257`；同值重复幂等。COFF 与跨格式词仍报 `AS255`。

NASM 方言的 ELF 对象格式下，表达式可带后缀修饰 `expr wrt ..gotpc`（TC-126 / ADR-0090），产出与 NASM 同款的 GOT 相对重定位：

- **非 PC 相对 32 位字段**（`dd`、`mov eax, sym`、`[abs sym]`、moffs 偏移）：ELF32 发 `R_386_GOTPC`，字段写「表达式值 + 字段节内偏移」；ELF64 发 `R_X86_64_GOTPC32`，字段清零、同一数值进 RELA 加数。
- **PC 相对上下文**（`call`/`jmp` 目标，以及 `[rel sym]` / `default rel` 下的裸 `[sym]`）：ELF64 发 `R_X86_64_GOTPCREL`、加数 = 表达式值 − 4，左侧必须是裸外部符号（常量偏移或本文件已定义符号报 `AS256`）；ELF32 报 `AS256`。
- nasm 方言下带该修饰的无基址 `[sym]` 按 NASM 的隐式 `abs` 编码（与 Tatum 对象格式默认 rip-relative 不同），显式 `rel` 仍走 GOTPCREL。
- 只接受 32 位字段：`db`/`dw` 与 `mov r64, sym wrt ..gotpc` 报 `AS256`——NASM 会把这些写成「窄字段 + 32 位重定位」的坏对象，属有意偏离。
- 特殊符号名**大小写敏感**；其他目标报 `AS256`，非 ELF 输出格式同样报 `AS256`，默认方言仍报 `PA006`。

同族的其余四个 PIC 修饰（TC-128 / ADR-0092）也已按 NASM 3.02 实测补齐：

- `..gotoff`：非 PC 相对字段。ELF32 只接受 32 位字段 → `R_386_GOTOFF`，字段与加数 = 表达式值；ELF64 只接受 8 字节字段 → `R_X86_64_GOTOFF64`，字段清零、RELA 加数 = 表达式值。本文件定义的符号（未 `global`）按既有规则改写成节符号，加数加上符号节内偏移。
- `..got`：左侧必须是裸符号（系数 1），可为 `extern` 或本文件声明 `global`，普通局部报 `AS256`。ELF32 只接受 32 位非 PC 字段 → `R_386_GOT32`；ELF64 32 位非 PC → `R_X86_64_GOT32`、64 位非 PC → `R_X86_64_GOT64`、PC 相对 32 位 → `R_X86_64_GOTPCREL`（加数 − 4）。
- `..plt`：只接受 PC 相对 32 位字段（`call`/`jmp`、rip-relative 内存）。ELF32 → `R_386_PLT32`，ELF64 → `R_X86_64_PLT32`，加数 = 值 − 4；非 PC 上下文报 `AS256`。
- `..sym`：只接受非 PC 绝对字段，强制重定位打符号本身（不改写节符号）。1/2/4/8 字节字段分别用对应绝对类型；ELF64 的 32 位有符号位移上下文（`[abs]`/`lea`）用 `R_X86_64_32S`；ELF32 的 8 字节字段按 ADR-0048 D4 拒收，报 `AS256`。
- 宽度不足/超出的组合一律报 `AS256`，不退化成「窄字段 + 宽重定位」的坏对象；纯常量左侧被接受且忽略修饰，不产生重定位。
- 与 NASM 的有意偏离：ELF32 `dd sym+4 wrt ..sym` 本实现保留常量 4（NASM 的 REL 字段写 0，会丢常量）；ELF32 `..plt` 的普通局部与 `sym+4` 形式统一按 `AS256` 拒收（NASM 接受并落节符号，登记 gap）。

NASM 方言的 OMF 输出（`-f omf`）下，`SEG sym` 取符号所在段的段落值（TC-312 / ADR-0223 D7、TC-325 / ADR-0230）：

- 可重定位段或未定义外部符号产生段基址重定位：被修正字段写 0，`FIXUPP` 用 `LOC=2`（`M=1`、`FRAME=TARGET`、无 Target Displacement）；本文件定义的目标 `FIXDAT=0x54` 指向 `SEGDEF`，外部符号 `0x56` 指向 `EXTDEF`。链接器把它转成 `LINK_R_SEG16`，MZ 头写重定位表项。
- 16 位字段（`dw`、`mov r16, ...`）总是写 `LOC=2`；32 位节的 4 字节字段（`dd seg sym`、`mov eax, seg sym`）写 `LOC=13`（`M=1`、`P=1`、字段 0），链接器转成 `LINK_R_BASE32`，PE32 平坦模型写 0。
- 组名与 16 位节以外的 4 字节字段、8/64 位字段报 `AS020`。32 位 OMF 下 NASM 3.02 对 4 字节字段仍写 `LOC=2` 并警告零扩展，属已登记的差异。
- 绝对段（`SEGMENT AT`）仍返回段落常量；非 OMF 输出只能对绝对段求值，否则报 `AS282`。
- 只在 `--syntax nasm` 下解析；默认方言与 `masm` 方言的 `SEG` 行为不变。

NASM 方言的 16 位 OMF 输出下，`group <name> <sec>...` 声明段组（TC-313 / ADR-0223 D9）：

- 成员必须是此前已出现的节，节名可带前导点；一个节只能属于一个组，组名不得与符号、节或另一组重名。非 `--syntax nasm` + `-f omf`、成员未知/重复、组重名一律报 `AS284`。
- 组名可作 16 位段值：`mov r16, dgroup` / `dw dgroup` 产生段基址重定位（`FRAME=TARGET`、`FIXDAT=0x55` 指向 `GRPDEF`，字段写 0）；其他上下文（如内存基址）报 `AS282`。
- 组内符号的 16 位偏移以组为 frame（`FRAME=组`、`FIXDAT=0x14`），target 仍是节；组内符号的 `SEG` 与裸组名一样指向组（`0x55`）。
- 组内全局符号的 `PUBDEF` group 字段写组索引；无组仍写 0。

`%pragma`（NASM 手册 5.13）由预处理器处理：`ignore`、`preproc`（`sane_empty_expansion`）与 `limit`（`rep`/`macro-levels`/`include`）三个命名空间有实际效果，其余命名空间与未知子指令静默（ADR-0078 D5）。其中唯一会改产物的是 Mach-O 的格式设施（TC-130 / ADR-0094）：

- `%pragma macho subsections_via_symbols` 在 `-f macho32`/`-f macho64` 下把头 `flags` 置 `MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`），并**关闭跳转短形择优**：所有 `jmp`/`jcc`（前向与后向）一律走近形 `E9 rel32` / `0F 8x rel32`；显式 `short`/`near`、`call` 与 `loop`/`jcxz` 一族不受影响，立即数择优（`add eax, 1` → `83 C0 01`）也不受影响。重复书写幂等。
- 命名空间须与当前格式匹配（`macho` 通吃 macho32/macho64，`macho32` 只在 macho32 下生效）；命名空间与子指令都大小写不敏感。非 macho 格式下静默接受、无效果（跳转仍是短形）。它与 `--syntax` 正交：默认方言里写它同样生效，不写它的源在任何方言下产物零变化。
- 多余实参报 `PP104`；只有命名空间没有子指令时静默（NASM 3.02 在此崩溃）。`%pragma macho no_dead_strip <sym>` 在 3.02 下对任何符号都报 `cannot parse contents after symbol`，本实现静默忽略（登记为 gap）。

**尚未支持（按 NASM 语义报错）**：无。（`db`/`dw` 浮点、对象格式 `global sym:type`、`wrt ..gotpc`、`wrt ..gotoff/..got/..plt/..sym`、`-O`、ELF bind/visibility、Mach-O `private_extern` 与 `%pragma` 的格式设施均已完成，移出本列表。）

覆盖（2026-11-24 TC-126 收口实测）：入库语料 libjpeg-turbo SIMD 的 71 个可独立汇编文件 **71 个全部与 NASM 逐字节相同**；117 条 NASM 写法对照里 NASM 有效 97 条，Tatum **95 条逐字节相同**，余 2 条登记为 `gap:`（嵌套 `struc`、64 位 `es:` 段前缀），无 `diff`。

### 2.4 方言开关 `--syntax=asm86|masm`

`asm86` 是 ADR-0162 为 IBM 5150 BIOS 引入的**冻结子集**：只接受 `SEGMENT AT` 绝对段、`PROC`/`LABEL`/数值 `EQU`/`ORG`/`ASSUME`/`DB`–`DQ`/`END`，强制 16 位并只允许 `-f bin`；白名单外汇编构造按其既有诊断报错（`AS121`/`AS165`/`PA006` 等），不随 masm 扩展。自 ADR-0260 D2 起，`asm86` 与 `masm` 运行**同一套 MASM 文本预处理器**（`MACRO`、`REPT`、`IF`、`INCLUDE`、条件汇编），因此 `-E` 与 `-M` 在两个方言下对称可用；IBM PC 5150 BIOS ROM 回归产物保持逐字节一致。

`masm` 是 ADR-0217 的独立方言，沿用 asm86 的词法、表达式与绝对段语义，首批增加：

| 项 | masm 行为 |
| --- | --- |
| 符号名 | 标签、`EQU`、段名按 ASCII 大小写不敏感（asm86 同样生效）；仅大小写不同的重复定义报 `SY001` |
| 位宽 | `-f bin` 默认 16 位；`.8086`/`.186`/`.286` 切 16 位，`.386`/`.486`/`.586`/`.686` 切 32 位；`bits 16\|32\|64` 作为 Tatum 扩展可用。本批仍只允许 `-f bin`（`CL006`） |
| 声明 | `PUBLIC name[, …]`、`EXTRN/EXTERN name[:type][, …]` 接受、不产生字节 |
| 对齐 | `ALIGN n`（正的 2 的幂）、`EVEN`；bin 下补 `0x00` |
| 列表/标题 | `TITLE`、`SUBTITLE`、`PAGE`、`ECHO`、`NAME` 接受、不产生字节 |
| 块注释 | `COMMENT <分隔符>` 从该行起吞到下一次出现该分隔符 |
| 数据 | `n DUP(?)`、`n DUP(初值列表)`；支持嵌套 `n DUP(m DUP(...))`（TC-329），按「外层重复 × 内层列表」展开 |
| 运算符 | `SEG sym`（仅绝对段，返回段落值）、`TYPE`（数据宽度 1/2/4/8；`NEAR` 代码标签 0xFFFE、`FAR` 0xFFFD）、`LENGTH`（首个初始化器的外层 `DUP` 计数，无 `DUP` 为 1）、`SIZE = TYPE × LENGTH` |
| 位置 | `$` 为当前段内偏移 |
| 结束 | `END [start]` 的 `start` 接受并忽略 |

第二批（ADR-0218）增加简化段模型，只支持 `.MODEL tiny` / `.MODEL small`：

| 项 | masm 行为 |
| --- | --- |
| `.MODEL tiny\|small [, 语言类型]` | 只能出现一次，且必须在任何代码/数据之前；语言类型接受并忽略；`compact`/`medium`/`large`/`huge` 报 `AS282` |
| `.CODE [name]` | `_TEXT`；small 下带 `name` 报 `AS282` |
| `.DATA` | tiny：`_TEXT`；small：`_DATA` |
| `.DATA?` | tiny：`_TEXT`；small：`_BSS`；只允许未初始化数据（`?`/`n DUP(?)`），否则 `AS282` |
| `.CONST` | tiny：`_TEXT`；small：`CONST` |
| `.STACK [n]` | 默认 1024 字节；tiny 只记录大小，small 建 `STACK` 段；都不产生文件字节；负数报 `AS263` |
| `.FARDATA [name]` | small：`FAR_DATA` / `FAR_DATA_<name>`；tiny 报 `AS282`；`.FARDATA?` 未实现，报 `AS282` |

第三批（ADR-0231 B1/B2）增加可重定义等价与匿名标号：

| 项 | masm 行为 |
| --- | --- |
| `name = expr` | 可重定义的数值等价：同一名字可多次赋值，值在该语句处求值（前向引用报 `AS012`）；与 `name EQU expr` 共用常量表，但不要求唯一 |
| `@@:` | 匿名标号，可按源序重复出现任意次 |
| `@F` / `@B` | 分别指向**下一个**/**上一个** `@@`；没有对应标号时报 `AS012`（`undefined symbol '@F'`） |

B1 同时把 MASM 保留伪指令的诊断归口：`OPTION`、`EXTERNDEF`、`INCLUDELIB` 等语句头与孤立的 `ENDM`/`ENDS`/`ENDIF`/`ELSE`/`ELSEIF` 统一报 `AS282`，不再落到通用指令路径报 `AS067` 之类与原因无关的诊断。

第四批（ADR-0231 B3）增加 **MASM 预处理器**：它在预处理层按 MASM 的文本替换语义处理，先于词法/语法分析，因此宏展开后的语句仍走同一套编码路径。

| 项 | masm 行为 |
| --- | --- |
| 宏定义 | `name MACRO [p1[:REQ][:=<默认值]], …` … `ENDM`；`p:VARARG` 只能出现在最后一个形参 |
| 形参代入 | 按**名字**代入（大小写不敏感）；`&` 在与形参相邻时是连接符（`mov &reg&x, v`）；`!` 转义下一个字符；`<>` 内的文本按字面取（其中的逗号不切分实参） |
| `LOCAL` | 宏体内 `LOCAL a, b` 为每次调用生成唯一的 `@@L<序号>_<名>`（`?` 在 tatum 词法里是数字前缀，不能用作局部名） |
| `EXITM` | 立即结束所属宏或重复块 |
| 重复块 | `REPT n` / `REPEAT n`、`IRP var,<a,b>`、`IRPC var,<abc>`、`WHILE expr` … `ENDM`；`WHILE` 每轮重求条件，迭代上限同 `--max-rep` |
| 条件汇编 | `IF`/`IFE`/`IFDEF`/`IFNDEF`/`IFB`/`IFNB`/`IFIDN`/`IFIDNI` 与 `ELSE`、`ELSEIF` 族、`ENDIF`，可任意嵌套 |
| 条件表达式 | 常量表达式：`+ - * / MOD SHL SHR`、关系 `EQ NE LT LE GT GE`（真为 -1）、`NOT AND OR XOR`；字面量支持 `0FFh`/`1010b`/`777o`/`10d` 与 `0x` 前缀 |
| 符号可见性 | `IFDEF` 认本层记录过的 `EQU`/`=`/文本等价与宏定义 |
| 文本等价 | `name EQU <text>`、`name TEXTEQU <text>`、`CATSTR`、`SUBSTR`、`SIZESTR`、`INSTR`；裸实参先展开文本等价，`<>` 内的不展开 |
| 包含 | `INCLUDE file`、`INCLUDE <file>`、`INCLUDE "file"`，搜索顺序与 `%include` 相同 |
| 其他 | `PURGE name[, …]` 删除宏与等价；`.ERR`/`.ERRE`/`.ERRNZ`/`.ERRDEF`/`.ERRNDEF`/`.ERRB`/`.ERRNB`/`.ERRIDN`/`.ERRIDNI`/`.ERR1`/`.ERR2` 按条件报 `AS286` |

MASM 预处理构造的错误归三个码：`AS287`（`MACRO`/`ENDM`/`REPT`/`IF` 的配对、签名与位置）、`AS288`（条件表达式不是常量）、`AS286`（`.ERR` 族触发，消息由源提供）。已知缺口：`%` 展开运算符、`IFDEF` 看不见代码标签（MASM 在汇编趟才认识标签）、`OPTION` 语义与 HLL 项（`.IF`/`.WHILE`/`.REPEAT` 高级语法糖）——后两类仍报 `AS282`，缺口清单登记在 ADR-0231 §4 的复审触发里。

第五批（ADR-0231 B4，逐项落地）扩展类型与结构。已支持**嵌套 `DUP`**（TC-329）：`db 2 DUP(3 DUP(4))` 展开为 6 个 `04`，`db 2 DUP(1, 2 DUP(2))` 展开为 `01 02 02 01 02 02`；计数是布局期常量，`LENGTH`/`SIZE` 仍取最外层计数，层数上限 32（超限报 `AS282`）。

**宽数据伪指令与浮点字面量**（TC-330）：`DF` 6 字节（fword）、`DT` 10、`DO` 16、`DY` 32、`DZ` 64，整数初值按 int64 值写 width 字节，正数高位补 0、负数高位补 0xFF（二补码符号扩展，`DT -1` → `FF`×10）。`DD`/`DQ` 接受浮点字面量并按其 IEEE 单/双精度位模式小端写出（`DD 1.5` → `00 00 C0 3F`、`DQ 1.5` → `00 00 00 00 00 00 F8 3F`）；`DT`/`DO` 接受浮点字面量按 x87 80 位 / 128 位位模式写出（`DT 1.5` → `00 00 00 00 00 00 00 C0 FF 3F`）。`DB`/`DW`/`DF`/`DY`/`DZ` 无对应浮点格式，浮点字面量仍按整数表达式报 `AS011`。

**结构与类型**（TC-331）：`name STRUCT [字段…] name ENDS` 按字段顺序布局，`STRUC` 是 `STRUCT` 的同义；`UNION` 字段同偏移、尺寸取最大；`RECORD`（`name RECORD f:w[=init], …`）从最高位起打包，总位宽 ≤ 32 时尺寸取 1/2/4；`TYPEDEF`（`PTR BYTE/WORD/DWORD/FWORD/QWORD/TBYTE`、`NEAR`/`FAR` 或别名指向既有类型名）。实例化 `p Point <初值…>` 按字段布局写字节；字段名记 `type.field` 偏移常量，`var.field` 按变量名关联的类型取字段偏移加变量地址。新增一元运算符 `MASK`/`WIDTH`（仅 RECORD 字段）。

**公共变量**（TC-332）：`COMM [[NEAR|FAR]] [langtype] label:type[:count][, …]` 保留未初始化空间；`type` 为内建标量或结构/`TYPEDEF` 名，`count` 为常量表达式（缺省 1）。`NEAR` 是缺省距离，语言类型前缀（`C`/`BASIC`/`FORTRAN`/`PASCAL`/`SYSCALL`/`STDCALL`）接受并忽略，`FAR` 仍报 `AS282`。tiny 模型落入 `_TEXT`（未初始化字节按 `0x00` 写出），small 模型落入 `_BSS`（不进文件字节）；`TYPE`/`LENGTH`/`SIZE` 与结构成员访问 `p.field` 可用。

`-f bin` 的布局是确定的：段序固定 `_TEXT → _DATA → CONST → _BSS →STACK → FAR_DATA*`，同角色按出现序；每段从 16 字节边界开始、基址从 0 递增（`base = align16(cursor)`）。简化段都按绝对段处理，符号值仍是段内偏移，
`SEG` 返回段落基址。不自动插入 PSP/EXE 头，也不自动 `ORG 100h`；tiny 的 COM 前缀由用户显式 `ORG` 决定。`.DATA?`/`.STACK` 不产生初始化字节，文件中的空洞按 `--rom-fill` 填充（默认 `0x00`）。简化段与显式 `SEGMENT AT` 互斥。

基址分配后写入数值 `EQU`（第二趟编码前可见）：`@code` = `_TEXT` 段落值；`@data` = `DGROUP` = tiny 的 `_TEXT` / small 的 `_DATA` 段落值；`@stack` = tiny 的 `_TEXT` / small 的 `STACK` 段落值；`@CodeSize` = `@DataSize` = 0。`ASSUME` 仍按 ADR-0217 忽略，用户需自行装载 `DS`。

白名单外（`PROC` 形参/`LOCAL`/`USES`/`INVOKE`、
非 `AT` 的 `SEGMENT`、`GROUP`/`DGROUP` 伪指令、
far 模型与对象格式）统一报 `AS282`，带源位置。
`--compat=asm86|asm86-v2` 与
`--rom-size/--rom-fill/--rom-checksum` 对 `masm` 同样可用。

