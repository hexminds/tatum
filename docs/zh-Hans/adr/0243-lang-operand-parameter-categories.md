---
title: "Lang 操作数语义参数类别与编译期谓词（L2）"
adr_id: ADR-0243
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: true
---

# ADR-0243 Lang 操作数语义参数类别与编译期谓词（L2）

- **状态**：Accepted（2026-12-17，由用户批准；TC-387 实现 P27-M3）
- **日期**：2026-12-17
- **范围**：仅 `--frontend=lang`（`src/lang_ast.{h,c}`、`src/lang_parser.c`、`src/lang_exec_internal.h`、`src/lang_exec_macro.c`、`src/lang_exec_expr.c`、`src/lang_asm.h`、`src/lang_asm_names.c`、`src/diag_codes.def`、测试）。不改变 `--frontend=asm` / `--frontend=preproc`、`--syntax=nasm`/`masm` 操作数解析、指令编码器、CLI 选项或生成的目标字节。
- **相关**：`docs/plan/roadmap.md` §17 P27-M3、`docs/syntax-v0.1.md` §4.2.1/§4.4（操作数类别推迟到指令语义层出现）、ADR-0029（寄存器名二分查找）、ADR-0035 / ADR-0037 / ADR-0038（作用域、文本池、切片别名）、ADR-0056（诊断代码）、ADR-0241（`#import` 命名空间）、ADR-0242（`#macro` 展开链池）。

## 1. 背景与问题

`--frontend=lang` 的宏参数目前有四个封闭类别：`tokens`（默认）、`ident`、`value` 与 `stmt`（`docs/syntax-v0.1.md` §4.4）。指令语义层及其只读寄存器表（`src/lang_cpu_tables.h`，`tools/regs.dat` → `lang_is_register()`）现已存在，但宏作者仍无法声明或测试某个参数接受何种**操作数**：

- 诸如 `#macro load(dst, src) { mov dst, src }` 的宏对 `load(rax, [rbp - 8])`、`load(rax, 5)` 与 `load(rax, rbx)` 一视同仁；在需要内存操作数处传入寄存器，或在需要寄存器处传入内存操作数，只会在 `lang_asm` 稍后以宏体位置的一条通用操作数诊断失败。签名没有记录期望哪种操作数形式，错误也不指明调用位置的收缩（只有 ADR-0242 加入的展开链提示）。
- 没有编译期办法在 `#if` / `#expr` 中按 token 参数的形状分支。想给立即数套上 `[...]`、选择不同编码形式或拒绝寄存器的通用模板，无法检查某个 `tokens` 实参到底是寄存器、内存操作数还是立即数表达式。
- `docs/syntax-v0.1.md` §4.4 明确把操作数类别推迟到指令语义层出现；`docs/macro-system.md` 决策 10 记录了同样的推迟。`docs/plan/roadmap.md` §17 的 P27-M3 正是用只读 `lang_cpu_tables` 接口（而非第二份寄存器名列表）关闭该缺口的计划批次。

分类必须停留在**宏层**且保持语法性：`lang_exec` 在汇编/布局之前运行，没有 `Asm` 状态，且不得重复编码器的操作数解析。寄存器表是已与汇编器及主题分类器共享的只读数据。

## 2. 决策

为 `#macro` 参数新增三个操作数语义参数类别（`reg`、`mem`、`imm`），为表达式新增三个编译期谓词（`is_reg`、`is_mem`、`is_imm`），二者都由一个复用只读 `lang_cpu_tables` 寄存器表的 token 形状分类器支撑。

### D1 参数类别 `reg` / `mem` / `imm`（仅宏）

把 `docs/syntax-v0.1.md` §4.4 的封闭类别集从四个扩展到七个：

| 类别 | 调用点检查 | 替换语义 |
| --- | --- | --- |
| `tokens`（默认） | 无 | 任意 token 序列逐字替换 |
| `ident` | 恰好一个标识符 | 传入调用点的名字 |
| `value` | 一个表达式 | 在调用点求值，绑定为整数 |
| `stmt` | 恰好一条语句 | 按语句结构替换 |
| `reg` | 一个被 D2 分类为 `reg` 的操作数 | 作为 token 序列逐字替换 |
| `mem` | 一个被 D2 分类为 `mem` 的操作数 | 作为 token 序列逐字替换 |
| `imm` | 一个被 D2 分类为 `imm` 的操作数 | 作为 token 序列逐字替换 |

