---
title: "Lang `#macro` 展开链池与回溯传播到汇编诊断、列表与调试行表（L2）"
adr_id: ADR-0242
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0242 Lang `#macro` 展开链池与回溯传播到汇编诊断、列表与调试行表（L2）

- **状态**：Accepted（2026-12-17，由用户批准；TC-386 实现 P27-M2）
- **日期**：2026-12-17
- **范围**：仅 `--frontend=lang`（`src/lang_ir.{h,c}`、`src/lang_exec_internal.h`、`src/lang_exec.c`、`src/lang_exec_macro.c`、`src/lang_asm.c`、`src/lang_asm_output.c`、`src/dwarf.c`、`src/codeview.c`、`src/lang_run.c`、测试）。不改变 `--frontend=asm`/`--frontend=preproc` 行为、`--emit-asm`、CLI 选项、诊断代码分配，或生成的目标字节（除 `-g` 下 `lang` 宏展开语句的行号外）。
- **相关**：`docs/plan/roadmap.md` §17 P27-M2、ADR-0063 / ADR-0064 / ADR-0106（`%line` 源位置与展开链）、ADR-0098（`PP105` 定义位置提示）、ADR-0095（单一源位置准则）、ADR-0037 / ADR-0038 / ADR-0039（文本池、切片别名、错误恢复）、ADR-0070 / ADR-0071（两种列表与汇编管线）、ADR-0099 / ADR-0101（`-g` DWARF/CodeView 行表）、ADR-0241（`#include`/`#import` 文件归属）。

## 1. 背景与问题

`--frontend=lang` 在执行解析后的 AST（`lang_exec`）时展开 `#macro` 调用。每次调用把一个 `CallFrame`（`name`、调用 `file`/`line`/`col`、`is_expr`）压入 `Exec.stack`；宏体被内联执行，其语句经 `exec_raw` 直接追加到 `LangIr`。`lang_exec` 返回时，`Exec.stack` 被释放。`LangIrStmt` 只保留宏体内语句的 `file`、`line`、`col`（外加一个 `owned` 标志）—— 没有任何宏身份、调用位置、定义位置或外围链存活到汇编阶段。

这在同一条数据路径上造成三个具体缺口：

1. **汇编阶段诊断丢失展开回溯。** `lang_exec` 期间产生的诊断（例如宏体内的 `EX007`）调用回溯钩子 `exec_trace`，它在每个调用帧追加 `EX015` 提示（`in expansion of #macro '<name>'`）。`lang_asm` 稍后产生的诊断（例如对 `#macro emit(v) { db v }` 调用 `emit(300)` 时的 `AS023: value 300 out of range for db`）无法访问 `Exec.stack`，只报宏体位置 `m.tasm:2:5`，没有调用位置或定义位置提示。相比之下：
   - NASM 3.02 对等价的 `%macro` 在调用行打印警告，并在定义行打印 `... from macro 'emit' defined here`；
   - tatum 自己的 `--frontend=asm` 路径（preproc 发射 `%line ... "#at" ... "#def" ...`）已经携带一个 `LangSrcMap` 标记，其 `defs` 在汇编期产生 `PP105` 定义提示，其 `chain`/`ats` 由 ADR-0106 加入。
2. **`lang` 宏展开的 `-l` 列表不显示链。** 对 `%line` 标记的输入，`render_listing` 在源列之后打印 `  ; <- %m (a.asm:12) <- @2/5`（ADR-0063 / ADR-0064 / ADR-0106 D1）。原生 `lang` 输入没有 `%line` 标记，因此 `LangSrcMap` 为空，`lang` 宏展开语句只列宏体行而没有链；若不经两阶段 `--line-markers` 管线（而它对 `lang` `#macro` 本就不存在），无法看出是哪次调用产生了该行。
3. **`-g` 行表把宏展开代码归属到宏体。** DWARF `emit_line` 与 CodeView `f2 LINES` 读取 `sp->line`（语句在宏体内的行号），仅通过 `LangSrcMark.src_line` 覆盖；没有 `%line` 标记时调试器看到的是定义体行号，而若宏在另一个文件定义，语句的 `line` 属于定义文件，而行表唯一的 `name` 条目却是主输入。
4. **跨文件宏定义错误归属 `file`。** `call_macro` 从不把 `ex->file` 切换到宏定义文件。由文件 A 中定义、文件 B 中调用的宏发射的语句被存为 `file = B` 与来自 A 体的 `line/col`。同一问题影响跨文件/被导入宏的执行期诊断。

