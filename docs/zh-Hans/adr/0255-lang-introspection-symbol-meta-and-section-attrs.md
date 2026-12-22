---
title: "扩展 lang 前端内省：符号元数据、助记符与段寄存器查询、`__CPU__` 与节属性（L2）"
adr_id: ADR-0255
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0255 扩展 lang 前端内省：符号元数据、助记符与段寄存器查询、`__CPU__` 与节属性（L2）

- **状态**：Accepted（2026-12-20）
- **日期**：2026-12-20
- **范围**：`--frontend=lang`，仅默认 tatum 方言：`src/lang_exec_expr.c`、`src/lang_asm_eval.c`、`src/lang_parser.c`（保留名列表）、`src/diag_codes.def`、文档与测试。`src/lang_asm_names.c` 原样复用（其只读名字谓词已经 `lang_asm.h` 暴露）。不改 `--frontend=asm`/`preproc`、不改 `--syntax nasm|masm|asm86`、不改编码器、不改 CLI、不改不使用新内建时的发射字节。
- **相关**：ADR-0250（三层求值纪律）、ADR-0243（操作数谓词）、ADR-0103 D6（只读名字谓词 `lang_is_register`/`lang_is_mnemonic`/`lang_is_segment_register`）、ADR-0046 D4（`LangSymType` `STT_*` 对齐）、ADR-0093 D4（`LangSymBind`/`LangSymVis` `STB_*`/`STV_*` 对齐）、ADR-0082（bin 节对齐）、ADR-0031 D6（数据宽度自然对齐）。

## 1. 背景与问题

ADR-0250 建立了三个内省层并有意停在最小集。它遗漏了四个族，而 lang 前端本就持有这些数据，因此加入它们是零膨胀扩展（无新表、无新遍、未使用时不改字节）：

1. **符号元数据** —— `type`（ADR-0046）与 `global sym:type`/`weak`/`hidden`/…（ADR-0089、ADR-0093）已把 `sym_type`/`bind`/`vis`/`global` 写入汇编器的最终符号记录（`Asm.sym_order`，一个 `LangObjSym[]`）。宏目前无法读回它们。
2. **助记符与段寄存器形状查询** —— `lang_is_mnemonic` 与 `lang_is_segment_register` 已作为语法高亮器的只读名字谓词存在（ADR-0103 D6）。它们未暴露为 Tier A 内建。
3. **当前 CPU 名** —— `Asm.cpu_name` 持有活动 `cpu` 指令的名字（或 `"all"`），但只有 `cpu_has(name)` 暴露数值能力集，而非名字本身。
4. **节属性** —— 当前节的标志与最终对齐已计算并发射（`sh_addralign`），但 `#assert` 无法陈述它们。

绑定风险与 ADR-0250 相同：依赖数据/指令发射的值**不得**被允许去主导 `#if` 或数据操作数，否则汇编器会震荡（`AS238` 类）。三层已编码该纪律；本 ADR 只把每个新名字分配到正确层并固定其值语义。

## 2. 决策

给 `--frontend=lang` 的默认 tatum 方言增加九个内建，每个恰在一个 ADR-0250 层。`is_mnemonic`/`is_segment_register` 是 Tier A；`__CPU__`/`__SECTION_FLAGS__` 是 Tier B；`sym_type`/`sym_bind`/`sym_vis`/`sym_global`/`__SECTION_ALIGN__` 是 Tier C。

### D1 Tier A —— 助记符与段寄存器形状查询

沿既有 `query_kind`/`eval_query_builtin` 路径（`src/lang_exec_expr.c`），恰如 `is_label`/`op_size` 取一个操作数切片。

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `is_mnemonic(name)` | 当 `name` 是命名共享表中指令助记符的单个标识符时为 `1`；否则 `0`。大小写不敏感，无 CPU 能力检查，无诊断。非标识符操作数得 `0` | `lang_is_mnemonic()` |
| `is_segment_register(name)` | 当 `name` 是命名段寄存器（`RegDef.sreg`）的单个标识符时为 `1`；否则 `0`。非标识符得 `0` | `lang_is_segment_register()` |