- **语法**：`#macro NAME(p: reg, m: mem, i: imm) { ... }`；`reg`/`mem`/`imm` 加入 `src/lang_ast.h` 中的 `LANG_PARAM_TOKENS`/`IDENT`/`VALUE`/`STMT`，以及 `src/lang_parser.c` 中的 `param_class()`。未知类别名仍报 `PA017`。
- **仅宏**：操作数类别描述语句/操作数替换，而 `#expr`（仅值表达式）无法表达。在 `#expr` 定义上使用 `reg`/`mem`/`imm` 会在类别 token 处报新的解析错误 `PA026`（而非静默接受一个死类别或复用误导性的 `PA017`）。`parse_params()` 取一个标志表示是否允许操作数类别（`parse_macro_def` 为 true，`parse_expr_def` 为 false）。
- **调用点检查**：在 `bind_macro_arg()`（`src/lang_exec_macro.c`）中，实参 token 切片先经调用方作用域用与 `tokens` 相同的 `subst_tokens()` 遍替换（因此从外层宏转发参数可行），再由 D2 分类。匹配时把已验证的 token 列表绑定为 `LVAL_TOKENS`（`toks_owned = true`），与 `tokens` 参数完全一样，故宏体内替换逐字进行且发射相同 token。不匹配时在宏调用语句的 `line`/`col` 报 `EX064`（`reg`）、`EX065`（`mem`）或 `EX066`（`imm`），并点名参数；消息模板为 `parameter '<name>' expects a register`、`parameter '<name>' expects a memory operand` 与 `parameter '<name>' expects an immediate operand`。
- **默认值**：`name: reg = rax`、`name: mem = [rbp]`、`name: imm = 0` 遵循现有默认规则（`docs/syntax-v0.1.md` §4.4）：默认值仍是 token 序列，连续置于尾部，实参省略时在调用方作用域替换，然后由同一分类器验证（不匹配的默认值在调用点报同样的 `EX064`–`EX066`）。可变参数仍不能带类别或默认值。
- **不求值**：`reg`/`mem`/`imm` 从不求值其实参。`value` 仍是获取编译期整数的途径；`imm` 为汇编器保留符号、`$`、可重定位表达式与原始表达式文本。
- **实参拆分**：操作数类别是固定参数，使用现有的顶层逗号拆分，唯一例外是 `stmt` 仍保持「吞掉剩余全部 token」的尾随规则。

### D2 共享分类器：`lang_operand_classify()`

定义一个内部分类器（声明于 `src/lang_exec_internal.h`，实现于 `src/lang_exec_macro.c`），从 `(const LangTok *v, size_t n)` token 切片返回 `NONE` / `REG` / `MEM` / `IMM`：

```c
typedef enum {
    LANG_OPERAND_NONE = 0,
    LANG_OPERAND_REG,
    LANG_OPERAND_MEM,
    LANG_OPERAND_IMM
} LangOperandClass;
```

按顺序应用的规则：

1. **`REG`**：恰好一个 token，`kind == LANG_TOK_IDENT`，且 `lang_is_register(text)` 为真。`lang_is_register()` 是对 `lang_cpu_tables.h` `REGS[]` 的现有只读二分查找（`lang_asm_names.c`）；匹配按表意图为 ASCII 大小写不敏感。不引入第二份寄存器列表。
2. **`MEM`**：可选的段前缀后跟一个带括号的地址操作数：
   - 可选地一个命名段寄存器的前导标识符（`es`/`cs`/`ss`/`ds`/`fs`/`gs`，依 `lang_cpu_tables`；在 `src/lang_asm.h` / `src/lang_asm_names.c` 中用 `reg_lookup()` + `RegDef.sreg` 增加一个只读助手 `lang_is_segment_register()`），后跟标点 token `:`；
   - 然后下一个 token 必须是 `[`；括号须按 `[`/`]` 嵌套，且第一个 `[` 的匹配必须是切片的**最后一个** token；内部至少含一个 token。
   - 前导大小/环境前缀（`byte`、`word`、`far`、`strict`、`ptr`）、尾随修饰符或方言替代内存拼写（`es:foo`、`sym[reg]`、`(type PTR [mem]).field`）不属于 `mem`；这些被拒绝为 `NONE`（方言特定形式用 `tokens`）。规范 `[expr]` 与 `sreg:[expr]` 被接受。
3. **`IMM`**：非空切片，既非 `REG` 也非 `MEM`，任意位置都不含 `[`、`]` 或 `,` token，且不以段寄存器 `:` 前缀开头。这覆盖数字、字符常量、符号、`$` / `$$`、算术表达式与带括号表达式。`imm` 是**形状**检查，而非求值或完整表达式文法检查：畸形表达式与越界值仍由汇编器在正常汇编阶段诊断。
4. **`NONE`**：其余一切 —— 空切片、不平衡或尾随括号文本、顶层逗号、未后跟 `[` 的段寄存器 `:` 前缀，或畸形的段前缀。

