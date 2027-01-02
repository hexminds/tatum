---
title: Tatum 用户手册
doc_id: GUIDE-USER
version: 0.64
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
category: guide
source_of_truth: false
---

# Tatum 用户手册

> **性质**：面向使用者的功能说明与示例集，不是规范。语法细节的权威出处是 [`syntax-v0.1.md`](./syntax-v0.1.md)，宏语义是 [`macro-system.md`](./macro-system.md)，`%` 文本预处理器的关键字是[`keywords.md`](./keywords.md)。本手册与它们冲突时以规范为准，并应报告冲突而不是自行统一。
>
> **示例约定**：手册中每个示例都可用本仓的工具链原样复现。代码块的「产物」一律指 `-f bin` 下的输出字节（十六进制、大写、空格分隔），除非显式写了 `-f elf64` / `-f win64` /`-f macho64` / `-f elf32` / `-f win32` / `-f macho32` / `-f omf` 或 `--emit-asm`。所有示例由 `tools/um/um_check.py`（开发期脚本，不进 CTest）批量跑过，输出的字节与诊断与文中一致。
>
> **版本对应**：Tatum 0.1.0，`insns.dat` 3094 行（含注释）/ 2465 个形式 / 1205 个助记符（2026-11-27）。

## 怎么读这本书

| 你是 | 从哪读起 |
| --- | --- |
| 第一次用 | 第 1 章 → 第 2 章 → 第 3 章，然后照着第 5、6 章的示例改 |
| 要写实模式程序 | 第 5 章（`org`/`section`/`bits`）+ 第 6.6–6.7 节（段超越、远指针） |
| 要写宏/生成代码 | 第 4 章全章，尤其 4.5（参数类别）与 4.6（`#local`） |
| 要产目标文件 | 第 5.7、5.10 节与第 8.2 节；调试信息见第 8.3 节 |
| 从 NASM 迁过来 | 第 9.3 节的差异速查表 |
| 查关键字 | 附录 A（元语句、伪指令、修饰符、preproc 指令全表） |

---

# 第 1 章 概览

## 1.1 Tatum 是什么

Tatum 是一个单二进制汇编工具，有**四个方言，各自绑定一个宏阶段**（ADR-0260）：

| `--syntax` | 默认？ | 宏/展开阶段 | 输入语言 | 典型用途 |
| --- | --- | --- | --- | --- |
| `tatum` | 是 | 执行器内展开 `#` 原生元语句 | 本手册描述的自有语言 | 原生 tatum 源 |
| `nasm` | 否 | `%` 文本预处理器，随后内存中汇编 | NASM 兼容方言（[`design-frontends.md`](design-frontends.md) §2.3、ADR-0074） | NASM 风格 `%macro` 源 |
| `masm` | 否 | MASM 文本预处理器，随后内存中汇编 | 基础 MASM 兼容方言（[`design-frontends.md`](design-frontends.md) §2.4、ADR-0217） | MASM 风格 `MACRO`/`REPT`/`IF` 源 |
| `asm86` | 否 | MASM 文本预处理器，随后内存中汇编（与 `masm` 同一宏阶段） | ASM86/PCBIOS 冻结子集（ADR-0162） | PC BIOS 源 |

每个方言只有一个展开阶段，由 `--syntax` 选择；没有单独的前端选项（`--frontend`、`-a`、`--assemble` 已移除）。`-E/--preprocess` 停在方言的宏阶段并输出展开文本；`--no-preprocess` 直接汇编已展开输入（仅限文本预处理方言）。方言不能混用：`--syntax=nasm` 下写 `#macro` 报词法错误（`LX004`），`--syntax=tatum` 下写 `%define` 报 `AS165`（消息指向 `#` 指令或 `--syntax=nasm`）。

| 特性 | 原生 `tatum` | `nasm` | `masm` / `asm86` |
| --- | --- | --- | --- |
| 宏定义 | `#macro NAME(p) { ... }` | `%macro NAME 1` … `%endmacro` | `NAME MACRO p` … `ENDM` |
| 调用 | `NAME(expr)` | `NAME arg` | `NAME arg` |
| 参数 | 具名，支持默认值与可变参数 | 位置参数 `%1`、`%2`、… | 具名，`:REQ`、`:=default`、`:VARARG` |
| 条件 | `#if (...) { }` / `#elseif` / `#else` | `%if` / `%elif` / `%else` / `%endif` | `IF` / `ELSE` / `ENDIF` |
| 重复 | `#repeat (n) { }`、`#while`、`#for` | `%rep` / `%endrep` | `REPT n` / `ENDM`、`WHILE` |
| 局部标签 | `#local a, b` | `%%label` / `%local` | `LOCAL a, b` |
| 文本替换 | `#const` / `#var` / `#expr` | `%define`、`%assign`、`%xdefine` | `EQU`、`TEXTEQU`、`CATSTR` |

```bash
tatum boot.asm                     # 默认：汇编，产物 boot.bin（无 -o 时按输入名派生）
tatum -f elf64 boot.asm            # 同上，产物 boot.o
tatum --syntax=nasm boot.asm       # NASM 风格 %macro 源：展开后汇编
tatum -E pre.txt -o out.txt        # 只做宏展开，展开文本写 out.txt
tatum -E pre.txt                   # 只做宏展开，展开文本进 stdout
tatum --syntax=nasm -E pre.txt     # 只做 % 预处理展开
tatum --syntax=nasm --no-preprocess pre.pp -o out.bin   # 汇编已展开文本
```

## 1.2 第一个程序

```asm
db "Hi"
```

产物：`48 69`。
`db` 把一个双引号字符串按解码后的字节原样写出，不追加 NUL。

把默认输出宽度改成 64 位指令，
再加一条指令：

```asm
        mov eax, 1
        ret
```

产物：`B8 01 00 00 00 C3`。

## 1.3 一个完整的 16 位引导扇区

下面这段是实模式引导扇区的骨架：定位到 `0x7C00`、
切 16 位、限定 CPU、打印一行字、以 `0xAA55` 结尾。

```asm
bits 16
cpu 8086
org 0x7C00

start:
        mov ax, cs
        mov ds, ax
        mov si, msg
.next:
        lodsb
        test al, al
        jz .done
        mov ah, 0x0E
        int 0x10
        jmp .next
.done:
        jmp .done

msg:    db "tatum", 0
        resb 484
        dw 0xAA55
```

产物 512 字节，前 20 字节是
`8C C8 8E D8 BE 14 7C AC 84 C0 74 06 B4 0E CD 10 EB F5 EB FE`，
随后是 `74 61 74 75 6D 00`（`"tatum"`），末尾 `55 AA`。

三条要点，后面各章会展开：

- `org` 必须是**第一条汇编语句**，
  给全文件一个基址（这里 `0x7C00`）；
  符号值 = `org 基址 + 段在输出中的偏移 + 段内偏移`。
- `.next` / `.done` 是**局部标签**，
  完整名是 `start.next` / `start.done`，归属最近一个普通标签。
- 补到 512 字节只能用 `resb` 手算常量：
  **`resb` 的计数不接受 `$`**（见 5.4 节）。
  上面 484 = 512 − 26（20 字节代码 + 6 字节字符串）− 2（签名）。

## 1.4 设计取向：明确优先于隐式

Tatum 在几处刻意比 NASM 严格，
理解这条能少踩很多坑：

| 场景 | NASM | Tatum |
| --- | --- | --- |
| 内存操作数宽度无法推导 | 猜 32/64 位 | 报 `operand size required`，要求写 `byte`/`word`/`dword`/`qword` |
| 段超越写法 | `cs:[bx]` 与 `es mov ax,[bx]` 都收 | 默认方言只收方括号外的 `es:[bx]`；`--syntax=nasm` 也收 `[es:bx]` |
| 隐含内存访问的段前缀 | 当成裸字节前缀，可以独占一行 | 只有语句首词一种写法，不跨行 |
| `loop` 目标超出 rel8 | 静默截断位移 | 报 `branch target out of range` |
| 长条件分支（8086/286） | 展开成 `短跳 + jmp rel16` | 同法展开成 `75 03 E9 <rel16>`（TC-010 / ADR-0012 D2/D3） |

---

# 第 2 章 命令行

## 2.1 调用形式

```text
tatum [options] <input>
```

`<input>` 为 `-` 时从标准输入读。
短选项可合并（`-hV`），可紧贴取值（`-Ifoo`、
`-DFOO=1`）；长选项支持 `--name=value` 与无歧义前缀缩写。
`--` 之后的参数不再当选项解析。

退出码：`0` 成功；`1` 有诊断（语法错误、值域错误、
I/O 错误等）；`2` 致命（命令行用法错误或内存分配失败）；
`77` 保留给测试脚本的 SKIP（不是 Tatum 自己产生的）。

诊断行带稳定错误码，形如 `文件:行:列: error[AS014]: 消息`。
码是必需契约（ADR-0056 D9），不存在无码形态。
用法错误没有源文件位置，输出 `tatum: error[CL005]: 消息`。
码表见
[`diagnostics.md`](./diagnostics.md)。

## 2.2 选项全表

**输出与格式**

| 选项 | 说明 | 缺省 |
| --- | --- | --- |
| `-o, --output <file>` | 输出文件；`-` 为标准输出 | 标准输出 |
| `-f, --format <bin\|elf64\|win64\|macho64\|elf32\|win32\|macho32\|omf>` | 汇编模式的输出格式 | `bin` |
| `-g, --debug-info` | 对象格式写调试信息：ELF 用 DWARF 3、Mach-O 用 DWARF 2、win 用 CodeView 8（ADR-0099/0101）；`bin` 报 `CL006` | 关 |
| `-O<n>` | 编码择优档位（ADR-0213）：`-O0`/`-O1`/`-O2`+ 三档，后两档以上与不带 `-O` 相同；非法取值报 `CL022`；只有短选项写法 | 全择优（`-O2`+ 档） |
| `-l, --list <file>` | 写清单（listing）；`-` 为标准输出 | 不写 |
| `-E, --preprocess` | 停在方言的宏/展开阶段并输出展开文本（`tatum` 下为无 `#` 指令的纯汇编文本） | 关 |
| `--no-preprocess` | 直接汇编已展开文本（`nasm`/`masm`/`asm86`；`tatum` 下报 `CL007`，与 `-E`/`-M` 组合报 `CL006`） | 关 |
| `--emit-asm` | 只转储规范化语句 IR 文本，不产二进制 | 关 |
| `--dump-tokens` | 只转储词法记号流 | 关 |
| `-M, --dependencies` | 输出 Make 依赖规则而非产物 | 关 |
| `--line-markers` | 文本预处理方言的 `-E` 输出行前加 `%line` 标记 | 关 |
| `--color <auto\|always\|never>` | 诊断与 `--disasm` 行的配色模式；数据类输出永不着色（ADR-0103） | `auto`（按流判定，管道恒为纯文本） |
| `--theme <file>` | 读配色主题；独立于 `tatum.jsonc`，与 `tatum-dbg` 共用格式 | `./tatum-theme.jsonc`（存在时） |
| `--no-theme` | 不读默认主题文件 | — |
| `--show-colors` | 打印生效配色（JSONC，可当配置模板）并退出 | — |

**方言与输入**

| 选项 | 说明 | 缺省 |
| --- | --- | --- |
| `-I, --include <dir>` | 追加包含搜索目录（`nasm` 的 `%include`、`masm`/`asm86` 的 `INCLUDE`、`tatum` 的 `#include`/`#import`；可重复） | 无 |
| `-D, --define <name[=v]>` | `nasm` 文本预处理器预定义宏；原生 `tatum` 绑定顶层 `#const`（可重复，默认值 `1`） | 无 |
| `-p, --prefix <char>` | `%` 文本预处理器（`--syntax=nasm`）的指令前缀字符；对 `tatum` 无效 | `%` |
| `--config <file>` | 载入配置文件 | `./tatum.jsonc` |
| `--no-config` | 不载入默认配置文件 | — |
| `--show-config <default\|actual>` | 打印内置默认或生效配置（JSON） | — |
| `--syntax <tatum\|nasm\|asm86\|masm>` | 汇编语言方言及其宏/展开阶段（ADR-0260）：`nasm` 为 NASM 兼容方言（[`design-frontends.md`](design-frontends.md) §2.3、ADR-0074），`asm86` 为带 MASM 文本预处理器的 ASM86/PCBIOS 冻结子集（ADR-0162），`masm` 为带 MASM 文本预处理器的基础 MASM 兼容方言（[`design-frontends.md`](design-frontends.md) §2.4、ADR-0217） | `tatum` |

**词法与展开（主要影响文本预处理方言）**

| 选项 | 说明 | 缺省 |
| --- | --- | --- |
| `--comment <char>` | 行注释字符 | `;` |
| `--comment-priority <keep\|discard>` | 注释与分隔符冲突时的取舍 | `discard` |
| `--comment-nesting <on\|off>` | 块注释是否可嵌套 | `off` |
| `--whitespace <normalize\|preserve>` | 记号间空白折叠或保留 | `preserve` |
| `--empty-ws <keep\|drop>` | 空展开后的空白去留 | `keep` |
| `--max-depth <n>` | 宏展开递归上限 | `256` |
| `--max-include <n>` | `%include` 嵌套上限 | `64` |
| `--max-rep <n>` | 单次循环迭代上限 | `1000000` |
| `--max-errors <n>` | 汇编/展开路径一次运行最多报多少条错误（`0` = 不限制；纯文本预处理 `-E` 循环不受此限） | `20` |
| `--read-buffer <n>` | preproc 读入缓冲区字节数：`0` 走原 `fgets` 按行路径，`n > 0` 用环形流读入（满时翻倍扩容）；上限 16777216（ADR-0096） | `0` |
| `--suppress <码\|前缀>` | 抑制 warning 与 note（如 `AS014`、`PP`；可重复、可逗号分隔；error 不可抑制） | 无 |
| `--show-suppressed` | 运行末尾补一条 `note[CL020]`，说明抑制掉多少条、分别是什么码 | 关闭 |
| `-Werror` / `-w+error` | 把所有 warning 提升为 error（退出码 1、不产出）；`-Wno-error` / `-w-error` 取消（ADR-0100） | 关 |
| `-Werror=<码\|前缀>` / `-w+error=<码\|前缀>` | 按码或两位前缀提升 warning；`-Wno-error=<码\|前缀>` 取消该规格的覆盖 | 无 |
| `-Wno-<码\|前缀>` / `-w-<码\|前缀>` | `--suppress` 的别名，禁用 warning/note | 无 |
| `--branch-relax <auto\|none>` | 分支是否松弛到最短形式 | `auto` |

