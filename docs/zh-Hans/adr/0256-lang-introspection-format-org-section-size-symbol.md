---
title: "补全 lang 前端内省面：输出格式、org 基址、节类型/位宽/大小与剩余符号元数据（L2）"
adr_id: ADR-0256
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
category: decision
source_of_truth: false
---

# ADR-0256 补全 lang 前端内省面：输出格式、org 基址、节类型/位宽/大小与剩余符号元数据（L2）

- **状态**：Accepted（2026-12-27）
- **日期**：2026-12-21
- **范围**：`--frontend=lang`，仅默认 tatum 方言：`src/lang_exec_expr.c`、`src/lang_asm_eval.c`、`src/lang_parser.c`（保留名列表）、文档与测试。不改 `--frontend=asm`/`preproc`、不改 `--syntax nasm|masm|asm86`、不改编码器、不改 CLI、不改不使用新内建时的发射字节。
- **相关**：ADR-0250（三层求值纪律）、ADR-0255（首批补全：符号元数据、助记符/段寄存器查询、`__CPU__`、节属性）、ADR-0243（操作数谓词）、ADR-0048（32 位对象格式）、ADR-0223 D11（OMF `common` COMDEF）、ADR-0224（OMF 逐节位宽）、ADR-0093 D4（`private_extern` 与 `LangSymBind`/`LangSymVis` 对齐）、ADR-0046 D4（`LangSymType` 对齐）。

## 1. 背景与问题

ADR-0250 建立了三个内省层，ADR-0255 填补了第一个缺口族（符号 `type`/`bind`/`vis`/`global`、`is_mnemonic`/`is_segment_register`、`__CPU__`、`__SECTION_FLAGS__`/`__SECTION_ALIGN__`）。还剩两个族，lang 前端本就持有数据但宏或 `#assert` 无法读回，故补全它们同样是零膨胀扩展（无新表、无新遍、未使用时不改字节）：

1. **输出格式名** —— `Asm.format`（`LangAsmFormat`）在 CLI/配置期固定且汇编期从不改变，但只暴露了 `__ABI__`（一个推导归约）。宏无法按实际输出格式（`bin` vs `elf64` vs `omf` …）分支，迫使写作者经 `__ABI__`/`__BITS__` 间接推断。
2. **Org 基址** —— `Asm.org_base`（由 `org` 指令设置，由 `Asm.seen_org` 跟踪）是平坦输出基址，但 `#assert` 无法陈述它。
3. **剩余节属性** —— 当前节的类型（`PROGBITS`/`NOBITS`）、逐节位宽（16/32，ADR-0224）与最终大小都存于 `Section`/`LangObjSection`，但 ADR-0255 只暴露了标志与对齐。
4. **剩余符号元数据** —— `LangObjSym.offset`、`common_size`/`common_align`（ADR-0223 D11）与 `private_extern`（ADR-0093）已写入最终符号记录，但 ADR-0255 加入的元数据族止于 `type`/`bind`/`vis`/`global`。

绑定风险与 ADR-0250 相同：依赖数据/指令发射的值**不得**主导 `#if` 或数据操作数（`AS238` 震荡类）。本 ADR 只把每个新名字分配到正确层并固定其值语义。

## 2. 决策

给 `--frontend=lang` 的默认 tatum 方言增加九个内建，每个恰在一个 ADR-0250 层。`__FORMAT__` 是 Tier A；`__SECTION_TYPE__`/`__SECTION_BITS__`/`__ORG__` 是 Tier B；`__SECTION_SIZE__`/`sym_offset`/`sym_common_size`/`sym_common_align`/`sym_private_extern` 是 Tier C。

### D1 Tier A —— `__FORMAT__`

沿 `__ARCH__`/`__ENDIAN__`/`__ABI__` 的既有字符串常量路径（Tier A，不可变 CLI 配置，可用于 `#assert` 字符串比较）。

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `__FORMAT__` | 字符串值：活动输出格式的 CLI `-f` 名 —— `"bin"`、`"elf64"`、`"win64"`、`"macho64"`、`"elf32"`、`"win32"`、`"macho32"` 或 `"omf"`。仅在 `#assert` 的 `==`/`!=` 字符串比较中可用；任何数值上下文报 `EX070` | `Asm.format`（`LangAsmFormat`） |

字符串拼写即 CLI `-f` 开关接受的同名（ADR-0045/0047/0048、ADR-0223），故值稳定、格式无关，且除一个 8 项 `LangAsmFormat` → 字符串映射外无需翻译表。

### D2 Tier B —— `__SECTION_TYPE__`、`__SECTION_BITS__`、`__ORG__`

