---
title: Tatum 架构说明
doc_id: ARCH
version: 0.104
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
category: design
source_of_truth: true
---

# Tatum 架构说明

## 1. 模块划分

```
                    ┌─────────┐
                    │  main   │   tatum
                    └────┬────┘
                         ▼
                  ┌─────────────┐   ┌─────────┐
                  │     cli     │──▶│  opts   │  GNU 风格参数解析
                  └──────┬──────┘   └─────────┘
                         │           ┌─────────┐
                         │           │ config  │  JSONC 配置
                         │           └─────────┘
             --syntax + TatumOptions.mode（默认：tatum, assemble）
      ┌──────────────────┼────────────────────┐
      ▼                  ▼                    ▼
┌───────────────┐  ┌───────────────┐   ┌───────────────┐
│    preproc    │  │      lang     │   │   pipeline    │
│ % / MASM 文本 │  │   # 展开 +    │   │ preproc → lang│
└───────┬───────┘  └───────┬───────┘   └───────────────┘
        │                  │
        ▼                  ▼
┌───────────────┐  ┌─────────────────────────────────────┐
│    lexer      │  │ lang_lexer → lang_parser → lang_exec │
│    macro      │  │   → lang_ir → lang_asm → lang_obj    │
│    expr       │  │   （-d 时用 lang_disasm）             │
│    strutil    │  └─────────────────────────────────────┘
│    outfile    │
└───────────────┘

独立工具（各自链接 tatum_core + opts）：
  tatum-dbg   dbg — 交互式汇编前端（ADR-0052）
  tatum-link  link/ — link_coff|link_elf|link_macho|link_omf → link_merge → link_*_out
  tatum-ar    ar/ — ar_omf|ar_coff|ar_elf|ar_macho → ar_lib
  tatum-nm    nm/ — nm_main|nm_elf|nm_coff|nm_macho|nm_omf|nm_archive → link_elf/ar_lib (link_image, objfmt)
```

