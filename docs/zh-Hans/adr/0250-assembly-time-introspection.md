---
title: "带三层求值纪律的汇编期内省原语（L2）"
adr_id: ADR-0250
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0250 带三层求值纪律的汇编期内省原语（L2）

- **状态**：Accepted（2026-12-19；0.3 将上下文常量改名为 `__UPPER__` 族；0.4 把决策收窄到 `--frontend=lang` 的默认 tatum 方言，把 `op_size` 改为位，拆分 `has_isa`/`cpu_has`，引入 `#assert`，并退役类型/布局查询与 `code_size`；0.5 修正 `op_size` 示例，使 x87 `st(i)` 与零宽表条目返回 0）。
- **日期**：2026-12-19
- **范围**：仅 `--frontend=lang` 默认 tatum 方言：`src/lang_parser.c`、`src/lang_exec*.c`、`src/lang_asm_eval.c`、`src/lang_asm.c`、`src/lang_ir.*`、`src/diag_codes.def`、文档与测试。不改 `--frontend=asm`/`preproc`、不改 `--syntax nasm|masm|asm86`、不改编码器、不改 CLI，不使用任何新内建时不改输出字节。
- **前序**：ADR-0243（操作数谓词与共享 token 分类器）、ADR-0080 D2（`__FILE__`/`__LINE__` 语义）、ADR-0241（导入）、ADR-0242（展开链）、`docs/design-assembler-passes.md`（趟结构）、TC-400（Tier A 实现）、TC-401/TC-402（将按本 ADR 修订）、TC-403（Tier A 修正）。消费者上下文：Atalanta ADR-0004 因今天不存在符号/源码原语，把 panic 位置报告为裸 `RIP`。

## 1. 背景与问题

`--frontend=lang` 宏已经能检查操作数形状：ADR-0243 增加了 `is_reg`/`is_mem`/`is_imm`，`defined()`/`is_macro()` 回答编译期绑定问题（`docs/syntax-v0.1.md` §4.2.1）。TC-400 增加了寄存器元数据与目标常量。宏或静态检查接下来想问的是：

1. 当前汇编器状态是什么（`bits`、当前节、当前 `cpu`）；
2. 最终的符号/节布局是什么（某符号是否存在、它在哪个节）。

lang 前端的数据源有限且已只读：生成的寄存器表（`tools/regs.dat` → `RegDef`）、`Asm` 状态（`bits`、`cur`、`cpu_feat`、节表）、最终符号表，以及不可变的 CLI 配置。前端**没有用户可见的类型系统**，也**没有过程构造**；`MasmType`/`MasmField` 与 `PROC` 属于 MASM 方言，不是默认 tatum 语言的一部分。暴露它们的设计要么让默认方言依赖另一方言，要么发明一套并行的类型系统，两者都违反 INV-01/INV-03。

核心风险是求值时机。token 形状与不可变目标查询可以在宏展开（`lang_exec`）期间、任何字节存在之前回答。依赖布局的查询需要汇编器的最终状态。若允许这种查询驱动 `#if` 去改变指令大小，汇编器就会震荡：条件改变长度，长度改变标签，标签又改变条件。这与分支松弛已防护的非收敛同属一类（`AS238`，`src/lang_asm.c` §`relax_step`）。

## 2. 决策

采用三个明确命名的层加一个零字节断言语句。一个内建恰好属于一层；在错误上下文使用它是一个诊断，而不是静默重求值。

### D1 Tier A — 展开期（在 `lang_exec` 中求值）