**信息**

| 选项 | 说明 |
| --- | --- |
| `-h, --help` | 帮助 |
| `-V, --version` | 版本 |

## 2.3 常用组合

**汇编到文件并生成清单**

```bash
tatum --no-config -f bin -l boot.lst -o boot.bin boot.asm
```

清单不能与 `-o` 指向同一文件（报 `--list and --output must be differentfiles`），
两者也不能同为标准输出（报 `listing and output cannot both go to stdout`）。

**从标准输入汇编**

```bash
echo 'db 1, 2, 3' | tatum --no-config -f bin - -o out.bin
```

**产 ELF64 目标文件**

```bash
tatum --no-config -f elf64 -o m.o m.asm
```

`-f elf64` 要求汇编模式，否则报
`tatum: error[CL006]: --format=elf64 and --preprocess (-E) are mutually exclusive`；
与 `--emit-asm`、`-M`、`--dump-tokens` 互斥（报 `CL006`）。
七种对象格式同一规则，
报错文案把 `elf64` 换成对应格式名。

**产 COFF（win64）目标文件**

```bash
tatum --no-config -f win64 -o m.obj m.asm
```

产物是 COFF AMD64，`link.exe` / `lld-link` 可直接消费。
三条限制与 ELF64 不同：① 只有 64 位一种解释，
`bits 16`/`bits 32` 报
`format 'win64' requires bits 64`；
② 没有 8/16 位重定位，`db`/`dw` 引用符号报
`COFF (win64) has no 8-bit relocation`（16 位同理）；
③ 符号表不写时间戳与 `.file` 符号，同一份源两次汇编字节相同（可复现）。

**产 Mach-O（macho64）目标文件**

```bash
tatum --no-config -f macho64 -o m.o m.asm
```

产物是 Mach-O x86-64 `MH_OBJECT`，
`ld64` / `ld -arch x86_64` 可直接消费（Apple 平台）。四条注意点：
① 同样只接受 `bits 64`，报 `format 'macho64' requires bits 64`；
② 8/16 位重定位与**全部 32 位绝对寻址**都不存在——`dd sym`、
`mov eax, sym`、`[abs sym]` 一律报
`Mach-O (macho64) has no 32-bit absolute relocation; use a 64-bitabsolute or RIP-relative form`，
改用 `mov rax, sym` 或 `[sym]`（RIP 相对）；
③ 节名映射到两段式（`.text`→`__text/__TEXT`、
`.data`→`__data/__DATA`、`.bss`→`__bss/__DATA`、
`.rodata`→ `__const/__TEXT`），其余名字自动变成 `__<原名>`，
落在 `__TEXT`（可执行节）或 `__DATA`，超过 15 字符报错而不是截断；
④ `type` 指令在这一格式下不产生字节（`nlist_64` 没有类型位）。

**带调试信息的目标文件**

```bash
tatum --no-config -f elf64  -g -o m.o   m.asm
tatum --no-config -f macho64 -g -o m.o   m.asm
tatum --no-config -f win64  -g -o m.obj m.asm
```

`-g` / `--debug-info` 对六种对象格式都有效：ELF 写 DWARF 3、
Mach-O 写 DWARF 2、win 写 CodeView 8；`-f bin` 报 `CL006`。详见第 8.3 节。

**产 32 位目标文件（elf32 / win32 / macho32）**

```bash
tatum --no-config -f elf32  -o m32.o   m.asm   # ELF32 i386
tatum --no-config -f win32  -o m32.obj m.asm   # COFF i386
tatum --no-config -f macho32 -o m32.mo  m.asm   # Mach-O i386
```

三个值分别对应 i386 的 ELF32 `ET_REL`、COFF（`Machine 0x14c`）
与 Mach-O `MH_OBJECT`（`cputype 7`）。五条注意点：
① 位宽与格式强制绑定，只接受 `bits 32`，**缺省也是 32**；
写 `bits 16`/`bits 64` 报 `format 'elf32' requires bits 32`；
② 32 位没有 RIP-relative，`[sym]` 就是绝对
`disp32`（`mov eax, [sym]` 编成 `A1` + 绝对偏移），
`[abs sym]` 与之等价；③ `dq sym` 无法表达——报
`elf32 has no 64-bit relocation; use 'dd' or a 64-bit output format`，
要 64 位地址就改用 `-f elf64`；④ `-f win32` 没有 8/16
位重定位（`db`/`dw` 引用符号报 `COFF (win32) has no 16-bit relocation`），
`-f elf32` 与 `-f macho32` 支持；
⑤ `type` 指令在 ELF32/COFF 下落符号类型位，在 macho32 下不产生字节。

**产 16 位 DOS 目标文件并链接（omf）**

```bash
tatum -f omf -o app.obj app.asm          # 16 位 OMF 对象
tatum-link -o app.exe app.obj            # MZ EXE（默认）
tatum-link -o app.com app.obj            # .COM（单段）
```

`-f omf` 只接受 16 位，**缺省也是 16**；
写 `bits 32`/`bits 64` 报 `AS283`。
OMF 只支持 16 位绝对、近 `call`/`jmp` 与段基址三类重定位，
`mov eax, sym`、`dq sym` 等报 `AS020`。
`--syntax nasm` 下可用 `SEG sym` 取段值（`mov ax, seg data`、
`dw seg data`），字段必须是 16 位，其他宽度报 `AS020`；
MZ 头会写段基址重定位表，`.COM` 含段基址修正报 `LK028`。
同一方言下可用 `group dgroup .data .bss` 声明组（ADR-0223 D9）：
`mov ax, dgroup` 取组段落值，组内符号的 16 位偏移以组为基址，
`seg sym` 指向组；链接器会自动把组员重排为连续块（非组节可能被整体前移或后移），
无需手工保证节序。同一方言下还可用
`common name size[:align]` 声明公共符号（ADR-0223 D11）：
链接器取多个声明的最大 size/最严对齐并放进 `.common` 段（镜像只有一个组时并入该组，
D12），真实定义优先；`size` 必须被 `align` 整除，
否则报 `AS285`；含公共符号的 `.COM` 报 `LK028`。
`tatum-link` 读 OMF 时按段名合并同名段，
MZ 输出按段落（16 字节）对齐并在镜像后合成 4 KiB 栈；
`.COM` 要求恰好一个段，
文件即装入映像（DOS 装到 `0x100`），
绝对 16 位地址自动加 `0x100`。
OMF 不能与 32/64 位目标混链（`LK013`），
也不接受
`--subsystem`/`--dynamic-linker`/`--image-base`/`-l`（`LK009`）。

**看汇编器实际吃到了什么**

```bash
tatum --no-config --emit-asm m.asm      # 语句 IR 文本
tatum --no-config --dump-tokens m.asm   # 记号流
```

`--emit-asm`
对宏展开后的结果最有价值——它显示的是汇编器真正消费的语句。
示例（`#local` 的新鲜名在这里可见）：

```text
jne ..@1.done
..@1.done :
jne ..@2.done
..@2.done :
```

`--dump-tokens` 显示词法层的原始记号：

```text
1:1 IDENT "db"
1:4 NUMBER "1"
1:5 NEWLINE "\n"
2:1 EOF ""
```

## 2.4 配置文件

默认读取工作目录的 `tatum.jsonc`（JSONC：
允许注释）。`--no-config` 跳过它，
`--show-config actual` 打印生效值，
`--show-config default` 打印内置默认值。命令行选项的优先级高于配置文件。

```bash
tatum --show-config actual
```

`debug-info`（布尔）对应 `-g`，
命令行覆盖配置文件。警告提升层只有命令行 `-W/-w` 与公共 API 字段，
**没有配置键**；
`--suppress` 对应的 `suppress` 键可与 `-Wno-<规格>` 并用，
抑制始终先于提升（ADR-0100 D6）。

---

# 第 3 章 源文件与语句规则

## 3.1 语句边界

- **换行**结束一条语句。
- **`;` 是语句分隔符，
  不是注释符**（这是从 MASM/NASM 迁来时最容易错的一条）。

```asm
db 1; db 2; db 3
```

产物：`01 02 03`。

## 3.2 注释

只有两种注释：`//` 到行尾，
`/* ... */` 块注释（不嵌套，可跨行）。

```asm
// 行注释
db 1   /* 块注释 */ , 2
/* 跨行
   块注释 */ db 3
```

产物：`01 02 03`。块注释内部的换行**不**结束语句。

原生 `tatum` 方言还支持文档注释 `/** ... */` 和 `///`（ADR-0253）。它们不产生记号或字节，但 `tatum --emit-doc html file.asm` 会把它们收集成 API 页面，内容包括参数名/类别、`#expr` 结果类型以及 `#struct` 声明（来自源码的字段名和声明类型，不含字节偏移或大小；ADR-0277）。偏移仍可作为 `Name.field` 常量供汇编代码使用。运行 `tatum --emit-doc json file.asm` 可得到机器可读的模型；`-o` 会把结果写入文件而不是标准输出。文本预处理方言（`nasm`/`masm`/`asm86`）保持各自可配置的注释规则，不受影响。

## 3.3 续行

没有反斜杠续行。
只有 `()` 与 `[]` 内部的换行不结束语句：

```asm
dw (1 +
    2)
db 3
```

产物：`03 00 03`。`{}` 是语句块，
块内换行**仍然**结束语句。

## 3.4 大小写

| 对象 | 规则 |
| --- | --- |
| 伪指令名（`db`/`org`/`section`…） | 不敏感（`DB`、`Db` 都行） |
| 元语句名（`#const`/`#macro`…） | 不敏感 |
| 寄存器名（`rax`/`EAX`/`es`…） | 不敏感 |
| 标签与符号名 | **敏感**（`Start` ≠ `start`） |
| 宏名与 `#expr` 名 | 敏感 |

## 3.5 标识符与字面量

**标识符**：`[A-Za-z_][A-Za-z0-9_]*`，仅 ASCII。

**数字**

| 形式 | 例 | 说明 |
| --- | --- | --- |
| 十进制 | `123` | — |
| 十六进制 | `0x1F` | 必须有至少一位十六进制数字 |
| 二进制 | `0b1010` | 同上 |
| 八进制 | `0o17` | 同上 |
| 浮点 | `1.5`、`1e3`、`2.5E-4` | 只在 `float`/`double` 中合法 |

不支持 `_` 分隔符、不支持 `$` 前缀（`$` 是「当前位置」）、
不支持 `12h` 这类后缀写法。基前缀后跟非法字符报 `invalid numeric literal`（`0x`、
`0b2`、`0o8`、`12ab`）。

**字符与字符串**

| 形式 | 例 | 用途 |
| --- | --- | --- |
| 单引号 | `'A'`、`'\n'` | 单字节字符常量，按整数参与表达式 |
| 双引号 | `"abc"` | 字节串，**只能**作 `db` 的操作数 |

转义：`\\`、`\'`、`\"`、`\n`、`\r`、`\t`、`\0`、`\xHH`。

```asm
db 0x1F, 0b1010, 0o17, 100
db 'A', '\n'
dw 0x1234
```

产物：`1F 0A 0F 64 41 0A 34 12`。

## 3.6 元语句前缀

元语句以 `#` 开头，宏调用是裸标识符、**不带**前缀。
`#` 是原生 `tatum` 方言的固定前缀：
`-p` 只改 `%` 文本预处理器的前缀（用于 `--syntax=nasm`，默认 `%`），对 `tatum` 不生效：

```asm
#const N = 3        // 元语句
#macro emit(x) { db x }
emit(1)             // 宏调用
```

---

# 第 4 章 宏与元语句

## 4.1 全景

原生 `tatum` 方言有 14 条元语句（`#` 开头，
`-p` 对其不生效）：

| 元语句 | 类别 | 一句话 |
| --- | --- | --- |
| `#const NAME = expr` | 定义 | 编译期常量，定义时求值，不可赋值 |
| `#var NAME = expr` | 定义 | 可变绑定，可赋值，逐次求值 |
| `#expr NAME(params) = expr` | 定义 | 带参的编译期函数，调用点求值 |
| `#macro NAME(params) { ... }` | 定义 | 语句级宏，展开为语句序列 |
| `#local a, b` | 定义 | 在宏体内声明「每次展开都不同名」的标签名 |
| `#if (cond) { }` | 控制 | 条件；条件必须带括号 |
| `#elseif (cond) { }` | 控制 | 否则如果；写作 `#elseif`，不是 `#else if` |
| `#else { }` | 控制 | 否则 |
| `#while (cond) { }` | 循环 | 条件为真时重复 |
| `#repeat (n) { }` | 循环 | 重复 n 次 |
| `#for (x in seq) { }` | 循环 | 遍历列表或整数区间，可 `step` |
| `#break` | 跳转 | 结束最内层循环 |
| `#continue` | 跳转 | 进入最内层循环的下一轮 |
| `#return` | 跳转 | 立即结束当前宏（不带值） |

两条内建查询函数（按普通调用写法使用）：`defined(name)`、
`is_macro(name)`，返回 `1` 或 `0`。

**没有的**：`#include`（原生 `tatum` 方言不支持文件包含）、
`#ifdef`/`#ifndef`（用 `defined()` 代替）、
`#define`（用 `#const`/`#expr`）、
`#rotate`（用 `#for` 遍历实参）、
`%00`/`%?` 一类拼名记号（`#local` 已自动给出新鲜名，且 lang 没有记号拼接运算符）、
三目运算符、逗号运算符、`#else if` 两词写法。以上取舍的理由见 ADR-0049。

## 4.2 `#const`

```text
#const NAME = expr
```

- 定义时求值，存 int64；
  不可赋值（赋值是编译期错误）。
- 不带参数列表；要参数化用 `#expr`。
- 同一作用域重复定义报错；
  内层块可遮蔽外层同名。

```asm
#const SIZE = 4
db SIZE
```

产物：`04`。常量可以在定义时就算清：

```asm
#const W = 2
#const BYTES = (W * 4 + 3) & ~3
db BYTES
```