- `include/tatum/tatum.h`：公共 API（库化预留）。提供 `tatum_run_file`（按路径）与 `tatum_run_stream`（按已打开流，供标准输入使用）两个入口；`TatumOptions.syntax` 选择方言及其宏/展开阶段（ADR-0260）；`TatumOptions.mode` 选择执行模式（`TATUM_MODE_ASSEMBLE` 0 默认、`TATUM_MODE_PREPROCESS` 1 对应 `-E`、`TATUM_MODE_ASSEMBLE_NO_PREPROC` 2 对应 `--no-preprocess`）。
- `include/tatum/tatum_embed.h` / `tatum_embed.c`：无头 C11 嵌入 API Phase 1/2/3/4/5/6/7/8/9（TC-475/TC-477/TC-478/TC-479/TC-480/TC-481/TC-482/TC-483/TC-484，ADR-0281/ADR-0284/ADR-0285/ADR-0286/ADR-0287/ADR-0288/ADR-0289/ADR-0290/ADR-0291）。自包含公共头（仅 `<tatum/tatum.h>`、`stdbool.h`、`stddef.h`、`stdint.h`）；`src/tatum_embed.c` 是 `tatum_pipeline`/`tatum_asm` 内部接口的薄适配层：四种方言的内存内汇编（`preproc_run_mem_into` + `lang_run_image_opts`，支持 `bits`/`org`/`syntax`/`cpu_profile`）、带 flat binary `byte_offset` 的原始源码行跨度、收集式非 stderr 诊断 sink、单条 `lang_disasm_one` 反汇编及编码解剖字节段（`tatum_embed_disasm_anatomy` 基于 `lang_disasm_one_anatomy`），以及封装 `ExecCpu` 的不透明 `TatumEmbedCpu` 句柄（可配置平坦内存、按模式宽度的寄存器访问器、仅在提交时合并投递的单步写回调、带 `TATUM_EMBED_EXEC_UD` 的 CPU 配置门控、确定性 `CPUID`、可选 16 位段式实模式翻译与段超越/A20，以及 Phase 3：宿主端口 I/O 与陷阱回调、`INT`/`INT3`/`IRET` 实模式 IVT 投递、`STI`/`CLI`/`SYSCALL`、单向量 IRQ 注入、确定性指令/周期计数、全模式 halted 强制与带 `struct_size` 前缀处理的架构状态快照，以及 Phase 4：整数 ALU 补全（`AND`/`OR`/`XOR`/`TEST`/`NOT`/`NEG`、`SHL`/`SHR`/`SAR`、`LEA`、group-1 立即数）、`PUSHF`/`POPF`、`INTO`、段寄存器 `MOV`/`PUSH`/`POP`，以及经 IVT 向量 6 的实模式 `#UD` 投递与 `TATUM_EMBED_EXEC_FAULT`，以及 Phase 5：`ADC`/`SBB`/`XCHG`、带可移植 128 位辅助函数与经 IVT 向量 0 实模式 `#DE` 投递的 `MUL`/`IMUL`/`DIV`/`IDIV`（平坦模式返回 `TATUM_EMBED_EXEC_DIVIDE = 9`）、`CBW`/`CWD`/`CWDE`/`CDQ`/`CDQE`/`CQO`、`CLC`/`STC`/`CMC`、循环移位、带 `REP`/`REPE`/`REPNE` 与 `CLD`/`STD` 且在 4096 字节单步写日志下的字符串指令、`LOOP`/`LOOPE`/`LOOPNE`/`JCXZ`/`JECXZ`/`JRCXZ`、`RET imm16`，以及 Phase 6：`LAHF`/`SAHF`/`XLAT`、`PUSHA`/`POPA`、`PUSH imm`、`ENTER`/`LEAVE`、二/三操作数 `IMUL`、`MOVZX`/`MOVSX` 与按指令 CPU 配置门控（`i80186`/`i386`），以及 Phase 7：`SETcc`/`CMOVcc`、`BT`/`BTS`/`BTR`/`BTC`、`BSF`/`BSR`、`SHLD`/`SHRD`、`XADD`/`CMPXCHG`/`BSWAP` 与按指令 CPU 配置门控（`i386`/`i486`/`i686`），以及 Phase 8：可锁定内存形式上的 `F0` LOCK 前缀、`CMPXCHG8B`/`CMPXCHG16B`、带确定性数值的 `RDRAND`/`RDSEED` 与按指令 CPU 配置门控（`cx8`/`cx16`/`rdrand`/`rdseed`），以及 Phase 9：确定性计时计数器（`RDTSC`/`RDTSCP`/`RDPMC`）、`PAUSE`/`UD2`、`XGETBV`/`XSETBV`、`SYSENTER`/`SYSEXIT` 宿主陷阱、规范 512 字节 `FXSAVE`/`FXRSTOR` 与按指令 CPU 配置门控（`i586`/`rdtscp`/`i686`/`sse2`/`i386`/`xsave`/`fxsr`），以及 Phase 10（TC-488/ADR-0292）：`0F AE` 屏障/`CLFLUSH`/`LDMXCSR`/`STMXCSR`、`F3 0F` `POPCNT`/`TZCNT`/`LZCNT`、`0F 38` `MOVBE` 与按指令 CPU 配置门控（`sse`/`sse2`/`popcnt`/`bmi1`/`abm`/`movbe`），以及 Phase 11（TC-489/ADR-0293）：`CLFLUSHOPT`/`CLWB`、`CRC32`、`ADCX`/`ADOX` 与按指令 CPU 配置门控（`sse2`/`sse42`/`adx`），以及 Phase 12（TC-490/ADR-0294）：`ENDBR64`/`ENDBR32`、`SERIALIZE`、`RDPID`、`PREFETCHNTA`/`T0`/`T1`/`T2`/`PREFETCHW`/`PREFETCHWT1` 与按指令 CPU 配置门控（`cet`/`serialize`/`rdpid`/`sse`/`prefetchw`/`prefetchwt1`），以及 Phase 13（TC-492/ADR-0295）：多字节 `NOP r/m`（`0F 1F /0`，`i686`，仅解码跳过）、`CLDEMOTE`（`0F 1C /0`，`cldemote`）、3DNow! `PREFETCH`（`0F 0D /0`，`amd3dnow`）与基线 `WAIT`/`FWAIT`（`9B`），以及 Phase 14（TC-493/ADR-0296）：精简 VEX 3 字节（`C4`）GPR 前缀解码器（`0F38`、`L=0`、`pp=0`）与 `BMI1`（`ANDN`/`BEXTR`/`BLSR`/`BLSMSK`/`BLSI`，`bmi1`），以及 Phase 15（TC-494/ADR-0297）：VEX3 map `0F3A`/`pp` 扩展与 `BMI2`（`BZHI`/`PEXT`/`PDEP`/`MULX`/`SHLX`/`SARX`/`SHRX`/`RORX`，`bmi2`））。不写文件、不写 stderr；内部 `src/` 头只对适配层保持 `PRIVATE`。
- `strutil`：动态字符串缓冲区与字符串工具，无依赖。
- `alloc`：全仓唯一的内存分配原语（`tatum_xmalloc`/`tatum_xrealloc`），空尺寸按 1 字节处理、失败经 `diag_oom()` 终止（TC-267）；`lang_asm`/`lang_exec`/`lang_obj` 保留各自原名作单行转发，调用点不变。
- `quote`：引号字面量的唯一解码实现（ADR-0069）。除 `quote_decode`/`quote_is_backtick` 外导出 `quote_utf8_encode`，供 `lineedit` 的码点回显共用同一份 UTF-8 编码（TC-268）；代理区与超范围判断仍由调用方在编码前完成。
- `diag`：诊断上下文（sink 回调 + 错误/警告计数）。每次 `tatum_run_*` 创建并绑定独立的 `Diag`，结束后恢复调用方上下文；未绑定时退回 stderr 默认输出。默认格式为 `file:line:col: error|warning|note: msg`（列号未知时省略 `:col`）；note 是附加说明（如宏展开回溯链），不计入错误/警告计数。错误/ 警告上报后触发线程局部回溯钩子（`diag_set_trace`，由 `preproc` 在 PP 存活期间注册）。内存分配失败统一经当前上下文报告 `out of memory` 后以退出码 2 终止。
- `lexer`：逐字符扫描一段文本并产出记号流（`TokVec`），参数化指令前缀与注释规则表。行注释到行尾结束，块注释由可配置的起止符界定且可以跨行；注释按保留性附上 `Tok.keep` 标记。起始符冲突时先按 `LexRules.keep_priority` 选择保留性，再在选定保留性内按最长起始符匹配（默认不可保留优先）。`LexRules.block_nesting` 开启后块注释可嵌套：内层起始符按最长匹配压栈，由对应结束符逐层关闭。
- `lang_lexer`：新语言（[`docs/syntax-v0.1.md`](syntax-v0.1.md)）的词法模块，与上面的 `lexer` 完全独立。按换行敏感规则产出 `LangTok`：`()`/`[]` 之外的换行是语句边界，`;` 是同行分隔符，注释 `//` 与 `/* */` 按空白处理；标识符限定 ASCII，数字支持 0x/0b/0o，字符串支持反斜杠转义，多字符运算符包含 `..`、`<<`、`>>`、`<=`、`>=`、`==`、`!=`、`&&`、`||` 与变参后缀 `...`。
- `lang_ast`：新语言的语法树与生命周期管理（`LangExpr`、`LangStmt`、`LangParam`、`LangSeq`、`LangModule`）。所有字符串与记号文本由节点拥有，`lang_module_free` 递归释放。
- `lang_parser`：新语言的语法分析，把 `LangTokVec` 解析为模块级语法树。表达式使用优先级爬升，采用 C 风格优先级；`#elseif` 表示为 `#else` 体中的嵌套 `LangStmt`。语法错误经 `diag` 上报并携带源位置，失败时释放已构建的部分语法树。普通语句只按记号序列保存，分组 `()`/`[]` 内的 `;` 不结束语句。另提供记号切片入口（`lang_parse_expr_tokens`、`lang_parse_stmt_tokens`）供执行器解析宏实参与默认值。
- `lang_ir`：新语言的语句 IR（`LangIrStmt` 保存带源位置的记号序列）与渲染。`lang_ir_render` 每条语句一行，记号之间用一个空格分隔，`--emit-asm` 使用该文本。
- `lang_exec`：新语言执行器。`lang_exec(file, mod, opt, ir)` 执行模块语句并产出 IR：作用域链与 `#const`/`#var`/赋值、int64 表达式、`#expr`/`#macro` 展开、`#local` 新鲜名（`..@<序号>.<名字>`）、`#if`/`#while`/`#repeat`/`#for` 与 `#break`/`#continue`/`#return`。普通语句中的编译期名字按记号文本替换，但不解析表达式。宏展开帧的父作用域是全局作用域；`max-depth`/`max-rep` 分别约束展开深度与循环迭代，超限报错并附展开链。内部按职责拆为 4 个编译单元（TC-264）：`lang_exec.c` 保留入口与语句控制（`#local`/`#while`/`#repeat`/`#for`/源标记/清理）、`lang_exec_value.c` 负责值生命周期与作用域哈希、`lang_exec_expr.c` 负责表达式求值与 `#expr` 调用、`lang_exec_macro.c` 负责宏定义校验/注册与实参绑定/展开帧；共享类型与跨模块原型集中在 `src/lang_exec_internal.h`。
- `lang_run`：新语言前端入口 `lang_run_stream`，串联 `lang_lex` → `lang_parse` → `lang_exec`，然后按模式分派：`--emit-asm` 时 `lang_ir_render` → `outfile_write_text`（诊断转储）；默认时 `lang_asm_assemble` 产出 `LangObj` 目标对象中间表示，再按 `-f/--format` 交给 `lang_obj` 的对应 writer 写出（`bin`、`elf64`/`elf32`、`win64`/`win32`、`macho64`/`macho32`、`omf`）。给出 `--list` 时汇编器把清单渲染到内存缓冲区，二进制写成功后再由 `outfile_write_text` 写出清单文件。失败时不写输出。另有内存入口 `lang_run_image`（ADR-0052）：同一条链但两端都在内存里，按 flat binary 语义装配，返回字节与逐语句的地址/字节（`LangAsmSpans`），供交互式前端逐行回显。
- `lang_symbol`：新语言的汇编符号表（链式哈希，1024 桶，FNV-1a）。符号按完整名存储（局部标签为 `<归属基>.name`），表项记录段下标、org 基址与段内偏移；重复定义报错并附首次定义位置的 note。
- `lang_asm`：新语言汇编器（[`docs/syntax-v0.1.md`](syntax-v0.1.md) 第 9 节）。两趟消费语句 IR：第一趟收集标签并累计语句大小（直接分支在 `auto` 模式下迭代松弛 rel8/rel32 直到稳定），第二趟求值操作数表达式并把节字节、符号与重定位收集进 `LangObj` 中间表示（flat binary/elf64 输出由 `lang_obj` 的 writer 完成；elf64 下表达式求值升级为 "常量 + 符号引用集"，符号引用按 9.4 规则生成重定位）。`omf` 输出接受 `bits 16` 与 `bits 32`（默认 `bits 16`，`bits 64` 报 `AS283`），16 位节只允许 16 位绝对、近分支与段基址（含 `group` 的组 frame）重定位，32 位节另允许 32 位绝对/自相对（`LOC=9`，ADR-0224），其余报 `AS020`。支持 `db`/`dw`/`dd`/ `dq`（`db` 接受双引号字节串，单引号为字符常量）、`float`/`double`（IEEE-754 位模式）、`resb`/`resw`/`resd`/`resq` 预留空间、`align` 对齐、`$` 当前位置、`org`、`section`（含 elf64 节属性 `(exec, write, alloc, progbits|nobits, align=N)`）、`global`/`extern`、`cpu` 能力设置、标签定义，以及 x86-64 常用整数子集指令（`mov`/`movabs`/`lea`/ALU/`test`/`inc`/`dec`/`neg`/`not`/`push`/ `pop`/`jmp`/`jcc`/`call`/`ret`/`nop`/`int`/`syscall`）与常用 SSE/SSE2 标量打包浮点、打包整数、SSE3/SSSE3/SSE4.1/SSE4.2 扩展指令、AVX/AVX2 的 VEX 浮点、转换、比较、洗牌、排列、掩码传送与打包整数子集、字符串指令（movs/stos/lods/cmps/ scas 的 b/w/d/q 形式及 `rep`/`repe`/`repne` 前缀）、`lock` 前缀与原子指令（xadd/cmpxchg/cmpxchg8b/cmpxchg16b）、系统信息指令（cpuid/rdtsc/rdtscp/rdpmc/xgetbv/xsetbv）、位计数与字节序指令（popcnt/lzcnt/tzcnt/crc32/movbe）、随机数（rdrand/rdseed）、端口 I/O（in/out）、系统寄存器与描述符指令（rdmsr/wrmsr、swapgs、sgdt/lgdt、sldt/lldt、smsw/lmsw、invlpg 等）及 x87 浮点指令，包括寄存器、xmm/ymm/x87 栈寄存器、立即数、`[base+index*scale+disp]` 与 `[rel expr]`/`[abs expr]` 操作数（elf64 下内存默认 RIP-relative）。通用寄存器整数指令（`mov`/`movabs`/`lea`/ALU/`test`/`inc`/`dec`/`neg`/`not`/ `movsx`/`movzx`/`imul`/`mul`/`div`/`idiv`/移位/`xchg`/`xadd`/ `cmpxchg`/`bswap`/`bt` 族/`bsf`/`bsr`/`push`/`pop`/`ret`/`nop`/ `int`）、直接与间接分支（`jmp`/`jcc`/`call`）、`cmovcc`/`setcc` 及固定字节指令均已迁移到统一模式引擎（`GPR.`、`BR.` 与 `FIXED.` 规格）；`in`/`out`、描述符指令与字符串指令（movs/stos/lods/cmps/scas 的 b/w/d/q 形式）仍由手写编码器处理。直接分支的短/近形式按 `branch_near` 布局松弛结果选择，间接分支只接受 64 位寄存器或内存。已迁移的 AVX/AVX2 与 SSE/SSE2/SSE3/SSSE3/SSE4.1/SSE4.2 的 xmm/ymm 形式由统一模式引擎编码：VEX 形式自动选择 2 字节或 3 字节前缀并校验 xmm/ymm 宽度一致，传统 SSE 形式按强制前缀与 0F/0F38/0F3A 转义发射（含 movd/movq、打包移位、pextr/pinsr、舍入、整数/浮点转换、movnti 与 clflush/prefetch 等）。x87 浮点指令的固定项、内存形式与栈寄存器形式同样由模式引擎编码（`X87.` 规格 + `st`/`st0` 操作数）。前缀在 `encode_insn` 中解析并校验组合合法性，其字节写在指令自身的 `66`/REX 之前。SSE/AVX/AVX2、原子、系统与扩展指令按 `cpu` 设置的型号或指令集能力检查扩展要求，未启用时报错。不支持的助记符报 `unsupported instruction`。
- `lang_asm_*`：`lang_asm` 的内部职责划分（TC-260），共享模型与跨模块原型集中在 `src/lang_asm_internal.h`。`lang_asm.c` 保留入口、两趟循环、语句分派、`times`、分支松弛与 spans 导出；`lang_asm_parse.c` 负责寄存器/操作数/装饰符解析、表达式记号切分与字符字面量，`lang_asm_mem.c` 负责内存操作数与地址表达式解析（TC-269）；`lang_asm_eval.c` 负责表达式求值、xref、重定位与宽度判据；`lang_asm_encode.c` 是统一模式引擎（操作数匹配、形式选择与形式发射），`lang_asm_mem_encode.c` 负责内存寻址编码、RIP 位移回填与 `0x67` 地址前缀（TC-272）；`lang_asm_encode_legacy.c` 收手写编码（字符串、`in`/`out`、描述符与 VEX/EVEX 前缀）；`lang_asm_names.c` 维护名字表；`lang_asm_data.c`、`lang_asm_symbol.c`、`lang_asm_directive.c`、`lang_asm_output.c` 分别覆盖数据伪指令、符号与段、位宽/节指令、清单与对象收尾。依赖方向：`lang_asm.c` → 其余模块；`encode` → `eval`/`parse`/`names`/`legacy`；`output` → `symbol`/`eval`。
- `lang_obj`：目标对象输出模块（[`docs/design-object-files.md`](design-object-files.md) 第 4/5/7/10 节）。定义 `LangObj` 中间表示——节数组（名称、字节、属性、重定位表）、符号表（名称、(节, 偏移) | UNDEF、绑定）与各节 SECTION 符号——及五个 writer：`lang_obj_write_bin`（节按首现顺序拼接，字节与 flat binary 现状一致）、`lang_obj_write_elf64`（ELF64 ET_REL：header、NULL 节 → 用户节按首现顺序 → `.rela.<name>` 紧随对应节 → `.symtab` → `.strtab` → `.shstrtab`；`LANG_R_X86_64_*` 数值与 System V ABI 一致）、`lang_obj_write_win64`（COFF AMD64：文件头 → 节头表 → 节数据 → 重定位 → 符号表（含节符号的 aux）→ 字符串表；加数折进字段、`PC32`/`PLT32` 映射到 `REL32`，8/16 位重定位无对应类型）、`lang_obj_write_macho64`（Mach-O x86-64 MH_OBJECT）与 `lang_obj_write_omf`（OMF 16/32 位：THEADR/LNAMES/SEGDEF/GRPDEF/PUBDEF/EXTDEF/COMDEF/LEDATA/LIDATA/FIXUPP/MODEND，变长索引，LEDATA 1 KiB 分块并对 ≥8 字节的重复串写 LIDATA；按节级 `bits` 选 `0x98/0x99`、`0x90/0x91`、`0xA0/0xA1`、`0xA2/0xA3`、`0x9D` 与 `0x8A/0x8B`，FIXUPP 写 16 位偏移、近分支、32 位绝对/自相对、段基址与组 frame，ADR-0224）。`lang_asm` 填充中间表示，`lang_run` 按格式选择 writer。内部按输出格式拆为 5 个编译单元（TC-262 / TC-312）：`lang_obj.c` 保留 IR 构造/释放与 flat binary 拼接；`lang_obj_elf.c`、`lang_obj_coff.c`、`lang_obj_macho.c`、`lang_obj_omf.c` 分别承载 ELF64/ELF32、COFF win64/win32、Mach-O 64/32 与 16/32 位 OMF 的 writer；跨 writer 共享的小端写出原语、对齐与分配器集中在 `src/lang_obj_internal.h`，writer 之间不互相调用。
- `link`：链接器 `tatum-link`（[`docs/design-linker.md`](design-linker.md)，ADR-0219 / TC-308 / ADR-0220 / TC-309 / ADR-0221 / TC-310 / ADR-0222 / TC-311 / ADR-0223 / TC-312 / ADR-0224 / TC-319 / ADR-0225 / TC-320 / ADR-0238 / ADR-0248）。`link_coff.c` 读取 COFF AMD64/I386 节、符号与重定位；`link_merge.c` 合并节并解析全局/局部/弱符号；`link_import.c` 读取 DLL 导出表并生成导入描述符、ILT/IAT 与 `FF 25` 跳转桩（32/64 位槽宽与寻址）；`link_pe.c` 完成 PE32+/PE32 节布局、重定位应用与文件写出；`link_elf.c` 读取 ELF64/ELF32 ET_REL 节、符号与 RELA/REL；`link_elf_dyn.c` 读取 ELF64/ELF32 ET_DYN 导出表并生成 PLT 导入与动态节；`link_elf_out.c` 完成 ELF64/ELF32 ET_EXEC 布局、重定位、程序头/节头与文件写出；`link_macho.c` 读取 Mach-O 64/32 MH_OBJECT 节、符号与重定位；`link_macho_dyn.c` 读取 MH_DYLIB 导出并生成 `__stubs`/`__got` 导入；`link_macho_out.c` 完成 Mach-O 64/32 MH_EXECUTE 布局、立即绑定 opcodes 与 ad-hoc 签名；`link_omf.c` 读取 16/32 位 OMF 记录、合并同名段与 `GRPDEF` 组、展开 `LIDATA`、解析 `COMDEF` 公共符号并在布局前分配 `.common`（16 位）或 `.bss`（32 位）、把 FIXUPP 转成 16 位绝对/PC 相对/段基址重定位并按 frame 回填组基址，32 位模块另把 `LOC=9` 转成 `ADDR32`/`REL32` 并按类名映射 PE 固定节（ADR-0225）；`link_mz.c` 完成 MZ EXE 与 `.COM` 布局与写出；`link_codeview.c` 在 PE 布局前把多个 `-g` COFF 输入的 `.debug$S`/`.debug$T` 合并为单一符合规范的 CodeView 8 流（TC-525 / BUG-091）；`link_lib.c` 读取 Microsoft Library 与 GNU/SVR4 归档（长名表、GNU 风格尾部 `/` 成员名）并按未定义符号拉取 16/32 位 OMF、COFF（ADR-0238）与 ELF64 ET_REL（ADR-0248）成员；`link_sha256.c` 提供 CodeDirectory 使用的 C11 SHA-256；`link_main.c` 按输入魔数分派 COFF/ELF64/Mach-O/OMF（OMF 按 `SEGDEF` P 位分 16/32 位，32 位写 PE32，`-l` 以 `.dll` 后缀区分导入与静态库）、负责 CLI、库搜索与阶段编排。只依赖 C11 标准库，复用 `tatum_core` 与 `opts`；诊断前缀 `LK`，退出码 0/1/2，`tatum`/`tatum-dbg` 行为不变。
- `ar`：归档工具 `tatum-ar`（[`docs/design-linker.md`](design-linker.md) §18 / §22，ADR-0226 / TC-321 / ADR-0227 / TC-322 / ADR-0238 / ADR-0248 / ADR-0254）。`ar_member_scan` 自动识别成员格式（OMF/COFF/ELF64）并分派到对应扫描器：`ar_omf.c` 按 OMF 记录框架校验成员并收集 `PUBDEF`/`COMDEF` 符号，`ar_coff.c` 校验 COFF win32/win64 目标并收集已定义外部符号，`ar_elf.c` 校验 ELF64 ET_REL 目标并收集已定义的全局/弱符号；`ar_lib.c` 以 Microsoft Library 双链接成员布局或 GNU/SVR4 布局（单个 `/` 符号索引 + `//` 长名表，ADR-0248 D2/D3）写出归档，并提供 `t`/`x` 的读取；`ar_main.c` 负责 `r`/`q`/`s`/`d`/`t`/`x` 子命令、合并与删除的成员编排、参数校验与退出码（`r` 合并、`q` 快速追加与 `s` 重建索引见 ADR-0254，`d` 删除与临时文件原子替换见 ADR-0227）。只依赖 C11 标准库，复用 `tatum_core` 与 `opts`；诊断前缀 `AR001`–`AR008`，退出码 0/1/2。产物是 `tatum-link -l` 可直接消费的 `.lib`；`tatum`/`tatum-dbg`/`tatum-link` 行为不变。ADR-0283 增加 `ar_macho.c`：校验小端 Mach-O 64/32 `MH_OBJECT` x86 成员并收集已定义外部符号；`ar_lib.c` 另支持 Darwin/BSD 布局（`__.SYMDEF SORTED` 索引、`#1/<len>` 长名、8 字节对齐，ADR-0283 D6/D7）。
- `nm`：只读符号检查器 `tatum-nm`（ADR-0262/0263/0265/0283；TC-416/420/424/426/466）。`nm_main.c` 处理 CLI（`-S`/`-g`/`-u`/`-n`）与格式分派；`nm_elf.c` 包装 `link_elf.c` 处理 ELF64/ELF32 ET_REL；`nm_coff.c` 读取独立 COFF 对象；`nm_macho.c` 读取小端 Mach-O 64/32 `MH_OBJECT` x86 对象；`nm_omf.c` 解析 16/32 位 OMF 记录；`nm_archive.c` 经 `ar_lib.c` 遍历归档并按内容魔数分派独立文件与成员；只链接 `link_elf.c`、`link_image.c`、`ar_lib.c`、`opts.c` 与 `tatum_util`（绝不链接 `link_merge.c` 或 `link_pe.c`）。
- `lang_disasm`：反汇编器（[`docs/design-disassembler.md`](design-disassembler.md)）。方向与 `lang_asm` 相反，但**数据源同一份**：`INSN_FORMS` / `INSN_DEFS` / `INSN_OP_DESCS` 不另立解码表（ADR-0053 D1）。首次调用时按 `(class, map, opc)` 建候选索引——`class` 区分传统/VEX/EVEX/3DNow!，桶内保持表序即优先级；一个形式可占多个桶（`/o` 的低 3 位是寄存器号，分支短形式在 `opc2`），所以索引是「(形式, 桶) → 一条边」而不是链指针。命中后按 `kind` 分派渲染，三个**手写分派族**（字符串、`in`/`out`、`0F 00`/`0F 01` 描述符组）各有一份镜像表，改 `lang_asm_encode_legacy.c` 的手写路径必须同步改这里。输出判据是**往返**：文本必须能被 `lang_asm` 重新汇编出相同字节；源语言表达不了的编码（64 位 RIP 相对）标 `rip_rel`，认不出的字节退化成 `db 0xXX`。`lang_disasm_one` 永不失败。内部按职责拆为 3 个编译单元（TC-263）：`lang_disasm.c` 保留公共入口、输出缓冲与清单行；`lang_disasm_decode.c` 负责候选索引、前缀/ModRM/SIB 解码与宽度/立即数长度；`lang_disasm_render.c` 负责寄存器名、各 kind 渲染与 VEX/EVEX 装饰符。共享类型与跨模块原型集中在 `src/lang_disasm_internal.h`；`{evex}` 的判定（`evex_vex_shadow`）随入口留在 `lang_disasm.c`，因为 `INSN_FORMS` 在每个编译单元各有一份 `static` 副本，跨单元做指针减法会失配。TC-477（ADR-0284 D2）增加 `lang_disasm_one_anatomy` 与仅在请求时记录的 `Ctx` 内 `AnatSpan`（`lang_disasm_one` 传 `NULL` 且输出不变），经 `tatum_embed_disasm_anatomy` 暴露覆盖 `[0, len)` 的字节段划分。
- `lang_cpu_tables.h`：CPU 能力数据（64 位能力位掩码、通过 `parent` 链累积的指令集级别、CPU 型号与别名）与寄存器表（`RegDef`/`REGS[]`），由 `tools/gen_cpu_tables.py` 读取 `tools/cpus.dat` 的 `[isa]` 与 `[cpu]` 两表及 `tools/regs.dat` 生成，并纳入源码树。`[isa]` 的位序即声明顺序，扩展只允许追加到末尾；`[cpu]` 每行记录型号、别名、厂商、年份、最大位宽、数据总线、地址总线与指令集键列表；`CpuDef.vendor` 编码厂商列（`0` generic、`1` intel、`2` amd，TC-477/ADR-0284），供确定性 `CPUID` 厂商串使用，ISA 级条目固定为 `0`。`lang_asm` 只保留 `cpu` 伪指令的解析、校验与诊断逻辑，指令的扩展要求在 `dispatch_insn` 入口按 `lang_insn_tables.h` 的模式数据检查；寄存器按声明顺序经 `reg_lookup` 线性查找（宽度 1/2/4/8 为通用寄存器，16/32 为向量寄存器）。新增或调整 CPU 型号与寄存器时只需修改 `tools/cpus.dat` 或 `tools/regs.dat` 并运行 `python tools/gen_cpu_tables.py`（或构建目标 `gen-cpu-tables`）；指令自身的扩展要求记在 `tools/insns.dat`。编译器 C 源码无需改动。数据表收录 8086 以来的完整型号，但当前输出只有 64 位，`max_bits` 小于 64 的型号在 `cpu` 伪指令处被拒绝。
- `lang_insn_tables.h`：指令模式数据（操作数形式、VEX/SSE/FIXED/x87/ GPR/BR 编码规格、所需最低扩展），由 `tools/gen_insn_tables.py` 依据 `tools/insns.dat` 生成并纳入源码树。`lang_asm` 中的模式引擎按声明顺序匹配各形式并统一编码，CPU 能力要求随模式数据在 `dispatch_insn` 入口检查。新增或调整指令形式时只需修改 `tools/insns.dat` 并运行 `python tools/gen_insn_tables.py`，编译器 C 源码无需改动。DSL 语法规范见 `tools/insns.dat` 文件头注释：操作数类型词涵盖共享宽度族（`vx`、`vx/mvx`）、仅内存形式（`mvx`、`m8`/`m16`/`m32`/`m64`/`m128`、不限宽度的 `m`，以及要求显式宽度前缀的 `m16!`/`m32!`/`m64!`/`m80!` 与 APX 立即数用的 `r8/m8!`/`r16/m16!`/`r32/m32!`/`r64/m64!`（寄存器或内存，内存侧必须写宽度前缀））、定宽寄存器与内存（`xmm`、`ymm`、`xmm/m16` 至 `xmm/m128`、`ymm/m256`）、通用寄存器（`r8`、`r16`、`r32`、`r64` 及其组合形式）、GPR 形式词（`gpr8`/`gpr16`/`gpr32`/`gpr64`、`gprW`、`gprm8`/`gprmW`、仅内存的 `memg`、固定源宽度的 `rm8`/`rm16`/`rm32`、仅 64 位的 `rm64`、`cl`、`imm`）、x87 栈寄存器（`st`、`st0`）、固定累加器 `ax` 及 `imm8`；同一助记符可声明多条连续形式（如寄存器计数与立即数计数两种移位形式），匹配按声明顺序取第一条完全匹配者；编码规格分六类：`VEX.` 前缀形式支持 NDS/NDD 角色、`W` 与 `L0`/`L1` 标志，`SSE.` 传统前缀形式（`66`/`F3`/`F2` 强制前缀 + `0F`/`0F38`/`0F3A` 转义）支持 `W`（REX.W）；两类均支持组扩展 `/N`、存储布局 `/s`、无 ModRM 的 `/n`（零操作数形式，仅 VEX，须显式给出 `L0`/`L1`）与立即数后缀 `+ib`；`FIXED.` 发射固定字节序列（操作数为 `void` 或单个 `ax`）；`X87.` 支持 `D8`–`DF` 转义的内存形式（`/m`，组号作 ModRM.reg）与栈寄存器形式（`+st`，基字节加 `st(i)`），并可用 `WAIT` 发射前置 `9B`；`GPR.` 通用寄存器形式按宽度共享推导操作数宽度（宽度 2 发 `66`，宽度 8 发 REX.W，`D64` 表示默认 64 位且不发 REX.W），支持 `/r`、`/N`、`/s`、`/o`（操作码低 3 位编码寄存器）与 `/n`，立即数后缀包括 `ib`/`ibu`/`iw`/`id`/`is`/`iz`/`io`；`BR.` 直接分支形式（`jcc` 的近/短操作码为 `80+cc`/`70+cc`，`jmp` 为 `E9`/`EB`，`call` 仅有 `E8`）的操作数表恰为单个 `imm`，短形式在布局松弛不满足 rel8 时自动升级为近形式。操作数类型词的匹配与诊断语义由 `INSN_OP_DESCS` 描述符表驱动（生成器 `TYPE_WORDS` 词汇表，含宽度约束、共享宽度与诊断类别），新增类型词只需改词汇表；数据文件支持 `$group` 组宏（成员 × 模板展开，`{p}` 算术替换，见 `tools/insns.dat` 头部注释）。AVX-512 的 `EVEX.` 规格为第六类编码形式（kind=6）：支持 NDS/NDD 角色、L0/L1/L2（128/256/512 位）、NM（该形式不接受任何装饰符）、`{k1}..{k7}{z}` 掩码/零合并装饰符（只允许目标操作数，出现装饰符时强制 EVEX 编码）与 `T4`/`T8`/ `T16`/`T32`/`T64` disp8 压缩元组（disp8×N，按形式登记）；寄存器表含 zmm0..31 与 k0..7（掩码寄存器可作 ModRM.reg/rm 与 vvvv 源，不可作地址寄存器；掩码指令本身为 VEX 编码，掩码↔向量传送的 k 位于 EVEX 的 ModRM.rm/reg）。每形式登记自身所需最低扩展（`InsnForm.feat`），同一助记符的 VEX/EVEX 形式按宽度与装饰符自动选择、能力按形式独立检查。`INSN_DEFS` 按助记符（忽略大小写）排序，助记符查找为二分搜索；形式与助记符表以 C99 designated initializers 输出，字段增删不会静默错位。生成物与数据源的一致性、生成器对非法数据行（角色错误、未知类型词、同签名歧义/乱序形式等）的拒绝路径由 `tests/check_insn_tables.py`（CTest 用例 `insn_tables_gen`）校验。架构演进分析与改进计划见 [`docs/design-insn-tables.md`](design-insn-tables.md)。
- `lang_eval`：int64 表达式求值原语（数字字面量解析、一元/二元运算），由 `lang_exec` 与 `lang_asm` 共享，保证编译期与汇编期表达式语义一致。
- `outfile`：共享的原子输出工具（`outfile_same`、`outfile_temp_path`、`outfile_commit`、`outfile_write_text`、`outfile_write_binary`），供 `%` 预处理器与新语言前端复用；写 `<output>.tmp` 后替换目标；二进制写出在 Windows 下把标准输出切换为二进制模式。
- `macro`：链式哈希（1024 桶，FNV-1a）存储宏定义。
- `expr`：int64 表达式递归下降求值。
- `preproc`：NASM 方言预处理器入口。`preproc.c` 保留 `PP` 生命周期、公共入口、流/文件驱动、输出行与 `%line` 标记、诊断绑定；内部再按 `preproc_*` 分工：`preproc_expand.c`（实参解析与展开引擎）、`preproc_cond.c`（条件指令与条件栈）、`preproc_macro.c`（多行宏、`%rep`、上下文栈）、`preproc_directive.c`（`%include`/`%depend`/`%pragma`/`%line`/`%note`/`%use`、别名与 MASM 改写）、`preproc_string.c`（字符串工具与 `%defstr`/`%deftok`/`%strcat`/`%strlen`/`%substr`）、`preproc_func.c`（预处理器函数族与分派，TC-270）、`preproc_source.c`（源读取）、`preproc_render.c`（记号渲染）、`preproc_stdmac.c`（标准宏与 `%use` 包）、`preproc_dep.c`（依赖收集与 `-M`）。共享内部类型与跨模块原型集中在 `src/preproc_internal.h`。
- `opts`：独立的 GNU 风格命令行解析器。以 `OptSpec` 声明选项表，`opt_parser_init` 初始化后反复调用 `opt_next`，逐个产出 `OPT_OPTION`/`OPT_OPERAND`/`OPT_ERROR`/`OPT_END` 事件；不依赖系统 getopt，保持跨平台与零第三方依赖。
- `config`：JSONC 配置文件解析（扁平对象，支持 `//`、块注释、尾逗号与 BOM；拒绝 `\u` 转义）。提供 `config_defaults`、`config_load_file`、`config_parse_text`、注释规则表解析（`comments` 数组与旧键 `comment`）、`comment-priority` 优先级键、`whitespace` 空白模式键、`empty-ws` 空宏空白处理键、`comment-nesting` 块注释嵌套开关、`max-depth`/`max-include`/`max-rep` 预处理器上限键（正整数），`config_comments_valid`（起始符重复、起始符与指令前缀冲突）校验，以及 `config_print`（把配置以 JSON 输出，格式可被 `config_parse_text` 重新读取），供 `cli` 与单元测试复用。底层扫描原语（跳过空白/行注释/块注释、`true`/`false` 关键字边界）抽到 `src/jsonc.c`，与 `theme.c` 的扁平主题解析共用（TC-266）；字符串解析因两者可接受语法不同（配置允许 `\"`/`\\`/`\/` 且超长截断，主题拒绝一切转义且超长报错）而各自保留。
- `dbg`：交互式汇编前端（`tatum-dbg`，ADR-0052）。命令态解析单字母命令（`A`/`D`/`O`/`B`/`W`/`Q`/`?`，`U` 反汇编，`R`/`T`/`G`/`E`/`P`/`F`/`C`/`M` 执行），`A` 模式把会话当作「`bits`/`org` 前导行 + 语句文本」，每提交一行就整段重汇编并只回显新增语句的地址与字节；出错的行从会话里撤回。诊断经自定义 sink 回折成 `<dbg>:<会话语句序号>:<列>`；提示符只在 stdin/stdout 都是终端时输出。
- `cli`/`main`：命令行前端。`cli` 只负责用 `opts` 遍历参数、做业务分发（收集 `-I`/`-D`、选择输入与输出、校验并设置 `-p` 指令前缀与 `--comment`（改写首条行注释规则）、`--comment-priority`（冲突保留性优先级）、`--whitespace`（normalize/preserve 空白模式）与 `--empty-ws`（空宏后继空白 keep/drop）与 `--comment-nesting`（块注释嵌套开关）与 `--max-depth`/`--max-include`/`--max-rep`（预处理器上限）；`--max-errors <n>`（汇编/展开路径的错误条数上限，`0` = 不限制；无配置键，纯文本预处理器 `-E` 的循环不查上限）；按命令行 > 配置文件 > 内置的优先级合并配置），不实现解析细节；`--show-config default|actual` 用 `config_print` 输出内置默认配置或合并后的实际配置并直接退出，不需要输入文件；`-h/--help` 与 `-V/--version` 一经识别即输出并结束解析，空输出文件名按用法错误处理。`--syntax tatum|nasm|asm86|masm` 是唯一的选择器，把汇编方言绑定到它的宏/展开阶段，**默认 `tatum`**（ADR-0260，取代 ADR-0006/0071/0072）：`tatum` 展开卫生的 `#` 指令后汇编，`nasm` 先跑 `%` 文本预处理器再在内存中汇编，`masm`/`asm86` 先跑 MASM 文本预处理器再汇编；`--frontend`、`-a` 与 `--assemble` 已移除（`CL011`，退出码 2）。不给 `-o` 时按输入名派生产物名（`.bin` / `.o` / `.obj`，落在当前目录），标准输入无法派生报 `CL021`。`-E/--preprocess` 在方言的宏/展开阶段后停下并写出展开文本；`--no-preprocess` 为三个文本预处理方言直接汇编已展开的文本（`tatum` 下报 `CL007`，与 `-E`/`-M` 组合报 `CL006`）。`--emit-asm` 在汇编模式下输出规范化语句 IR 文本（诊断转储），与 `-E`/`--no-preprocess`/`-M` 互斥。`-M`/`--dependencies` 对四种方言都可用，并与 `-E`、`--no-preprocess`、`--emit-asm`、`--dump-tokens`、`--emit-doc`、`-l`、`-g` 及非 `bin` 的 `-f` 互斥（`CL006`）。`-l/--list <file>` 在汇编模式下写汇编清单，对 `nasm`/`masm`/`asm86` 的 `-E` 写预处理清单（ADR-0070；`tatum` 下 `-l` 与 `-E` 组合报 `CL006`），与 `--emit-asm`/`--dump-tokens`/`-M` 互斥，且不得与 `-o` 同文件或同为标准输出（同文件判定用 `outfile_same_path`：目标尚未创建时按规范化名字比较，否则首次输出时清单会覆盖二进制）；违反这些约束按用法错误（退出码 2）拒绝。内部按阶段拆为 3 个编译单元（TC-265）：`cli.c` 只保留 `cli_main` 的编排（控制台编码、三阶段调用与资源释放）；`cli_args.c` 承载选项表、用法文本、参数解析与第一次用法校验；`cli_config.c` 承载主题/配色、配置文件加载与「命令行 > 文件 > 默认」合并及 `--show-config`；`cli_run.c` 承载反汇编执行（`--disasm` 交给 `disasm_cmd.c`，容器模式再把头探测与代码节提取交给 `disasm_container.c`（ADR-0304）、可选符号表标签行交给 `disasm_symbols.c`（ADR-0305；PE 导出目录具名导出见 ADR-0308；PE CodeView `.debug$S` `S_LABEL32` 记录见 ADR-0309））、前端归一化、输出名派生、前端用法校验与运行分派。阶段间只通过 `cli_internal.h` 的 `CliArgs` 传状态，阶段函数返回 `-1` 表示继续。

