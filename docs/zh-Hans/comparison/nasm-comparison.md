---
title: Tatum 与 NASM 架构对比报告
doc_id: COMPARE-NASM
version: 0.7
status: Archived
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# Tatum 与 NASM 架构对比报告

> 本文件是**架构对比**（设计哲学、模块边界）；同一目录下的 [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md) 是**差距与改进落地报告**（功能/编码长度/性能的实测清单与修复进度），两者分工不重叠：想知道「为什么这样设计」看本文，想知道「还差什么、修到哪一步」看那一份。

> 本文件是一份**对比分析报告**，不是任何行为事实的权威来源；与 [`../design-insn-tables.md`](../design-insn-tables.md)、[`../syntax-v0.1.md`](../syntax-v0.1.md) 冲突时以那两份为准。NASM 在本项目中的地位是「逐条字节对拍基线」，不是设计标准（见 [`../reference/sources.md`](../reference/sources.md) §1、S-02 与 [`../charter.md`](../charter.md) §3.1 的 Non-goal）。文中出现的运行数字（助记符数、形式数、用例数）一律以 [`../development-status.md`](../development-status.md) 为唯一出处，本文不重复、不另立数字。

## 1. 结论摘要

Tatum 与 NASM 是**两种设计哲学**：

- **NASM** 是「工业级、全覆盖、历史兼容」的成熟产品，用字节码 IR + 评分匹配换取极致的数据密度与优化灵活性，代价是三十年级累积的复杂度与笼统的诊断。
- **Tatum** 是「小而美、可解释、易扩展」的教学/研究型汇编器，用固定字段模式引擎 + 三层数据驱动 + 全解析语句模型换取简洁、诊断质量与跨平台确定性，代价是覆盖窄、优化弱、生态空。

一句话：NASM 赢在**能力与兼容**，Tatum 赢在**架构洁净度与可解释性**。

## 2. Tatum 架构要点

Tatum 用 C11 写成，目标是把 x86/x86-64 源码稳定地汇编成 flat binary 或 ELF64 目标文件（`ET_REL`），并内置一整套宏预处理器。核心架构决策如下。

### 2.1 三前端：一个可执行文件、两套独立语言管道外加一条串联管道

这是最独特的决策之一（ADR-0006），后经 ADR-0071（`asm` 串联）与 ADR-0072（默认改回 `lang`）扩展：

```
tatum
 ├─ --frontend=preproc → 旧 `%` 前缀宏预处理器（lexer/preproc/macro/expr）
 ├─ --frontend=lang（默认）→ lang_lexer→lang_parser→lang_exec→lang_ir→lang_asm→lang_obj
 └─ --frontend=asm（别名 --assemble）→ 先 preproc 写入 tmpfile() 流，再交给 lang（内存串联，ADR-0071）
```

三个前端共享 `opts`（GNU 风格参数解析）、`diag`（诊断）、`outfile`（原子写出）、`strutil`，两套语言管道的词法/语法模块彼此独立；`asm` 不新增第三套词法，只是把两者串联。这样诊断格式、参数解析、安全写出逻辑只有一份实现，三个前端行为天然一致；代价是 CLI 选项要区分「共享」与「仅会汇编的前端有效」（如 `--emit-asm`、`-f elf64`，`lang` 与 `asm` 通用）。

### 2.2 全解析语句模型（区别于 NASM 的「行透传」）

语言前端走编译器式的完整管道：

```
源码 → lang_lexer（DFA 词法）→ lang_parser（AST）→ lang_exec（执行/宏展开）
     → 语句 IR → lang_asm（两趟汇编）→ lang_obj → bin / elf64
```

整份源文件先完成词法+语法解析、再执行，明确放弃 NASM「边读边输出、字节恒等」的行透传。宏展开产出带源位置的语句 IR，汇编器直接消费 IR，不经过文本中间层。由此：诊断能精确回溯宏展开链与源位置；`--emit-asm` 只是诊断转储，不承诺与输入字节恒等。

### 2.3 词法器是「单计数器自动机」而非普通 DFA

词法规则形式化为单计数器确定性自动机 `(q, d)`——用深度计数器 `d` 判定 `()`/`[]` 内的换行是否结束语句。规范、实现、网页演示器、C/JS 差分测试共用 `tools/lexer-dfa.json` 单一数据源。规范与实现靠生成器保证不漂移。