产物：`08`（`(2*4+3) & ~3` = 11 & ~3 = 8）。

## 4.3 `#var` 与赋值

```text
#var NAME = expr
NAME = expr          // 赋值，只对 #var 合法
```

- 每个宏展开帧拥有独立的 `#var` 实例，
  宏内修改不影响调用者。
- 赋值语句只对 `#var` 合法，`#const` 赋值报错。

```asm
#var n = 0
#while (n < 3) {
    db n
    n = n + 1
}
```

产物：`00 01 02`。

## 4.4 `#expr`

```text
#expr NAME(p1: value, p2: tokens) = expr
```

- 每次调用在调用点求值；定义体用 `=`，
  **不使用** `{}`（`{}` 严格留给语句块）。
- 零参定义写 `#expr NAME() = expr`，
  调用也必须写 `NAME()`；裸 `NAME` 是标识符、不是调用。
- 不支持变参。

```asm
#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
#const PADDED = align_up(5, 4)
#const DOUBLE = align_up(9, 8) * 2
db PADDED, DOUBLE
```

产物：`08 20`（8 与 32）。

零参与展开整体性：

```asm
#expr two() = 1 + 1
#const T = two()
db T
```

产物：`02`。

**限制：`#expr` 不能出现在汇编语句的操作数里。**
汇编语句的操作数由汇编器自己按「汇编期表达式」
求值，不经过宏展开，
所以下面这段是错的：

```asm
#expr two() = 1 + 1
db two()
```

报 `error: function calls are not supported in assembly operands`。正确写法是先落到
`#const`：

```asm
#expr two() = 1 + 1
#const T = two()
db T
```

## 4.5 `#macro`

```text
#macro NAME(p1, p2: ident, body: stmt) {
    ...
}
```

- `{}` 内是语句序列；
  调用形如 `NAME(args)`，写在**语句位置**。
- 零参调用写 `NAME()`。
- 默认允许递归；深度受上限约束（见 4.12）。
- 宏体内不得嵌套定义 `#macro`；
  后定义的宏覆盖先前的同名定义。

```asm
#macro counter(name: ident, init: value) {
    name: db init
}
counter(a, 7)
db a
```

产物：`07 00`。`name: ident` 让 `a` 作为一个标签名被写进宏体，
`db a` 引用到它的值 0（紧跟其后）。

### 4.5.1 参数类别

参数可写 `name` 或 `name: class`，
未标注即 `tokens`。类别是**调用点契约**：
只在调用点校验，通过后按该类别的语义替换。

| 类别 | 调用点校验 | 替换语义 |
| --- | --- | --- |
| `tokens`（默认） | 不校验 | 任意记号序列按原文替换 |
| `ident` | 恰好一个标识符 | 用调用点给的名字，不做改名 |
| `value` | 一个表达式 | 在调用点求值，按值使用 |
| `stmt` | 恰好一条语句 | 按语句结构替换 |

```asm
#macro counter(name: ident, init: value) { name: db init }
counter(my_ctr, 0)      // → my_ctr: db 0
counter([rbp - 8], 0)   // 调用点报错
```

第二行报 `error: parameter 'name' expects an identifier`（并附
`note: in expansion of #macro 'counter'`）。

`stmt` 实参吞掉剩余全部记号，
所以 `emit(mov eax, 1)` 是一个实参而不是两个：

```asm
#macro emit(s: stmt) { s }
emit(mov ax, 1)
```

产物：`66 B8 01 00`（`bits 64` 下 `mov ax, 1` 带 `0x66`）。

默认的 `tokens` 类别不做任何校验，
适合写「原样替换」的宏；
要表达式原文（而不是求值结果）时也用它：

```asm
#macro load(dst, src) {
    mov dst, src
}
load(eax, ebx)
```

产物：`89 D8`。

`value` 类别则在**调用点**求值，
宏体拿到的是数值：

```asm
#macro store(slot: value, n: value) {
    mov dword [slot], n
}
store(0x20, 6 * 7)
```

产物：`C7 04 25 20 00 00 00 2A 00 00 00`（`6 * 7` 已算成 `0x2A`）。

### 4.5.2 默认值与变参

形参默认值写作 `name[: class] = <tokens>`，
必须位于列表尾部且连续；变参写作 `name...`，
必须是最后一个形参，不能同时带类别与默认值。

```asm
#macro pad(n: value = 2) {
    resb n
}
pad()
pad(4)
```

产物：`00 00 00 00 00 00`（2 + 4 字节零；
flat binary 中 `resb` 写零）。

```asm
#macro bytes(first: value, rest...) {
    db first
    db rest
}
bytes(1, 2, 3, 4)
```

产物：`01 02 03 04`。

## 4.6 `#local`

`#local` 解决「宏展开两次，
标签撞名」的问题：它声明一个**每次展开都不同名**的标签名，
拼写为 `..@<展开序号>.<名字>`，
源程序不能直接引用。

```asm
#macro ret_zero() {
    cmp eax, 0
    #local done
    jne done
    xor eax, eax
done:
}
ret_zero()
ret_zero()
```

产物：`83 F8 00 75 02 31 C0` 重复两遍（两次展开各自 7 字节）。
用 `--emit-asm` 能看到新鲜名确实不同：

```text
jne ..@1.done
..@1.done :
jne ..@2.done
..@2.done :
```

规则：

- 只能出现在 `#macro` 体内（`#expr`/`#const` 不适用），
  可写在任意语句位置，包括嵌套块内。
- 作用域从声明行到**所在 `{}`
  块**结束（宏体本身也是一个块）。
- 先声明后使用；**不得外泄**——块外再以标识符出现同名，
  定义时报 `local 'tmp' escapes its block`。
- 新鲜名粒度是「每次展开 × 每个声明点」；
  同一展开内循环多轮**不变**，
  所以在循环体里用同名 `#local`
  定义标签会按普通重复定义报错。
- 同名重复声明、与形参同名、
  名字不是标识符，都报错。

```asm
#macro gen() {
    #local tmp
tmp: nop
}
gen()
jmp tmp
```

报
`error: undefined symbol 'tmp'`——宏外引用不到新鲜名（这正是它防撞名的原理）。

## 4.7 条件

```text
#if (cond) { ... } #elseif (cond) { ... } #else { ... }
```

- `#if` / `#elseif` 的条件**必须带括号**。
- 没有 `#else if`，写作 `#elseif`；
  `#else` 绑定最近未配对的 `#if`。
- `defined(name)`：`name` 是 `#const`/`#var`/`#expr` 绑定时返回 1。
- `is_macro(name)`：`name` 是宏时返回 1。

```asm
#macro kind(x: value) {
    #if (x == 0) {
        db 0x00
    } #elseif (x < 10) {
        db 0x01
    } #else {
        db 0xFF
    }
}
kind(0)
kind(5)
kind(99)
```

产物：`00 01 FF`。

```asm
#const FLAG = 1
#macro emit(x) { db x }
#if (defined(FLAG)) { db 0x11 }
#if (is_macro(emit)) { db 0x22 }
```

产物：`11 22`。

## 4.8 循环

### `#while`

条件必须带括号，每轮求值。

```asm
#var n = 0
#while (n < 3) { db n; n = n + 1 }
```

产物：`00 01 02`。

### `#repeat`

```asm
#repeat (3) {
    db 0xAA
}
```

产物：`AA AA AA`。
`n` 在执行到该语句时求值，必须非负。

### `#for`

三种序列形式：列表字面量 `[a, b, c]`、
整数区间 `a..b`、`tokens` 参数。

```asm
#for (i in 0..8 step 2) {
    db i
}
```

产物：`00 02 04 06`。区间是**左闭右开**：
`0..8` 给 0..7，写得 8 个数要写 `0..8`。

```asm
#for (r in [ax, bx, cx]) {
    push r
}
```

产物：`66 50 66 53 66 51`（`bits 64` 下
`push ax`/`push bx`/`push cx` 各带 `0x66`）。

区间规则：

| 写法 | 迭代值 |
| --- | --- |
| `0..8` | 0,1,2,3,4,5,6,7 |
| `8..0 step -1` | 8,7,…,1 |
| `8..-1 step -1` | 8,7,…,0 |
| `0..8 step 2` | 0,2,4,6 |

`step 0` 报错；
起点不满足方向条件时零次迭代。
循环变量每轮新建绑定并遮蔽外层同名。

## 4.9 跳转

```asm
#for (i in 0..8) {
    #if (i == 3) { #break }
    db i
}
```

产物：`00 01 02`。

```asm
#for (i in 0..6) {
    #if (i % 2 == 0) { #continue }
    db i
}
```

产物：`01 03 05`。

`#return` 立即结束整个宏，
可以从任意嵌套循环中直接返回：

```asm
#macro first_three() {
    #for (i in 0..10) {
        #if (i == 3) { #return }
        db i
    }
}
first_three()
db 0xEE
```

产物：`00 01 02 EE`。

`#break`/`#continue` 不在循环内、`#return` 不在宏内，
都是错误；`#return expr` 是语法错误（`#return` 不带值）。

## 4.10 作用域与卫生

- 形参是**卫生的**：
  宏体内引用形参不会捕获调用点的同名符号。
- 宏展开帧的父作用域是**全局**：
  宏体可读全局 `#const`/`#var`/`#expr` 与宏，
  但看不到调用点所在块的局部绑定。
- `#for` 循环变量与 `#var` 按展开帧隔离。
- 未声明的标识符保持字面，可以有意定义全局标签。
- 编译期名字（其他宏、`#const`、
  `#expr`）在**执行时**解析，
  因此后定义可见、重定义立即生效、支持互递归：

```asm
#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()
```

产物：`01`。

汇编符号（标签、`extern` 声明）
则交给汇编器的符号表，
在汇编期全局解析，与宏执行顺序无关。

## 4.11 表达式

原子：数字、字符串、标识符、`$`、调用 `NAME(args)`、`(expr)`。

一元：`+` `-` `~` `!`。
二元优先级（低 → 高，除一元外均左结合）：

| 级别 | 运算符 |
| --- | --- |
| 1 | `\|\|` |
| 2 | `&&` |
| 3 | `\|` |
| 4 | `^` |
| 5 | `&` |
| 6 | `==` `!=` |
| 7 | `<` `<=` `>` `>=` |
| 8 | `<<` `>>` |
| 9 | `+` `-` |
| 10 | `*` `/` `%` |

求值规则：整数是 int64；加减乘按无符号回绕；
`>>` 是**算术**右移；`&&`/`||` 短路、
结果 0/1；除零、`INT64_MIN / -1`、
移位位数不在 0..63 内都报错。

**`$` 不是编译期值**：
它只能在汇编期求值（`db`/`dw` 的操作数、指令的位移），
出现在 `#const`/`#if` 之类的执行期表达式里报错。

**编译期字符串**（ADR-0261）：双引号字符串字面量是编译期值。
`#const`/`#var` 可绑定它，`#expr` 函数与宏 `value` 参数可返回它，
`+` 拼接两个字符串，`==`/`!=` 逐字节比较。
没有隐式的 int/string 转换——整数与字符串混用，
或在需要整数的地方使用字符串（`#if` 条件、`#for` 区间、`#repeat` 计数），
报 `EX074`。字符串内建为 `str(x)`（十进制文本）、`hex(n)`（不带 `0x` 的小写十六进制）、
`strlen(s)`（字节长度）与 `substr(s, start, len)`（字节切片；越界报 `EX075`）。
单引号或反引号字符串不是编译期值，报 `EX020`。

## 4.12 递归与上限

递归默认允许，
超限报错并给出调用链（`gen_table -> gen_table -> ...`）。

| 项 | 默认值 | 配置键 / 选项 |
| --- | --- | --- |
| 宏展开深度 | 256 | `max-depth` / `--max-depth` |
| `#include` 嵌套 | 64 | `max-include` / `--max-include` |
| 单次循环迭代数 | 1000000 | `max-rep` / `--max-rep` |
| preproc 读入块大小 | 0（按行读入） | `read-buffer` / `--read-buffer` |

`read-buffer > 0` 时环形缓冲满且未遇换行会自动翻倍扩容，
每个 `%include` 源文件各持一份；
两种读入模式对同一源码的产物必须逐字节相同。含 NUL 字节的源码不在支持范围：
按行路径的 `fgets`/`strlen` 会在 NUL 截断，
环形路径按字节处理，两者不保证一致（ADR-0096 D5）。

```asm
#macro countdown(n: value) {
    #if (n == 0) {
        db 0
    } #else {
        db n
        countdown(n - 1)
    }
}
countdown(3)
```

产物：`03 02 01 00`。

---

# 第 5 章 汇编语句

一条汇编语句的形态是：

```text
[标签: ...] [伪指令 | 指令 | 宏调用]
```

先剥离开头的标签前缀链，
再按语句体首记号判定这句话是什么。

## 4.13 标识符合成

`#ident(...)` 与 `#sym(...)` 在语句需要名字的地方用部件拼出一个名字：

```text
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
}
```

- `#ident(...)` 是卫生的：结果拼写为 `..@<展开号>.<parts>`，与 `#local` 同一命名空间，
  同一次展开内的两次调用产生同一标签，两次展开之间不会冲突。
  它只能在 `#macro` 体内使用（否则报 `EX072`）。
- `#sym(...)` 是显式公共形式：结果是裸的 `<parts>` 拼写，可用于 `global` / `extern`，
  也可以在顶层使用。
- 部件先经当前作用域替换，替换后必须各自是一个标识符或一个非负整数，
  且首个部件必须是标识符。否则报 `EX073`；名字超过 255 字节报 `EX076`。

## 5.1 标签

| 写法 | 说明 |
| --- | --- |
| `name:` | 普通标签，同时成为局部标签的归属基 |
| `.name:` | 局部标签，完整名 `<归属基>.name` |
| `..@N.name:` | `#local` 新鲜名，由宏系统生成，源程序不能书写 |

```asm
start:  mov eax, 1
.loop:  dec eax
        jnz .loop
again:  ret
```

产物：`B8 01 00 00 00 FF C8 75 FC C3`（`jnz .loop` = `75 FC`，即跳到 −4）。

要点：

- 标签可独占一条语句，也可作语句前缀；
  **一条语句允许连续多个标签**前缀，
  都定义在当前位置：

  ```asm
  a: b: db 0xAA
  ```

  产物：`AA`。

