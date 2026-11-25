---
title: NASM 3.02 源码架构分析
doc_id: COMPARE-NASM-ARCH
version: 0.4
status: Draft
owner: funnyddq
last_reviewed: 2026-11-25
source_of_truth: false
---

# NASM 3.02 源码架构分析

分析对象：`C:\Users\marcv\src\nasm`，版本 `3.02`，HEAD `fbdc88565ccccfa0e8c69b21b1953d1eded02e89`（2026-08-19）。
分析方式：只读通读源码与内部文档、构建文件、数据表、ChangeLog / doc/changes.src、golden 测试集，并对关键结论做行号级复核。
规模实测：核心目录（`asm/ include/ x86/ output/ disasm/ nasmlib/ stdlib/ common/ config/`）约 6.86 万行；其中 `asm/preproc.c` 25.8 万字节、`asm/assemble.c` 12.2 万字节、`x86/insns.dat` 48.5 万字节、`output/outelf.c` 11.9 万字节。

## 一、总体判断

NASM 是一个**1990 年代设计范式 + 持续 30 年增量演进**的 x86 汇编器：核心资产是「单一指令集数据源 + 多遍松弛收敛 + 清晰的模块/后端边界 + 稳定的语法与二进制输出兼容」；主要负担是「过渡态未清理的接口双轨、16 位段模型编码、DOS/TASM 兼容分支、Perl 代码生成链、全局静态后端状态、测试覆盖严重偏斜」。

它不是一个"架构优雅但没人用"的项目，也不是"全是补丁的泥球"：其架构选择高度贴合"独立、可嵌入、输出与 GAS 不同但被生态广泛依赖的 x86 汇编器"这一历史定位；今天的问题大多来自定位延续，而非原始设计错误。

## 二、设计思想

1. **模块化、主程序充当总线**。`doc/internal.doc:3-32` 明确声明目标是"modular, re-usable x86 assembler, can be embedded in other programs"，并要求 `preproc.c / parser.c / assemble.c / labels.c / listing.c / outform.c / *out.c` 之间"do not directly inter-communicate except through the main program"。实际代码基本遵守：前端通过 `insn` / `expr` / `operand` 等结构体和 `struct ofmt` / `struct dfmt` 函数表交互。
2. **数据驱动而非硬编码指令**。`x86/insns.dat`（四列：助记符、操作数类型、字节码串、CPU 标志）、`x86/regs.dat`、`x86/iflags.ph` 是唯一真相源；Perl 脚本生成汇编表、反汇编表、opcode 枚举、名称表、寄存器表。`doc/changes.src:2815-2817` 记载了这一设计初衷："a new instruction can be added by adding it *only* to insns.dat"。目前新增 AVX-512/APX 指令仍主要靠改数据表。
3. **以多遍收敛代替靠猜测的定址**。`include/nasm.h:1510` 定义 `PASS_INIT / PASS_FIRST / PASS_OPT / PASS_STAB / PASS_FINAL`；`asm/nasm.c:1817-1940` 的循环中 `PASS_OPT` 可重复，靠 `global_offset_changed` 与 `stall_count` 检测收敛（`LIMIT_STALLED` / `LIMIT_PASSES`，超限报 `ERR_UNDEAD` 并提示递归 EQU、宏滥用）。`doc/changes.src:3306-3311` 记录了 0.93 时代"EA 尺寸跨遍变化导致 pass1/pass2 指令长度不一致"的经典 bug，这是该机制的直接历史动因。
4. **前端与输出格式解耦，但保持编译期可裁剪**。`struct ofmt`（`include/nasm.h:985`）/`struct dfmt`（`:1201`）是纯函数表 + 元数据；`output/outform.h:63-233` 用 `OF_ALL / OF_DOS / OF_UNIX / OF_ONLY / OF_NO_*` 宏在编译期决定编译哪些后端，没有动态插件。这与"随发行版附带全部格式、单进程单输出文件"的模型一致。
5. **兼容性与可诊断性优先于内部纯粹性**。`-t` TASM 兼容、`warnings.dat` 的数十个 `*-legacy` / `*-deprecated` 类别（如 `pp-macro-params-legacy` 明说 "bug-compatibility ... strange and highly context-dependent"）、`%pragma preproc sane_empty_expansion yes` 这类"可选择脱离历史行为"的开关，体现"宁可保留旧语义，也要给用户迁移路径"的治理思路。