依赖方向严格单向：cli → opts、config、preproc；preproc → {lexer, macro, expr, diag, strutil, outfile, lang_run}（内部再按 `preproc_*` 分工）；lang_run → {lang_lexer, lang_parser, lang_exec, lang_ir, lang_asm, lang_obj, outfile, diag}；lang_asm → {lang_ir, lang_symbol, lang_eval, lang_parser, lang_cpu_tables, lang_obj, diag, strutil}（内部再按 `lang_asm_*` 分工，依赖方向见 §1 的 `lang_asm_*` 条）；lang_exec → {lang_ast, lang_ir, lang_parser, lang_eval, lexer（记号/表达式工具）, diag, strutil}。`ar` 只依赖 {opts, diag, strutil, alloc}，不引用 `lang_*` 或 `link_*` 模块（归档格式独立实现，ADR-0226）。

## 2. 记号模型（lexer）

| 种类 | 含义 |
|------|------|
| `TK_IDENT` | 标识符——单行宏的**调用形态** |
| `TK_NUMBER` | 数字字面量（原文保留，合法性留给 expr） |
| `TK_STRING` | 字符串/字符常量（含引号原文） |
| `TK_MREF` | `%name`——行首为指令候选，行内为元记号；`%?`/`%??`/`%00` 亦为此类 |
| `TK_CONCAT` | `%+` |
| `TK_LITPCT` | `%%`（转义）或孤立 `%`（如取模），text 保留原文 |
| `TK_PUNCT` | 标点/运算符（两字符运算符已合并） |
| `TK_COMMENT` | 行注释（起始符到行尾，`text` 保留原文） |
| `TK_BCOMMENT` | 块注释（含起止符原文，可跨行；`Tok.keep` 表示保留性） |
| `TK_PARAM` | 宏体参数引用（预处理器生成，index 0=%0） |