`LangSrcMap` / `LangMacroDefs` / `LangMacroAts` 不能作为主载体复用：它们由 `preproc` 产生的文本 `%line` 指令构建，而 `lang` 宏展开不产生这种文本。但二者必须共存，因为 `--frontend=lang` 接受含字面 `%line` 标记的输入（`lang_exec` 中的 ADR-0095 回退），且 `--frontend=asm` 把预处理的、携带 `%line` 的文本经同一 IR/汇编器路径送入。

## 2. 决策

为 `LangIr` 增加一个**原生展开链池**：`lang_exec` 为每个活动 `#macro` 调用记录一个 `LangExpNode`，并为每个发射的 `LangIrStmt` 打上 `exp_id`；`lang_asm` 诊断、`render_listing` 与 `-g` 行表发射器消费该池。只要存在带宏元数据的匹配标记，现有的 `%line` `LangSrcMap` 仍是权威。

### D1 `LangIr` 上的 `LangExpNode` / `exp_id` 池（由 `lang_exec` 创建）

```c
typedef struct {
    const char *name;       /* 宏名，驻留于 LangPool */
    const char *call_file;  /* 调用位置文件（调用时的 ex->file），驻留 */
    int call_line, call_col;
    const char *def_file;   /* 包含 #macro 定义的文件，驻留 */
    int def_line, def_col;  /* #macro 头语句的 line/col */
    int parent;             /* 外围节点的 exp_id；0 = 顶层 */
} LangExpNode;

typedef struct {
    LangExpNode *v;
    size_t n, cap;
} LangExpPool;
```

- **`exp_id` 编码**：`LangIrStmt.exp_id == 0` 表示「非宏展开」。非零 id 以 1 为基标识池节点（`parent == 0` = 顶层）。选 `0` 为默认值使 `LangIrStmt` 的 `memset`/`{0}` 初始化安全；所有现有 `lang_ir_push*` 函数初始化 `exp_id = 0`（`exec_raw` 中的两处调用点使用新的 `*_exp` 变体或等价的设置器来打上活动 id）。
- **池所有权**：节点数组由 `LangIr` 所有，在 `lang_ir_free` 中释放；`lang_ir_init` 清空它。所有字符串驻留于 `LangPool`（ADR-0037）并被借用，因此池必须与 `LangIr` 同寿命，正如 token 文本与 `LangSrcMap` 字符串一样。`LangIr` 增加一个指针/大小/容量三元组（`exp_pool`）。
- **节点创建**：`call_macro` 在 `push_frame` 成功后追加一个节点（对非限定与 `alias::macro(...)` 调用都是），其 `parent = ex->exp_cur`，然后设 `ex->exp_cur = id`；所有退出路径在 `pop_frame` 前恢复保存的 `ex->exp_cur`。`#expr` 帧不记录：表达式从不发射 IR 语句，`#expr` 的执行期回溯仍走现有 `exec_trace` 路径。
- **共享节点**：宏体执行期间发射的语句（包括嵌套控制流 `#if`/`#while`/`#repeat`/`#for` 发射的语句）都得到最内层活动 id；沿 `parent` 遍历得到内到外的帧。每次调用一个节点（而非每语句一个）使内存与宏调用次数成正比，而非展开行数。
- **调用/定义坐标**：`call_file`/`call_line`/`call_col` 来自宏调用语句（传给 `push_frame` 的同一组值，取自调用方的 `ex->file`）。`def_file` 在 `register_macro` 运行时捕获（注册时的 `ex->file` —— 在 `#include`/`#import` 执行期间 `ex->file` 是子/被导入路径，因此被导入宏指向被导入文件）。`def_line`/`def_col` 是 `#macro` 头 `LangStmt` 现有的 `line`/`col`。`MacroDef` 增加 `const char *def_file`。
- **定义文件执行上下文**：`call_macro` 保存 `ex->file`，在宏体持续期间设其为 `m->def_file`，并在每次退出时恢复。宏体发射的语句因此携带定义文件（宏体内的 `#include` 仍切换到被包含文件并恢复到定义文件）。`CallFrame` 已捕获调用方文件，所以 `EX015` 调用位置仍在调用方。
- **IR 文本不变**：`lang_ir_render`（`--emit-asm`）输出不变；池是语句旁的元数据。

### D2 传播到 `lang_asm` 诊断（不新增诊断代码）