两者复用只读名字谓词，故不引入第二个助记符/寄存器列表。在汇编操作数中它们保持既有 `AS013`（「不支持函数调用」）行为，与 `is_reg`/`op_size` 相同。

### D2 Tier B —— `__CPU__` 与 `__SECTION_FLAGS__`

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `__CPU__` | 字符串值：当前 `cpu` 指令的名字，未受限时为 `"all"`。仅在 `#assert` 的 `==`/`!=` 字符串比较中可用，与 `__SECTION__` 完全一致；任何数值上下文报 `EX070` | `Asm.cpu_name` |
| `__SECTION_FLAGS__` | 数值：当前节的标志位，采用前端的规范 ELF64 `SHF_*` 词汇（`SHF_WRITE`=0x1、`SHF_ALLOC`=0x2、`SHF_EXECINSTR`=0x4）。可在汇编表达式与 `#assert` 中使用 | `Section.flags` |

`__SECTION_FLAGS__` 是 Tier B，因为节标志在节创建或声明属性的 `section` 指令时一次性设置，绝不被节内的 `align`/`sectalign`/数据/指令指令修改。因此语句观察到稳定值。内部 ELF64 `SHF_*` 词汇是所有写出器的规范表示（COFF/Mach-O 在输出时转换它），故直接暴露它避免特定格式的标志集。

`__CPU__` 是字符串值，因为面向人的值是名字而非位掩码；数值问题已是 `cpu_has(name)`。

### D3 Tier C —— 符号元数据与 `__SECTION_ALIGN__`

仅在最终布局遍后、`#assert` 内部求值，与 `sym_kind`/`section_of` 同点。

| 内建 | 含义 |
| --- | --- |
| `sym_type(name)` | `LangSymType`：`0` NOTYPE、`1` OBJECT、`2` FUNC、`10` IFUNC（ELF64 `STT_*` 对齐） |
| `sym_bind(name)` | `LangSymBind`：`0` LOCAL、`1` GLOBAL、`2` WEAK（ELF `STB_*` 对齐） |
| `sym_vis(name)` | `LangSymVis`：`0` DEFAULT、`1` INTERNAL、`2` HIDDEN、`3` PROTECTED（ELF `STV_*` 对齐） |
| `sym_global(name)` | 符号在全局/导出组中（`LangObjSym.global`）时为 `1`，否则 `0` |
| `__SECTION_ALIGN__` | 数值：当前节的输出对齐，与 `asm_finalize_obj` 写为 `os->align` 的值相同 |

元数据族的值语义：

- 数据源是 `Asm.sym_order` 中的最终符号记录（一个 `LangObjSym[]`），即 `asm_finalize_obj` 拷贝进对象的同一批记录，故内省值等于发射对象的符号元数据。到 assert 求值时刻记录已完全应用：`define_label` 填 `global`/`section`/`offset`，`extern`/`common` 以 `global = true` 追加记录，且 `global`/`type` 应用循环（`src/lang_asm.c`，第一遍后）设置 `global`、`sym_type`、`bind`、`vis`、`private_extern`。
- `sym_type`、`sym_vis` 与 `sym_global` 原样报告对应 `LangObjSym` 字段。
- `sym_bind` 报告*推导出的*绑定，与 `asm_finalize_obj` 经 `lang_obj_add_sym`（ADR-0093 D4）写出的值相同：当记录 `bind` 非 LOCAL（一个 `weak` 声明）时用它，否则当 `global` 设置时为 `GLOBAL`、未设置时为 `LOCAL`。此推导是强制的 —— `sym_order[i].bind` 本身只存*显式*绑定（memset 默认 LOCAL；`weak` 声明写 WEAK），故仅读该字段会把普通 `global foo` 符号误报为 LOCAL。
- 未定义名（无定义、无 `extern`、无 `equ`）与 `equ` 常量对四个函数都返回 `0`（它们没有 `LangObjSym` 记录）。`extern` 符号有 `global = true` 的记录，故 `sym_global` 与推导的 `sym_bind` 为 `1`；除非 `type` 声明覆盖，`sym_type`/`sym_vis` 默认为 `0`。