每个记号带 `line/col/sp_before/sp_count/ws`（前置空白标记、原始空白字符数与原始空白文本）与 `keep`（注释的保留性），供渲染与诊断；`sp_count` 与 `ws` 只在 `preserve` 渲染模式下使用。`TokVec` 的注释处理辅助函数把注释视为语义空白：`tv_strip_comments` 移除全部注释（移除后若与后继记号粘连则补一个前置空白），`tv_first_significant` 定位首个非注释记号，`tv_has_discarded_comment` 判断是否存在不可保留注释。

lang 前端额外暴露 `LangDocVec` 旁路通道（ADR-0253 D2）：当 `LangLexOptions.docs` 非空时记录 `///` 与 `/** ... */` 片段，而可观测的 `LangTokVec` 流与所有输出字节保持不变。`src/lang_doc.c` 把这些片段与 `LangModule` 声明对齐，并为 `--emit-doc` 渲染 HTML、Markdown 或 JSON。

词法核心是增量接口：`lex_text` 一次扫描整段文本；`lexer_feed` 以 `LexState{in_block, rule, depth, stack}` 跨段续接，块注释未闭合时返回 false 并保留部分 `TK_BCOMMENT`，下一次调用先把 `\n` 追加到该记号文本再继续寻找结束符。`depth` 与 `stack` 记录嵌套层与每层的规则下标（`block_nesting` 开启时使用，上限 `LEX_MAX_NEST`）。注释起始符按最长匹配消解；字符串内不开启注释；未闭合块注释在非 quiet 模式报告 `unterminated block comment`，`quiet` 供条件假分支使用（不产生诊断）。`lex_line`/`lex_line_quiet` 保留为单行规则的兼容包装。