- **活动节点绑定**：在 `lang_ir` 中新增线程局部钩子，仿照现有 `lang_srcmap_set_active` 模式：`lang_exp_set_active(const LangIr *ir, int exp_id)` 与 `lang_exp_trace()`。`asm_pass`（`src/lang_asm.c`）在每条语句分发周围绑定 `ir->v[i].exp_id`（两遍及所有分支松弛轮次），并在返回前/提前退出时清除；`lang_asm_assemble` 在所有退出路径上保持清除，`lang_run` 的清理与 `lang_srcmap_set_active(NULL)` 一起清除它。
- **回溯钩子**：`lang_run` 安装一个汇编阶段回溯钩子（取代直接调用 `lang_macro_defs_trace`），它先运行现有 `%line` 的 `lang_srdefs_trace()`，然后若无活动 `LangSrcMark` 携带宏元数据（`in_macro`、`chain` 或非空 `defs`），再运行 `lang_exp_trace()`。发射这些提示时临时摘除诊断重映射钩子（与 `lang_srdefs_trace` 同样的技巧），因为池坐标已是源坐标。
- **活动节点链产生的提示**：
  - 调用帧，**内 → 外**（匹配 `exec_trace`）：`EX015` 提示 `in expansion of #macro '<name>'` 于 `call_file:call_line:call_col`；
  - 定义位置，**外 → 内**（匹配 `pp_defs_trace_rev` / `lang_srdefs_trace`）：`PP105` 提示 `from macro '<name>' defined here` 于 `def_file:def_line:0`。
  - 诊断自身的主位置不变：仍指向宏体内违规语句的位置（现在由 D1 得到正确的定义文件）。这使同一 `lang` 源执行期与汇编期诊断保持一致，并避免改变现有主位置。
- **覆盖边界**：语句处理期间发射的诊断携带提示 —— token/操作数/编码/值错误（`AS*`、`SY001` 等）、嵌套 `times` 体与松弛轮诊断。语句循环之后、无活动语句时发射的整体遍诊断（如 `AS238` 不收敛、`asm_validate_decls` 声明检查、ROM 大小检查）没有活动节点，保持当前输出。单元测试直接调用汇编且无池节点时不受影响。

### D3 `-l` 列表传播

在 `render_listing`（`src/lang_asm_output.c`）中，当语句没有匹配的 `%line` 标记且 `s->exp_id != 0` 时，在源列之后的首字节行追加展开链，位置与现有 `; <- ` 后缀相同：

```
  ; <- #emit (main.tasm:4)
  ; <- #inner (main.tasm:8) <- #outer (main.tasm:3)
```

- 格式仿照 ADR-0106 D1：帧按**内 → 外**渲染，每个为 `#<name> (<call_file>:<call_line>)`；`#` 标记 `lang` `#macro` 帧（与 preproc `%macro` 帧的 `%` 前缀平行），链最多渲染 8 层并以尾随 ` <- ...` 截断（池本身保留完整链，供诊断使用）。
- 基础行文件/行号保持语句自身坐标（D1 的定义文件与宏体行），因此列表同时显示代码写在哪里与被调用于哪里。若存在匹配的 `LangSrcMark`，它仍对行文件/行号保持权威；其链非 NULL 时使用之，仅当标记无链时才回退到池链。
- 符号表与交叉引用节继续使用语句坐标（无链列）；`lang` 宏体内的引用/定义因此报宏体行与有意义的源列（不同于文本 preproc 展开中 `src_in_macro` 清除列的情况）。

### D4 `-g` 行表传播

在 `lang_ir` 中新增单一解析器 —— `int lang_ir_debug_line(const LangIr *ir, size_t stmt_index)` —— 并让两个调试发射器都经它路由（把 `LangIr` 而非仅 `&ir.srcmap` 传给 `dwarf_emit_elf` / `dwarf_emit_macho` / `codeview_emit_win`）：

1. 若匹配的 `LangSrcMark` 有 `src_line > 0`，返回 `mk->src_line`（现有 `%line` 行为，不变）；
2. 否则若 `s->exp_id != 0`，返回**最外层**节点的 `call_line`（用户代码中的原始调用行）；
3. 否则返回 `s->line`。