- 在定义任何普通标签之前用 `.name:` 报
  `local label '.name' without preceding non-local label`。
- 标签值是地址：
  `org 基址 + 段在输出中的偏移 + 段内偏移`。
- 同一完整名重复定义报 `duplicate symbol`；
  引用未定义符号报 `undefined symbol`。
- `.name`
  形式的**引用**先归属到当前归属基再查找。

## 5.2 数据：`db` / `dw` / `dd` / `dq`

| 伪指令 | 每个操作数宽度 | 值域 |
| --- | --- | --- |
| `db` | 1 字节 | −128 … 255 |
| `dw` | 2 字节 | −32768 … 65535 |
| `dd` | 4 字节 | −2³¹ … 2³²−1 |
| `dq` | 8 字节 | int64 全域 |

```asm
db 1, 2, 0xFF
db "AB", 0x21
dw 0x1234, 0x5678
dd -1
dq 0x1122334455667788
```

产物：`01 02 FF 41 42 21 34 12 78 56 FF FF FF FF 88 77 66 55 44 33 22 11`。

值域超出报错：

```asm
db 256
```

报 `error: value 256 out of range for db`。

字符串只在 `db` 中合法（逐字节写出、
不追加 NUL、空串不产字节）；
出现在其他宽度或指令操作数里报错。

`$` 是当前位置，
同一语句内按操作数写出的先后顺序**逐个**求值：

```asm
db 1
dw $, $ + 1
```

产物：`01 01 00 04 00`——第一个 `$` 求值时偏移是 1，
第二个 `$` 求值时已经把前一个 `dw` 的 2 字节算进去（偏移 3），
所以 `$ + 1` = 4。

## 5.3 浮点：`float` / `double`

```asm
float 1.5
double -2.5
float 0x3f800000
```

产物：`00 00 C0 3F` `00 00 00 00 00 00 04 C0`
`00 00 80 3F`——`1.5f`、`−2.5d`、
以及用整数位模式写的 `1.0f`。操作数可以是浮点字面量（可带一元 `+`/`-`）、
整数表达式（取低 32/64 位作位模式）或整数位模式字面量。

## 5.4 保留空间：`resb` / `resw` / `resd` / `resq`

```asm
db 0xAA
resb 3
db 0xBB
resw 1
```

产物：`AA 00 00 00 BB 00 00`（flat binary 中写零）。
四个宽度同名同义：

```asm
resb 1
resw 1
resd 1
resq 1
db 0xFF
```

产物：`00 00 00 00 00 00 00 00 00 00 00 00 00 00 00 FF`（1+2+4+8
= 15 字节零，再一个 `FF`）。

计数必须是**第一趟就能确定的纯常量**：不得引用符号、
不得用 `$`、不得为负。重复语句用 `#repeat`：

```asm
#repeat (2) { resb 2 }
```

## 5.5 对齐：`align n[, fill]`

```asm
db 1
align 4
db 2
align 8, 0xCC
db 3
```

产物：`01 00 00 00 02 CC CC CC 03`——第一次补 3 个 0 到偏移 4，
第二次补 3 个 `0xCC` 到偏移 8。
`n` 必须是正的 2 的幂；对齐只影响**当前段**。

## 5.6 `org`

```text
org expr
```

- 必须是**第一条汇编语句**（其前不允许标签、
  数据、`section` 或其他产生输出的语句）；
  至多一次；表达式只含常量（不含符号与 `$`）。
- `cpu` 不产生输出，可以出现在 `org` 之前。
- 表达式只含常量：`org base + 0x100` 非法，
  `org 0x7C00` 合法。

```asm
bits 16
org 0x7C00
here: jmp here
dw here
```

产物：`EB FE 00 7C`（`jmp here` 短跳到自身；
`dw here` 写出 0x7C00）。

对象格式（`-f elf64` / `-f win64` / `-f macho64` / `-f omf`）
下报 `org requires flat binary output`。

## 5.7 `section`

```text
section name                 // 切段，不存在则创建
section name(attrs)          // 仅对象格式：首次出现时声明属性
```

- 默认段 `.text`；切换本身不产生字节。
- **flat binary**：
  各段按**首次出现**的顺序拼接，
  段内按语句顺序，段间**无对齐填充**。

```asm
org 0x100
section .text
start: db 0xAA
section .data
msg: db "hi"
section .text
      dw msg
```

产物：`AA 03 01 68 69`——`.text` 先出现（3 字节：`AA` 与 `dw msg`），
`.data` 在后（2 字节）；`msg` 的值是 `0x100 + 3 = 0x103`，所以 `dw msg` 是 `03 01`。

- **对象格式（elf64/win64/macho64）**：
  符号值是**节内偏移**（地址交给链接器），
  段属性写法为 `section .data(write, align=16)`：

  ```asm
  section .text
  entry: ret
  section .data(write, align=16)
  value: dq 0
  ```

  清单确认属性被记录：

  ```text
  ; section .text
      3  00000000                           section .text
      4  00000000  C3                       entry: ret
  ; section .data
      5  00000000                           section .data (write, align = 16)
      6  00000000  00 00 00 00 00 00 00 00  value: dq 0
  ```

- 属性表：类型 `progbits`（默认，有文件内容）/ `nobits`（只占大小），
  二者互斥；旗标 `exec`/`write`/`alloc`；
  `align=N`（正的 2 的幂，默认 1）。公认默认：`.text` = exec+alloc、
  `.data` = write+alloc、
  `.bss` = nobits+write+alloc，其余节名 = alloc+progbits。
- 属性只在节首次出现时声明，重开时再写报
  `section '<name>' attributes already declared`。
- flat binary 下写属性报
  `section attributes require an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`。

## 5.8 `bits`

```text
bits 16 | bits 64
```

不产生字节，可多次切换，每条语句按当时的位宽编码，
默认 `bits 64`。

```asm
bits 16
mov ax, bx
bits 64
mov rax, rbx
```

产物：`89 D8 48 89 D8`。

| 项 | `bits 64`（默认） | `bits 32` | `bits 16` |
| --- | --- | --- | --- |
| 默认操作数 | 32 位（16 位补 `0x66`） | 32 位（16 位补 `0x66`） | 16 位（不补 `0x66`） |
| 默认地址 | 64 位 | 32 位（16 位地址补 `0x67`） | 16 位（32 位地址补 `0x67`） |
| 内存基址/变址 | `rax` 一类的 64 位寄存器、可 scale/SIB | `eax` 一类的 32 位寄存器、可 scale/SIB | `bx`/`bp`/`si`/`di` 组合，无 SIB、无 scale |
| 近分支 | rel32 | rel32 | rel16（短分支仍 rel8） |
| REX | 有 | 无 | 无 |
| 段超越 / 段前缀词 | 不支持 | 支持 | 支持 |
| 可用编码 | REX、VEX、EVEX | VEX、EVEX（无 64 位寄存器、无 `[rel]`） | 无 64 位寄存器、无 `[rel]` |

位宽与输出格式强制绑定（ADR-0048 D2）：`bits 16` 支持 flat binary
与 `-f omf`（`-f elf64` 下报 `bits 16 requires flat binary output`，
其他对象格式下分别报 `format '…' requires bits 64/32`）；
`bits 32` 支持 flat binary 与 `-f elf32|win32|macho32`（对
`-f elf64` 报 `bits 32 requires flat binary output`，
对 `-f win64|macho64` 报 `format 'win64' requires bits 64`，
对 `-f omf` 报 `AS283`）；
`bits 64` 支持 flat binary 与 `-f elf64|win64|macho64`（对三个
32 位格式报 `format 'elf32' requires bits 32`，
对 `-f omf` 报 `AS283`）。三个 32 位格式的缺省位宽就是 32，
`-f omf` 的缺省位宽就是 16。`bits 32` 的残留缺口：
远指针 `seg:off32`、`jmp`/`call far [mem]` 的 m16:32 形态。

## 5.9 `cpu`

```text
cpu <型号|指令集|all>
```

设定后续指令允许使用的能力；不产生字节；
可多次出现，只影响其后语句；名称大小写不敏感，
比较时忽略 `-`、`_`、
`.`（`sse4.1` ≡ `sse41`）。

```asm
bits 16
cpu 286
movzx ax, al
```

产物：`0F B6 C0`（286 有 `0F` 映射）。

```asm
bits 16
cpu 8086
shl ax, 2
```

报
`error: instruction 'shl' requires 80186, which is not enabled bycpu '8086'`（`C1`
形式是 186 才有的；计数为 1 的 `D1` 属 8086）。

型号名受位宽约束：`bits 64` 下 `cpu 386` 报
`cpu '386' cannot execute 64-bit code`；
`cpu all` 取消限制。名称解析顺序是先 `[cpu]` 型号名、
再 `[isa]` 指令集键；数据来源是 `tools/cpus.dat`（经
`tools/gen_cpu_tables.py` 生成 `src/lang_cpu_tables.h`）。

> **已知边界**：`cpu 8086` 目前只门控 186
> 专有形式（`pusha`/`ins*`/ `leave`/`shl ax, 2`/`imul` 三操作数等）；
> `0F` 映射（`movzx`/`cmovcc`/ `cpuid`）
> 与 286/386 的边界尚未门控，见 9.2 节。

## 5.10 `global` / `extern` / `type`

```text
global name[, ...]
extern name[, ...]
```

- 只在对象格式（`-f elf64` / `-f win64`）下有效；flat binary 下报
  `'global' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`。
- `global` 可在定义之前写（前置声明），
  第一趟末校验必须已定义，
  否则报 `global symbol 'x' is not defined`。
- `extern` 是文件作用域声明，
  引用可以出现在声明之前；与定义冲突、
  同时 `global` 与 `extern` 都报错；重复声明幂等。
- 无隐式 extern：
  未定义且未声明 extern 的符号维持 `undefined symbol`。

```asm
global entry
extern puts
section .text
entry: call puts
```

清单：

```text
    1  00000000                           global entry
    2  00000000                           extern puts
; section .text
    3  00000000                           section .text
    4  00000000  E8 00 00 00 00           entry: call puts
```

`call puts` 的 4 字节位移留 0，
交给重定位（`R_X86_64_PLT32`）。

### `common name size[:align]`

只在 `--syntax nasm` + `-f omf`
下有效（ADR-0223 D11）；
其他方言/格式报 `AS285`。声明一个公共符号，交汇链接器分配：

```asm
bits 16
section .text
common buf 16:2
start:
    mov ax, seg buf
    mov ds, ax
    mov dx, buf
```

- `size` 必须是 `1..65535` 的常量，
  `align` 默认 1、必须是 2 的幂且整除 `size`（NASM 对非整除会静默截断，
  本汇编器报 `AS285`）。
- `common` 隐含全局；再写同名 `global`/`extern` 报 `AS285`，
  与标签同名按重复定义报 `SY001`。
- `tatum-link` 把多个模块的同名公共声明合并为最大 `size`、
  最严 `align`，真实定义优先；
  仍为公共的符号按对齐放进 `.common` 节。
  镜像只有一个组时 `.common` 并入该组（典型 DGROUP），
  `mov ax, dgroup` 之后可直接用 16 位偏移访问公共变量；
  无组或多个组时 `.common` 独立，
  需用 `mov ax, seg buf` 装载该段。
- 含公共符号的 `.COM` 因多出 `.common` 节不满足单节约束，
  报 `LK028`。

### `type name kind`

给符号标类型，
只影响对象文件的符号表（ADR-0046）：

```text
type add function
type counter object
```

| `kind` | ELF64 | COFF（win64） | Mach-O（macho64） |
| --- | --- | --- | --- |
| `function` | `STT_FUNC` | `Type = 0x0020` | 无落点 |
| `object` | `STT_OBJECT` | `Type = 0` | 无落点 |
| 不写 | `STT_NOTYPE` | `Type = 0` | 无落点 |

Mach-O 的 `nlist_64` / `nlist` 既没有 size 字段也没有函数/对象类型位，
`type` 在 `-f macho64` / `-f macho32` 下**接受但不产生字节**（ADR-0047 D7）；
三个 32 位格式里 ELF32 与 COFF 的落点与 64
位同名格式一致（`STT_*` / `Type = 0x0020`）。

- 一条语句一个符号；`kind` 大小写不敏感。
- 可标在任意符号上：本地标签、`global` 符号、
  `extern` 符号都行；可以写在定义之前（第一趟末校验）。
  `.name` 形式按归属基展开（`type .loop function`
  → `base.loop`）。
- 符号既无定义也无 `extern` 声明 → `type symbol 'x' is not defined`；
  类型词不认识 → `unknown symbol type '…'; expected 'function' or 'object'`；
  同一符号两种类型 → `symbol 'x' already has type '…'`。
  flat binary 下报
  `'type' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)`。
- **不改变符号大小**：`st_size` 仍为 0。
- 与 NASM 的差异：NASM 的 win64 后端不收 `object`/`data`，
  本汇编器接受并写 `Type = 0`，
  这样同一份源能同时编 `-f elf64` 与 `-f win64`。

```asm
global add
type add function
section .text
add: ret
```

`readelf -s` 里该符号显示为 `FUNC`（绑定按 `global` 决定）。

## 5.11 符号解析与 `$`

- 两趟：第一趟算每条语句的大小、
  收集符号定义；
  第二趟求值并写字节。允许前向引用。

```asm
dw later
later: db 1
dw $
```

产物：`02 00 01 03 00`——`later` = 2（前向引用在第二趟解析），
`$` = 3。

- 数据伪指令的大小只依赖操作数个数与宽度，
  与表达式值无关；指令的大小由助记符与操作数形态决定；
  直接分支在自动松弛模式下要迭代到稳定。
- 对象格式下任何符号引用都产生重定位（含本地标签），
  例外是本地短分支与 `extern` 目标固定 near。
  带重定位的字段不做值域检查。

---

# 第 6 章 操作数与寻址

## 6.1 寄存器