### 2.1 关键歧义消解

1. **宏调用形态是裸标识符**（NASM/m4 式），`%name` 仅用于指令与元记号。行内未知 `%name` 原样透传（GAS `%eax` 安全）；行首未知 `%name` 报 "unknown directive"。
2. **指令名大小写不敏感**（strcasecmp 分发），**宏名大小写敏感**（`i` 变体以小写键存储；不敏感查找只命中 `icase=true` 的宏）。
3. **`%` 与取模**：`%` 后跟标识符首字符/数字 → `TK_MREF`；`%%` → 转义字面量；`%+` → 拼接；其余 → `TK_LITPCT`（孤立 `%`）。表达式求值前做变换：`TK_LITPCT("%")` → 取模运算符，`TK_MREF(纯数字)` → `%` + 数字。
4. **`?`/`~` 与运算符**：二者是标识符**内部**字符但不是首字符，使 `~5`、`a ? b : c` 能正确词法化（紧邻标识符时需空白分隔，见 keywords.md 1.3）。
5. **`$`**：后接十六进制数字 → 数字字面量；否则标识符首字符。

## 3. 展开引擎（preproc）

核心是不动点重扫，借鉴 m4：

```
pp_expand(tv, depth):
  for i in [0, n):
    TK_CONCAT   → handle_concat：合并左右记号文本 → 重新词法 →
                  递归展开 → 替换 [i-1, i+2)，从 i-1 重扫
    TK_MREF("str") → expand_str_op：%str(...) 展开并字符串化
    TK_IDENT    → 查宏（精确 → 不敏感）；未命中或"进行中"则跳过
                  命中 → expand_macro_at
```