## 三、系统框架

入口与调度：

```
asm/nasm.c:638 main()
  ├─ 两阶段 parse_cmdline()（先定输出/调试格式，再校验参数）
  ├─ 三种模式：仅依赖 / 仅预处理 / 正常汇编
  └─ asm/nasm.c:1786 assemble_file()
       while (!pass_final()):
         pp_reset() → pp_getline() → parse_line()
                    → forward_refs() → process_insn() → cleanup_insn()
         每遍：ofmt->reset() / ofmt->section(NULL)
         最终遍：assemble() 真正 emit；此前只做 insn_size()
```

分层：

| 层 | 主要文件 | 职责 |
|---|---|---|
| 主程序与选项 | `asm/nasm.c`、`common/` | 命令行、多遍调度、文件管理、错误汇总 |
| 预处理 | `asm/preproc.c`、`asm/pptok.dat`、`asm/pragma.c` | 宏（单行/多行）、条件、`%include`、`%line`、依赖收集；`pp_getline()` 在 `:8979` |
| 解析与求值 | `asm/parser.c`（`:713 parse_line`）、`asm/eval.c`、`asm/exprlib.c`、`asm/stdscan.c` | 行 → `insn`；递归下降表达式求值；前向引用/重定位用 `expr` 向量表达 |
| 符号与段 | `asm/labels.c`、`asm/directiv.c` | 标签/EQU/全局符号、`[section]`、`[bits]`；在 `PASS_STAB` 调 `ofmt->symdef()` |
| 指令编码 | `asm/assemble.c`、`x86/*` | `find_match()`（`:2932`）评分选模板；`calcsize()`（`:1435`）算长度；`gencode()`（`:2402`）写字节；`process_insn()`（`:4157`）按遍次分派 |
| 输出与调试 | `output/out*.c`、`output/outform.c`、`output/codeview.c`、`output/dwarf.h`、`output/stabs.h` | 11 类对象格式、3 类调试格式；`ofmt->output()` 在 `cleanup()` 阶段真正落盘 |
| 辅助库 | `nasmlib/`（SAA/RAA/hashtbl/rbtree/strlist/file/crc/md5）、`stdlib/`（系统函数补齐） | 可突破单次 malloc 上限的分块数组、侵入式红黑树、CRC64 哈希等 |
| 反汇编 | `disasm/`（disasm.c/prefix.c/sync.c/ndisasm.c） | 与汇编器共享指令数据和 `libnasm.a`，行为层独立为 `libdis.a` |

后端数据流：`parse_line` → `process_insn` → `out(struct out_data *)`（`asm/assemble.c:339`）→ `dfmt->linenum()` / listing / 宏调试 → `nasm_ofmt_output()`（`:271`，新旧接口转换）→ `ofmt->output()` → `cleanup()` 生成文件。对象后端在掌握段索引后会**反向**调用 `dfmt->debug_output()`（如 `output/outelf.c:1113`、`outmacho.c:557`）写 DWARF 行号。

### 3.1 遍数的实测代价：预处理器每遍都要重跑

`pp_reset()` 在遍循环体内，因此「多遍」意味着源码被**重读、重词法、重展开**
同样多次。`-Ov` 会把这件事直接打印出来（`asm/nasm.c` 的 `pass_count()` 反算
`A+B+C`）：

```
$ nasm -O0 -Ov -f bin -o /dev/null tiny.asm
tiny.asm: info: assembly completed after 1+2+2 passes
```

