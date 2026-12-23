---
title: 基础——工具、方言、格式、第一批字节
doc_id: LEARN-FOUNDATIONS
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-23
category: guide
source_of_truth: false
---

# 1. 基础

> 目标：能够回答「我用哪个工具、哪种方言、哪种格式」，并把一条单指令程序汇编到字节级。所有命令都对照 [`operations.md`](../operations.md) §2 构建的发布版二进制运行。

## 1.1 四个工具

tatum 不是一个程序，而是四个，各司其职：

| 工具 | 职责 | 使用时机 |
| --- | --- | --- |
| `tatum` | 汇编器：源码 → 目标/裸映像 | 编译完整源文件（或读取 stdin） |
| `tatum-dbg` | 交互式汇编前端：汇编/转储/反汇编/**执行**一个会话 | 探查某条指令的字节，或单步执行一段 16/32/64 位整数例程 |
| `tatum-link` | 链接器：目标 → 可执行/扁平映像 | 合并目标文件、解析符号、产出可运行文件 |
| `tatum-ar` | 归档工具：创建/列出/提取目标库 | 把目标打包成 `.lib`/`.a` 静态库 |

本课程其余内容不过是把这四个工具用好而已。

## 1.2 四种方言

`tatum` 有四种由 `--syntax` 选择的*方言*；每种方言绑定一个宏/展开阶段（ADR-0260；默认是 `tatum`）：

| `--syntax` | 接受的内容 | 宏/展开阶段 |
| --- | --- | --- |
| `tatum` | `#` 原生元语句加上已展开的汇编 | 执行器中的卫生 `#` 指令 |
| `nasm` | 带 `%` 指令的 NASM 兼容汇编 | `%` 文本预处理器，随后内存中汇编 |
| `masm` | 带 `MACRO`/`REPT`/`IF` 的 MASM 兼容方言 | MASM 文本预处理器，随后内存中汇编 |
| `asm86` | 冻结的 ASM86/PCBIOS 子集（`SEGMENT AT`、`PROC`、…） | MASM 文本预处理器，随后内存中汇编 |

要牢记的心智模型：**`%` 宏与 `#` 宏是两套相互独立的系统，`--syntax` 决定你得到哪一套。** `tatum` 是自带结构化 `#` 宏语言的汇编器；`nasm` 是在同一条命令里把 `%` 文本宏展开器与汇编器串联（或单独 `-E`）；`masm`/`asm86` 使用 MASM 文本预处理器。被移除的前端标志（`--frontend`、`-a`、`--assemble`）会报告 `CL011`（退出码 2）。

- `-E` 在方言的宏阶段之后停止，并打印展开后的文本——这是你学习任一套宏系统的最佳工具，在模块 2 与 3 中会大量使用。
- `--no-preprocess` 直接汇编已展开的文本（`nasm`/`masm`/`asm86`）。
- `--emit-asm`（汇编模式下）把语句 IR 转储为规范化汇编而非汇编——用来查看 `tatum` 生成了什么很有用。

## 1.3 输出格式

`-f` / `--format` 选择输出。共有八种：

| 格式 | 产物 | 所需位宽 |
| --- | --- | --- |
| `bin` | 扁平裸映像（默认） | 任意 |
| `elf64` | ELF64 `ET_REL` 目标 | 64 |
| `win64` | COFF AMD64 目标 | 64 |
| `macho64` | Mach-O x86-64 目标 | 64 |
| `elf32` | ELF32 i386 目标 | 32 |
| `win32` | COFF i386 目标 | 32 |
| `macho32` | Mach-O i386 目标 | 32 |
| `omf` | OMF 目标 | 16 或 32 |

不带 `-o` 时，输出命名为当前目录下的 `<input-stem><ext>`——`bin` 对应 `.bin`，elf/macho 对应 `.o`，win 对应 `.obj`。从标准输入读取（`-`）**必须**显式给出 `-o`（`-E` 除外，它写往 stdout）。

## 1.4 你的第一个程序

汇编一条指令并查看其字节：

```asm
bits 64
mov eax, 60
```

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f bin - -o first.bin
```

`mov eax, 60` 汇编为 `B8 3C 00 00 00`——操作码 `B8`（`mov r32, imm32`），然后是作为小端 32 位立即数的 `60`。`first.bin` 是 5 字节。

注意 `tatum` 的默认代码宽度是 **`bits 64`**（不像 `tatum-dbg`，它默认 `bits 16`）。观察当你在 `bits 64` 下请求 16 位操作数时出现的 `66h` 操作数大小前缀：

```asm
bits 64
mov ax, 0x1234
```

这会产出 `66 B8 34 12`。若不想要前缀，先切换到 `bits 16`。

## 1.5 读取 stdin、文件与 `-o`

```bash
# 从文件读取，使用默认输出名
printf 'bits 64\nmov eax, 60\n' > first.asm
tatum --no-config -f bin first.asm        # 写 first.bin

# 显式 -o
tatum --no-config -f bin -o out.bin first.asm

# stdin（需要 -o）
printf 'bits 64\nret\n' | tatum --no-config -f bin - -o ret.bin
```

## 1.6 列表

`-l` 写一份源码列表（地址与字节并排于源码旁）。`-l -` 打印到 stdout：

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f bin -l - -o /dev/null -
```

```text
    1  00000000                           bits 64
; section .text
    2  00000000  B8 3C 00 00 00           mov eax, 60

; symbols (0)
; xref (0)
```

列表是你逐行查看汇编器决定的方式，无需十六进制转储。

## 1.7 `bits`、`org`、`section`、`cpu`

这些状态指令设置代码宽度、起始地址、当前节与 CPU 限制（它们都不产出字节）：

```asm
bits 32          ; 后续指令按 32 位宽度编码
org 0x100        ; 设置基起始地址（扁平 bin 与 $ 使用）
section .text    ; 把以下内容放入 .text
section .data    ; 一个可写数据节
cpu 8086         ; 限制为 8086 指令；cpu all 解除限制
```

- `bits` 可在一个文件中多次切换；每条语句按其生效时的宽度编码。
- `org` 设置起始基址；`$`（当前位置）为 `org + 节偏移 + 节内偏移`。
- `section` 命名一个节并可携带属性，例如 `section .data (progbits, write, align=16)`。
- `cpu` 门控指令集（`cpu '386'`、`cpu x86-64`、`cpu all`）；超出限制的指令会报错。

权威细节：[`syntax-v0.1.md`](../syntax-v0.1.md) §9.3 与 [`guide-user-manual.md`](../guide-user-manual.md) §2/§4。

## 1.8 实验

1. 在 `bits 64`、`bits 32`、`bits 16` 下汇编 `mov eax, 60`（加上 `bits 16` 并改用 `mov ax, 60`）。比较字节长度以及是否出现 `66h`。
2. 用 `-l -` 确认在加上 `org 0x100` 后地址列随之移动。
3. 运行 `tatum --help` 与 `tatum-dbg --version`，识别每个工具的默认值（bits、org）。
4. 对一个 16 位程序试 `-f elf64`，阅读告诉你需要 bits 64 的诊断。

下一篇：[02-lang-macros.md](02-lang-macros.md) —— `#` 指令宏系统。