`expand_macro_at`：

1. **无参宏**（`nparams == 0` 且非 `paren_decl`）：替换体 = 宏体克隆（`MK_NUM` 为十进制数值记号）。
2. **函数式宏**（`nparams > 0` 或 `paren_decl`，后者的零参形态即 `%define NAME()`）：要求紧邻无空格 `(`（否则按字面量保留，不报错）。`parse_args` 按顶层逗号切分（花括号分组并剥离）；实参与形参个数必须一致；**实参先各自递归展开**（m4 式预展开，此时本宏未压栈，实参可递归调用本宏）；再代入 `TK_PARAM`（`%0` → 计数，`%k` → 第 k 个实参克隆，首记号继承空白/列号）。`MK_NUM` 不克隆宏体，直接生成数值记号。
3. 替换体先与本宏压栈后递归 `pp_expand`（**防自递归**：`%define foo foo` 展开为字面量 `foo` 并终止），再替换原调用区间。
4. 扫描位置：默认跳过已完全展开的替换区间；**特例**——替换体尾记号是函数式宏且原文紧随其后有无空格 `(` 时，从替换起点重扫（覆盖 `%define f g` 后 `f(1)` 的别名调用场景）。

深度上限内置默认 `TATUM_DEFAULT_MAX_DEPTH = 256`（配置键 `max-depth` / 命令行 `--max-depth` 可覆盖）。

### 3.1 定义时处理（handle_define）

- 名字必须是 `TK_IDENT`；紧邻无空格 `(` 才解析参数列表（名字仅计数校验），并置 `paren_decl=true`。`%define NAME()` 因此是**零参函数式宏**：调用必须写 `NAME()`，裸 `NAME` 不展开。
- 宏体克隆时：丢弃注释与 `%dnl` 之后内容；`%N` 转 `TK_PARAM` 并在**定义时**校验 N ≤ 形参数。
- `MK_LAZY`（%define）：存原文；`MK_EAGER`（%xdefine）：定义时展开后存结果；`MK_NUM`（%assign）：定义时展开并求值，只存 int64，宏体清空。
- 重定义：警告后替换。

### 3.2 输出与恒等性质

- `exec_line` 维护 `line_changed`：任何展开/拼接/`%dnl` 截断/ `%%` 转义都会置位。
- **未修改行快速路径**：`fputs(原文)`，保证字节级恒等（含行首空白、注释、行内未知 `%name`）。含不可保留注释的行不走快速路径。
- 修改行 `pp_render`（`normalize`）：行首空白按首记号列号保留；其余记号间空白归一化为单空格；`pp_render_preserve`（`preserve`，默认）改为输出 `Tok.ws` 保存的原始空白字节（无 `ws` 时退回 `sp_count` 个空格）。`TK_MREF` 渲染为 `%`+name；`TK_LITPCT("%%")` 渲染为单个 `%`。
- 空宏展开：`expand_macro_at` 删除调用记号后，把其前导空白数量与原始空白文本并入下一个记号，使 `preserve` 下 `db EMPTY 7` 输出 `db  7`（两个空格；`--empty-ws=drop` 时只保留前导空白，输出 `db 7`）。宏替换不改变后继记号的原始空白（`db WIDTH + 1` → `db 32 + 1`）。
- 注释渲染：`TK_COMMENT` 保留时输出原文，不可保留时不输出；`TK_BCOMMENT` 保留时输出原文，不可保留时输出其内部 `\n` 的个数（`normalize` 下无内部换行时再输出一个空格，`preserve` 下不额外插入），保证输出行数与输入一致且相邻记号不粘连。指令行与宏调用行在语义处理前剥离注释。
- 多行宏的宏体行**始终**按记号渲染，不存在字节级恒等快速路径；其空白按当前 `whitespace` 模式处理。
- `--line-markers`：`PP` 记录上次输出位置（文件副本 + 行号 + 整条展开链）；每次输出行前调用 `mark_output_line`，位置、链或附注变化时先写 `%line <行号> "<文件>"`，链非空时追加若干字段（ADR-0063 / ADR-0064：沿回溯帧由内向外，宏名照写、多轮帧写 `"@<轮次>/<总数>"`，超 8 层写 `"..."`）。宏体行沿用调用行位置；指令行不触发标记。链字段之后是两类结构化附注（ADR-0098 / ADR-0106）：`"#at" "<文件>" "<行>"` 给每层宏的**调用点**（与链里的宏名按出现顺序一一对应，多轮帧不占位），`"#def" "<宏>" "<文件>" "<行>"` 给多行宏的**定义处**。两组各自截断到 8 层，去重键也各含一份文本。
- `%dnl` 预扫描在词法后、指令判定前：位于行首则整行（含换行）无输出，否则截断该记号起的内容。
- **原子输出**：指定输出文件时先写入同目录临时文件 `<output>.tmp`，全部成功后才 `rename` 替换目标；任何错误都会删除临时文件并保留原有输出。输入与输出指向同一文件时直接报错。

### 3.3 `%include`、`%pathsearch` 与 `%depend`

搜索顺序：绝对路径直接探测；相对路径按当前文件目录（`dir_of` 取最后一个 `/` 或 `\`）→ `-I` 顺序；用 `fopen` 探测存在性。嵌套上限内置默认 64（配置键 `max-include` / 命令行 `--max-include` 可覆盖）。诊断中的文件名始终为打开的实际路径。参数为字符串常量，或先展开为单个字符串常量的宏。

`%pathsearch` 复用同一搜索函数，但不打开文件：找到后向单行宏存储写入一个反引号编码的路径字符串宏；未找到报错。

`%depend` 同样复用该搜索函数，只把解析后的路径加入 `PP` 的依赖列表（按字符串去重、保持首次出现顺序），不读取文件内容；未找到报 `depend file '...' not found`。

### 3.4 条件指令

- `PP` 维护条件栈 `CondFrame{file,line,parent,active,taken,seen_else}`；`pp_active()` 以栈顶 `active` 判断当前行是否参与处理。
- 活动行：正常词法 → `pp_cond_directive` 优先匹配条件指令 → 其余指令与展开流程。
- 非活动行：quiet 词法（`pp_lex(...quiet=true)`）后只识别条件指令以跟踪嵌套，其余内容丢弃，因此假分支内的语法错误、未知指令与 `%error` 均不影响编译。多行宏体内的条件指令行例外：会先经 `body_substitute` 代入 `%N`/`%%` 再求值，保证 `%elif` 的条件使用本次调用的实参。
- `%fatal` 置位 `PP.fatal`：`exec_source` 各层循环在看到该标志后立即停止；宏/`%rep`/文件结束时不再检查未闭合条件块，避免级联诊断。
- 条件块以文件为边界：`pp_do_file` 记录进入时的栈深，结束时仍有未闭合帧则逐条报 `unterminated conditional block` 并弹出，避免条件块跨 `%include` 泄漏。
- 参数求值：`%if` 先 `pp_expand` 再 `expr_eval`；`%ifidn`/`%ifnidn`/ `%ifidni`/`%ifnidni` 两侧各自展开后逐记号比较（负向形式由 `cond_idn` 的极性参数取反，参数不合法或展开失败一律为假）；`%ifnum`/`%ifstr`/`%iftoken`/`%ifempty` 及各自负向形式展开后判断记号形状（`cond_kind` 的极性参数取反，展开失败一律为假）；`%ifdef`/`%ifndef` 不展开，在单行与多行两个宏存储中查询；`%ifctx`/`%ifnctx` 不展开，与上下文栈顶名字做大小写敏感比较（无上下文时前者为假、后者为真）；`%ifenv`/`%ifnenv` 不展开，按平台 `getenv` 判断变量存在且值非空；`%ifmacro`/`%ifnmacro` 不展开，只在多行宏存储中查询。
- `%error`/`%warning` 在活动区展开消息并渲染为诊断；`%error` 计入错误计数，影响退出码。`%fatal` 同样计入错误，并立即终止处理。

### 3.5 多行宏与循环执行

- `Macro` 增加 `MK_MULTI`，宏体以**原始逻辑行**数组保存（定义时按词法块捕获，同名嵌套按层数配对；`%macro`/`%imacro`/`%rmacro`/ `%irmacro` 都计入层数，`capture_block` 以指令名数组识别开启行）。
- 宏声明支持精确个数、`最少-最多` 范围与默认值列表：`Macro` 保存 `min_params`/`max_params` 与 `defaults[]`（默认值以记号序列保存，执行时才展开）；`%imacro` 以 `icase=true` 存小写键，原始拼写另存 `decl_name` 供 `%??` 使用；`%rmacro`/`%irmacro` 置 `recursive`。
- 执行以"行源（`Src`）"为抽象：文件源经 `read_logical_line` 读取，内存源遍历宏体/%rep 行数组。文件源读取一行后先用 `lexer_feed` 探测块注释是否闭合：未闭合则继续读取下一行、以 `\n` 连接，直到闭合为止，因此跨行块注释被组装为单条记录交给 `exec_line`；记录内的 `\n` 使行号按实际增长。`exec_source` 循环取行并交给 `exec_line`；宏调用与 `%rep` 通过递归 `exec_source` 深度优先执行，深度与单行宏共享 `TATUM_DEFAULT_MAX_DEPTH`（可配置）。
- 多行宏调用压入 `MacroFrame`：实参列表、宏体副本（防止执行期间 `%undef`/重定义导致悬空）、宏名键/声明拼写/调用拼写副本、`%%` 局部标签序号与 `exit` 标志。
- **递归保护**：调用前沿 `mframe` 链比较存储键与参数范围；普通宏命中同一重载即报 `recursive invocation of macro`，不同参数范围的重载可相互调用，`recursive` 宏放行（仍受深度上限）。
- 调用时先按实参个数选择参数范围匹配的重载（无匹配则报错），再把列表补齐到 `max_params`：第 k 个缺省实参取 `defaults[k - min_params]`，无默认值则为空。默认值在建立 `MacroFrame` 之后逐项经 `body_substitute` 解析，因此其中的 `%N`/`%0`/`%%`/`%00`/`%?`/`%??` 可以引用已就位实参与更早的默认值。`%rotate` 作用于补齐后的列表。
- 宏体行执行前做 `body_substitute`：`%0` → **实际传入**的实参个数，`%1..%N` → 实参记号，`%%name` → `..@<序号>.<name>`，`%00` → `..@<序号>.`，`%?` → 调用拼写，`%??` → 声明拼写，`%local` 声明的名字 → `..@<序号>.<名字>`；生成记号的行号统一指向调用行，诊断因此定位到调用点。
- 宏展开/执行体与 `%rep` 迭代中的错误/警告附带回溯链：`diag` 的回溯钩子沿统一的 `TraceFrame` 链由内向外逐帧输出 note（位置为各帧的调用/执行点）；note 不计入错误/警告数。多行宏、单行宏展开与 `%rep` 迭代均建立帧，消息分别为 `invoked from here`、`expanded from here` 与 `in %rep body (iteration N) from here`。
- `%exitmacro` 置 `MacroFrame.exit`；`exec_source` 与 `%rep` 循环均在每行/每次迭代前检查，实现当前宏的立即终止（不影响外层宏），宏结束时若已 exit 则静默截断该宏内打开的条件栈。
- `%rep` 经 `capture_block` 捕获正文，求值次数后逐次以内存行源执行；`RepFrame.exit` 实现 `%exitrep`（所属行源在下一行前立即截断）。
- `pp_expand` 跳过 `MK_MULTI`；多行宏调用仅由 `exec_line` 在行首识别：首个记号是 `TK_IDENT` 且命中 `MK_MULTI`，或位于行首连续标签链（`IDENT:`/`IDENT::`）之后；标签链中每个标签单独渲染成行。
- `cond_check_base` 统一处理条件块边界：文件、宏调用与 `%rep` 三者结束时都会报告并弹出未闭合的条件帧（`%exitmacro` 除外）。

### 3.6 上下文栈

- `PP` 维护 `ctx` 字符串数组（`strdup` 拥有）与 `n_ctx/cap_ctx`。
- `%push [name]` 压入（省略名字为空名）；`%pop` 弹出，空栈报错；`%repl name` 替换栈顶名称，空栈报错。
- 上下文名大小写敏感，栈在文件、`%include` 与宏调用之间共享；文件结束时允许残留上下文，不报错。

### 3.7 字符串指令

- 共用工具（`preproc.c` 顶部）：`string_decode` 取字符串常量内容（反引号串解释转义对，单/双引号串取原文）；
  `string_encode` 把字节序列写成反引号字面量（`\` 与 `` ` `` 加反斜杠）；`stringize_tokens` 按渲染规则把记号序列拼为文本（注释截断、空白归一化）。