`tiny.asm` 只有两行（`bits 32` / `mov eax, 1`），照样 5 遍。实测六份源
（2026-11-22，NASM 3.02，Windows，每项取 3 次最小值；复现脚本
`tools/probes/nasm_passes/run.py`）：

| 源 | 源行数 | 展开行数 | 遍数 `-O0` | 遍数 `-Ox` | 全量 `-O0` | 全量 `-Ox` | 仅展开 `-E` | 仅汇编 `-a` |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `tiny.asm`（2 行裸指令） | 2 | 3 | 5 | 5 | 0.01 s | 0.01 s | 0.01 s | 0.01 s |
| `rep.asm`（`%rep 300000`） | 4 | 300004 | 5 | 5 | 1.50 s | 1.53 s | 0.16 s | 1.72 s |
| `heavy.asm`（`%rep` + `%if` + `%assign`） | 10 | 300004 | 5 | 5 | 5.1–6.9 s | 5.1–6.9 s | 0.88 s | 1.88 s |
| `plain.asm`（30 万条 `mov`） | 300001 | 300002 | 5 | 5 | 1.80 s | 1.84 s | 0.22 s | 1.71 s |
| `mac.asm`（6 万次单行宏） | 60007 | 300002 | 5 | 5 | 1.64 s | 1.63 s | 0.30 s | 2.22 s |
| `jumps.asm`（2000 组前向 `jmp`） | 6001 | 6002 | 5 | **2004** | 0.07 s | **33.38 s** | 0.02 s | 0.06 s |

三点结论：

1. **遍数是常量，与源码规模无关**：六份源里最小的两行、最大的 30 万行，`-O0` 都是 5 遍
   （全部按 `-f bin` 量，该格式的下限见 §3.1.1）。
   优化的只是 `PASS_OPT` 的重复次数——`jumps.asm` 在 `-Ox` 下跑了 **2004 遍**，
   耗时 33.38 s，是 `-O0` 的 476 倍；而同一份源按 `-E` 物化后走 `-a` 只需 0.06 s。
2. **重复展开的成本取决于 pp 有多重**：`heavy.asm` 全量 5.1–6.9 s（跨进程波动大）、
   跳过展开 1.88 s，即 **63%–73%** 的时间在把同一次展开重算 5 遍；而 `plain.asm`
   （每行只是切词再拼回）只浪费 5%。所以「重跑 pp 很贵」这句话只在宏/条件密集时成立。
3. **物化不是普遍加速**：`-E` 落盘 + `-a` 消费，只有 pp 真的贵时才划算
   （`heavy.asm` 1.8–2.5×）；pp 便宜时反而更慢——`mac.asm` 0.65×、`rep.asm` 0.80×、
   `plain.asm` 0.94×，因为 `-a` 要重新读入一份比原文大得多的展开文本
   （`rep.asm`：43 字节源 → 3.9 MB 展开）。**收益来自「少算一遍 pp」，不是来自「少做一遍 I/O」**。

#### 3.1.1 遍数模型：下限 4 遍，没有「固定 2 趟」

遍数由 `asm/nasm.c:1817-1832` 的状态机决定，一共六态、三条转移规则
（枚举见 `include/nasm.h:1510-1517`）：

```
case PASS_INIT:  _pass_type = PASS_FIRST;            // 无条件
case PASS_OPT:   if (global_offset_changed) break;   // 原地再来一遍
default:         _pass_type++;                       // FIRST/STAB/FINAL 各前进一档
```

只有 `PASS_OPT` 才检查 `global_offset_changed`，`PASS_FIRST → PASS_OPT` 是
**无条件**推进的，因此 `PASS_OPT` 至少执行一次；再加上必走的 `PASS_STAB` 与
`PASS_FINAL`，**结构性下限就是 4 遍**，与 `-O` 档位、与源码内容都无关。`-Ov`
打印的 `1+A+B` 里，首位 `1` 是 `print_final_report()` 写死的字面量
（`asm/nasm.c:1771-1785`），`A` 是优化遍数，`B` 恒为 `STAB+FINAL`。

