---
title: 汇编——指令、操作数、前缀、输出格式
doc_id: LEARN-ASSEMBLY
version: 0.1
status: Draft
owner: funnyddq
last_reviewed: 2026-12-22
category: guide
source_of_truth: false
---

# 4. 汇编——指令、操作数、格式

> 目标：从助记符走到精确字节，掌控每一种寻址模式与前缀，并选择正确的输出格式。这一层把规范化语句转成机器码。

## 4.0 汇编处在什么位置

`tatum` 的流水线是 `preproc`（文本）→ `lang`（语句 + `#` 宏）→ 汇编器（编码）。到模块 4 你已知道如何喂给它；本模块讲的是汇编器所做的编码决策，以及如何驾驭它们。

## 4.1 操作数与寻址

三种操作数类别是寄存器、立即数与内存。内存操作数支持基址/变址/比例/位移：

```asm
bits 64
mov rax, [rbx + rcx*4 + 8]   ; 基址 rbx、变址 rcx、比例 4、位移 8
```

```text
48 8B 44 8B 08                ; REX.W + mov r64, r/m64 带 SIB（比例 4）
```

用 `-l -` 确认任何编码决策，无需十六进制转储：

```bash
printf 'bits 64\nmov rax, [rbx + rcx*4 + 8]\n' | tatum --no-config -f bin -l - -o /dev/null -
```

## 4.2 数据与空间指令

```asm
section .data
b: db 1, 2, 3                 ; 字节
w: dw 0x1234                  ; 字
d: dd 0x12345678              ; 双字
q: dq 0x1122334455667788      ; 四字
z: resb 4                     ; 保留 4 个零字节
t: times 5 db 0xAA            ; 重复 5 次
```

```text
01 02 03 | 34 12 | 78 56 34 12 | 88 77 66 55 44 33 22 11 | 00 00 00 00 | AA AA AA AA AA
```

一切都是小端；`times n <op>` 重复一个数据或空间操作；`resb`/`resw`/`resd`/`resq` 保留未初始化空间（在扁平输出中填零）。

## 4.3 前缀：LOCK 与 REP

```asm
bits 64
lock add dword [rax], 1        ; F0 83 00 01
rep movsb                      ; F3 A4
```

`lock` 为内存操作数上的读-改-写锁住总线；`rep`/`repe`/`repne` 重复其后的串指令（这里是 `movsb`）。这些是遗留前缀——操作码前的一个字节。

## 4.4 SIMD：VEX 与 EVEX

```asm
bits 64
vaddps ymm0, ymm1, ymm2              ; C5 F4 58 C2  (VEX)
vaddps zmm0 {k1} {z}, zmm1, zmm2     ; 62 F1 74 C9 58 C2  (EVEX)
```

VEX（2–3 字节）编码 AVX 256 位操作；EVEX（4 字节）加入 512 位 ZMM、掩码寄存器 `{k1}` 与清零 `{z}`。汇编器自动选择编码；你只需挑选寄存器宽度与掩码语法。

## 4.5 立即数与 `strict`

`add rax, 5` 选择*最短*编码——一个符号扩展的 imm8（`48 83 C0 05`）。要强制完整宽度，把 `strict byte|word|dword|qword` 放在**立即数之前**：

```asm
bits 64
add rax, 5                ; 48 83 C0 05          (imm8 符号扩展)
add rax, strict dword 5   ; 48 05 05 00 00 00    (imm32)
```

`strict` 只允许出现在立即数上，且只在存在匹配宽度形式的位置。

## 4.6 RIP 相对与绝对内存

在 `bits 64` 下，tatum 方言的默认内存模型使用显式 `[rel …]`/`[abs …]`：

```asm
bits 64
mov rax, [rel myvar]        ; 48 8B 05 <disp32>   RIP 相对
mov rbx, [abs 0x4000]       ; 48 8B 1C 25 00 40 00 00   经 SIB 的绝对寻址
myvar: dq 0
```

`[rel expr]` 请求 RIP 相对（PC 相对）寻址；`[abs expr]` 请求显式绝对 `disp32`。NASM 方言还支持 `default rel` 让所有裸内存引用都成为 RIP 相对。

## 4.7 `bits` 与 16/32/64 宽度

```asm
bits 32
mov eax, 1
int 0x80
```

```text
B8 01 00 00 00 CD 80
```

`bits` 可在文件中间切换；每条指令按其生效时的宽度编码。`cpu`（例如 `cpu 8086`、`cpu '386'`、`cpu x86-64`、`cpu all`）门控允许的指令集。

## 4.8 输出格式

`-f` 在八种格式间选择（见模块 1 §1.3）。重要的实用规则：

- `bin`（默认）是扁平映像——用于引导扇区、ROM 与本课程字节级示例。
- `elf64`/`win64`/`macho64` 产出*可链接的可重定位目标*（`ET_REL`、COFF AMD64、Mach-O x86-64），并要求 `bits 64`。
- `elf32`/`win32`/`macho32` 是 32 位对应物，要求 `bits 32`。
- `omf` 产出 OMF 目标，接受 `bits 16` 或 `bits 32`。

```bash
printf 'bits 64\nmov eax, 60\n' | tatum --no-config -f elf64 - -o out.o   # 可重定位目标
```

加 `-g` 产出调试信息（elf/macho 为 DWARF，win 为 CodeView）。

## 4.9 用 `--syntax` 切换方言

`--syntax <tatum|nasm|asm86|masm>` 切换词法/语法方言（默认 `tatum`）。实用差异：

| 方言 | 增加的内容 |
| --- | --- |
| `tatum` | 原生语法：常量用 `#const`，显式 `[rel …]`/`[abs …]` |
| `nasm` | NASM 3.02 词法外加 `equ`、`section align=`、裸内存宽度、`default rel` |
| `asm86`/`masm` | Intel ASM86/MASM 子集，`ptr` 式宽度（`qword ptr [rbx]`） |

```bash
printf 'COUNT equ 3\ndb COUNT\n' | tatum --no-config --syntax nasm -f bin - -o c.bin
printf 'bits 64\nmov rax, qword ptr [rbx]\n' | tatum --no-config --syntax masm -f bin - -o p.bin
```

注意：即使在 `nasm` 方言中，NASM 关键字 `end`/`dup`/`offset`/`short`/`near` 也**不存在**；`equ` 是 NASM 方言的常量拼写（在默认方言中用 `#const`）。`asm86`/`masm` 增加 `--compat none|asm86|asm86-v2` 与用于扁平 ROM 映像的 ROM 选项 `--rom-size`/`--rom-fill`/`--rom-checksum`。

## 4.10 实验

1. 在有与没有 `strict dword` 的情况下汇编 `add rax, 5`，比较字节数。
2. 产出 `mov rax, [rbx+rcx*8]`，对照 Intel 编码表手工解码 SIB 字节。
3. 取 §4.2 的数据块，重新以 `-f elf64` 产出，然后用 `tatum-link` 检查该节（模块 5）。
4. 用 `times`/`resb` 与 `0xAA55` 结尾构建一个 512 字节扁平二进制（经典引导扇区形状）。
5. 对同一内存加载在 `tatum` 与 `masm` 间切换 `--syntax`，确认字节一致。

权威细节：[`guide-user-manual.md`](../guide-user-manual.md) §5–§8 与 [`keywords.md`](../keywords.md)。

下一篇：[05-toolchain.md](05-toolchain.md) —— `tatum-dbg`、`tatum-link`、`tatum-ar`。