- `%defstr NAME tokens...`：把 [2, arg_end) 切片，按 `%define` 规则截断 `%dnl`，`pp_expand` 后字符串化，定义 `MK_LAZY` 单字符串宏。
- `%deftok NAME string`：展开并解码字符串，用 `pp_lex` 重新切分为记号作为宏体（丢弃注释与 `%dnl` 之后内容），按 `MK_LAZY` 存储。
- `%strcat`：`split_args` 切分实参，逐个展开并要求单字符串常量，解码后拼接，定义为字符串宏。
- `%strlen`：展开并解码单字符串，`MK_NUM` 存字节数。
- `%substr`：实参为“字符串, 起始[, 长度]”；起始 1 起始、负数从末尾计，长度非负并截断到末尾，结果定义为字符串宏。
- `%str(...)`：在 `pp_expand` 的扫描循环中作为 `TK_MREF("str")` 处理（`expand_str_op`）。要求紧邻 `(`，括号内记号递归 `pp_expand` 后字符串化，替换整个 `%str(...)` 区间并置 `line_changed`；括号不配对时报 `unterminated %str argument list`。

### 3.8 依赖收集与 `-M` 输出

- `PP` 维护 `deps` 字符串数组；`dep_add` 按字符串去重并保持首次出现顺序。主输入文件（非 `<stdin>`）在 `run_stream` 中记录，`%include` 在 `pp_do_file` 成功打开后记录，`%depend` 在解析成功后记录。
- `-M`（`TatumOptions.emit_dependencies`）时展开文本写入 `tmpfile()` 后丢弃，不产生普通输出；只有处理完全成功才生成依赖规则，出现诊断错误时退出码 1 且不写依赖。
- 依赖目标：有 `-o` 用其值；否则取输入 basename 去扩展名加 `.o`。输入为标准输入且未给 `-o` 时由 CLI 按用法错误拒绝（退出码 2）。
- 依赖文本为一行 Make 规则 `目标: 依赖...`；路径中 `\` 转 `/`，空格、`#`、非盘符 `:` 与 `$`（→ `$$`）按 Make 规则转义。
- 有 `-o` 时依赖同样经 `<output>.tmp` 原子替换；否则写 stdout。

### 3.9 预定义宏

- `pp_init` 向单行宏存储注册 `__FILE__`、`__LINE__` 与 `__COUNTER__`，种类为 `MK_BUILTIN`（`Macro.builtin` 记录 `BUILTIN_FILE`/`BUILTIN_LINE`/`BUILTIN_COUNTER`）。
- 三者经正常的存储查找进入 `expand_macro_at`，在展开时生成记号：`__FILE__` 生成当前行源文件名的反引号字符串常量，`__LINE__` 生成 `PP.cur_line` 的数值记号，`__COUNTER__` 生成 `PP.counter++` 的数值记号。`exec_line` 在每行入口更新 `cur_line`；宏体行以调用点行号执行，单行宏包装因此取调用行。
- 作为普通存储条目，三者支持 `%undef` 删除与重定义（走统一的重定义警告），删除或覆盖后不再恢复。

## 4. 表达式求值（expr）

- 递归下降：
  `?: → || → && → | → ^ → & → ==/!= → 比较 → 移位 →加减 → 乘除模 → 一元 → 初等`。
- 所有算术在 **uint64** 上进行（回绕、无 UB），对外解释为 int64。
- 除法/取模：C 截断语义；除零与 `INT64_MIN / -1` 报错。
- 移位计数 `<0` 或 `>=64` 报错；`>>` 算术右移（负数用 `~((~x) >> n)` 可移植实现）。
- `&&`/`||`/`?:` 双侧求值（对齐 NASM；表达式无副作用故安全）。
- 数字合法性在求值时校验（非法数字字符、uint64 溢出均报错），词法层只宽松收集。
- 字符常量：单引号、1–8 字节、小端打包；双引号串报错。

## 5. 存储（macro）

- 链式哈希 1024 桶，FNV-1a；键为 `Macro.name`（`i` 变体存小写），`decl_name` 保留声明时的原始拼写（`%??` 使用）。
- `ms_put`：同键替换（返回 true 供单行宏重定义警告）。
- `ms_put_multi`：多行宏按参数范围重载——同范围替换，不重叠追加，重叠或大小写敏感性冲突拒绝定义（`MS_PUT_OVERLAP`/ `MS_PUT_CASE_CONFLICT`）。
- `ms_find_multi_args`：按实参个数选择重载，回传同名定义数量供诊断区分“无匹配重载”与“无定义”。
- `ms_find_icase`：只命中 `icase=true` 的宏（大小写敏感宏不参与不敏感查找）。
- `ms_remove`：先精确后不敏感；同名多行宏重载全部删除。
- 同一名字的大小写敏感与不敏感定义共享存储键；单行宏同键后定义者覆盖前者，多行宏同键可保存多个不重叠范围的定义。

## 6. 测试

- `tests/unit`：30 个可执行文件（strutil/lexer/lang_lexer/lang_parser/lang_exec/lang_symbol/ lang_asm/lang_obj/lang_omf/expr/macro/expand/directives/diag/opts/config、link_coff/link_merge/link_pe/link_elf/link_elf_dyn/link_macho/link_macho_dyn/link_omf 等），另加 `nasm_macros`，覆盖正常路径、错误路径与边界条件；经 ctest 注册。`test_directives` 以内存源驱动每条预处理指令，并在用例注释中标注所验证的隐藏特性（如 `%str` 的括号配对与转义、宏命名空间分离、条件栈边界、`%include` 搜索顺序）；`test_diag` 验证自定义 sink 上报、嵌套绑定恢复与 `tatum_run_stream` 的诊断回调端到端行为；`test_opts` 直接编译 `src/opts.c`，验证短选项聚簇、粘连/分离参数、长选项 `--name=value`、唯一前缀缩写、歧义、`--` 终止与错误消息。`nasm_macros/test_nasm_macros` 把 NASM 测试套件（BSD-2-Clause）中的宏/预处理器用例按 Tatum 语义改写为只验证预处理输出文本的单元测试（`%macro` 参数范围与默认值、`%rotate`/`%rep`/`%exitrep`、条件族、`%+`、`%xdefine` 时机、嵌套 `%include`），并以 CTest 用例名 `macro_nasm_macros`（标签 `macro`）独立分类。
- `tests/golden`：端到端用例（共注册 172 个 Golden CTest 用例，其中 8 个覆盖新语言前端及其用法/执行错误），cmake 脚本驱动 `tatum` 可执行文件，行尾归一化后文本比较；错误用例以非零退出码 + stderr 正则（`PASS_REGULAR_EXPRESSION`）校验。行标记用例通过 `NORMALIZE` 把用例目录前缀归一化为 `<root>`。CLI 用例覆盖长选项、前缀缩写、`--include`、`-` 标准输入、选项位于操作数之后（GNU 排列）与未知选项报错；`-M` 依赖用例由 `run_deps.cmake` 驱动（stdout 或 `-o` 文件输出）。