同一份两行源，换格式就把下限抬到 5（`tools/probes/nasm_passes/pass_model.py`）：

| 输出格式 | `-O0` | `-Ox` |
| --- | --- | --- |
| `-f bin` | `1+2+2` = 5 | `1+2+2` = 5 |
| `-f elf64` | `1+1+2` = 4 | `1+1+2` = 4 |
| `-f win64` | `1+1+2` = 4 | `1+1+2` = 4 |
| `-f macho64` | `1+1+2` = 4 | `1+1+2` = 4 |

多出来的这一遍在 `-f bin` 自己身上：`output/outbin.c:1191-1192` 只在
`!pass_first()` 时调用 `bin_define_section_labels()`，这些段起始标签首次创建被
`asm/labels.c:515-519` 的 `created || ...` 记成一次 change，于是 `PASS_OPT` 再转一圈。
其余三种格式在首遍之后没有新标签，第一遍 `PASS_OPT` 就收敛。

`-O` 档位不改变下限，只改变 `PASS_OPT` 的重复次数。16 组「前向 `jmp` + 130 字节
填充」的源上：

| 档位 | 遍数 | 档位定义（`include/nasm.h`） |
| --- | --- | --- |
| `-O0` | `1+2+2` = 5 | `OPTIM_LEVEL_0`：`STRICT_INSTR + STRICT_OSIZE + STRICT_OPER + NO_JMP_RELAX`（`:838-840`，注释 `0.98 behavior`） |
| `-O1` | `1+2+2` = 5 | `OPTIM_LEVEL_1`：把 `STRICT_OPER` 换成 `NO_Jcc_RELAX`，另加 `DISABLE_FWREF`（`:843-845`，`0.98.09 behavior`） |
| `-O2` / `-Ox` | `1+17+2` = 20 | `OPTIM_ALL_ENABLED`（0），正向松弛全开 |

打开的松弛就是上界的来源：目标未知时 `jmp_match()` 按 rel8「乐观」处理
（`asm/assemble.c:739-742`，注释 `Be optimistic in pass 1`），装不下就长大，
长大又移动后面所有标签，于是再收敛。**每遍只吃下一级收缩**，所以遍数随级联
线性长（`-O2`，`-f bin`）：

| 组数 n | 1 | 2 | 4 | 8 | 16 | 32 | 2000 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 遍数 | 5 | 6 | 8 | 12 | 20 | 36 | **2004**（33.38 s） |

护栏在 `asm/nasm.c:1904-1930`：`LIMIT_STALLED` / `LIMIT_PASSES` 超限报
`ERR_UNDEAD` 并提示递归 EQU、宏滥用，所以「无上界」在工程上是被截断的。

「固定 2 趟」的说法有三个来源，都不是在讲总遍数：语义上确实是两段——`asm/assemble.c:7-8`
声明入口为 `insn_size()`（非最终遍）与 `assemble()`（最终遍），`:4080` 按
`pass_final()` 分派，`PASS_STAB` / `PASS_FINAL` 的注释直接写着
`original pass 1` / `original pass 2`（`include/nasm.h:1515-1516`）；`-O0`/`-O1`
的语义至今锁在 0.98 上，而 0.98.09 的变更记录把它们描述为
**strict two-pass assembly**（`doc/changes.src:2255-2273`）；`doc/internal.doc`
的 pass one / pass two 叙述也是那一代接口。3.02 的手册正文只说
**optional multi-pass optimizer**（`doc/lang.src:899-906`），`doc/*.src` 里检索不到
「NASM is a two-pass assembler」。

#### 3.1.2 物化为什么不等价：三组可复现实验

不能简单缓存这份展开物，原因是它并非源文本的纯函数。三组源，真汇编与 `-E`
给出不同结论（脚本同上，第 4 节）：