### 2.4 三层数据驱动的指令表（核心亮点）

这是架构灵魂（ADR-0001）：

```
tools/insns.dat → gen_insn_tables.py → src/lang_insn_tables.h → lang_asm.c 模式引擎（match→emit）
```

「改不改 C 源码」被明确划成三层边界：

| 层 | 场景 | 改动 |
| --- | --- | --- |
| ① 纯数据 | 现有类型词 + 现有编码种类可表达 | 只改 `insns.dat` + 重新生成 |
| ② 新类型词 | 需要新操作数类别（如 AVX-512 的 `k`） | 改生成器 `TYPE_WORDS` 词汇表 |
| ③ 新编码种类 | 新前缀/新 ModRM 语义（如 EVEX） | 生成器加 kind + `lang_asm.c` 加 `emit_*_form` |

编码规格按前缀与 ModRM 语义分类（类数与成员清单见 [`../design-insn-tables.md`](../design-insn-tables.md) §2，本文不硬编码），模式引擎按 `insns.dat` 行序首匹配（ADR-0002）。寄存器表、CPU 能力表也全部数据化（`regs.dat`、`cpus.dat`），由生成器产出。

### 2.5 语言层：现代风格的元编程

语言用 `#` 前缀做元语句，宏调用是裸标识符；`{}` 是块、`;` 是语句分隔符（不再是注释）、`//` 与 `/* */` 是注释。元编程能力包括：

- `#const` / `#var` / `#expr`（参数化表达式）/ `#macro`（带类别参数：`tokens`/`ident`/`value`/`stmt`）；
- 卫生宏：`#local` 生成新鲜名，形参不捕获调用点符号；
- `#if`/`#elseif`/`#else`、`#while`/`#repeat`/`#for`（含区间 `a..b`、列表字面量）、`#break`/`#continue`/`#return`；
- 作用域链 + 宏展开帧隔离；递归深度、循环次数都有显式上限。

### 2.6 两趟汇编 + 分支松弛 + ELF64 重定位

第一趟收集标签、累计语句大小（直接分支在 `auto` 模式迭代松弛 rel8/rel32 到稳定），第二趟求值表达式、产出重定位。ELF64 下符号引用生成 `R_X86_64_*` 重定位，内存默认 RIP-relative（`[rel]`/`[abs]` 可显式覆盖）。这是完整的可重定位对象文件输出能力，不是只能出 flat binary。

## 3. 与 NASM 的核心差异

| 维度 | NASM | Tatum |
| --- | --- | --- |
| 指令数据表达 | 字节码 IR：`insns.dat` 编码字符串经 `insns.pl` 编译成压缩字节码，`assemble.c` 里的解释器执行 | 固定字段 `InsnForm` 表 + 模式引擎直接 `emit_*_form` 发射，无字节码、无解释器 |
| 前缀建模 | 前缀本身也写成数据（如 `evex.nf0.nd0...`），通用编码器解释 | 编码种类硬编码在生成器 + C 引擎（类数见 `design-insn-tables.md`），新前缀类走第③层改 C |
| 匹配策略 | 评分匹配：`matches()` 对全部模板打分（`MOK_GOOD`/`MOK_FUZZYn`）+ 旗标（`OPT`/`SM`/`ND`…） | 首匹配：按 `insns.dat` 行序取第一条完全匹配，值域窄者靠排序写在前（ADR-0002） |
| 优化模型 | `-O0/-O1/-Ox`：立即数缩短、自动选 movabs、`strict` 关键字 | 分支松弛 + 形式级短编码选择（8086 专用形式按值域与模式排序），无 `-O` 级别模型 |
| 查找 | 完美哈希 | 二分查找助记符、线性查找寄存器 |
| 覆盖范围 | 8086 到 APX/AVX-512 全量 | x86-64 常用子集 + AVX-512 主要族 + 16 位模式（8086 起逐代收口，现状见 [`../development-status.md`](../development-status.md)） |
| 反汇编 | 同一数据源双产物（汇编器 + 反汇编器） | 明确不做反汇编器（Non-goal） |
| 语法 | 传统 `%`/`$` 风格，兼容历史 | 现代 C 风格 `#`/`{}`/`//`，不兼容 NASM |
| 输出 | 多种格式（bin/obj/elf64/macho…） | 仅 flat binary + ELF64 |