可用于 `#if`、`#expr`、`#var`、`#const` 与宏体。依赖：参数 token 切片加上不可变 CLI/目标配置；绝不依赖 `Asm` 状态。

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `is_reg`、`is_mem`、`is_imm` | 操作数形状谓词 | ADR-0243 D2 |
| `is_label(op)` | 当操作数恰为一个不是寄存器名的标识符时为 `1`（不检查声明） | `lang_is_register()` |
| `op_size(op)` | 操作数宽度**以位计**，来自 `RegDef.width * 8`（`rax`→64、`al`→8、`xmm0`→128）；非寄存器、零宽表条目（mask/MMX）以及 x87 `st(i)` 返回 `0`，因为 `st(i)` 是本地解析、不在生成表中 | `tools/regs.dat` |
| `reg_class(op)` | 整数类别：`1` GPR、`2` 向量、`3` x87/MMX、`4` mask、`5` 段、`6` 控制/调试/测试/tile、`0` 其他 | `RegDef` flags |
| `reg_id(op)` | 稳定数值 id（`code` 加类别判别位），用于比较两个寄存器；非寄存器为 `0`。`reg_id` 比较仅在 `is_reg` 守卫之后才有意义，因为两个非寄存器在 `0` 处也相等 | `RegDef.code` |
| `defined(name)`、`is_macro(name)` | 编译期绑定查询（不是汇编符号） | `docs/syntax-v0.1.md` §9.1 |
| `__FILE__`、`__LINE__` | 调用处源码位置；与同名预处理器内建的值一致（ADR-0080 D2） | ADR-0080 D2 |
| `__ARCH__`、`__ENDIAN__`、`__ABI__` | 不可变字符串：`x86`、`little`，以及由输出格式与动态链接器设置推导的 `win64`/`sysv`/`baremetal` | CLI 配置 |
| `has_isa(name)` | 当 `name` 在 CLI 选定的 CPU 能力集（`--cpu` 或格式基线）中时为 `1`；文件中的 `cpu` 指令**不**影响此值。当前 `cpu` 指令用 Tier B 的 `cpu_has` | `tools/cpus.dat`、`CpuFeat` |

`is_label` 刻意是*形状*谓词：前向标签仍是标签。存在性检查属于 Tier C（`sym_kind`），从而避开“它到底定义了没有？”的顺序陷阱。

### D2 Tier B — 汇编期（在 `lang_asm` 表达式位置求值）

在有 `Asm` 实例的位置可用。值反映该语句处、两趟中的状态。

| 内建 | 含义 | 依据 |
| --- | --- | --- |
| `__BITS__` | 当前 `a->bits`（16/32/64） | `Asm.bits` |
| `__SECTION__` | 当前节名（未命名时为 `".text"`）；字符串值，因此只能在 `#assert` 字符串比较中使用 | `Asm.cur` |
| `cpu_has(name)` | 当 `name` 在当前 `a->cpu_feat` 能力集（`cpu` 指令可见）中时为 `1` | `cpu_has()` |

它们只依赖*更早*指令建立的状态，因此不会震荡。Tier B 数值名字可出现在数据伪指令操作数与 `#assert` 中；字符串值的 `__SECTION__` 只能出现在 `#assert` 相等/不等比较中。在展开期表达式使用 Tier B 名字报 `EX069`（“内建需要汇编上下文”）。

### D3 Tier C — 依赖布局（最终布局趟之后求值）

| 内建 | 含义 |
| --- | --- |
| `sym_kind(name)` | `0` 未定义、`1` 标签、`2` Equ（`equ`/MASM `=`）、`3` Extern |
| `section_of(name)` | 最终节名（字符串）；未定义、`equ` 与 `extern` 符号为 `""` |

`section_of` 是字符串值，只参与 `#assert` 的 `==`/`!=` 比较。`sym_kind` 是存在性查询：`sym_kind(x) != 0`。`defined()` 仍是仅编译期，不得用作汇编符号存在性测试。

Tier C 名字**只**在新零字节语句内有效：

```text
#assert (cond, "message")
```

- 它是元语句（`#` 前缀，不产出字节），在语句位置解析，可用于
  顶层、块内、宏体内（每次展开一个断言，位于调用处
  位置）以及 `#import` 声明文件中。
- 展开把 `#const`/`#var`/参数绑定代入条件，然后把残余
  表达式降到 IR。它在第二趟之后、最终符号值与节名存在时求值一次。
- 断言内的 `$`/`$$` 使用第 1 趟为断言语句记录的位置。
- 失败时报 `EX071`，附断言源码位置与消息（INV-06）。
- Tier C 名字出现在其他任何位置报 `EX070`（“此处不允许依赖布局的内省”）；
  `code_size` 刻意不引入，因为 lang 表达式没有语句块原子。短跳范围、缓存行对齐
  与 SMC 补丁长度用现有标签加 `#assert` 表达（例如 `#assert (end - start <= 127, "...")`）。

### D4 诊断优先级

| 位置 | Tier B | Tier C |
| --- | --- | --- |
| 展开期（`#if`、`#const`、`#var`、`#expr`、宏体） | `EX069` | `EX069` |
| 汇编期表达式（`db` 操作数、指令操作数、`equ`） | 允许（仅数值） | `EX070` |
| `#assert` | 允许 | 允许 |

### D5 默认行为与范围