分类器只读取 token 种类/文本与只读寄存器表；它不分配任何东西、不报诊断。它是参数绑定（`EX064`–`EX066`）与谓词（`D3`）共同使用的**唯一定义**，因此被接受为 `mem` 的参数与 `is_mem(x)` 永远一致。

### D3 编译期谓词 `is_reg` / `is_mem` / `is_imm`

在 `defined()` / `is_macro()` 旁新增三个保留内建谓词：

```text
is_reg(<operand>)
is_mem(<operand>)
is_imm(<operand>)
```

- **解析**：解析器在表达式原子位置特判这三个名字。在 `is_reg(` 等之后，它捕获直到匹配 `)` 的原始 token 序列（定界符深度为零），平衡嵌套 `()` 与 `[]`，因此 `[rax + (1 << 2)]` 之类的操作数形式可解析。原始 token 数组被拷贝进 `LangExpr` 调用节点（调用联合成员中新增 `raw`/`n_raw` 字段；token 文本仍从 `LangPool` 借用，数组由 `lang_expr_free()` 释放）。不平衡定界符使用现有解析诊断（`PA004` / `PA007` / `PA009`）。`defined` / `is_macro` 保持其现有标识符实参解析与 `EX024`。
- **语义**：在 `lang_exec_expr.c` 中作为特殊形式、先于用户 `#expr` 查找求值（保留名，与 `defined()` / `is_macro()` 同位置）。捕获的 token 序列经与宏实参相同的调用方/当前作用域 token 替换（`subst_tokens()`）—— 因此绑定到 `tokens`/`reg`/`mem`/`imm` 参数或 `#local` 的 `src` 展开为其 token 文本，`#const`/`#var`/`value` 标识符展开为其十进制整数文本 —— 再由 D2 分类。当分类类别等于请求类别时谓词返回 `1`，否则返回 `0`。它从不求值操作数或解析汇编符号；未知标识符仍是字面 token，因此分类为 `imm`。
- **示例**：

  ```text
  #macro choose(dst: reg, src: tokens) {
      #if (is_mem(src)) {
          mov dst, src
      } #else {
          mov dst, src
          ; is_reg(src) / is_imm(src) 在此选择其他模板
      }
  }
  #const a = is_reg(rax)             // 1
  #const b = is_mem([rbp - 8])       // 1
  #const c = is_imm(sym + 4)         // 1
  #if (is_imm(5)) { ... }
  ```

- **上下文**：可用于任何编译期表达式（`#if` / `#elseif`、`#const`、`#var`、赋值、循环条件、`#expr` 体）。在 `#expr` 内，字面寄存器/内存/立即数操作数可用；`#expr` 参数是表达式值（`LVAL_EXPR`）且不可 token 替换，因此对这类参数应用谓词遵循现有 `EX032`（记录于 §4.4/§4.2.1；改用 `value` 参数或宏层谓词）。
- **畸形实参**：空操作数（`is_reg()`）或顶层逗号（`is_reg(a, b)`，或多 token 绑定产生的逗号）在谓词调用位置报新错误 `EX067`（`<name>() expects one operand`）。嵌套在括号或方括号内的逗号是原始操作数的一部分，且由于 D2 拒绝 `imm` 中的任何逗号与任何非括号形状，按所得 token 形状（或 `NONE`）分类。

### D4 诊断（`src/diag_codes.def`）

| 代码 | 级别 | 条件 / 消息 |
| --- | --- | --- |
| `PA026` | error | 在 `#expr` 定义上使用操作数参数类别（`reg` / `mem` / `imm`）：`operand parameter class '<name>' is only allowed on #macro` |
| `EX064` | error | `reg` 参数的实参不是寄存器：`parameter '<name>' expects a register` |
| `EX065` | error | `mem` 参数的实参不是内存操作数：`parameter '<name>' expects a memory operand` |
| `EX066` | error | `imm` 参数的实参不是立即数操作数：`parameter '<name>' expects an immediate operand` |
| `EX067` | error | `is_reg()` / `is_mem()` / `is_imm()` 实参为空或含顶层逗号：`<name>() expects one operand` |

- 现有 `PA017`（未知类别）、`EX024`（`defined`/`is_macro` 实参）、`EX025`（缺少实参）、`EX026`（`ident` 不匹配）、`EX027`（表达式中的 `stmt`）不变。
- 期望诊断清单：578 → **583** 个代码；覆盖率 1545/1545 → **1550/1550（100%）**（每个新代码一个字面调用点；`docs/diagnostics.md` 与 `src/diag_codes_table.h` 由 `tests/gen_diag_codes.py` 重新生成）。