## 7. 跨平台约定

- C11、无第三方依赖；MSVC `/W4` 与 GCC/Clang `-Wall -Wextra
  -Wpedantic` 下零警告。
- `compat.h` 封装 `strcasecmp`（MSVC 为 `_stricmp`）。
- 路径拼接同时接受 `/` 与 `\`（`dir_of`）。
- 文件以文本模式读写（Windows 上 `\r\n` 可能归一化）。
- 可执行文件统一输出到 `build/bin/<Config>/`；Release 额外复制到 `build/bin/tatum(.exe)`，便于直接分发。
- 独立二进制：MSVC 使用静态 C 运行库（`CMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded...`）；GCC/Clang 在非 macOS 平台附加 `-static`（macOS 不支持，保持系统默认）。

跨平台注意点（原 [`AGENTS.md`](../AGENTS.md) §8，出现分歧时的判据）：

1. 文件路径分隔符与大小写敏感性：路径拼接同时接受 `/` 与 `\`，不得假设文件系统大小写不敏感。
2. 换行：仓库文本统一 LF（`.gitattributes` 的 `* text=auto eol=lf` 与 `.editorconfig` 的 `end_of_line = lf` 强制）；确需 CRLF 的文件（如将来的 `.bat`/`.cmd`）必须在两处显式豁免。
3. 字符编码：源文件按 UTF-8 读写；输出编码行为改变属于语言可见行为，需 ADR。**控制台侧**是另一回事：进程启动时把 Windows 控制台的输出/输入代码页对齐到 UTF-8（`console.c`，退出恢复），那是让控制台按我们的字节约定解释——写出去的字节不变，重定向流一个字节都不碰（TC-147）。
4. 整数类型宽度与对齐、`char` 符号性：不得依赖实现定义行为。
5. 平台特定行为不得当作通用行为；`strcasecmp` 一类单点差异经 `compat.h`，需要系统调用的平台层各收在各模块 `.c` 的 `#if` 分支里、不进任何头文件：`theme.c`（VT 启用）、`lineedit_input.c`（raw 模式读写与按键解析，TC-271）、`console.c`（代码页）。
6. 无法在非本平台验证时，必须在测试报告中声明未验证范围，不得声称跨平台功能已完成。

## 8. 公共 API 与诊断

公共头文件 `include/tatum/tatum.h` 提供两个入口：

- `tatum_run_file(input, output, opt)`：按路径读取输入；`output` 为 NULL 时写 stdout。
- `tatum_run_stream(fp, input_name, output, opt)`：处理已打开的输入流，不关闭 `fp`；`input_name` 为 NULL 时按 `<stdin>` 处理。

`TatumOptions` 字段：`include_dirs`/`n_include_dirs`、`defines`/ `n_defines`、`emit_line_markers`、`emit_dependencies`、`prefix`（0 表示默认 `%`）、`comment`（0 表示默认 `;`）、`diag_sink`、`diag_user`、`frontend`（`TATUM_FRONTEND_*`）、`emit_asm`（lang 前端必需）。调用方必须初始化所有字段（可用 `{0}`）。

诊断规则：

- `diag_sink` 为 NULL 时诊断写入 stderr，格式`文件:行:列: error|warning: 消息`（列号未知时省略 `:列`）；文件无关时写 `tatum: error: 消息`。
- `diag_sink` 非 NULL 时在调用线程上同步调用，消息不含换行，`file` 可为 NULL，`line`/`col` 为源位置（`col` 为 0 表示未知），`diag_user` 原样传入。
- 每次 `tatum_run_*` 创建独立 `Diag` 并绑定到当前线程，返回前恢复之前的上下文；因此可在 sink 中重入调用而不污染调用方状态。
- 上下文使用线程局部存储（MSVC `__declspec(thread)`，其他 `_Thread_local`），不同线程互不影响；未绑定时使用 stderr 回退。
- 返回值：0 成功；1 出现诊断错误（含无法打开输入、输入输出同文件、语法/宏错误、输出写入失败）。
- 内存分配失败为致命错误：`diag_oom()` 经当前上下文报告 `out of memory` 后以退出码 2 终止进程，不返回。

## 9. 源输入模型：整文件流 vs. 分块流 vs. 面向行读取

Tatum 按方言绑定的流水线——加上独立的 `tatum-dbg` 交互前端——刻意使用不同的源读取模型，因为它们的语言模型有着根本差异：

- **原生 `tatum` 与汇编路径（整文件连续字符流）**：`lang_run_stream()`（`src/lang_run.c`）经 `read_all()`（4 KiB `fread` 循环）把整个输入读进一个 NUL 结尾的堆上 `SBuf`，再把连续的 `const char *` 缓冲区交给 `lang_lex()`（`src/lang_lexer.c`）。词法器用单个指针 `lx.p` 推进，配以括号深度计数器 `lx.depth`（`()`/`[]` 抑制 `NEWLINE` 边界），产出完整 `LangTokVec`（文本在 `LangPool` 中驻留，ADR-0037），释放 `src`，并把 `LangTokVec` 的所有权移交给 `lang_parse()` 做零拷贝切片别名（ADR-0038）。
- **文本预处理器路径（面向行语义，可选环形缓冲 I/O）**：`preproc`（`src/preproc_source.c`）按逻辑行处理（对齐 NASM 面向行的 `pp_getline()` 模型），默认用 `fgets`，或可选环形缓冲（`--read-buffer`，ADR-0096）批量 `fread` 并在不移动缓冲字节的情况下切出逻辑行。
- **文本预处理器流水线（串联、内存内）**：`run_pipeline()`（`src/preproc.c`）把 `preproc` 的面向行阶段运行进一个 `tmpfile()` 流，再把该流交给 `lang_run_stream()`，因此 `asm` 无中间文件地结合两种读取模型（ADR-0071 D3）。
- **`tatum-dbg` 交互前端**：通过在 REPL 外壳收集行并把组装好的会话缓冲区作为整缓冲区内存流交给 `lang_run_image()`，把交互与词法解耦（ADR-0052）。

### 9.1 三方权衡矩阵

「流读取」涵盖两种不同的设计——**整文件缓冲**与**增量分块流**——它们相对**面向行读取**（NASM）各有不同的权衡：

| 维度 | 整文件流（`tatum` / 汇编） | 增量分块流 | 面向行读取（NASM 文本预处理器） |
| --- | --- | --- | --- |
| 多行语法（`/* */`、`(\n)`、`{}` 块） | **原生**：换行是普通流记号；无需 `\` 续行 | **支持**，但需要跨块的词法状态与部分记号拼接 | **受限**：假设一行一条语句；多行结构需要 `\` 续行或带外状态（`LexState`） |
| 词法吞吐与缓存局部性 | **最高**：线性批量 `fread`、以 `\0` 哨兵终结的裸 `*p++` 循环、无分块回绕检查 | **高**：批量系统调用，但每次推进都要检查缓冲边界/环形回绕 | **中等**：逐行缓冲拷贝；与 NASM 式多趟重展开结合时按趟数倍增 |
| 大输入峰值内存 | **最高**：完整源码 + 完整 `LangTokVec` + AST + IR 同时驻留（实测约 19× 源码大小） | **最低**：`O(分块大小)` 内存，与文件大小无关 | **极低**：`O(行长 + 活动宏栈)`；处理百万行 `%rep` 不物化全文 |
| 交互 / 管道响应性 | **低**：词法开始前必须到 EOF | **好**：按块推进 | **最佳**：每个换行发出一条语句 |
| 源码诊断与未来片段渲染 | **最佳**：诊断完成前保留 `src`，能以近零成本支持 Clang/Rustc 式源码行摘录与多行 span | **更难**：被覆盖的块需要重新 seek 或单独行缓存 | **仅局部**：当前行很方便，但多行错误（未闭合的 `{` / `/*`）丢失起始行文本 |
| 实现复杂度 | **最低**：干净映射到形式化单计数器 DFA（`tools/lexer-dfa.json`），零跨块边界情况 | **最高**：跨块多字节序列、长记号增长与环形回绕边界易出错 | **中等**：逐行简单，但为每个跨行结构累积特殊状态 |

### 9.2 对 `lang` 的架构结论

1. **为 `lang` 保留整文件流**：手写汇编文件通常从几 KB 到几 MB；整文件读取让 `lang_lexer` 保持形式可验证、快速、无跨块缺陷，同时支持完整的块/多行语法与未来的源码片段诊断。
2. **不要为极端输入把 `lang` 退化为面向行或分块词法**：改为通过显式输入/展开上限（`docs/security-privacy.md` §2.1）与多文件模块化编译（`#include` / `#import`，ADR-0241；分离的 `.o`/`.obj` 链接）约束最坏情况内存。
3. **保留交互解耦**：把 REPL/逐行 UX 留在外层外壳（`tatum-dbg`），而不是让核心 `lang` 词法器复杂化。