三者由一个指令在每个可观测 span 内至多设置一次，绝不被 `align`/`sectalign`/数据/指令发射修改，故语句观察到稳定值（正是让 `__SECTION_FLAGS__` 在 ADR-0255 中为 Tier B 的同一论证）。

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `__SECTION_TYPE__` | 数值：当前节在前端词汇中的类型 —— `0` PROGBITS、`1` NOBITS（`LangSecType`） | `Section.type` |
| `__SECTION_BITS__` | 数值：当前节的逐节位宽 —— `16` 或 `32`（ADR-0224；`bits` 指令在节创建时固定节，故当后续 `bits` 指令改变代码宽度时它可与 `__BITS__` 不同） | `Section.bits` |
| `__ORG__` | 数值：当前 org 基址，即 `org` 指令最近设置的值（默认 `0`）。主要对平坦输出（`bin`/`omf`）有意义；对象格式在输出时以 `0` 携带它 | `Asm.org_base` / `Asm.seen_org` |

`__SECTION_TYPE__` 是数值（`0`/`1`）而非字符串值，因为 `LangSecType` 是两值枚举，在源文本中无面向人的拼写 —— `#assert` 比较针对数值，与 `sym_type` 对称。`__SECTION_BITS__` 区别于 `__BITS__`（代码宽度，16/32/64，ADR-0250）：节位宽在节创建时固定，仅在 OMF 中变化，因为节可越过 `bits` 变更存活。

### D3 Tier C —— `__SECTION_SIZE__` 与剩余符号元数据

仅在最终布局遍后、`#assert` 内部求值，与 `sym_kind`/`section_of`/`sym_type`（ADR-0250/0255）同点。

| 内建 | 含义 |
| --- | --- |
| `__SECTION_SIZE__` | 数值：当前节的最终字节大小，匹配对象写出器发射的 `size`（`sh_size`/`SizeOfRawData`；对 NOBITS 节计数含 `resb`/`align` 填充） |
| `sym_offset(name)` | 数值：符号在其节内的最终偏移（`LangObjSym.offset`） |
| `sym_common_size(name)` | 数值：符号的 OMF common 大小（`LangObjSym.common_size`）；非 common 符号为 `0` |
| `sym_common_align(name)` | 数值：符号的 OMF common 对齐（`LangObjSym.common_align`）；非 common 符号为 `0` |
| `sym_private_extern(name)` | 数值 `0`/`1`：符号的 Mach-O 私有外部标志（`LangObjSym.private_extern`） |

元数据族的值语义，形状与 ADR-0255 D3 相同：

- 数据源是 `Asm.sym_order` 中的最终符号记录（一个 `LangObjSym[]`），即 `asm_finalize_obj` 拷贝进对象的同一批记录，故内省值等于发射对象的元数据。
- `sym_offset` 原样报告 `LangObjSym.offset`（节相对偏移，非绝对地址）。`extern` 符号（节 `-1`）报告 `0`。
- `sym_common_size`/`sym_common_align` 原样报告字段；仅 16 位 OMF `common name size[:align]` 声明设置它们（ADR-0223 D11），其他符号报告 `0`。
- `sym_private_extern` 原样报告 `LangObjSym.private_extern`（`0`/`1`）；仅 Mach-O 写出器消费它，且仅 `private_extern` 声明设置它（ADR-0093）。
- 未定义名（无定义、无 `extern`、无 `equ`）与 `equ` 常量对四个函数都返回 `0`（它们没有 `LangObjSym` 记录）。

`__SECTION_SIZE__` 是 **Tier C 而非 Tier B**，原因与 `__SECTION_ALIGN__`（ADR-0255 D3）相同：大小在节完全汇编前不是最终值。其值匹配发射的 `LangObjSection.size`（`asm_finalize_obj` 写出的同一 `size`）。

### D4 诊断优先级

ADR-0250 D4 / ADR-0255 D4 表形状不变地扩展：

| 位置 | Tier A | Tier B | Tier C |
| --- | --- | --- | --- |
| 展开期（`#if`、`#const`、`#var`、`#expr`、宏体） | 允许 | `EX069` | `EX069` |
| 汇编期表达式（`db` 操作数、指令操作数、`equ`） | 仅字符串；`__FORMAT__` 数值用 `EX070` | 仅数值 | `EX070` |
| `#assert` | 允许 | 允许 | 允许 |

新 Tier B/C 名字加入 `introspect_assembly_context`，故展开期使用照旧报 `EX069`。

### D5 默认行为与范围

内省仅为观察。无新内建且无 `#assert` 时，所有格式与方言的输出字节不变。所有名字限 `--frontend=lang` 的默认 tatum 方言；其他前端与方言保持既有行为。

## 3. 替代方案与拒绝理由