### D5 验证与兼容性

- **单元测试**：`test_lang_parser` —— 新类别解析为 `LANG_PARAM_REG` / `_MEM` / `_IMM`；带操作数类别的 `#expr` 报 `PA026`；谓词调用 AST 捕获原始 token。`test_lang_exec` —— `reg`（`rax`、`R15`）、`mem`（`[rbp - 8]`、`es:[bx]`）、`imm`（`17`、`sym + 4`、`$ - $$`）的正向绑定/替换、默认值、经外层宏参数转发，以及多次使用间的共享 token；每种错误形状（寄存器 vs 内存 vs 立即数、畸形括号、顶层逗号）的负向 `EX064`–`EX066`，以及空/逗号谓词实参的 `EX067`；字面操作数、参数绑定、`#const`/`#if` 与 `#expr` 上下文的谓词结果，包括嵌套括号与 `NONE` 形状。
- **黑盒测试**：`tests/unit_tests.py` 中新增 `TestLangOperandCategories`，覆盖使用 `reg`/`mem`/`imm` 参数编译出的宏（验证字节）以及带源位置与 ADR-0242 展开链 `EX015` 提示的诊断 `PA026`、`EX064`–`EX067`。
- **门禁**：Debug/Release `ctest -E "^web_demo_smoke$"` 保持 308/308；`gen_diag_codes.py --check`；`check_docs.py`；`doc_version.py --check`；`gen_ai_index.py --check`；`check_context_budget.py`；`format.py --check`；`git diff --check`。

**兼容性**：现有四个参数类别与所有现有程序行为相同；`tokens` 仍是未检查的逃生舱。`LangParamClass` 与私有 `LangExpr` 调用结构是内部头（公开的 `include/tatum/tatum.h` 不动）。token 所有权遵循 ADR-0037/ADR-0038：谓词原始数组是 AST 所有的拷贝、文本从 `LangPool` 借用；操作数绑定像 `tokens` 一样拥有其替换后的 token 数组。发射字节、列表、调试信息、CLI 选项或 `--frontend=asm` 行为均不变。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 只保留 `tokens` 并在宏体内用 `#if (is_...)` 验证 | 签名不陈述契约；每个宏都重复守卫；调用错误丢失参数名/代码，退化为通用汇编错误 |
| 加一个通用 `operand` 类别加运行时子类型检查 | 调用方无法请求特定操作数形式；错误消息在缺少第二层谓词时无法点名寄存器/内存/立即数，默认值也无法按声明的契约验证 |
| 像 `value` 一样在调用期求值 `imm` | 拒绝地址符号、`$`、`$$` 与可重定位表达式，并把替换从逐字文本改为整数；`value` 已覆盖求值后的常量 |
| 在宏调用期复用完整的 `lang_asm_parse` 操作数解析器 | 需要 `Asm` 布局/节/cpu 状态，在汇编器运行前发射汇编阶段诊断（`AS*`），并把 `lang_exec` 耦合到编码器内部；分类只需只读寄存器表与括号形状 |
| 硬编码 GPR/向量寄存器名或在 `lang_exec` 加第二份寄存器列表 | 重复数据并违反表驱动不变量（INV-03 / ADR-0029）；`lang_is_register()` 已对 `REGS[]` 二分查找 |
| 仅对单个标识符用 `lang_is_register` 识别 `reg`，但把谓词解析为仅标识符实参 | 无法写 `is_mem([rax])` 与 `is_imm(5 + 1)`；用户需临时宏参数才能测试操作数形状 |
| 所有操作数类别不匹配复用 `EX026` | `EX026` 是 `ident` 契约且其消息点名标识符；独立的 `EX064`–`EX066` 保持已发布代码稳定并识别确切契约 |
| 允许 `#expr` 参数使用操作数类别 | `#expr` 求值且无法替换语句操作数；`mem` 在表达式实参文法中根本无法拼写，故接受会制造死语义；在定义期用 `PA026` 拒绝是显式的 |
| 对 `imm` 在宏展开时做完整表达式验证 | 重复解析器/汇编器表达式文法、改变诊断归属，并会拒绝合法汇编立即数的符号/`$`/可重定位形式；`imm` 是语法类别护栏 |

## 4. 影响

**正面**

