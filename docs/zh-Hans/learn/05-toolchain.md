---
title: 工具链——tatum-dbg、tatum-link、tatum-ar
doc_id: LEARN-TOOLCHAIN
version: 0.2
status: Draft
owner: funnyddq
last_reviewed: 2026-12-30
category: guide
source_of_truth: false
---

# 5. 工具链：`tatum-dbg`、`tatum-link`、`tatum-ar`

> 目标：闭合闭环——交互式探查指令、把目标变成可执行文件、管理目标归档。到这里四个工具不再各自为战，而是组成一条工作流。

## 5.1 `tatum-dbg`——交互式汇编与离线执行

`tatum-dbg` 是交互式前端：进入汇编模式，逐行输入语句，每行立即回显 `地址 字节 源码`。它还运行一个**离线解释执行引擎**（ADR-0112），覆盖 16/32/64 位整数子集。

启动（默认 `bits 16`、`org 0x100`，DOS DEBUG 风格）：

```sh
tatum-dbg               # bits 16, org 0x100
tatum-dbg -b 64         # 64 位
tatum-dbg -b 32 --org 0x400
```

命令在提示符处输入**或通过管道输入**以用于脚本。一个管道会话长这样：

```sh
printf 'a\nmov ax, 0x1234\nint 0x21\n\nd 100 4\nu 100 2\nq\n' | tatum-dbg
```

```text
tatum-dbg 0.1.0 (bits 16, org 0x100)
0100  B8 34 12                 mov ax, 0x1234
0103  CD 21                    int 0x21
0100  B8 34 12 CD                                      .4..
0100  B8 34 12                 mov ax, 0x1234
0103  CD 21                    int 0x21
```

核心命令：

| 命令 | 含义 |
| --- | --- |
| `A` | 进入汇编模式（空行返回命令模式） |
| `D [addr [len]]` | 十六进制转储（每行 16 字节 + ASCII） |
| `U [addr [n]]` | 反汇编 |
| `W [file]` | 写扁平映像（默认 `tatum-dbg.bin`） |
| `O [addr]` / `B [16\|32\|64]` | 设置/回显起始地址 / 位宽 |
| `R [reg[=val]]` | 显示或读/写一个寄存器 |
| `T [n]` | 单步执行 1–1000 条指令，打印执行的指令 + 寄存器摘要 |
| `G [addr [bp...]]` | 运行直到 `HLT` 或断点 |
| `E addr byte...` | 写执行内存 |
| `P` / `C` / `M` | 持久断点 / 条件断点 / 写监视点 |
| `F [flag[=0\|1]]` | 列出或置位/清除 9 个标志 |
| `Q` / `?` | 退出 / 命令表 |

执行是一个*离线*解释器——没有真实 CPU、没有 OS 调用。16 位整数子集是完整的；32/64 位加入 REX.W、R8–R15、SIB/disp32 与宽度正确的栈。向量、系统 I/O 与 JIT 不在授权范围内（它们报告 `DB012`）。

```sh
printf 'a\nmov ax, 0x1234\n\nr ax=1234\nt\nq\n' | tatum-dbg
```

```text
AX=1234
0100  B8 34 12                 mov ax, 0x1234
AX=1234 BX=0000 CX=0000 DX=0000 SP=FFFE BP=0000 SI=0000 DI=0000 IP=0103 FLAGS=0000
```

失败的汇编行会被**回滚**（会话保留最后的好状态）；跨行前向引用不可用（与 DOS DEBUG 相同）。权威细节：[`tatum-dbg.md`](../reference/tatum-dbg.md)。

## 5.2 `tatum-link`——把目标变成可执行文件

`tatum-link` 读取 `tatum -f` 产出的可重定位目标，产出可执行文件或扁平映像。用法：

```text
tatum-link [options] object...
  -o <file>          输出可执行文件
  -e <symbol>        入口符号
  -l <name>          库（DLL / 共享对象 / 静态 .lib，可重复）
  -L <dir>           库搜索目录
  --subsystem <name> console（默认）、windows 或 efi_*（仅 PE）
  --image-base <addr>  基地址（按格式有默认值）
  --lma-base <addr>    ELF 物理加载地址
  --dynamic-linker <path>
  --oformat <fmt>    输出格式；'binary' = 扁平裸映像
  --section-first <name>  把该节放在最前（仅 binary 输出）
  -g, --emit-symtab  产出 .symtab/.strtab（静态 64 位 ELF）
```

端到端——汇编一个 ELF64 目标，然后把它链接成可执行文件：

```asm
; prog.asm
bits 64
global _start
section .text
_start:
  mov eax, 60
  mov edi, 42
  syscall
```

```sh
tatum --no-config -f elf64 prog.asm -o prog.o   # 可重定位目标
tatum-link -o prog -e _start prog.o             # ELF64 可执行文件
```

链接器是交叉链接器：在任何宿主上都能产出 PE32+/PE32、ELF64/ELF32、Mach-O 64/32 与 OMF（MZ EXE/`.COM`/PE32）。在 PE 上用 `-l kernel32` 导入系统 API，用 `--oformat binary` 得到扁平映像，用 `--section-first` 控制布局。权威细节：[`design-linker.md`](../design-linker.md)。

## 5.3 `tatum-ar`——目标归档

`tatum-ar` 产出 16/32 位 OMF 成员的 Microsoft Library 归档（`!<arch>`），也接受 ELF64 `ET_REL` 成员（每个归档一种风格）。四个子命令：

```text
tatum-ar r <archive> <object>...     不存在则创建，存在则合并
tatum-ar d <archive> <member>...     删除具名成员
tatum-ar t <archive>                 列出成员，每行一个
tatum-ar x <archive> [member...]     提取到当前目录
```

```sh
tatum-ar r libtest.a prog.o   # 创建/合并
tatum-ar t libtest.a          # prog.o
tatum-ar x libtest.a          # 提取 prog.o
tatum-ar d libtest.a prog.o   # 移除 prog.o
```

`r` 幂等合并（同名成员原位替换）；`d` 精确匹配名称；归档缺失报告 `AR004`。

## 5.4 完整流水线

把四个工具合到一起完成一次构建：

```sh
# 1. 编写并探查代码
printf 'a\nmov ax, 0x1234\n\nq\n' | tatum-dbg      # 检查字节

# 2. 汇编目标
tatum --no-config -f elf64 prog.asm -o prog.o

# 3. 打包成库（可选）
tatum-ar r libhexminds.a prog.o

# 4. 链接最终可执行文件
tatum-link -o prog -e _start prog.o
```

## 5.5 实验

1. 在 `tatum-dbg` 里用 `T` 单步执行你用 `A` 汇编的一个循环，观察 `IP` 前进；设 `P` 断点并 `G` 到断点。
2. 用 `E` 补丁内存中的一个字节，再用 `D` 确认改动（记住 `E` 写的是执行内存，不是汇编映像）。
3. 把同一源码汇编为 `-f elf64` 与 `-f win64`，各自链接；用十六进制转储比较输出头。
4. 用两个目标创建归档，`t` 列出、`x` 提取、`d` 删除一个、再 `t`。
5. 用 `--oformat binary` 与 `--section-first` 链接，从多节对象产出扁平映像。

权威细节：[`operations.md`](../operations.md)、[`tatum-dbg.md`](../reference/tatum-dbg.md)、[`design-linker.md`](../design-linker.md)。

至此学习路径完成。返回[学习中心](README.md)查看完整课程地图。