| 类别 | 名字 |
| --- | --- |
| 8 位 | `al` `cl` `dl` `bl` `ah` `ch` `dh` `bh` `spl` `bpl` `sil` `dil` `r8b`–`r15b` |
| 16 位 | `ax` `cx` `dx` `bx` `sp` `bp` `si` `di` `r8w`–`r15w` |
| 32 位 | `eax` `ecx` `edx` `ebx` `esp` `ebp` `esi` `edi` `r8d`–`r15d` |
| 64 位 | `rax` `rcx` `rdx` `rbx` `rsp` `rbp` `rsi` `rdi` `r8`–`r15` |
| 段寄存器 | `es` `cs` `ss` `ds`（`bits 16` 下可作 `mov`/`push`/`pop` 对象） |
| 向量 | `xmm0`–`xmm15`、`ymm0`–`ymm15`、`zmm0`–`zmm31` |
| 掩码 | `k0`–`k7` |
| x87 | `st`（=`st(0)`）、`st(0)`–`st(7)` |

名字大小写不敏感。高字节寄存器（`ah`/`ch`/`dh`/`bh`）
不能与需要 REX 的寄存器同时出现；
`spl`/`bpl`/`sil`/`dil` 总是带 REX。

## 6.2 内存操作数

**64 位模式**：`[base + index*scale + disp]`，
`scale` 为 1/2/4/8，三段都可省略。

```asm
mov eax, [rbx + 8]
mov eax, [rbx + rcx*4 + 16]
mov eax, [rsp]
mov eax, [0x1000]
```

产物：`8B 43 08` `8B 44 8B 10` `8B 04 24` `8B 04 25 00 10 00 00`。

- `[rel expr]`：RIP 相对；`[abs expr]`：显式绝对（`disp32`）。
- flat binary 下符号地址是绝对值；
  对象格式下**默认 RIP 相对**（`[sym]` 等价 `[rel sym]`）。
- 对象格式下 `[base+sym]`/`[index*scale+sym]`
  报错（带寄存器的符号位移无法重定位）。

**16 位模式**（`bits 16`）：只有 SDM 表 2-2 的 8 种 rm 形态——`bx+si`、
`bx+di`、`bp+si`、`bp+di`、`si`、`di`、`bp`、`bx`；
没有基址变址时是 `mod=00,rm=110` + disp16 绝对地址。

```asm
bits 16
mov ax, [bx+si]
mov ax, [bp+di+4]
mov ax, [bx-1]
mov ax, [0x1234]
```

产物：`8B 00` `8B 43 04` `8B 47 FF`
`A1 34 12`（最后一条走了 8086 的 `A0`–`A3` 短形式）。

非法组合各有专门诊断，例如：

```asm
bits 16
mov ax, [eax]
```

报 `error: address register must be bx, bp, si or di in 16-bit mode`。
`[bx*2]`、`[si+di]`、`[bx+bp]` 同理。

## 6.3 宽度前缀

内存操作数没有寄存器可推导宽度时，
必须写 `byte`/`word`/`dword`/`qword`（x87 还有 `tword`）。

```asm
mov byte [rax], 1
inc word [rax]
```

产物：`C6 00 01` `66 FF 00`。

```asm
inc [rax]
```

报 `error: operand size required for 'inc' (add byte/word/dword/qword)`。

> 宽度前缀**只接受内存操作数**。
> `push word 0x1234` 报
> `size prefix requires a memory operand`——立即数的宽度由形式与值域决定，
> 不允许用前缀强指（NASM 在这里接受）。

## 6.4 立即数与 `strict`

常量立即数按值域自动选短/宽形式（`-128..127` 用 `83 /N ib`，
否则 `81 /N iz`）；
**含符号引用**的立即数一
律用宽形式（保证两趟长度稳定）。

`strict byte|word|dword|qword` 写在**立即数操作数前**，
强制指定编码宽度：

```asm
add rax, 5
add rax, strict byte 5
add rax, strict dword 5
```

产物：`48 83 C0 05` `48 83 C0 05`
`48 81 C0 05 00 00 00`——第一条自动选了短形式，
第二条强制短，第三条强制宽。

`strict` 只允许出现在立即数上：`strict byte rax` 报错；
`strict 5` 报错；
无对应宽度的形式报错（`add rax, strict word 5`）。

`mov reg64, imm` 是符号扩展的 imm32；
要完整 64 位立即数用 `movabs`。

## 6.5 分支与松弛

直接分支的目标是标签或表达式。`call` 固定 rel32；
`jmp`/`jcc` 在 `auto` 模式下从 rel8 开始，
目标超范围才升级 rel32。

```asm
jmp near_label
db 0x90, 0x90
near_label:
```

产物：`EB 02 90 90`（rel8，跳 2 字节）。

```bash
tatum --no-config --branch-relax none -o out.bin in.asm
```

同样的源码产物变成 `E9 02 00 00 00 90 90`（固定 rel32）。

`loop`/`loope`/`loopne`/`jcxz`/`jecxz`/`jrcxz`
只有 rel8 形式，不参与松弛，
超范围报 `branch target out of range`。

## 6.6 前缀词：`rep` / `lock` / 段前缀

前缀词写在**语句首**，
与指令**同一语句**（不跨行），
不能叠加。

```asm
rep movsb
lock inc dword [rax]
repe cmpsb
```

产物：`F3 A4` `F0 FF 00` `F3 A6`。

可用前缀词：`rep`、`repe`/`repz`、`repne`/`repnz`、
`lock`，以及四个段寄存器名（段前缀词，只在 `bits 16`）。

### 段超越

段寄存器写在**方括号外**、
紧贴内存操作数：

```asm
bits 16
mov ax, es:[bx]
mov al, cs:[bx]
```

产物：`26 8B 07` `2E 8A 07`。

- 默认方言只接受方括号外的写法：`[es:bx]` 报
  `segment override must be written outside the brackets`。
- `--syntax=nasm` 下也接受 NASM
  的方括号内写法（`[es:bx]` 与 `es:[bx]` 同字节，
  ADR-0084）；段寄存器必须在方括号内首位。
- 整条指令最多一个段超越。
- 「前缀语句」写法 `es mov ax, [bx]` 报错——这是刻意的偏离，
  避免同一件事有两种写法。

### 段前缀词（隐含内存访问）

`xlat`/`lods*`/`movs*`/`cmps*`
的源操作数由指令隐含（`DS:[SI]` 或 `DS:[BX+AL]`），
没有方括号可挂，此时段寄存器可作**语句首词**：

```asm
bits 16
cs xlatb
ss lodsb
cs movsb
```

产物：`2E D7` `36 AC` `2E A4`。

- 只对 `xlat`/`xlatb`、`lods*`、`movs*`、`cmps*` 开放。
- `stos*`/`scas*` 拒绝：
  它们唯一的内存访问是 `ES:[DI]`，而 ES 不可超越：

  ```asm
  bits 16
  cs stosb
  ```

  报
  `error: the ES segment of 'stosb' cannot be overridden: its onlymemory access is ES:[DI]`。

- 有显式操作数时仍写 `cs:[bx]`，不要写前缀词。

## 6.7 远指针与近间接分支（`bits 16`）

```asm
bits 16
jmp 0x1234:0x5678
call 0x1234:0x5678
jmp far [bx]
call far [bx]
les ax, [bx]
lds ax, [bx]
jmp ax
call ax
jmp [bx]
```

产物：`EA 78 56 34 12` `9A 78 56 34 12` `FF 2F` `FF 1F` `C4 07` `C5 07` `FF E0` `FF D0` `FF 27`。

- 远指针的字节序是**先 off16、后 seg16**；
  `seg` 必须是 16 位常量，`off` 可以是含符号的表达式（求值为绝对地址、
  `org` 参与，ADR-0027）：
  `org 0x7C00` 下的 `jmp 0x1000:target`（`target` 在 `0x7C05`）
  → `EA 05 7C 00 10`。
  段侧写符号报 `far pointer segment must be a constant`。
- `jmp far <seg>:<off>` 里的 `far` 是冗余但允许的。
- `jmp far [mem]` = `FF /5`，`call far [mem]` = `FF /3`；
  **远间接必须写 `far`**，`far` 不会被静默丢弃。
- 近间接：`jmp r16/mem` = `FF /4`，
  `call r16/mem` = `FF /2`；裸内存按 16 位默认宽度编码，
  `word` 等价，可与段超越组合（`jmp es:[bx]` = `26 FF 27`）。
- 16 位下远指针只有 m16:16，`dword` 前缀报错；
  `bits 32` 下 `les eax, [eax]` = `C4 00`、`les ax, [eax]` = `66 C4 00`。
- `bits 32`/`bits 64` 的 `jmp far [mem]`（m16:32 / m16:64）
  尚未实现，报 `'far' is only valid for far pointer operands`。

## 6.8 EVEX 装饰符

装饰符紧贴操作数，按位置生效：
掩码与舍入只允许目的操作数，
广播只允许 ModRM.rm 的内存操作数。

```asm
cpu avx512f
vmovdqu32 zmm0{k1}{z}, [rax]
vaddps zmm1, zmm2, dword [rax]{1to16}
vaddss xmm1{rn-sae}, xmm2, xmm3
vaddps zmm1{k1}{z}, zmm2, zmm3
```

产物：`62 F1 7E C9 6F 00` `62 F1 6C 58 58 08` `62 F1 6E 18 58 CB` `62 F1 6C C9 58 CB`。

| 装饰符 | 位置 | 说明 |
| --- | --- | --- |
| `{k1}`–`{k7}` | 目的操作数 | 写掩码，编进 `EVEX.aaa` |
| `{z}` | 目的操作数（紧跟掩码） | 零化，`k0` 目的不允许 |
| `{1toN}` | ModRM.rm 的内存操作数 | 广播，N 必须与向量宽度/元素宽度匹配 |
| `{sae}` | 目的操作数 | 只接受 SAE 的形式才能用 |
| `{rn-sae}`…`{rz-sae}` | 目的操作数 | 舍入模式，只接受 ER 的形式才能用 |

写错位置报错而不是静默忽略；
数量不匹配也给专门诊断：

```asm
cpu avx512f
vaddps zmm1, zmm2, dword [rax]{1to8}
```

报
`error: invalid broadcast count '{1to8}' for 'vaddps' (vector width64, element 4 bytes)`。

**权限不能互推**：`vaddps`/`vdivps`/`vsqrtps` 属 ER（可带舍入，
裸 `{sae}` 报错）；`vmaxps`/`vminps`/`vgetexpps`
属 SAE（只收裸 `{sae}`）；`vrangess`/`vrangesd` 两者都不收。
出现装饰符时即使操作数是 xmm/ymm 也强制走 EVEX 编码。

## 6.9 VSIB：gather / scatter

变址位置可以放向量寄存器（VSIB），
用于 `vgather*`/`vscatter*`；
此时向量寄存器只能作变址、不能作基址。

```asm
cpu skylake-avx512
vgatherdps zmm1{k1}, [rax+zmm2]
```

产物：`62 F2 7D 49 92 0C 10`。

宽度组合由助记符决定、不能自由选：`dps/dd`、
`qpd/qq` 的变址与目的（scatter 为源）
同宽；`dpd/dq` 的变址元素是 dword；
`qps/qd` 的变址比目的宽一档。
掩码 `{k}` 可省略（省略时 `EVEX.aaa=0`，
与 NASM 字节一致，SDM 视为非法），`{z}` 一律拒绝。

---

# 第 7 章 指令清单

## 7.1 覆盖规模

| 指标 | 数值 |
| --- | --- |
| `tools/insns.dat` 数据行 | 3094 行（含注释） |
| 编码形式 | 2465 个 |
| 助记符 | 1205 个 |

指令表是单一数据源：
`tools/gen_insn_tables.py` 生成 `src/lang_insn_tables.h`，
新增指令只改数据文件。
完整形式表以 `tools/insns.dat` 为准，本章只给按族的索引。

## 7.2 条件码

`jcc`、`setcc`、`cmovcc` 共用同一套条件码：

| 条件 | 别名 | 含义 |
| --- | --- | --- |
| `o` / `no` | — | 溢出 / 未溢出 |
| `b` | `c`、`nae` | 低于（无符号） |
| `ae` | `nb`、`nc` | 不低于 |
| `e` | `z` | 相等 |
| `ne` | `nz` | 不等 |
| `be` | `na` | 不高于（无符号） |
| `a` | `nbe` | 高于（无符号） |
| `s` / `ns` | — | 符号位为 1 / 0 |
| `p` | `pe` | 奇偶为偶 |
| `np` | `po` | 奇偶为奇 |
| `l` | `nge` | 小于（有符号） |
| `ge` | `nl` | 不小于 |
| `le` | `ng` | 不大于（有符号） |
| `g` | `nle` | 大于（有符号） |

## 7.3 按族的索引