- 宏签名可声明操作数意图（`reg`、`mem`、`imm`），在汇编前给出点名参数与类别的调用点错误，并带 ADR-0242 展开链。
- 通用宏可通过 `is_reg()` / `is_mem()` / `is_imm()` 按操作数形状分支，使用与参数绑定相同的分类器，无重复寄存器数据。
- 复用 `lang_cpu_tables` 与 `lang_is_register()` 保持寄存器支持数据驱动：向 `tools/regs.dat` 添加寄存器无需本层的 C 改动。
- `tokens`/`ident`/`value`/`stmt` 与所有现有 `--frontend=asm`/编码器行为保持不变；`--emit-asm`/目标字节不变。

**负面**

- 操作数类别是语法的且保守的：x87 `st`/`st(i)` 与方言特定操作数拼写（`dword ptr [...]`、ASM86 `es:sym`、`sym[reg]`）不被识别为 `reg`/`mem`，须用 `tokens`；`imm` 接受任何非括号表达式形状的 token 列表，把表达式合法性留给汇编器。
- 解析器获得原始操作数捕获与三个谓词的特判名列表；`LangExpr` 的调用成员增加两个字段（仅私有 AST）。
- 五个新诊断代码与相应文档/覆盖条目；每个新类别都需要负向测试以满足 100% 调用点覆盖门禁。
- `is_reg`/`is_mem`/`is_imm` 名成为保留编译期内建（如同 `defined` 与 `is_macro`），故同名用户 `#expr` 会被内建遮蔽。
- `#expr` token 参数（表达式值）无法经 token 替换喂给谓词，报现有 `EX032`；宏层谓词是受支持的路径。

## 5. 复审触发条件

满足以下任一条件时重新评估本决策：

- 真实宏需要 `reg`/`mem`/`imm` 之外的操作数类别（如 `rm`、`moffs`、`sreg`、带宽度限定的操作数、立即数值谓词如 `is_u8`）—— 用新 ADR 扩展封闭集与分类器，而非临时加 `#if` 逻辑。
- 用户需要 `reg` 匹配 x87 `st(i)` 或方言特定操作数拼写；那么暴露只读 x87 助手（目前局部于 `lang_asm_parse.c`）并用显式形式拓宽 D2，而非重复名字。
- `imm` 调用需要编译期数值范围检查或常量求值；考虑独立的类 `value` 类别或谓词，而非把 `imm` 变成求值器。
- `#expr` 参数需要操作数形状内省（对表达式 AST 分类的请求）；重新审视谓词是否也应接受解析后的 `LangExpr` 值。
- 原始 token 捕获与谓词操作数内未来的表达式语法扩展（如三元/函数调用表达式）冲突，或谓词原始数组在循环密集宏中成为内存问题；那么采用解析后的操作数 AST 节点或池表示。

## 6. 依据

- `docs/plan/roadmap.md` §17 P27-M3 行：「操作数语义参数类别（`reg` / `mem` / `imm`）与编译期谓词（`is_reg` / `is_mem` / `is_imm`），复用只读 `lang_cpu_tables`」。
- `docs/syntax-v0.1.md` §4.2.1（表达式文法、`defined`/`is_macro` 特殊形式）、§4.4（封闭类别集与「操作数类别推迟到指令语义层出现」的明确推迟）、§4.3（`#macro` 调用与展开）；`docs/macro-system.md` 决策 9/10（参数模型与推迟的操作数类别）。
- `src/lang_ast.h`（`LangParamClass`、`LangParam`、`LangExpr` 调用节点、`lang_expr_free`）；`src/lang_parser.c`（`param_class`、`parse_params`、`parse_call_args`、`parse_atom` 后缀调用）；`src/lang_exec_internal.h`（`LVal`、`LValKind`、`Scope`、`subst_tokens`、`define_value`、`binding_as_value`）；`src/lang_exec_macro.c`（`bind_macro_arg`、`call_macro`、`subst_tokens`）；`src/lang_exec_expr.c`（`eval_special_form`、`eval_call`、`bind_expr_param`）。
- `src/lang_cpu_tables.h`（`RegDef`、`REGS[]`、标志 `sreg`，由 `tools/gen_cpu_tables.py` 从 `tools/regs.dat` 生成）；`src/lang_asm.h`（`lang_is_register`）；`src/lang_asm_names.c`（`reg_lookup`、`lang_is_register`、`prefix_kind` 段寄存器检查）；ADR-0029（寄存器名二分查找与只读表共享）。
- `src/diag_codes.def` / `tests/gen_diag_codes.py`（诊断注册表与覆盖门禁）、ADR-0056（诊断代码契约）、ADR-0242（错误中显示的宏展开链）。