`__SECTION_ALIGN__` 是 **Tier C 而非 Tier B**，因为节对齐在节完全汇编前不是最终值：`align`/`alignb` 与数据宽度指令抬高 `max_align`，`sectalign` 抬高 `attr_align`（`src/lang_asm_data.c`），这些都可在节内较早语句之后发生。其值定义为匹配发射的 `sh_addralign`（`asm_finalize_obj`）：NASM `-f bin` 为 `attr_align`（`bin_section_align`），否则为 `max(attr_align, max_align)`。

### D4 诊断优先级

ADR-0250 D4 表形状不变地扩展：

| 位置 | Tier A | Tier B | Tier C |
| --- | --- | --- | --- |
| 展开期（`#if`、`#const`、`#var`、`#expr`、宏体） | 允许 | `EX069` | `EX069` |
| 汇编期表达式（`db` 操作数、指令操作数、`equ`） | `AS013`（非调用） | 仅数值；`__CPU__` `EX070` | `EX070` |
| `#assert` | 允许 | 允许 | 允许 |

新名字加入 `introspect_assembly_context`，故 Tier B/C 名字的展开期使用照旧报 `EX069`。

### D5 默认行为与范围

内省仅为观察。无新内建且无 `#assert` 时，所有格式与方言的输出字节不变。所有名字限 `--frontend=lang` 的默认 tatum 方言；其他前端与方言保持既有行为。

## 3. 替代方案与拒绝理由

| 方案 | 为何拒绝 |
| --- | --- |
| 让 `__SECTION_ALIGN__` 成为可在数据操作数中使用的 Tier B 名字 | `attr_align`/`max_align` 被后续 `align`/`sectalign`/数据宽度指令抬高，故节中的值不是最终值；让它主导操作数或 `#if` 重新引入 ADR-0250 §1 已防护的 `AS238` 震荡类。 |
| 在展开期（Tier A）暴露 `sym_type`/`sym_bind`/`sym_vis`/`sym_global` | 最终 type/bind/vis 仅在布局后可知；前向标签尚无记录。展开期需要占位并会静默误 assert（ADR-0250 §3）。 |
| 让 `__CPU__` 数值化（能力位掩码） | 位掩码问题已是 `cpu_has(name)`；同一问题的第二个数值拼写冗余。字符串名是 `#assert` 实际要比较的值，与 `__SECTION__` 对称。 |
| 把 `sym_global` 并入 `sym_bind`（报 `sym_bind == GLOBAL`） | `global`（导出分组，COFF StorageClass）与 `bind`（ELF 绑定，含 `weak`）是 `LangObjSym` 中不同字段；合并会丢失 `weak` 区分与 LOCAL/非 LOCAL 分组事实。 |
| 把 `__SECTION_FLAGS__` 暴露为格式规范化标志集 | 前端的规范词汇已是 ELF64 `SHF_*` 位且每个写出器都转换它们；逐格式集会让同一节属性的含义分叉并破坏 ADR-0251 所珍视的「每种格式同值」属性。 |
| 加 `is_segment_register` 并让用户改写 `reg_class(name) == 5` | `reg_class == 5` 已回答段性，但直接谓词匹配既有 `is_reg`/`is_label` 形状谓词族，读作意图而非魔数。为对称接受冗余。 |
| 在 `is_mnemonic` 内检查 CPU 能力 | `lang_is_mnemonic` 是纯名字形状谓词（ADR-0103 D6），无能力检查无诊断；能力门禁是 `cpu_has`/`has_isa` 的职责。 |