| 源 | 真汇编产出 | `-E` |
| --- | --- | --- |
| `%assign off $-$$` + `db off` | `90 01`（`off` = 1） | `rc=1`：`error: '$' not supported in preprocess-only mode` |
| `%if (here - $$) == 5` | `00 00 00 00 00 11`（条件成立） | `rc=1`：`error: symbol references not supported in preprocess-only mode` |
| `%if __?PASS?__ == 2` → `db 0xAA` / `%else db 0xBB` | `AA` | `rc=0`，展开成 `db 0xBB` |

机制在 `asm/eval.c:917-944`：预处理器做表达式求值时直接读 `location`（`$` / `$$`）
并调 `lookup_label()` 查符号表，只有 `location.known == false`（即 `-E` 模式）
才在 `:926-931` 报 `not supported in preprocess-only mode`。`%if` 走的
`evaluate(ppscan, ...)`（`asm/preproc.c:3211`）读的就是「这一遍此刻」的符号位置。
`__?PASS?__` 则是 `asm/preproc.c:8614-8638` 每遍重定义的宏（依赖收集 0、
预备遍 1、最终遍 2、仅预处理 3），`doc/stdmac.src:244-251` 明文文档化并建议别用。

所以「先展开一次、再汇编 N 遍」对 NASM 不是优化，而是换了一个语言子集：上表
前两行在 `-E` 下根本编不出来，第三行即使编得出来，得到的也是预备遍的文本。
NASM 的应对是把物化做成**用户显式选择的**两步（`-E` 落盘 + `-a` 消费），默认
仍每遍重跑；内存占用与源码规模无关，代价是 CPU 乘以遍数。

对 Tatum 的意义：默认 `asm` 流水线是「物化一次、只展一遍」，而 Tatum 的 pp
不读汇编状态（没有 `$`、没有遍号宏），所以这个选择不丢语义，只少付了上面
这笔「灵活性税」。反过来说，哪天给 Tatum 加 `__?PASS?__` 或让 `%if` 读 `$`，
默认流水线就必须退化成每遍重跑，否则那个语义是假的。

## 四、功能模块要点

- **预处理器**：`pp_getline()` → `pp_tokline()` → `do_directive()`；include 栈 `istk`、条件栈 `Cond`、宏栈 `mstk`；`%rep` 用无名多行宏实现；`deadman` 计数器防无限展开。每遍 `pp_reset()` 完全重置状态，保证多遍确定性。
- **表达式系统**：`expr` 是 `{type, value}` 向量（`include/nasm.h:349`），`EXPR_UNKNOWN` 表示前向引用，`EXPR_WRT` / `EXPR_SEGBASE` 承载重定位语义；`expr_class()` 分类，`evaluate()` 按递归下降处理。
- **指令匹配**：`enum match_result`（`asm/assemble.c:24-67`）把失败原因和成功"模糊度"统一为有序枚举，`find_match()` 扫描该 opcode 的所有模板取最高分、`MOK_GOOD` 提前退出；`matches()` 依次过滤操作数类型/decorator、前缀、尺寸、CPU 等级、模式与特殊前缀。
- **输出后端**：`outbin/outelf/outcoff/outmacho/outobj/outaout/outas86/outieee/outaoutb/outieee/outdbg` 等，其中 COFF/win32/win64 共用一个文件（`output/outcoff.c`），ELF32/64/x32 三份 `struct ofmt` 共享回调，Mach-O 用 `struct macho_fmt` 参数化。DWARF/STABS 以头文件形式被 ELF 与 Mach-O 包含（实现重复），CodeView 独立在 `output/codeview.c`。
- **构建**：`configure.ac`（autoconf ≥ 2.71）+ 38 个 `autoconf/m4/pa_*.m4` 自定义探测宏；`Makefile.in:288-395` 定义 Perl 生成链；`Makefile.in:271-273` 说明生成物随发行版分发，因此最终用户无需 Perl；`Mkfiles/msvc.mak`、`openwcom.mak` 覆盖无 autoconf 环境。作为"永远交叉汇编 x86"的工具，configure 只有 build/host，没有 `--target`。