| 族 | 说明与代表助记符 |
| --- | --- |
| 数据传送 | `mov`、`movabs`、`lea`、`push`、`pop`、`xchg`、`bswap`、`movsx`/`movzx`、`cmovcc`、`setcc` |
| 算术逻辑 | `add`/`adc`/`sub`/`sbb`、`and`/`or`/`xor`、`cmp`/`test`、`inc`/`dec`/`neg`/`not`、`imul`/`mul`/`div`/`idiv` |
| 移位旋转 | `shl`/`sal`/`shr`/`sar`、`rol`/`ror`/`rcl`/`rcr` |
| 位操作 | `bt`/`bts`/`btr`/`btc`、`bsf`/`bsr`、`popcnt`、`lzcnt`/`tzcnt` |
| 转换 | `cbw`/`cwde`/`cdqe`、`cwd`/`cdq`/`cqo` |
| 控制转移 | `jmp`/`call`/`ret`（`retn`）/`nop`/`int`/`int3`/`syscall`、`jcc`、`loop`/`loope`（`loopz`）/`loopne`（`loopnz`）/`jcxz`/`jecxz`/`jrcxz` |
| 串操作 | `movs*`/`cmps*`/`stos*`/`lods*`/`scas*`/`ins*`/`outs*`/`xlat`/`xlatb`，可配 `rep`/`repe`/`repne` |
| 标志与系统 | `clc`/`stc`/`cmc`、`cld`/`std`、`lahf`/`sahf`、`hlt`/`ud2`、`cpuid`/`rdtsc`/`rdmsr`/`wrmsr`、`lgdt`/`lidt`/`sgdt`/`sidt`、`sldt`/`str`/`smsw`/`lmsw`/`lldt`/`ltr`/`verr`/`verw` |
| x87 | `fld`/`fst`/`fstp`/`fild`/`fistp`/`fisttp`、`fadd`/`fsub`/`fmul`/`fdiv` 族、`fcom`/`fucom` 族、`fxch`、`fldz`/`fld1`、`fstsw`/`fnstsw` |
| MMX | 70 个助记符（`paddb` 一族、`pmullw`、`pack*`、`pshufw` 等，含 SSE/SSE2 追加的 MMX 形式） |
| SSE / SSE2 | 标量浮点 `addss`/`addsd` 等、打包浮点 `addps`/`addpd` 等、打包整数 `padd*`/`psub*`/`pcmpeq*`/`punpck*` 等、`movaps`/`movups`/`movdqa`/`movdqu` |
| SSE3 / SSSE3 / SSE4 | `haddps`/`movsldup`/`lddqu`、`pshufb`/`phadd*`/`pmaddubsw`/`palignr`、`blend*`/`dpps`/`roundps`/`pmovsx*`/`pmovzx*`/`ptest`/`pcmpistri` |
| AVX / AVX2 | `vaddps` 等三操作数形式、`vmovdqu`/`vmovnt*`、`vperm2f128`/`vpermilps`/`vmaskmovps`、`vpadd*`/`vpshufb`/`vpmaskmovd` |
| AVX-512（EVEX） | `vaddps`/`vpaddd`/`vpxord`、`vmovdqu8/16/32/64`、`vpbroadcastd/q`、`vpslld`/`vprold`/`vpsllvq`、`vpternlogd/q`、`vshufi32x4`、`vpermi2d`/`vpermt2d`、`vscalefps`/`vgetexpps`/`vrcp14ps`、`vplzcntd`/`vpconflictd`、`vcompressps`/`vexpandps`、`vpmovdb` 族 |
| AVX-512 掩码寄存器 | `kand`/`kandn`/`kor`/`kxor`/`kxnor`/`kadd`/`knot`/`kshiftl`/`kshiftr`/`kunpck*`/`ktest`/`kortest`/`kmov` |
| gather / scatter | `vgatherdps`/`vgatherdpd`/`vgatherqps`/`vgatherqpd`、`vpgatherdd`/`dq`/`qd`/`qq`、`vscatter*`、`vpscatter*`、AVX512PF 的 16 个预取形式 |
| 其他 | 位计数/CRC/字节序（`crc32`/`bswap`）、随机数（`rdrand`/`rdseed`）、端口 I/O（`in`/`out`/`ins*`/`outs*`）、缓存控制（`prefetch*`/`clflush`/`clflushopt`） |

**取向**：这是「常用子集」，不是全指令集。
AVX-512 覆盖 EVEX 首批与 BW/DQ/CD/ER/PF/VL 的主要族；
3DNow! 无数据行；
六种对象格式（ELF/COFF/ Mach-O 各 32/64 位）均已支持，见第 8 章。

---

# 第 8 章 输出

## 8.1 flat binary（默认）

```bash
tatum --no-config -f bin -o out.bin in.asm
```

- 各段按首次出现顺序拼接，
  段内按语句顺序，段间无对齐填充。
- 地址 = `org 基址 + 段在输出中的偏移 + 段内偏移`；
  `resb` 写零。
- 不给 `-o` 时写标准输出（Windows 下为二进制模式）。

## 8.2 ELF64 目标文件

```bash
tatum --no-config -f elf64 -o m.o m.asm
```

- 产出 ELF64 ET_REL；
  符号值为节内偏移，地址由链接器决定。
- 节属性、`global`/`extern`、重定位在这里才有意义。
- 内存操作数默认 RIP 相对；
  `[rel ...]`/`[abs ...]` 可显式覆盖。
- `org`、`bits 16`、
  `global`/`extern` 之外的 flat-only 特性会报错。

写入形态 → 重定位类型：

| 写入形态 | 重定位 | 加数 |
| --- | --- | --- |
| `db`/`dw`/`dd`/`dq sym+off` | `R_X86_64_8/16/32/64` | `off` |
| `mov r64, sym` | `R_X86_64_64`（强制 movabs 形式） | 0 |
| `mov r32, sym` | `R_X86_64_32` | 0 |
| 直接 `call`/`jmp`/`jcc sym` | `R_X86_64_PLT32` | `disp − 4` |
| 内存 `[sym+off]`（默认 RIP 相对） | `R_X86_64_PC32` | `off − 4` |
| `[abs sym]` | `R_X86_64_32S` | 0 |
| `$` 写入数据/立即数 | 对节符号重定位 | 节内偏移 |

`常量 − sym` 的语义是「符号恒以正号参与」
（链接结果 = S + addend），与 NASM 一致。

## 8.3 调试信息（`-g`）

`-g` / `--debug-info` 让汇编模式在对象文件里附调试信息。
配置文件键同名（布尔），命令行覆盖配置；
**无 `-g` 时对象字节零变化**（ADR-0099
/ ADR-0101）。

| 格式 | 调试信息 | 主要节 |
| --- | --- | --- |
| `-f elf32`、`-f elf64` | DWARF 3 | `.debug_info`、`.debug_abbrev`、`.debug_line`、`.debug_aranges` 及对应重定位节 |
| `-f macho32`、`-f macho64` | DWARF 2 | `__DWARF` 段的 `__debug_abbrev`、`__debug_info`、`__debug_line`、`__debug_str`；节 flags `0x02000000` |
| `-f win32`、`-f win64` | CodeView 8 | `.debug$S`（签名 4 + f3/f4/f2/f1 子节）与 `.debug$T`（签名 4 + `LF_ARGLIST` / `LF_PROCEDURE`）；节 flags `0x42100040` |

三族都给 CU/compiland 记录源文件与代码地址范围，
行表把每条产生字节的语句映射到源行。
坐标来自 `LangAsmSpans` + `LangSrcMap`：
两段式流程带 `--line-markers` 时回指原始源行，
否则用喂给汇编器的输入行。
对 DWARF（ELF 与 Mach-O），CU 的 `DW_AT_name` 与唯一的 `file_names` 表项
还跟随管辖首个产出字节的 `.text` 语句的 `%line` 标记：标记带文件名时用它，
无标记时回退到输入路径；
多个文件名的标记仍共用这一条表项。
CodeView 保留输入路径。ELF 的地址字段走重定位；
Mach-O 写节内偏移且 `nreloc=0`、
字符串用 `DW_FORM_strp`、不产 `__debug_aranges`；
win 的符号记录是 `S_OBJNAME` / `S_COMPILE2` / `S_LABEL32`。
这些都是**语义对拍**（producer 与绝对路径不同，
不承诺逐字节与 NASM 相同）。

限制：局部变量与类型 DIE、`.debug_frame` 不在范围内；
`-f bin` 报 `CL006`，
`-E` / `--emit-asm` / `--dump-tokens` 也报
`CL006`（`--debug-info requires an assembling mode`）。

### 8.3.1 展开信息（`.cfi_*`，ADR-0282）

在 `--syntax=nasm` 且对象格式为 ELF（`-f elf32`/`-f elf64`）时，核心调用帧指令会生成 ELF `.eh_frame` 节：

| 指令 | 含义 |
| --- | --- |
| `.cfi_startproc` / `.cfi_endproc` | 开启 / 关闭一个帧；每个帧产出一条 FDE |
| `.cfi_def_cfa <reg>, <off>` | 定义 CFA = 寄存器 + 偏移 |
| `.cfi_def_cfa_register <reg>` | 只改 CFA 寄存器 |
| `.cfi_def_cfa_offset <off>` | 只改 CFA 偏移 |
| `.cfi_offset <reg>, <off>` | 记录保存在 `CFA + off` 的寄存器（须为数据对齐因子的倍数） |
| `.cfi_register <reg>, <reg>` | 记录保存在另一寄存器中的寄存器 |
| `.cfi_restore <reg>` | 把寄存器恢复为 CIE 规则 |
| `.cfi_remember_state` / `.cfi_restore_state` | 压入 / 弹出规则集 |

```sh
cat > f.asm <<'EOF'
bits 64
section .text
global _start
_start:
.cfi_startproc
push rbp
.cfi_def_cfa_offset 16
.cfi_offset rbp, -16
mov rbp, rsp
.cfi_def_cfa_register rbp
pop rbp
ret
.cfi_endproc
EOF
tatum --syntax nasm -f elf64 -o f.o f.asm
tatum-link -o app -e _start f.o
```

该节可分配、只读、8 字节对齐；`tatum-link` 会合并所有对象的 `.eh_frame` 输入，
对相同 CIE 去重并重写 FDE 的 CIE 指针。帧外指令、输入结束时仍未闭合的帧、
非 ELF 格式、未支持的 `.cfi_*` 名字（`.cfi_lsda`、`.cfi_personality` 等）
以及畸形操作数都报 `AS301`。不生成 `.debug_frame`、`.eh_frame_hdr`、
personality 与 LSDA；非 NASM 方言不接受 `.cfi_*`。

## 8.4 清单（listing）

```bash
tatum --no-config -f bin -l out.lst -o out.bin in.asm
```

```text
; tatum listing for in.asm
; format bin
    1  0000                           bits 16
    2  7C00                           org 0x7C00
; section .text
    3  7C00                           section .text
    4  7C00  B8 34 12                 start: mov ax, 0x1234
    5  7C03  00 7C                    dw start

; symbols (1)
name              value  sec    line
start             7C00   .text  3

; xref (1)
symbol            refs
start             5:4 A

; stats (1 section)
name              size  stmts  insns   data
.text             0005      3      1      1
; total           0005      5      1      1
```

- 表头两行（文件名、格式），
  段标记 `; section <名>` 在段变化时出现。
- 行号 5 列右对齐；地址列 = 基址 + 拼接偏移 + 段内偏移，
  列宽按文件末尾位宽（`bits 16` 4 位、
  `bits 64` 8 位）。
- 机器码两位大写十六进制、单空格分隔，每行最多 8 字节，
  超出续行；`nobits` 节的 `res*` 留空。
- 源码列是记号的规范化文本（`mov dx, msg`、`[bp+si]`）。
- 空行与注释不产生记录；宏展开逐条记录，行号取源位置。
  **要看真正的源行号与宏名，
  预处理那一步要加 `--line-markers`**：

  ```bash
  tatum --syntax=nasm --line-markers -o x.pp a.asm && tatum --no-preprocess -f bin -l x.lst -o x.bin x.pp
  ```

  带标记时表头多出 ` (source a.asm)`，
  行号是**源文件**的行号（宏体语句取调用点行，
  与 `__LINE__` 同口径），
  宏体与 `%rep` 里的语句在源码列之后标出完整**展开链**：
  `; <- %m <- @2 <- %outer` 读作「来自 `m`，
  它在 `outer` 的第 2 轮里」，`%rep` 用 `@<轮次>` 表示，
  链深上限 8（超出以 `...` 结尾）。
  不带标记时行号是预处理产物 `.pp` 的行号——两段式流程里宏一展开，`.pp` 行号与源码就对不上了。

- 语句之后是**符号表**与**交叉引用**两节（ADR-0028）：
  符号表按定义顺序，`value` 与地址列同一算法与列宽；
  交叉引用只列被引用过的符号，
  每处引用给 **`行:列 访问标记`**（ADR-0062 / ADR-0065，
  列是标识符记号的起始列、1 起），
  按 `(行, 列)` 升序——同一行出现两次就记两条（`db msg - msg`
  → `4:8 A, 4:14 A`）。访问标记四类：`R` 读、`W` 写、
  `RW` 读改写（`add [msg], 1`）、
  `A` 只取地址不访存（`lea rax, [msg]`、`mov eax, msg`、
  `dq msg`、跳转目标）；`W` 只给「指令不读这个值」的目的。
  空表只留一行 `; symbols (0)` / `; xref (0)`。

- 最后是**统计信息**一节（ADR-0060）：按段给 `size`（字节）
  与 `stmts`/`insns`/`data`（三列都是「条」），
  末行 `; total` 是总计。`stmts` 按展开后的语句计，
  与清单行一一对应——它减去 `insns` 与 `data`
  就是布局类语句（`section`/`org`/`align`/`global`/`extern`/`type`/`res*`/`bits`/`cpu`
  与纯标签行）。`align` 归布局类（它写填充字节但不是指令），
  `nobits` 段与空段照列。

限制：展开链只给名字与 `%rep` 轮次，
每层自己的调用点位置不写（只给最外层的行号），
也不给 `%rep` 的总轮数；
落在宏体内的交叉引用只到行、不带列（列是展开文本里的列，
没有源意义）——`msg 5:8, 9` 就是「宏外一处带列、
宏内一处只有行」，按源文件行号升序排；
交叉引用不区分读/写（本语言没有可写符号）。

## 8.5 诊断转储

`--emit-asm` 把语句 IR 渲染成规范化文本（一条语句一行），
`--dump-tokens` 输出词法记号流。
两者都不产二进制，且与 `-f elf64`、`-l` 互斥。
它们的用途是看清「宏展开后汇编器到底收到什么」。

---

# 第 9 章 诊断与限制

## 9.1 诊断格式

```text
in.asm:4:9: error: undefined symbol 'msg'
```

`文件:行:列: 级别: 消息`。
宏展开出错时附带展开链（以 note 输出），
指向的是原始源位置而不是展开后的虚拟位置。

一次汇编运行会报**多条**错误：词法、
语法、执行三层各自在层内继续、层间不级联，
汇编层两趟内都继续收错；一条失败语句只报一条。
条数上限默认 20，`--max-errors <n>` 改上限、
`--max-errors 0` 表示不限制；
达到上限后工具补一条
`too many errors (limit N), stopping` 并停止继续收集。
纯文本预处理的 `-E` 路径不受这个上限约束（它逐行扫、逐行报）。

**按码抑制**：`warning` 与 `note`
可以按码或按前缀关掉——`--suppress AS014`、
`--suppress PP`（可重复，值内可逗号分隔）。
环境变量 `TATUM_SUPPRESS` 与配置文件 `"suppress": [...]` 同义，
三处取**并集**（环境变量 → 配置文件 → 命令行，只做加法、
没有 `--unsuppress`）。`error` **不可抑制**：
写 `--suppress PP071` 会直接报 `error[CL017]` 并退 2，
而不是静默失效。抑制是**原地丢弃**——既不输出也不计数；想知道当前生效表，
看 `--show-config actual` 的 `suppress` 键（ADR-0057）。