选最外层调用行的理由：DWARF/CodeView 行表把一个地址映射到一行源；把宏展开代码映射到用户的调用行符合现有 `%line` 惯例（宏体标记的 `src_line` 就是调用行），并让调试器步进到用户实际写的调用处。`LangAsmSpan.line` 保持原始 IR 行（因此 `tatum-dbg` 与 spans 契约不变）；只有 `-g` 发射器做解析。不引入新的调试节（无 DWARF `.debug_macro` / CodeView 宏记录）；对象文件条目仍是单个 `name` 文件，因此非主文件中的调用位置只贡献其行号。

### D5 兼容性、优先级与不变量

- **`%line` 优先级**：preproc 产生的 `LangSrcMap` 标记在坐标、列表链与 `PP105` 提示上仍保持权威（只要存在宏元数据）；池是纯 `--frontend=lang` 无此类标记时的原生机制。混合输入使用标记坐标并避免重复提示；若标记无链，列表回退到池链。
- **不变的接口**：`--frontend=asm` / `--frontend=preproc`、`--emit-asm`、`-M`、CLI 选项/帮助/`--show-config`、诊断代码（复用 `EX015`/`PP105`；不改 `src/diag_codes.def` 或 `docs/diagnostics.md`），以及无 `-g` 时的 bind/二进制产物字节。带 `-g` 时，仅 `lang` 宏展开 span 的行表行号变化。
- **执行期变化**：`ex->file` 现在在宏体内指向宏定义文件，因此宏体内的执行期诊断文件归属与相对 `#include`/`#import` 路径解析使用定义文件。这是对跨文件错误归属的有意修正；现有覆盖宏诊断的测试须检查修正后的文件。
- **结构/生命周期**：`LangIrStmt` 增加 `int exp_id`，`LangIr` 增加 `LangExpPool`，`MacroDef` 增加 `def_file`；均为私有引擎结构（公开的 `include/tatum/tatum.h` 不动）。无新增分配生命周期复杂度：节点随 `LangIr` 存活，字符串随 `LangPool`。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 保持 `Exec.stack` 瞬态，只在 `lang_exec` 期间发射回溯提示 | `lang_asm` 在 `lang_exec` 返回后才运行；编码/值/符号错误与 `-l`/`-g` 消费者无法访问该栈，而这正是缺失的一半回溯 |
| 把格式化链字符串拷贝进每个 `LangIrStmt` | 每语句重复文本，无法重构结构化调用/定义坐标或 `-g` 所需的最外层调用行，且对每次调用发射多语句的循环/宏密集源码膨胀 IR |
| 在 exec 与 asm 之间重跑文本 `%line` 预处理遍 | 需要把 AST/IR 序列化回文本并重新词法分析，丢失 token 所有权/切片保证（ADR-0038）并混用两个独立前端；原生结构化节点更小且精确 |
| 通过侧表的 `(file, line)` 查找推导宏链 | 一行源/一条语句可被不同调用位置与多次调用实例化；无每语句 id 时映射是有歧义的 |
| 把主诊断位置改为最外层调用位置（NASM 风格） | 会偏离现有 `lang` 执行期诊断（体位置 + `EX015` 提示）并丢弃体列；追加提示严格更有信息量 |
| 把调用/定义栈编码进 DWARF `.debug_macro` / CodeView 宏记录 | 跨格式且工具链负担重（DWARF5 宏节、新 CodeView 记录），超出行表传播批次的范畴；如需要则作为单独决策推迟 |
| 通过从 exec 生成 `%line` 标记来强制 `lang` 宏的标记 | 会创建第二份文本表示并要求 `lang_run` 再次经标记解析路由；池直接供给诊断/列表/行表，无文本往返 |
| 混合输入中总是拼接 `%line` 链与池链 | 对同一语句产生矛盾/重复的链；显式 `%line` 优先级是确定性的并保留现有 goldens |

## 4. 影响

**正面**

- `lang` 宏展开的汇编阶段错误报出与执行期错误及 NASM/`--frontend=asm` 相同的调用位置 `EX015` 链与 `PP105` 定义提示，同时保持违规体位置为主诊断。
- 原生 `lang` 源的 `-l` 列表显示 `#macro` 展开链及逐层调用文件/行号，无需两阶段 `--line-markers` 流程。
- `-g` DWARF/CodeView 行表把宏展开代码映射到用户代码中的调用行，在 ELF/Mach-O/CodeView 上一致。
- 跨文件与被 `#import` 的宏把生成语句/诊断归属到定义文件，修复潜在的归属错配。
- 每次调用一个节点并带 parent 链接，紧凑且结构化；所有不关心展开元数据的现有 `LangIr` 消费者不受影响。