## 五、实现特色

1. **单一数据源、双形态生成表**：同源数据生成汇编用 `nasm_instructions[]` 与反汇编用 `ndisasm_itable[map][opcode]`，保证汇编/反汇编语义一致，又各自优化查找方式（`include/insns.h:39-45`）。
2. **尺寸与代码生成双解释同一字节码流**：`calcsize()` 与 `gencode()` 都逐项解释 `itemplate->code`，前者累加长度、后者写字节，二者结果必须一致（不一致即报错）。这是多遍定址的关键不变式，也是明显的重复实现。
3. **评分式模板匹配 + 提前退出**：线性扫描所有模板，用有序枚举选最优，错误信息按 `MERR_*` 顺序优先报告——兼顾正确性、诊断质量和性能。
4. **为超大规模源设计的自研容器**：SAA 按 64KB 分块、RAA 分层 trie（每层 2^11）、侵入式红黑树、CRC64 哈希、完美哈希生成器。这些在 64 位系统上部分已非必需，但支撑了"处理超大汇编文件"的历史需求。
5. **警告分类与迁移开关**：`asm/warnings.dat` + `warnings.pl` 生成 GCC 风格 `-W/-Wno-`，把历史行为显式降级/升级；3.00 起弃用 `$` 十六进制前缀、64 位隐式 `DEFAULT ABS`，配合弃用警告过渡。
6. **golden 测试 + 压缩基准 + 多优化级别对比**：`travis/` 有 2913 个 JSON 描述符（实测 11335 条测试条目，其中 4003 条为预期错误），`tools/travis/nasm-t.py` 支持 `.xz` 压缩参考文件和二进制逐字节比较；`align13.json` 用同一源对比 `-Ox/-O1/-O0`。

## 六、历史包袱（证据 / 影响 / 迁移成本）

| 包袱 | 代码证据 | 影响 | 迁移成本 |
|---|---|---|---|
| 旧后端接口双轨：`OUT_REL1/2/4/8ADR` + `out_data_legacy` | `include/nasm.h:81-92,134-146`（注释明说应删除）；`asm/assemble.c:252-337 nasm_ofmt_output()`；`output/outlib.h:36-45` | 新后端要理解两套语义；`size` 字段被复用为"到指令尾距离" | 高：11 个后端都要迁移 |
| `ofmt->reset` 形同虚设 | `include/nasm.h:1038-1041`；`output/nullout.c:22-25`；多数后端直接填 `null_reset` | 有状态后端（Mach-O/ELF）未真正复位，遍间状态残留风险 | 低—中 |
| 16 位段模型位编码 | `include/nasm.h:49-50,344-347`；`asm/assemble.c:303-306` 的 `tsegment \|= 1`；`:114-115` 的 XXX "replace the segment numbers with a structure" | 表达式求值、重定位处处耦合段号奇偶语义，与 64 位平坦模型冲突 | 高：牵动 eval/exprlib/全部后端 |
| DOS 与 TASM 残留 | `asm/preproc.c:1473`（^Z EOF）；`nasm.txt:141-143`（-Z）；`include/nasm.h:56-62`（Digital UNIX `#undef R_SP`）；`-t` 模式见 `asm/nasm.c:68`、`asm/parser.c:43-58` | 条件分支、token 哈希、标签判定分叉，现代用户基本无感 | 低—中（要照顾存量用户） |
| 固定上限与定长缓冲 | `MAX_OPERANDS=5`（`x86/insns-iflags.ph:55`）；`MAXPREFIX` 被编码进 token hash 位宽（`include/nasm.h:757,760-771`）；COFF 8/18 字符、Mach-O 16 字符；`char[64]/[128]/[2048]` 散落 | 新前缀/长符号/长路径受限；历史上多次截断类 bug | 中—高（`PPS_BITS` 牵一发动全身；格式字段本身不可改） |
| 后端全局静态状态 | `output/outmacho.c:187-199` 自陈 "should be cleaned up into either a structure or as function arguments"；`asm/nasm.c:69-74` 遍状态全局 | 不可重入、难嵌入、多实例不可能（与 `doc/internal.doc` 的嵌入愿景矛盾） | 中：边界清晰但工作量大 |
| Perl 代码生成链 | `Makefile.in:57-58,288-395`；`doc/changes.src:2042` 记录 Perl4-isms | 从源码构建需要 Perl；隐含排序契约（如 `asm/assemble.c:713` "jcc8 字节码必须排第一"） | 高：需保证生成结果字节级一致 |
| 隐式 hack / FIXME 沉积 | `asm/assemble.c:713,362,610`；`asm/labels.c:146,511`；`asm/parser.c:763-765,1294`；`output/outobj.c:1943`；`output/outelf.c:561,754`；`output/outmacho.c:565,686` | 局部可读性差、易误改 | 低—中（逐个处理） |
| 测试覆盖严重偏斜 | 实测 11335 条测试描述符中 `bin` 11160、`elf64` 33、`elf32` 8、`win64` 6、`win32` 5、`macho64` 4；`travis/*.json` 中无 ndisasm golden；`test/gas2nasm.py` 只做一次性转换 | 后端重定位/符号/DWARF 与反汇编器缺回归保护，恰是历史 bug 高发区 | 中：无需改产品代码 |
| 已定义但未接线的调试宏 API | `include/dbginfo.h:54-59`；前端已在 `asm/preproc.c:3378,7210,4781` 调用，但 ELF/Mach-O/CodeView 的 `.debug_smacros/.debug_include/.debug_mmacros` 均为 NULL | 宏级调试能力对用户不可用 | 低—中：选一个后端实现即可 |