**看得见但不算数**：加上 `--show-suppressed` 后，
运行末尾会补一条统计，说明这次丢弃了多少条、分别是什么码：

```console
$ tatum --suppress PP072 --show-suppressed a.s -o a.bin
tatum: note[CL020]: suppressed 1 diagnostic: PP072 x1
```

计数按**实际命中的码**分行（写 `--suppress PP`
时也报 `PP071 x3, PP072 x12` 而不是 `PP x15`），
顺序是首次命中；不同码超过 32 个时末尾标 `+N more codes`。
这条统计**不受抑制影响**（写了 `--suppress CL` 也照发），
否则自查手段会被抑制本身关掉。
退出码不变（ADR-0059）。

**按文件抑制不做**：`--suppress` 是整次运行生效的，
而 Tatum 一次只编一个文件，所以它本来就是「这个文件」
的粒度；需要「不同文件不同规则」时，
按文件分次调用并各自带抑制参数（ADR-0059 D1）。

**警告提升（`-W/-w` 族，ADR-0100）**：
`warning` 可按码或两位前缀提升为 `error`，
级别在计数前改写，码与文案不变；提升后计入退出码 1、
受 `--max-errors` 约束，并**不产出文件**：

```console
$ tatum --no-config -E -Werror warn.s
warn.s:1:1: error[PP072]: hello
```

`-Werror` / `-w+error` 提升全部 warning，
`-Wno-error` / `-w-error` 取消；
`-Werror=<码\|前缀>` / `-w+error=<码\|前缀>` 按规格提升，
`-Wno-error=<码\|前缀>` / `-w-error=<码\|前缀>` 取消该规格的覆盖。
精确码优先于两位前缀，同级后写覆盖前写。
`-Wno-<码\|前缀>` / `-w-<码\|前缀>` 是 `--suppress` 的别名，
走同一张三来源并集；**抑制先于提升**，被抑制的码不会被提升成 error。
`note` 永不提升，`error` 不可抑制。
规格只用 Tatum 的 11 个两位前缀或五位码（不照搬 NASM
的 `user` / `pp-*` 语义类）；
纯 enable（`-WPP072`）、未登记规格、
只指向 error/note 的规格都报 `CL023` 并退 2。本族只有短选项写法，
**没有配置键**，也不接 `--disasm`（组合报 `CL006`）。

常见诊断（原文，便于检索）：

| 消息片段 | 含义 |
| --- | --- |
| `operand size required for '<mn>'` | 内存操作数缺宽度前缀 |
| `size prefix requires a memory operand` | 宽度/`strict` 前缀写在了非内存/非立即数位置 |
| `value N out of range for db` | 数据值域超出 |
| `undefined symbol` | 符号未定义 |
| `duplicate symbol` | 同一完整名重复定义 |
| `local label '.x' without preceding non-local label` | 局部标签先于普通标签 |
| `org must be the first assembly statement` | `org` 位置不对 |
| `requires 80186, which is not enabled by cpu '8086'` | `cpu` 门控 |
| `instruction '...' requires SSE4.1, which is not enabled by cpu '...'` | 指令集门控 |
| `branch target out of range` | `loop`/`jcxz` 等 rel8-only 分支超范围 |
| `instruction '...' is not available in N-bit mode` | 该形式的模式门控挡住（`bits 32` 的 `les`、`bits 64` 的 `pusha`） |
| `far pointer segment must be a constant` | 远指针的段侧写了符号（偏移侧可以写） |
| `segment override must be written outside the brackets` | 段超越写在方括号内 |
| `'global' requires an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)` | flat binary 用了 `global`/`extern` |
| `section attributes require an object format (elf64, win64, macho64, elf32, win32, macho32 or omf)` | flat binary 写了节属性 |
| `COFF (win64) has no 8-bit relocation` | win64 下 8/16 位字段要写符号 |
| `Mach-O (macho64) has no 32-bit absolute relocation` | macho64 下 `dd sym` / `mov eax, sym` / `[abs sym]` |
| `format 'win64' requires bits 64` | 非 64 位模式配了 `-f win64` |
| `format 'macho64' requires bits 64` | 非 64 位模式配了 `-f macho64` |
| `format 'elf32' requires bits 32` | 32 位格式配了 `bits 16`/`bits 64`（三个格式同一句式） |
| `elf32 has no 64-bit relocation` | 32 位格式下 `dq sym`（win32/macho32 同句式） |
| `COFF (win32) has no 16-bit relocation` | win32 下 `db`/`dw` 引用符号 |
| `format 'omf' requires bits 16 or bits 32` | `-f omf` 配了 `bits 64`（`AS283`） |
| `OMF (omf) has no N-bit relocation in N-bit mode; use 16-bit fields, 32-bit fields or near call/jmp` | `-f omf` 下用了 8/64 位字段或该位宽不支持的符号引用（`AS020`） |
| `'SEG' requires a 16-bit field` | `-f omf` 下 `SEG` 用在 `dd`/`dq` 或 32/64 位立即数字段（`AS020`） |
| `SEG requires an absolute segment or 16-bit OMF output` | `--syntax nasm` 下对可重定位符号用 `SEG`，但不是 `-f omf`（`AS282`） |
| `group is only supported with --syntax nasm and -f omf` | `group` 用在其他方言或输出格式（`AS284`） |
| `group member 'x' is not a defined segment` | `group` 成员不是此前出现的节（`AS284`） |
| `--debug-info requires an object format (not bin)` | `-g` 配 `-f bin` 或非汇编模式（`CL006`） |
| `invalid optimization level '...'` | `-O` 取值非法：非数字、负数、空值或 `-Oz`（`CL022`） |
| `warning '...' is enabled by default; use -Wno-... to disable it` | `-W/-w` 纯 enable（`CL023`）；非法规格或只指向 error/note 的规格同码 |

## 9.2 已知限制

**模式侧的缺口**：

- 远指针的符号与重定位未
  实现（远指针必须是常量）。
- `bits 32` 的 `moffs` 仍用 32 位偏移之外的写法：
  `mov eax, [0x1234]` 走 ModRM 绝对地址（7 字节）
  而不是 `A1 id`（5 字节），语义相同。
- `bits 32` 的远指针立即数只有 `seg:off16`；
  `seg:off32` 与 `jmp`/`call far [mem]` 的 m16:32 未实现。
- `les`/`lds` 的远指针内存操作数按 16 位宽度登记，
  写 `word` 或省略均可，
  写 `dword` 报 `operand size mismatch`。
- 8086 清单里唯一没有写法的助记符是 `esc`。

**刻意的偏离**（不是缺陷）：

| 写法 | NASM | Tatum | 理由 |
| --- | --- | --- | --- |
| `push word 0x1234` | 接受 | 报错 | 立即数宽度由形式与值域决定 |
| `[es:bx]` | 接受 | 默认方言报错（nasm 方言接受） | 段超越只有一种写法 |
| `es mov ax, [bx]` | 接受 | 报错 | 同一件事不给两种写法 |
| `cs stosb` | 静默编 `2E AA` | 报错 | ES 不可超越，前缀被硬件忽略 |
| `cs` 独占一行 | 编出裸前缀字节 | 报错 | 前缀词不跨行 |
| `loop` 超 rel8 | 静默截断 | 报错 | 截断是隐蔽错误 |
| `smsw ax` | 漏发 `0x66` | 发 `0x66` | 字节必须表达源码写的宽度 |
| `sldt rax` | 丢 REX.W | 保留 REX.W | 同上 |

## 9.3 与 NASM 的差异速查

| 主题 | NASM | Tatum |
| --- | --- | --- |
| 注释 | `;` | `//` 与 `/* */`；`;` 是语句分隔符 |
| 常量 | `equ` | `#const` |
| 宏 | `%macro`/`%endmacro` | `#macro NAME() { }` |
| 条件 | `%if`/`%endif` | `#if () { }`（前缀与块都不同） |
| 重复 | `%rep`/`%endrep` | `#repeat (n) { }` |
| `DUP` | `db 4 dup(0)` | `resb 4`（或 `#repeat`） |
| `$` 填充 | `times 510-($-$$) db 0` | 同样支持（`times` + `$`/`$$`，ADR-0073）；`resb` 的计数仍必须是常量 |
| 段 | `section .text` | 同名同义（`segment` 不是别名） |
| `org` 位置 | 可在代码之后（回算） | 必须是第一条汇编语句 |
| `short`/`near` 提示 | 支持 | 不支持（自动松弛） |
| 段超越 | `cs:[bx]`、`es mov`、前缀独占行 | 默认方言只有 `es:[bx]`（nasm 方言也收 `[es:bx]`），或隐含访问用前缀词 |
| 简写内存尺寸 | 可省 | 必须写 `byte`/`word`/`dword`/`qword` |
| 8086 短编码 | 64 位模式也选 `93`/`04`/`A0` | 只在 `bits 16` 生效（64 位字节零变化） |

---

# 第 10 章 文本预处理方言：nasm、masm、asm86

## 10.1 何时使用它们

`--syntax=nasm` 在一条命令中先运行 `%` 文本预处理器再汇编（`-E` 单独运行预处理器）；`--syntax=masm` 与 `--syntax=asm86` 同样先运行 MASM 文本预处理器（`MACRO`/`REPT`/`IF`/`INCLUDE`）。默认 `--syntax=tatum` 没有文本预处理器。`%` 预处理器只做文本替换与生成，不认识汇编语句：它的输出就是文本，除非同一命令继续汇编或用 `--no-preprocess` 重新输入，否则不会产生机器码。

- 给别的工具生成配置/表格/代码文本（`--syntax=nasm -E`）；
- 处理历史遗留的 `%` 或 MASM 宏脚本。

含 `%` 宏的源码用 `--syntax=nasm`（MASM 方言用 `--syntax=masm`/`asm86`）；`-E` 只出展开文本，`--no-preprocess` 汇编已展开文本。把 `%` 宏源码直接喂给默认 `tatum` 方言会在第一个 `%define` 报 `AS165`（消息指向 `#` 指令或 `--syntax=nasm`），而 `--syntax=nasm` 下写 `#macro` 报 `LX004`——这是选错方言的典型症状。

## 10.2 最小示例

```text
%define WIDTH 8
db WIDTH
%assign n 1
db n
%rep 3
db 0xAA
%endrep
```

产物（文本）：

```text
db 8
db 1
db 0xAA
db 0xAA
db 0xAA
```

```text
%macro pair 2
    %1 %2
%endmacro
pair mov, eax
%if 1
db 1
%endif
```

产物：

```text
    mov eax
db 1
```

## 10.3 指令总览

**单行宏**

| 指令 | 作用 |
| --- | --- |
| `%define` / `%idefine` | 定义单行宏（`i` 版大小写不敏感） |
| `%xdefine` / `%ixdefine` | 定义时立即展开再保存 |
| `%assign` / `%iassign` | 定义数值型单行宏 |
| `%undef` | 删除单行宏 |
| `%unmacro` | 删除多行宏 |
| `%+` | 记号拼接 |
| `%?` / `%??` / `%00` | 宏名、宏参数计数等内建记号 |

**字符串与记号**

`%defstr`（数值转字符串）、`%deftok`（字符串转记号）、
`%strcat`、`%strlen`、`%substr`、`%str`。

**多行宏**

| 指令 | 作用 |
| --- | --- |
| `%macro` / `%imacro` / `%rmacro` / `%irmacro` | 定义多行宏（含递归版） |
| `%endmacro` | 结束多行宏定义 |
| `%rotate` | 轮转参数 |
| `%exitmacro` | 从宏内提前退出 |
| `%local` | 宏内局部标签 |
| `%%label` | 每次展开唯一的局部标签拼写 |

**循环与条件**

| 指令 | 作用 |
| --- | --- |
| `%rep` / `%endrep` / `%exitrep` | 重复块 |
| `%if` / `%elif` / `%else` / `%endif` | 条件块 |
| `%ifdef` / `%ifndef` / `%ifmacro` / `%ifnmacro` | 按存在性判断 |
| `%ifidn` / `%ifidni` / `%ifnidn` / `%ifnidni` | 按记号相同判断 |
| `%ifempty` / `%ifnempty` | 按空判断 |
| `%ifnum` / `%ifnnum`、`%ifstr` / `%ifnstr`、`%iftoken` / `%ifntoken` | 按类型判断 |
| `%ifenv` / `%ifnenv`、`%ifctx` / `%ifnctx` | 按环境变量、上下文判断 |

`%elif` 与上面每个 `%ifxxx` 都有对应的 `%elifxxx` 形式。

**文件与上下文**

| 指令 | 作用 |
| --- | --- |
| `%include` | 包含文件（`-I` 追加搜索目录） |
| `%pathsearch` | 搜索文件并定义宏 |
| `%depend` | 记录依赖（配合 `-M`） |
| `%push` / `%pop` | 上下文栈 |
| `%error` / `%warning` / `%fatal` | 用户诊断 |
| `%dnl` | 丢弃本行剩余内容 |

**预定义宏**：`__FILE__`、`__LINE__`、`__COUNTER__`。

完整语义见 [`macro-system.md`](./macro-system.md)，
逐条语法与边界见 [`keywords.md`](./keywords.md)。

---

# 第 11 章 配套工具

## 11.1 BIOS 移植器

`tools/bios-port/masm2tatum.py`
把 IBM 5150 的 MASM 源码 `temp/PCBIOS.ASM` 直译成原生 tatum 源码，
用于验证 8086 能力覆盖。

```bash
python tools/bios-port/masm2tatum.py temp/PCBIOS.ASM -o temp/pcbios.asm
```

它做三类改写：段字段 → 绝对偏移（`word [0x42]`）、
段超越 → 方括号外写法、
`XLAT CS:表` → `cs xlatb`。

## 11.2 ROM 校验

`tools/bios-port/verify_rom.py`
把产物与原始 ROM 逐字节比对，报告语义差异、
编码差异、结构差异与长度差；
`tools/bios-port/cmp_rom.py` 给逐条对照表。

## 11.3 外部核对

| 工具 | 用途 |
| --- | --- |
| `tests/compare_nasm/nasm_diff.py` | 8086 对拍矩阵，与 NASM 逐例比对字节 |
| `tests/compare_nasm/iced_check.py` | 用 iced-x86 反汇编 Tatum 产物，核对「长度和」「助记符」「寄存器未降级」 |