| 方案 | 为何拒绝 |
| --- | --- |
| 加读取符号大小的 `sym_size(name)` | `LangObjSym` 无 `size` 字段（只有 `common_size`）；普通符号不跟踪符号大小，发射为 `st_size = 0`。加入它需要新符号表字段加声明面，**不是**零膨胀。推迟到引入符号大小跟踪的单独 ADR。 |
| 加读取 `RegDef.cpu` 的 `reg_min_cpu(op)` | 它报告寄存器*最小*能力要求，易被误读为「当前可用」（那个问题是 `cpu_has`/`has_isa`）。价值边际且名字招致误用。 |
| 让 `__SECTION_TYPE__` 字符串化（`"progbits"`/`"nobits"`） | `LangSecType` 无源文本拼写，数值是稳定、格式无关的事实；字符串拼写会为一个无比较收益的事加 2 项名字映射。 |
| 让 `__ORG__` 成为 Tier C 值 | `org_base` 是指令驱动（仅在 `org` 指令处改变）而非发射驱动，故节中读取稳定。Tier B 正确且与 `__BITS__` 对称。 |
| 把 `__SECTION_BITS__` 并入 `__BITS__` | 它们回答不同问题：`__BITS__` 是*代码*宽度（16/32/64）可中途改变，`__SECTION_BITS__` 是节创建时固定的逐节宽度（16/32，OMF `P` 位）。合并会在后续 `bits 32` 之后把 `bits 16` 下声明的节误报。 |
| 把 `sym_offset` 暴露为绝对地址 | 绝对地址是 `__ORG__ + section.file_off + offset`，依赖写出器的节拼接，非符号记录属性。节相对 `offset` 是稳定、可验证的事实；绝对寻址已可通过符号自身值得到。 |

## 4. 影响

**正面**

- 内省面现覆盖宏可能合理要 assert 的每个 `LangObjSym`/`Section`/`Asm` 字段，无第二个名字表、无新遍 —— 每个值来自最终符号记录、节状态或已在手的不可变 CLI 配置。
- `__FORMAT__` 关闭最大剩余盲点：格式特定宏分发不再需经 `__ABI__`/`__BITS__` 推断格式。
- `__SECTION_SIZE__`/`sym_offset` 启用「必须装入 bank/page/segment」类静态断言（`#assert __SECTION_SIZE__ <= 510`、`#assert sym_offset(entry) < 0x10000`）。

**负面**

- 再多九个名字扩大文档化内建面；每个都须在 `docs/syntax-v0.1.md` 陈述其层、在测试中陈述其值源。
- `__SECTION_TYPE__`/`__SECTION_BITS__`/`sym_common_*`/`sym_private_extern` 只对特定格式（OMF/Mach-O）有意义；其他格式报告中性 `0`，读者不得误为错误。
- `sym_offset` 是节相对而非绝对；期望地址的用户须加 `__ORG__ + section.file_off`，内建有意不提供。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 消费者想要符号大小；则在单独 ADR 中引入符号大小跟踪（一个 `size` 字段加声明面）并在那里加 `sym_size`，而非扩展本批次。
- 消费者请求在数据操作数或 `#if` 中使用 `__SECTION_SIZE__` 或 `sym_offset`；则在 ADR-0250 已列的同一条触发下重考受保护的定点模型。
- 非 ELF 格式需要不映射到既有 `LangSecType`/16/32 值的节类型或逐节位宽词汇；则扩展枚举而非加平行拼写。
- 消费者需要同时把 `__FORMAT__` 与架构或位宽比较；则优先 `__ARCH__`/`__BITS__`（已 Tier A/B）或加专用助手，而非重载 `__FORMAT__`。

## 6. 依据

- ADR-0250 §D1–D5：层定义、诊断优先级、范围与零膨胀契约。
- ADR-0255 D1–D5：首批补全与 Tier A/B/C 名字的精确挂载点。
- `src/lang_obj.h` `LangAsmFormat`/`LangSecType`/`LangObjSym`/`LangObjSection`：`LANG_FMT_*` 枚举（bin/elf64/win64/macho64/elf32/win32/macho32/omf）、`LANG_SEC_PROGBITS`/`NOBITS` 枚举，及作为本批次数据源的 `offset`/`private_extern`/`common_size`/`common_align`/`type`/`bits`/`size` 字段。
- `src/lang_asm_internal.h` `Asm.format`/`org_base`/`seen_org` 与 `Section.type`/`bits`/`size`：支撑 `__FORMAT__`、`__ORG__`、`__SECTION_TYPE__`、`__SECTION_BITS__` 与 `__SECTION_SIZE__` 的汇编期状态。
- `src/lang_asm_symbol.c`（ADR-0224）：新节继承当前位宽，是 `__SECTION_BITS__` 可与 `__BITS__` 不同的原因。
- ADR-0223 D11（`common` COMDEF）、ADR-0093 D4（`private_extern`）：本批次暴露的 OMF/Mach-O 特定元数据字段。
- ADR-0045/0047/0048/0223：`__FORMAT__` 复现的 `-f` 格式名拼写。
- `src/lang_asm_eval.c` `intro_eval_ident`/`intro_eval_call`/`assert_string_value`、`src/lang_exec_expr.c` `query_kind`/`eval_query_builtin`/`introspect_assembly_context` 与 `src/lang_parser.c` `is_operand_predicate`：新 Tier A/B/C 名字的挂载点。
- 交付：九个名字在提交 `2e87a7d7`（TC-408）落地；规范文本见 `docs/syntax-v0.1.md` §4.2.1（语义）与 §4.2.2（应用示例）。