内省只观察。不使用任何新内建、无 `#assert` 时，每种格式与方言的输出字节都不变。所有新名字与 `#assert` 都限定在 `--frontend=lang` 的默认 tatum 方言；`--frontend=asm`/`preproc` 与 `--syntax nasm|masm|asm86` 保持现有行为。扩展其中任何一个都是单独的 ADR。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 暴露一套处处可用的扁平内建集 | `sym_kind`/`section_of` 在布局前确实不存在；扁平集会令前向引用行为取决于哪一趟先回答，并破坏 INV-01。 |
| 在宏展开时求值所有内建，让前向标签解析为占位符 | 占位符会让已文档化的断言变假，并静默误断言。 |
| 允许依赖布局的内建进入 `#if` 并迭代到不动点 | 条件可能改变指令长度，长度改变标签地址，地址又改变条件；`AS238` 表明项目已需要显式非收敛护栏。 |
| 通过新的 `#const` 绑定暴露汇编状态，而非内建 | 会让状态快照在编译期命名空间中可变且依赖顺序，破坏已文档化的编译期/汇编符号分离。 |
| 增加链接脚本表达式语言（`-T`） | 按 ADR-0240 §5 与 ADR-0246 §D5 超出范围；无消费者要求任意节控制。 |
| 基于 MASM `MasmType` 注册表实现 `sizeof`/`alignof`/`offsetof` | 默认 tatum 方言没有类型系统；暴露 MASM 注册表会把两个方言耦合起来并制造第二事实源。类型布局是生产者的职责（见 ADR-0251 §D2）。 |
| 把 `code_size { ... }` 实现为表达式原子 | Lang 表达式没有语句块原子；块入表达式会改变文法并重复布局测量。现有标签加 `#assert` 覆盖短跳范围、对齐与 SMC 补丁长度。 |
| 扩展 `defined()` 去回答汇编符号存在性 | `defined()` 在展开期运行，看不到前向标签；改变其值也会改变现有程序。`sym_kind` 是显式的 Tier C 查询。 |
| 把布局后语句命名为 `#static_assert` | lang 前端用短元名（`#if`、`#for`、`#repeat`）；`#assert` 陈述同样的契约而不借用 C++ 拼写。 |

## 4. 影响

**正面**

- 宏获得操作数大小/类别/id 与目标上下文查询，而不需要第二张寄存器名表：所有值都来自生成表。
- 无需等待链接期即可对最终符号存在性与节位置做静态检查。
- 分层规则让前向引用行为可预测、可测试；震荡在结构上不可能发生，而不是事后才检测到。
- 默认方言保持自洽：无 MASM 类型注册表、无臆造的 struct/proc 构造、无新的 `sizeof` 式语言特性。

**负面**

- 三层加断言语句比一套扁平内建集更多；文档、测试与诊断必须说明每个名字属于哪一层。
- `has_isa`（CLI 基线）与 `cpu_has`（当前 `cpu`）是两个回答相关问题却不同的名字；用户必须读分层表。
- `section_of` 要求断言求值器支持字符串比较。
- 没有针对 struct 类数据的布局/类型内省；该能力推迟到未来的 lang 类型系统 ADR 或生产者产出的元数据。
- 只有 `--frontend=lang` 与默认 tatum 方言获得这些名字。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 有消费者需要 `sizeof`/`offsetof`/`alignof` 或类型布局描述符；则在单独 ADR 中定义 lang 布局构造（或生产者产出的描述符契约），而不是暴露 MASM 的注册表。
- 有消费者需要测量匿名语句块；则设计显式的 `#measure` 元语句，而不是块入表达式。
- 有消费者不止一次用 Tier B 或 Tier C 名字写 `#if`，或要求依赖布局的值去选择编码形式；则重新考虑带护栏的不动点模型。
- Atalanta（或其他内核消费者）要求 panic 报告中的 `file:line` 而非 `RIP`；则源码位置必须进入产出的调试元数据，而不仅停留在宏展开。
- 增加第二架构或大端目标；则 `__ARCH__`/`__ENDIAN__` 不再是常量。
- `--syntax=nasm`/`masm` 对这些名字出现真实消费者；则为方言对齐另开 ADR。

## 6. 依据