**存续价值高的设计**：模块边界、数据驱动指令表、多遍收敛与停滞检测、可配置限制体系（`nasm_limit[]` + `--limit-*` + `%pragma limit`）、警告分类、golden 测试。这些不该在"重写"中丢掉。

## 七、如果今天从零设计

假设目标是"保持 NASM 语法与输出二进制兼容的现代 x86 汇编器"，我会做这些不同选择：

1. **单一指令描述 + 现代生成器**：用带类型检查的 DSL/JSON/YAML（或借鉴 LLVM TableGen）描述指令、编码、CPU 特性、操作数约束，由 Rust/Python 生成器同时产出编码器表、解码器表、文档、语法高亮和测试向量。取消对 Perl 的依赖；显式表达模板优先级，取代"jcc8 必须排第一"这类靠数据顺序的隐含契约。
2. **消除尺寸/发射双实现**：编码器只实现一次——先把指令发射到带 fixup 的段缓冲，再在松弛阶段按 fixup 重算位移并原地修补；或者让 `calcsize` 与 `emit` 由同一份声明式字节码描述自动派生。这样从机制上消灭"两遍长度不一致"整类 bug。
3. **显式上下文对象取代全局变量**：`AssemblerContext` 持有段表、符号表、诊断、当前 pass、输出格式实例；每个后端是带实例状态的 trait/接口对象，运行时注册，可重入、可在测试中并行创建多个实例；段号改成带类型的 `Location { section, offset, kind }`，彻底替换段奇偶位编码。
4. **结构化 IR 与 source map**：预处理输出带 span 的 token 流（token tree 宏展开），解析产出带跨度的 typed IR，表达式是显式 DAG（含重定位/段基/WRT 节点），诊断携带源码片段与宏展开链；这会让宏调试、IDE 跳转和错误信息质量大幅提升。
5. **诊断与容错**：一次汇编报告多个错误并支持恢复；错误码稳定可机器读取；`warnings.dat` 的角色由版本化诊断目录替代。
6. **输出层**：保留自包含的对象文件写入器（NASM 的确定性输出是重要资产），但把 ELF/COFF/Mach-O 的共同逻辑（段、符号、重定位）抽到一个参数化库——`output/outlib.h` 里已写好 `ol_*` 却无人使用，正好是这条路线的未完成原型。调试格式用独立库而非头文件复制 DWARF 实现。
7. **测试作为一等公民**：golden 覆盖所有后端；asm→obj→disasm 往返性质测试；与 GAS/LLVM 的差分测试；fuzz 解析器/宏展开器；CI 跑 sanitizer。
8. **工具化**：把核心做成可嵌入库 + CLI 薄壳，附带 LSP server；保持可无 libc 依赖的 WASI/嵌入式构建。