**负面**

- `LangIrStmt` 增加一个 `int`，`LangIr` 增加一个池；每次 `#macro` 调用分配一个 `LangExpNode`，即使宏体未发射语句（宏密集项目按展开量增加内存；M5 的展开节点/语句上限仍是约束失控增长的位置）。
- 列表链最多渲染 8 层而诊断打印完整链，因此深层嵌套宏错误产生更长的提示输出；列表/符号/xref 节不新增链列。
- 仅语句活动期间的诊断得到提示；遍后诊断（`asm_validate_decls`、松弛收敛、ROM 检查）没有，`SY002` 前一定义提示不携带前一条语句的链。
- `-g` 文件表仍是单条目（`name`），因此非主源文件中的宏调用贡献行号而非文件路径；调试输出中无宏信息节。
- 宏体内 `ex->file` 切换改变了在 included/imported 文件中定义的宏的执行期诊断与相对 `#include`/`#import` 解析路径（行为变化，作为正确性修正有意为之）。
- 混合 `%line` + `#macro` 输入优先 `%line` 元数据；池链仅在标记无链时作为回退。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 用户或 IDE/调试器集成需要在 `-g` 对象中嵌入宏调用/定义记录（DWARF `.debug_macro` / CodeView 宏记录），或实现了多文件调试行表。
- 对宏定义声明的遍后校验诊断成为反复出现的困惑来源，并需要在 `Asm` 中按声明记录 `exp_id`/file。
- 展开池的逐调用内存或列表链长度成为被报告的问题（或 M5 展开限制落地）→ 考虑按发射调用惰性创建节点或共享链节点 arena。
- 混合 `%line` 与原生 `#macro` 输入变得足够常见，用户需要同时两条链而非 `%line` 优先。
- 符号/xref 节需要显示宏来源；那么用 `exp_id` 与链后缀扩展符号/xref 记录。

## 6. 依据

- `docs/plan/roadmap.md` §17 P27-M2 行（范围：`LangIrStmt` 展开链池，传播到 `lang_asm` 诊断、`-l` 列表、`-g` 行表，与 `%line` `LangSrcMap` 并存）。
- `src/lang_ir.h` / `src/lang_ir.c`：`LangIrStmt`、`LangSrcMap`/`LangSrcMark`、`LangIr`、`lang_ir_push*`、`lang_srcmark_parse`、`lang_srdefs_trace`（`PP105`，重映射摘除技巧）。
- `src/lang_exec_internal.h`、`src/lang_exec_macro.c`：`Exec.stack`/`CallFrame`、`push_frame`/`pop_frame`、`exec_trace`（`EX015`、`EX058`）、`register_macro`、`call_macro`（`home_scope`、`ex->file`）；`src/lang_exec.c`：`exec_raw` IR 压入、`exec_include`/`exec_import` 文件切换；`src/lang_exec_expr.c`：`eval_call` `#expr` 帧。
- `src/lang_asm.c`：`asm_pass` 逐语句 `a->file` 切换、`collect_spans`、`lang_asm_assemble`；`src/lang_asm_output.c`：`render_listing`、`; <-` 链后缀、`src_line_of`/`src_in_macro`；`src/dwarf.c`：`emit_line`；`src/codeview.c`：`codeview_emit_win` `f2 LINES`；`src/lang_run.c`：`lang_diag_remap`、回溯钩子接线、调试发射器调用；`src/diag.c`：`diag_set_trace`/`diag_set_remap`。
- ADR-0063 / ADR-0064（`%line` 源位置与链字段）、ADR-0098（`#def`/`PP105`）、ADR-0106（`#at` 调用位置、列表链渲染）、ADR-0095（源位置准则）、ADR-0241（`#include`/`#import` 文件归属）、ADR-0037 / ADR-0038 / ADR-0039（池、切片别名、恢复）。
- 观察到的行为：NASM 3.02 对 `%macro emit 1 / db %1 / %endmacro` 配合 `emit 300` 在调用行报警告并加 `... from macro 'emit' defined here`；当前 tatum `--frontend=lang` 对 `#macro emit(v) { db 300 } / section .text / emit(1)` 只报宏体行的 `AS023` 且无提示，`-l`/`-g` 反映宏体行而无链，而带 `%line` 标记的 `--frontend=asm` 产出 `PP105` 与 `; <- %m (file:line)`。