两者都缺依赖时 SKIP（退出码 77），
不阻塞其他测试。

## 11.4 链接可执行文件（tatum-link）

`tatum-link` 按输入目标文件的魔数与位宽分派：
COFF AMD64/I386 → Windows PE32+/PE32（ADR-0219 / ADR-0222），
ELF64/ELF32 ET_REL → Linux x86-64/x86 ET_EXEC（ADR-0220 / ADR-0222），
Mach-O 64/32 MH_OBJECT → macOS MH_EXECUTE（ADR-0221 / ADR-0222）。
所有形态都输出固定基址、无 CRT 的程序；同一链接内不得混用三种格式（`LK013`），
也不得混用 32 位与 64 位（`LK023`）。

```sh
# PE32+：未定义符号从 -l 指定 DLL 的导出表解析，生成 IAT 与 FF 25 桩
tatum -f win64 -o app.obj app.asm
tatum-link -o app.exe -e start -l kernel32 app.obj

# PE32：同一套流程，IAT 槽 4 字节、桩为 FF 25 绝对地址
tatum -f win32 -o app32.obj app32.asm
tatum-link -o app32.exe -e start -l kernel32 app32.obj

# ELF64 静态：不给 -l，产物无解释器、无 .dynamic
tatum -f elf64 -o app.o app.asm
tatum-link -o app -e _start app.o

# ELF32 静态：默认基址 0x08048000，无解释器
tatum -f elf32 -o app32.o app32.asm
tatum-link -o app32 -e _start app32.o

# ELF64 动态：从 glibc 的 .dynsym 解析函数导入，生成 .plt/.got.plt/.rela.plt
tatum-link -o app -e _start -l c app.o
./app

# ELF32 动态：.rel.plt + DT_PLTREL=DT_REL，默认解释器 /lib/ld-linux.so.2
tatum-link -o app32 -e _start -l c app32.o
./app32

# Mach-O 64 静态：直接 syscall 退出，产物带 ad-hoc 签名
tatum -f macho64 -o app.o app.asm
tatum-link -o app -e _start app.o
./app

# Mach-O 32 静态：结构同上，现代 macOS 不运行 i386，仅用于结构验证
tatum -f macho32 -o app32.o app32.asm
tatum-link -o app32 -e _start app32.o

# Mach-O 64 动态：从 /usr/lib/libSystem.B.dylib 解析函数导入
# （在 macOS 11+ 磁盘上没有该 dylib 时，从 SDK 的 libSystem.B.tbd 存根读取）
tatum-link -o app -e _start -l system app.o
./app
```

| 选项 | 说明 |
| --- | --- |
| `-o <file>` | 输出可执行文件（必需） |
| `-e <symbol>` | 入口符号（必需） |
| `-l <name>` | PE：导入 DLL；ELF：共享库名；Mach-O：dylib 名。可重复 |
| `-L <dir>` | 库搜索目录，可重复 |
| `--subsystem <name>` | PE 子系统：`console`（默认，3）、`windows`（2）、`efi_application`（10）、`efi_boot_service_driver`（11）、`efi_runtime_driver`（12）；未知名字与 ELF/Mach-O/OMF 报 `LK009` |
| `--image-base <addr>` | 镜像基址；64 位默认 PE `0x140000000`、ELF `0x400000`、Mach-O `0x100000000`；32 位默认 PE `0x400000`、ELF `0x08048000`、Mach-O `0x1000`；ELF 镜像基址加镜像长度越过位宽时报 `LK008` |
| `--lma-base <addr>` | 仅静态 ELF：`PT_LOAD` 段的物理加载地址（`p_paddr = addr + 段偏移`），`p_vaddr` 不变；非 ELF 输出或带 `-l` 时报 `LK009`，越过位宽报 `LK008` |
| `--dynamic-linker <path>` | ELF 解释器，64 位默认 `/lib64/ld-linux-x86-64.so.2`，32 位默认 `/lib/ld-linux.so.2`；Mach-O 下报 `LK009` |
| `-T`、`--script <file>` | 声明式链接脚本子集（`ENTRY`、`SECTIONS`、每节 VMA/LMA、`AT`、`ALIGN`、表达式）；仅静态 ELF64/ELF32 或 ELF/COFF 的 `--oformat=binary` |
| `--keep-section <name>` | 按真实名字保留指定输入节并合成 `__start_<stem>`/`__stop_<stem>` 边界符号；可重复 |
| `-shared` | PE32/PE32+：带 `IMAGE_FILE_DLL` 与 `.edata` 导出的 DLL（隐含 `--reloc`）；ELF64：带导出 `.dynsym` 的 `ET_DYN` 共享对象 |
| `-pie` | 仅 ELF64：`ET_DYN` 位置无关可执行文件，必须 `-e` |
| `--reloc` | 仅 PE：`.reloc` 基址重定位表（ASLR）并清除 `IMAGE_FILE_RELOCS_STRIPPED` |
| `--export <name>` | 导出符号；可重复；PE DLL 或 ELF64 `-shared`（ELF 省略时导出全部全局/弱定义） |
| `--def <file>` | 配合 `-shared` 从 MSVC `.def` 子集（`LIBRARY`、`EXPORTS`、`name[=internal][ @ordinal][ DATA]`）读取 PE DLL 导出 |
| `--soname <name>` | 仅 ELF64 `-shared`/`-pie`：`DT_SONAME`（`-shared` 默认取输出文件名基本名） |
| `-g`、`--emit-symtab` | 调试透传：静态 ELF64/ELF32 输出 `.symtab`/`.strtab` + `.debug_*`，静态 PE32+/PE32 输出 `.debug$S`/`.debug$T`；静态与动态（`-l`）Mach-O 输出原生 `LC_SYMTAB`/`LC_DYSYMTAB` 符号表（已定义符号 + `N_UNDF` 导入项）；动态 ELF/PE 链接、OMF、KEX 与 binary 输出报 `LK009` |

ELF 共享库搜索顺序：`-L` 目录 → 64 位 `/lib64` → `/usr/lib64`
→ `/lib/x86_64-linux-gnu` → `/usr/lib/x86_64-linux-gnu`
→ `/lib` → `/usr/lib`，或 32 位 `/lib/i386-linux-gnu`
→ `/usr/lib/i386-linux-gnu` → `/lib32` →
`/usr/lib32` → `/lib` → `/usr/lib`；候选名包括原名、
`lib<name>.so`、`.so.6`、`.so.1`，按目标 ELF class 过滤，
非 ELF 文件（如链接脚本）跳过。动态链接采用立即绑定，支持函数与仅 `GOTPCREL`
的 ELF64 数据导入，直接数据引用与 TLS 符号报 `LK017`；GOT 系列重定位报 `LK016`。

Mach-O 动态库搜索：`-l system`（或 `System`/`libSystem`）
解析到 `/usr/lib/libSystem.B.dylib`；若该路径不是磁盘上的文件（macOS 11+），
`tatum-link` 回退到 `$SDKROOT/usr/lib`、Command Line Tools/Xcode SDK 或某个
`-L` 目录下的 `libSystem.B.tbd`，并从这个 TAPI 文本存根读取导出（记录的加载名
仍是 `/usr/lib/libSystem.B.dylib`）。其他名字先 `-L`，再 `/usr/lib`、
`/usr/local/lib`、`/System/Library/Frameworks`。动态链接采用立即绑定，
支持函数与 `OBJECT` 数据导出（`__got` 指针槽、不生成 `__stubs`），TLS 符号报 `LK017`；两种形态都写 `LC_LOAD_DYLINKER`、
`LC_MAIN`、`LC_BUILD_VERSION`、一组空的
`LC_DYLD_INFO_ONLY`/`LC_DYSYMTAB`/`LC_SYMTAB` 与 ad-hoc 签名（静态映像还记录
`LC_LOAD_DYLIB /usr/lib/libSystem.B.dylib`，让 macOS `dyld` 接受 `LC_MAIN`）。

数据导入与本地执行 TLS：PE `__imp_<name>` 解析为 IAT 槽 VA，不生成 `.text` 桩；ELF64 仅当全部
引用为 `GOTPCREL` 时导入 `OBJECT` 符号（清零 `.got` 槽 + `.rela.dyn` 中的 `R_X86_64_GLOB_DAT`）；
Mach-O 通过 `__got` 导入 `OBJECT` 导出。ELF64 本地执行 TLS 使用 `.tdata`/`.tbss`（带
`SHF_TLS`/`STT_TLS`）与 `expr wrt ..tpoff`（`R_X86_64_TPOFF32`），链接器生成 `PT_TLS`；
`-shared`/`-pie` 以 `LK035` 拒绝。`tatum-ar` 也可把 Mach-O 64/32 对象打包为 Darwin/BSD 归档
（`__.SYMDEF SORTED` 索引、`#1/<len>` 长名），`tatum-nm` 按内容魔数列出 ELF、COFF、Mach-O 与
OMF 对象及其归档。

退出码：`0` 成功、`1` 链接错误、`2` 用法错误；
诊断前缀 `LK`，输出到 stderr。不支持 CRT、
copy relocation、符号版本、惰性绑定与 16 位；
`-g` 为静态 ELF64/ELF32 与 PE32+/PE32 透传调试信息，并合并来自 `.cfi_*` 的 ELF `.eh_frame`
（Mach-O `-g` 报 `LK009`）；
PE ASLR（`--reloc`）、PE DLL 导出（`-shared`、`--export`、`--def`）与 ELF64
`-shared`/`-pie` 已按选项表支持（无 `DT_HASH`/`DT_GNU_HASH`，无版本脚本；
不支持的重定位报 `LK035`，非法导出定义报 `LK034`）；Mach-O 的惰性绑定、
`chained fixups` 与 arm64 见 ADR-0219 D5 的后续阶段。
32 位 Mach-O 只做结构验证，现代 macOS 不提供 i386 运行时。

---

# 附录 A 关键字与宏清单

## A.1 lang 元语句（16 条）

| 元语句 | 类别 |
| --- | --- |
| `#const` | 定义 |
| `#var` | 定义 |
| `#expr` | 定义 |
| `#macro` | 定义 |
| `#local` | 定义 |
| `#ident` / `#sym` | 标识符合成 |
| `#if` / `#elseif` / `#else` | 条件 |
| `#while` / `#repeat` / `#for` | 循环 |
| `#break` / `#continue` / `#return` | 跳转 |

内建查询：`defined(name)`、`is_macro(name)`。
`#for` 头部关键字：`in`、`step`。

## A.2 lang 伪指令

| 伪指令 | 作用 |
| --- | --- |
| `db` / `dw` / `dd` / `dq` | 整型数据，1/2/4/8 字节 |
| `float` / `double` | IEEE-754 数据，4/8 字节 |
| `resb` / `resw` / `resd` / `resq` | 保留空间 |
| `align` | 段内对齐（可带填充字节） |
| `org` | 起始地址（必须是第一条汇编语句） |
| `section` | 切段 / 声明节属性 |
| `bits` | 位宽 16 / 64 |
| `cpu` | 能力上限 |
| `global` / `extern` | 符号绑定（仅对象格式） |
| `type` | 符号类型：`function` / `object`（仅对象格式） |

## A.3 修饰符与前缀词

| 记号 | 位置 | 作用 |
| --- | --- | --- |
| `byte` `word` `dword` `qword` `tword` | 内存操作数前 | 显式宽度 |
| `strict byte\|word\|dword\|qword` | 立即数前 | 强制立即数编码宽度 |
| `far` | 内存操作数前 / `<seg>:<off>` | 远指针 |
| `rel` / `abs` | 方括号内 | RIP 相对 / 显式绝对 |
| `rep` `repe` `repz` `repne` `repnz` `lock` | 语句首 | 前缀词 |
| `es` `cs` `ss` `ds` | 方括号外（nasm 也可方括号内）或语句首 | 段超越 / 段前缀词 |

## A.4 保留的寄存器名

`al cl dl bl ah ch dh bh spl bpl sil dil`、`ax cx dx bx sp bp si di`、
`eax ecx edx ebx esp ebp esi edi`、`rax rcx rdx rbx rsp rbp rsi rdi`、
`r8`–`r15`（含 `b`/`w`/`d` 后缀）、`es cs ss ds`、`xmm0`–`xmm15`、
`ymm0`–`ymm15`、`zmm0`–`zmm31`、`k0`–`k7`、`st`/`st(0)`–`st(7)`。

## A.5 当前**不支持**的关键字

| 写法 | 状态 |
| --- | --- |
| `segment` / `ends` / `assume` / `group` | 不存在（`segment .text` 会被当成本地标签） |
| `.code` / `.data` / `.model`（MASM 简化段） | 不存在（首字符 `.` 触发「点开头」语法错误） |
| `end` / `equ` / `dup` / `offset` / `ptr` / `short` / `near` | 不存在 |
| `include`（原生 tatum） | 不存在 |

## A.6 preproc 指令

见 10.3 节的四张表；
关键字全集另见 [`keywords.md`](./keywords.md)。

---

# 附录 B 示例索引

| 主题 | 位置 |
| --- | --- |
| 最小程序、引导扇区 | 1.2、1.3 |
| 语句分隔、注释、续行 | 3.1、3.2、3.3 |
| 字面量 | 3.5 |
| 常量、变量、带参函数 | 4.2、4.3、4.4 |
| 宏、参数类别、默认值、变参 | 4.5 |
| `#local` 防撞名 | 4.6 |
| 条件、三种循环、跳转 | 4.7、4.8、4.9 |
| 卫生与解析时机 | 4.10 |
| 标签、数据、浮点、`resb`、`align` | 5.1–5.5 |
| `org` / `section` / `bits` / `cpu` / `global` | 5.6–5.10 |
| 前向引用与 `$` | 5.11 |
| 内存寻址（64/16 位） | 6.2 |
| 宽度前缀、`strict` | 6.3、6.4 |
| 分支松弛 | 6.5 |
| 前缀词、段超越、段前缀词 | 6.6 |
| 远指针、近间接 | 6.7 |
| 装饰符、VSIB | 6.8、6.9 |
| 输出格式、调试信息与清单 | 8.1–8.5 |
| 文本预处理方言（`--syntax=nasm\|masm\|asm86`） | 10.2 |