## 4. 影响

**正面**

- 宏与 `#assert` 现可陈述符号 type/bind/vis/export 与当前节 flags/alignment，无需第二个名字表或新遍：每个值都来自 `Asm.sym_order` 记录、节状态或已在手的只读名字谓词。
- `__SECTION_ALIGN__` 报告对象将携带的确切 `sh_addralign`，故断言可捕获自然对齐跌破调用者要求的节。
- `is_mnemonic`/`is_segment_register` 复用高亮器谓词，故宏层与语法层共享「这是否助记符/段寄存器」的单一真相源。

**负面**

- 九个名字扩大文档化内建面；每个都须在 `docs/syntax-v0.1.md` 陈述其层、在测试中陈述其值源。
- `is_segment_register` 是对 `reg_class(name) == 5` 的薄便利；冗余是有意的，但多一个需记住的名字。
- `sym_global` 与 `sym_bind` 相邻但不同；用户须读 D3 表以免当作同义词。
- `__SECTION_FLAGS__` 暴露原始 ELF64 `SHF_*` 位；读者须了解内部词汇，它目前只在此处与 `lang_obj.h` 中记录，而非面向用户的语法文档。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 消费者想在展开期得到符号元数据（例如在符号定义前按声明类型分支）；则在单独 ADR 中对 `TypeDecl`/`global_decls` 定义 Tier A *声明*查询，而非对 `sym_type` 重新分层。
- 消费者不止一次请求在数据操作数或 `#if` 中使用 `__SECTION_ALIGN__`；则在 ADR-0250 已列的同一条触发下重考受保护的定点模型。
- 第二架构或非 ELF 格式需要不映射到 ELF64 `SHF_*` 位的标志词汇；则引入规范化标志集并弃用原始位形式。
- 消费者需要数值比较 `__CPU__` 或对照特性名比较；则加显式字符串相等助手或扩展 `cpu_has`，而非重载 `__CPU__`。

## 6. 依据

- ADR-0250 §D1–D5：层定义、诊断优先级、范围与零膨胀契约。
- ADR-0103 D6 / `src/lang_asm_names.c` `lang_is_mnemonic`/`lang_is_segment_register`：只读名字谓词，大小写不敏感，无能力检查。
- ADR-0046 D4 / ADR-0093 D4 / `src/lang_obj.h` `LangSymType`/`LangSymBind`/`LangSymVis`：与 ELF `STT_*`/`STB_*`/`STV_*` 对齐的枚举，及 `global` bool 与 `bind` 的区别。
- `src/lang_asm_internal.h` `Asm.sym_order`/`Asm.cpu_name`/`Section.flags`/`attr_align`/`max_align`：元数据族、`__CPU__`、`__SECTION_FLAGS__` 与 `__SECTION_ALIGN__` 的数据源。
- `src/lang_asm_data.c` `asm_align_ex`/`asm_sectalign`/`asm_data`：`max_align`/`attr_align` 在汇编期被抬高，是 `__SECTION_ALIGN__` 为 Tier C 的原因。
- `src/lang_obj.c` `lang_obj_add_sym`：`bind` 由 `global` 推导（GLOBAL/LOCAL）且仅被显式非 LOCAL `bind` 覆盖 —— `sym_bind` 必须复现的精确推导。
- `src/lang_asm_output.c` `asm_finalize_obj`：`os->align = attr_align`（bin）对比 `max(attr_align, max_align)`（对象格式），`__SECTION_ALIGN__` 镜像的值。
- `src/lang_asm_eval.c` `intro_eval_ident`/`intro_eval_call`/`assert_string_value`、`src/lang_exec_expr.c` `query_kind`/`eval_query_builtin`/`introspect_assembly_context` 与 `src/lang_parser.c` `is_operand_predicate`：新 Tier A/B/C 名字的挂载点。