- ADR-0243 §D1–D2：现有谓词与共享 token 分类器；无第二名字表。
- `docs/syntax-v0.1.md` §4.2.1、§4.4、§8.3、§9.1、§9.4：表达式文法、参数类别、int64 编译期值、符号命名空间与两趟解析。
- `src/lang_cpu_tables.h` §`RegDef` / `src/lang_asm_names.c`：寄存器元数据与只读 `REGS[]` 表。
- `src/lang_asm_eval.c`：汇编表达式求值；`src/lang_ir.h`：语句 IR 与源码位置；`docs/design-assembler-passes.md`：第一/第二趟与松弛。
- `src/lang_asm.c` §`relax_step` / `AS238`：现有非收敛护栏。
- Atalanta `docs/adr/0004-boot-panic-protocol.md` §4（只读消费者上下文）。

## 7. 修订 — 上下文常量命名（0.3）

`@file`/`@line`/`@arch`/`@endian`/`@abi`（Tier A）与 `@bits`/`@section`/`@proc`（Tier B）改名为 `__FILE__`、`__LINE__`、`__ARCH__`、`__ENDIAN__`、`__ABI__`、`__BITS__`、`__SECTION__` 与 `__PROC__`。分层语义与值不变；只有拼写改变。

理由：默认 tatum 方言的标识符起始集（`src/lang_lexer.c` 中的 `is_id_start`）排除 `@`，因此 `@` 形式产生 `LX004`，不修改词法器并改变 NASM/MASM 方言边界就无法解析。`__UPPER__` 族匹配现有预处理器内建 `__FILE__`/`__LINE__`/`__COUNTER__`（`src/macro.h`），无需词法器改动，且让汇编期常量与函数式内建（如 `op_size()`）在视觉上区分开来。决策负责人：funnyddq，2026-12-19。

## 8. 修订 — 语言前端范围修正（0.4）

0.2/0.3 决策写于仔细核对 lang 前端的类型/过程边界之前。0.4 修正范围与内建集：

- **范围**：仅 `--frontend=lang` 的默认 tatum 方言。其他前端（`--frontend=asm`/`preproc`）与其他方言（`--syntax nasm|masm|asm86`）明确排除。
- **`op_size` 以位计**，而非字节：`rax`→64、`al`→8、`xmm0`→128、非寄存器→0；零宽表条目（mask/MMX）与 x87 `st(i)` 也返回 0，因为它们不在承载宽度的 `REGS[]` 行内。字节值是 `op_size(x) / 8`。
- **`has_isa` / `cpu_has` 拆分**：`has_isa(name)` 仍是不可变 CLI/格式基线（Tier A）；当前 `cpu` 指令用 `cpu_has(name)`（Tier B）查询。同一名字不再在两个层中表示两个不同含义。
- **Tier B 退役** `sizeof`、`alignof`、`offsetof` 与 `__PROC__`。lang 前端没有类型注册表也没有过程构造；暴露 MASM 的 `MasmType`/`PROC` 会耦合方言并制造第二事实源。
- **Tier C 退役** `code_size`。Lang 表达式没有语句块原子；基于现有标签的 `#assert` 覆盖短跳、对齐与 SMC 检查。
- **`#assert` 取代 `#static_assert`**，以 `#assert (cond, "message")` 作为零字节布局后语句。`sym_kind` 返回 `0` 未定义、`1` 标签、`2` Equ、`3` Extern；`section_of` 返回字符串并在 `#assert` 中比较。
- **诊断优先级固定**：展开期 Tier B/C 用 `EX069`；`#assert` 之外的汇编期 Tier C 用 `EX070`；断言失败用 `EX071`。
- **卡片影响**：TC-400 的 `op_size` 值按 TC-403 修正；TC-401 去掉类型与 `code_size` 工作，实现 Tier B/C 加 `#assert`；TC-402 由 ADR-0251 0.3 单独修订。不使用新名字与 `#assert` 时不改任何输出字节。

## 9. 修订 — `op_size` 表覆盖（0.5）

TC-403 的红相显示 `st0` 不是 `tools/regs.dat` 行：x87 寄存器在 `lang_asm_parse.c` 中本地解析，MMX 条目（`mm0`–`mm7`）刻意携带 `width = 0`，因为它们与 mask 寄存器共享编码域。因此 `op_size` 无法在不改变寄存器表含义的前提下为 `st0` 报 80 或为 `mm0` 报 64。0.5 删除错误的 `st0`→80 示例：`op_size` 对非寄存器、零宽表条目与 x87 `st(i)` 返回 0。对每个承载宽度的行，值仍是 `RegDef.width * 8`。