**取舍要说清楚**：从零重写会失去 30 年积累的"任意 NASM 语法都能汇编、生成字节完全一致"的兼容性——这是 NASM 最大的真实价值。因此更现实的路径不是推翻，而是"保持前端语义不变，逐步替换内部实现"，并用 golden 测试当安全网。

## 八、可落地的改进建议（按性价比排序）

1. **补测试盲区**（收益高、成本低）：给 ndisasm 加 golden 用例；补 ELF/COFF/Mach-O 的重定位、符号表、DWARF/CodeView 回归；引入 asm↔disasm 往返与 fuzz 差分；把 `test/changed.asm` 这类人工观察项迁移到 golden。
2. **完成旧接口迁移**：以 `struct out_data` 的现代字段（`toffset/tsegment/twrt/relbase`）为准，逐个后端去掉 `legacy.*`，删除 `OUT_REL1/2/4/8ADR` 与 `nasm_ofmt_output()`；顺带清理 `null_reset`。
3. **后端上下文化**：先把最混乱的 `outmacho.c` 的 `static` 全局收进 `struct macho_ctx` 并贯穿参数，再推广到其他后端；这让并行测试和库化成为可能。
4. **消除尺寸/发射不一致**：给 `calcsize()` 与 `gencode()` 加共享的属性测试（随机模板 × 随机操作数），并把长度不一致从报错升级为内部断言 + 详尽上下文。
5. **去掉隐式排序契约**：给 `itemplate` 增加显式优先级/标志字段，替换 `asm/assemble.c:713` 这类"必须排第一"的 hack。
6. **去 Perl 化**：先把现有生成物纳入可复现构建（固定生成脚本版本 + 字节级校验），再逐步用 Python/Rust 生成器替换；同步把 `MAXPREFIX`/`PPS_BITS` 与 token hash 布局解耦。
7. **段模型结构化**（长期、高成本）：按 `include/nasm.h:114-115` 的 TODO 用结构体替换段号奇偶编码，分阶段迁移 eval/exprlib/后端重定位；每阶段用 golden 测试守住输出等价。
8. **清理弃用层**：对 DOS/TASM/古后端按 2.16 移除 RDOFF 的先例逐个评估，先降级为 warning，再提供 `-t` 兼容开关的长期维护声明；不要无声删除。
9. **接通已有能力**：在 ELF 后端实现 `debug_smacros/debug_include/debug_mmacros`，让宏级 DWARF 真正可用；启用或删除 `output/outlib.h` 中未使用的 `ol_*` 基础设施。
10. **继续可配置化**：把剩余固定上限（宏参数已在 3.02 可配置）纳入 `nasm_limit[]` / `%pragma limit`，避免再次出现"10 字符指令名撑爆 MAX_SYMBOL"式问题。

## 九、结论

NASM 的架构可以被概括为：**一条清晰的预处理—解析—多遍编码—后端输出流水线，外加以数据表为真相源的代码生成体系，上面沉积了三十年为兼容而保留的过渡结构**。它最值得学习的是"用数据描述指令集、用多遍收敛解决前向引用、用函数表隔离格式差异"；最值得改进的是"未完成的接口迁移、靠位技巧表达的段语义、全局静态状态、以及几乎只测 bin 格式的测试体系"。从零设计应当保留前三者并现代化实现手段，但任何重写都必须以"字节级兼容 NASM 既有输出"为第一约束，否则会丢掉这个工具真正的护城河。