## 4. Tatum 的优势

1. **架构简单、无历史包袱。** NASM 的 `assemble.c` 承载三十年级特殊旗标（HLE/ZU/NF!/APX…）；Tatum 匹配/发射分层清晰，编码规格分类直白，无 Perl、无字节码解释器，构建期不依赖代码生成。
2. **构建独立性极强。** 只依赖 C11 标准库 + CMake，工具脚本只依赖 Python 3 标准库（INV-05），克隆即可构建；生成物入库并靠 `check_insn_tables.py` 校验「重新生成 == 入库文件」逐字节一致（INV-02）。
3. **诊断质量高出一档。** 能给出 `operand N of 'x' must be …` 级别的定制错误链 + 宏展开回溯链；NASM 只有 `MERR_OPSIZEMISMATCH` 这类笼统错误。每条诊断强制带 `file:line:col`（INV-06）。
4. **数据校验更主动。** 生成器拒绝非法数据行（角色约定错误、未知类型词、同签名歧义/乱序形式）；NASM 很多约束只在运行时才暴露。
5. **语言设计现代且安全。** 全解析语句模型 + 卫生宏 + 显式上限，避免了传统汇编器的隐式行为与宏卫生陷阱；ELF64 重定位语义定义精确，与 System V ABI 一致。

## 5. Tatum 的劣势

1. **指令覆盖远不及 NASM。** 当前是 x86-64 常用子集（千余助记符级），AVX-512 尚有族内缺口、gather/scatter 与 VEX 时代仍在补；NASM 覆盖 8086→APX/AVX-512 全量。
2. **优化能力弱。** 只有形式级短编码选择（如 8086 的 `40+r`、`A0`–`A3`、`83 /r` 优先于 `81 /r`），没有 NASM 的 `-O` 级别模型：无立即数缩短搜索、无 movabs 自动选择、无 `strict`；松弛只覆盖分支。
3. **「改指令不改 C」只在第一层成立。** 判断新指令落在三层边界哪一层需要经验，判错会中途返工；NASM 的字节码 + 词汇表几乎总能落进纯数据。
4. **首匹配有静默风险。** 数据排序错了会静默改变编码（值域窄的形式必须写在前）；NASM 的评分匹配虽复杂但更稳健（ADR-0002 明确把行序纳入语义，这一风险是设计上已知的代价）。
5. **查找性能一般。** 二分查找 + 线性寄存器查找 vs NASM 完美哈希，汇编大型文件时每条指令语句一次查找，性能有差距（单人工具规模下可忽略）。
6. **无系统化安全验证。** 无 sanitizer 构建、无 fuzz 目标、无压力基线，属宪章 §7 承认的已知缺口。
7. **生态与兼容性为零。** 不兼容 NASM 语法意味着没有现成代码库、教程、工具链可复用；用户须学一门新语言。这是「设计洁癖」的代价。

## 6. 结论

- NASM 的价值在**能力边界**：覆盖全、优化强、生态成熟，适合生产环境与作为对拍基线。
- Tatum 的价值在**架构质量**：把「规范、实现、测试三者一致」（INV-01）与「生成物不手改」（INV-02）当成架构级不变量来对待——这在单人维护、AI 协作的仓库里，是远比指令覆盖率更稀缺的工程质量。

两者并非同一赛道：Tatum 不追求取代 NASM，而是追求「同一份源码在三平台产出相同字节」（INV-08）与「行为可解释」这两个 NASM 因历史包袱难以彻底兑现的目标。

## 7. 依据

- [`../charter.md`](../charter.md) §2–§5（范围、Non-goals、不变量）
- [`../high-level-design.md`](../high-level-design.md)（模块划分与管道）
- [`../syntax-v0.1.md`](../syntax-v0.1.md)（词法 DFA、语句模型、ELF64 重定位）
- [`../design-insn-tables.md`](../design-insn-tables.md)（三层边界、编码规格分类）
- [`../reference/sources.md`](../reference/sources.md)（NASM 作为对拍基线的定位）
- ADR-0001（三层数据驱动）、ADR-0002（首匹配顺序）、ADR-0006（双前端）、ADR-0071（asm 串联管道）、ADR-0072（默认前端改回 lang）
