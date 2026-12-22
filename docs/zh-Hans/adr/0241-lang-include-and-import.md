---
title: "Lang 前端多文件包含：`#include` 片段嵌入与 `#import` 编译期命名空间（L2）"
adr_id: ADR-0241
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0241 Lang 前端多文件包含：`#include` 片段嵌入与 `#import` 编译期命名空间（L2）

- **状态**：Accepted（2026-12-17，由用户连同 TC-384 及按批次提交授权一起批准）。
- **日期**：2026-12-17
- **范围**：`--frontend=lang`（`src/lang_lexer.*`、`src/lang_ast.*`、`src/lang_parser.c`、`src/lang_exec*.c`、`src/lang_ir.*`、`src/lang_run.c`、`src/diag_codes.def`、`tools/lexer-dfa.json`、`docs/syntax-v0.1.md`、`docs/keywords.md`）。不改变 `--frontend=preproc` 或 `--syntax=nasm`/`masm` 的兼容性语义。
- **相关**：`docs/syntax-v0.1.md` §2/§4/§9.5、`docs/high-level-design.md` §1、ADR-0006（双前端）、ADR-0037（文本驻留）、ADR-0038（切片别名）、ADR-0049（lang 宏边界）、`matum` ADR-0016 / ADR-0017（`::` 静态限定符惯例）。

## 1. 背景与问题

`--frontend=lang` 目前只支持单文件编译（`src/lang_parser.c` 与 `src/lang_exec.c` 没有文件包含指令，`src/lang_run.c` 对 `-M` 报 `CL007` 拒绝）。多文件汇编项目因此必须回退到 `--frontend=asm`（`preproc` → `lang`），使用 NASM 风格 `%include`，这带来两个架构问题：

1. **片段粘贴与声明共享被混为一谈**：传统的 `%include` / C `#include` 把一切倒入调用方的全局作用域，要求手写 `#ifndef` 包含守卫，存在 `#const`/`#macro` 名字冲突风险，并允许被包含文件意外地把指令发射到错误的 `section`。
2. **与 `matum` 生态对齐但又不过度工程化汇编器**：`matum` 采用四层 Package/Module/Namespace/Symbol 模型，以 `::` 作为静态限定符（`matum` ADR-0016/0017），同时保留 NASM/MASM/Tatum 后端互换性。汇编器**不得**引入 Package 清单或黑盒符号改写（ABI 符号名必须保持精确），但人工编写的 `--frontend=lang` 源码仍需要干净的编译期命名空间隔离与多文件组织。

## 2. 决策

在 `--frontend=lang` 中引入**两个正交的、以 `#` 为前缀的包含指令**，分两个增量切片实现（**P27-M1a** 与 **P27-M1b**）：

### D1 `#include "path"` —— 显式的 AST 级片段嵌入（P27-M1a）

- **语法与引号**：`#include "<path>"` 后接语句结束。只接受**双引号**字符串字面量（`"..."`）（单引号 `'...'` 与反引号 `` `...` `` 报 `PA024` 拒绝；尾随 token 报 `PA002`）。`"..."` 内的原始路径按字面使用（不解码转义，与 `docs/syntax-v0.1.md` §2.4 一致，其中 `"..."` 不处理任何转义）。空路径 `""` 报 `EX056`。
- **搜索顺序**：绝对路径直接探测（`/` 前缀，或 Windows 上的 `<drive>:/` / `<drive>:\`）；相对路径则先探测 `dir_of(current_file)`，再按 CLI 顺序探测 `-I` 搜索目录（`TatumOptions.include_dirs`）—— 与 `preproc` 完全一致。
- **执行与生命周期**：解析出的文件独立词法分析（`lang_lex`）与解析（`lang_parse`），共享同一个 `LangPool`（ADR-0037）并继承 `LangLexOptions`（`meta_prefix`、`syntax`），然后在**当前作用域**与**当前节位置**执行。因为子 `LangModule` 在 `lang_exec` 返回前就被释放，凡在 `include_depth > 0` 期间发射的任何 `LangIrStmt` **必须**拷贝其 `LangTok` 数组（`owned = true`，字符串仍从 `LangPool` 借用），从而避免悬空切片别名（ADR-0038）。
- **非幂等与深度护栏**：一个文件可以在不同位置被 `#include` 多次（例如数据表或重复模板）。嵌套深度受 `--max-include` 约束（`TatumOptions.max_include`，默认 `TATUM_DEFAULT_MAX_INCLUDE = 64`）；超限报 `EX057`，并附 `EX058` 包含链提示。
- **源归属**：子文件以其解析后的路径（驻留于 `LangPool`）作为 `ex->file` 执行。`LangIrStmt` 携带 `const char *file`（从 `LangPool` 借用），因此 `lang_asm` 诊断、`--list` 的 `; source <file>` 切换，以及 `-g` 行表都能把语句归属到实际源文件。

### D2 `--frontend=lang -M` 依赖输出（P27-M1a）

- 解除 `--frontend=lang` 上对 `-M`（`--dependencies`）的 `CL007` 拒绝（stdin + `-M` 且无 `-o` 仍报 `CL008`，与 `preproc` 一致；`-M` 仍与 `-l`、`--emit-asm`、`--dump-tokens`、`--frontend=asm` 互斥，依 ADR-0070/0072）。
- 执行与格式：运行 `lang_lex` → `lang_parse` → `lang_exec` 以收集依赖（从输入文件开始，然后是每个解析出的 `#include`/`#import` 路径，按精确字符串去重、首次出现顺序），格式化 Makefile 规则 `<target>: <dep1> <dep2> ...\n`，经 `outfile_write_text` 写出，并跳过汇编。
- 转义与默认目标与 `src/preproc_dep.c` 逐字节一致：`\` → `/`，转义空格（`\ `）、`#`（`\#`）、`$`（`$$`）与非盘符 `:`（`\:`）；当 `-o` 缺失时，默认目标是 `<basename-without-last-ext>.o`。

### D3 `#import "path" [as alias]` —— 幂等的、仅声明的编译期命名空间导入（P27-M1b）

#### D3.1 语法、`::` token 与规范去重键
- **语法**：`#import "<path>" [as <ident>]`（双引号路径，引号/空路径规则与 D1 相同；`as` 后必须紧跟单个 `LANG_TOK_IDENT`，否则报 `PA025`）。省略 `as <ident>` 时，默认别名是文件名主干（去掉目录与最后一个扩展名）；若该主干不是合法 ASCII 标识符（`[A-Za-z_][A-Za-z0-9_]*`），报 `EX059`。
- **词法**：在 `tools/lexer-dfa.json` 与 `src/lang_lexer.c` 中新增 `LANG_TOK_SCOPE`（`::`）（最长匹配优先于单个 `:`）。`::` 目前在 `lang` 中未使用，从而避免与本地标签（`.loop`）、成员访问（`.`）、标签（`foo:`）以及参数标注（`x: ident`）的所有冲突，同时对齐 `matum` ADR-0017。
- **规范去重键（纯 C11、跨平台）**：
  - 每个 `#import` 用 D1 的搜索顺序解析其文件，然后构建规范键：将 `\` 规范化为 `/`，对绝对/工作路径做 `.` 与 `..` 段的词法折叠（`_WIN32` 上用 `_fullpath`，POSIX 上可用时用 `realpath`，否则词法回退），并在 `_WIN32` 上对键做 ASCII 小写化。
  - 原始解析路径保留用于诊断、列表与 `-M`。
  - 若该规范键当前在活动 `#import` 栈上，报循环导入（`EX060`），并附 `EX058` 链提示。
  - 若该规范键在本翻译单元中已被导入，直接复用其缓存的只读命名空间，不重新解析或执行该文件（幂等 / 包含一次）。

#### D3.2 仅声明护栏（精确允许/禁止清单）
被 `#import` 的文件在隔离的模块作用域中执行，并且**不得发射机器码字节、数据字节或节/模式状态变更**：

- **允许**：
  - 编译期元语句：`#const`、`#var`（对导入期执行私有，永不导出）、`#expr`、`#macro`、`#local`（在 `#macro` 内）、`#if`/`#elseif`/`#else`、`#while`/`#repeat`/`#for`（`#break`/`#continue`/`#return`）、`#import`（嵌套）与 `#include`（受同一护栏约束）。
  - 纯声明性汇编语句（`LANG_STMT_RAW` 且无字节/节副作用）：`extern ...`、`type ...` 与 `<ident> equ <expr>`。这些声明性语句只在该规范路径首次加载时发射进 `LangIr` 一次。
- **禁止**（在违规语句处报 `EX061`）：
  - 任何指令、标签定义、数据/空间指令（`db`/`dw`/`dd`/`dq`/`dt`/`do`/`float`/`double`/`resb`/`resw`/`resd`/`resq`/`align`/`alignb`/`times`）、`section`、`org`、`bits`、`cpu`、`global`、`default`。

#### D3.3 命名空间作用域、冲突、非传递性与词法闭包
- **绑定作用域**：`#import "p" as a` 在当前词法作用域绑定别名 `a`（顶层 `#import` 绑定在模块顶层作用域；`#if (WIN64) { #import "win64.tasm" as os }` 把 `os` 绑定在该 `{}` 块内）。
- **冲突规则**：绑定的别名名字若在**同一作用域**已作为别名、`#const`、`#var`、`#expr` 或 `#macro` 存在，报 `EX062`。内层 `{}` 块可遮蔽外层别名（与 `#const`/`#var` 一致）。
- **导出与非传递性**：只有在被导入文件顶层作用域直接定义的 `#const`、`#expr` 与 `#macro` 才可通过 `alias::NAME` / `alias::macro(...)` 可见。`#var` 是私有的。被导入文件内的嵌套 `#import` **不会**被传递再导出（`a::b::X` 报 `EX063` 拒绝）。
- **被导入 `#expr` 与 `#macro` 的词法闭包**：每个 `MacroDef` 与 `ExprDef` 保留一个指向其**定义文件顶层作用域**的指针（`Scope *home_scope`，在 `Exec` 的已导入模块表中保持存活直到 `lang_exec` 返回）。当导入方调用 `alias::m(...)` 或 `alias::f(...)` 时，调用帧的父作用域是 `home_scope` 而非导入方的全局作用域，因此 `alias::m` 无需自限定即可解析自身文件的 `#const`/`#expr`/`#macro` 及自身的 `#import` 别名。

### D4 保留的作用域边界

- `--frontend=preproc` 与 `--syntax=nasm`/`masm`/`asm86` 完全不变；`lang` 指令（`#include`/`#import`/`::`）绝不泄漏到 NASM/MASM 方言契约中。
- 不引入 Package 清单、Module 可见性修饰符或汇编符号改写。
- 选择性导入（`#import "path" { A, B }`）推迟到未来的增量 L2 ADR（该语法与 D3 无冲突）。

### D5 诊断代码分配（`src/diag_codes.def`）

| 代码 | 级别 | 切片 | 条件 |
| --- | --- | --- | --- |
| `PA024` | error | M1a | `#include`/`#import` 缺少或非双引号路径字符串 |
| `PA025` | error | M1b | `#import ... as` 缺少标识符别名或出现意外 token |
| `EX056` | error | M1a | `#include`/`#import` 文件未找到、不可读或空路径 |
| `EX057` | error | M1a | `#include` 嵌套深度超过 `--max-include` |
| `EX058` | note | M1a | 包含/导入回溯提示（`included from <file>:<line>` / `imported from <file>:<line>`） |
| `EX059` | error | M1b | 由文件名主干推导出的 `#import` 默认别名不是合法标识符 |
| `EX060` | error | M1b | 检测到循环 `#import` |
| `EX061` | error | M1b | `#import` 文件内出现禁止的非声明性语句 |
| `EX062` | error | M1b | `#import` 别名与同一作用域中的既有名字冲突 |
| `EX063` | error | M1b | 未知命名空间别名、`alias::NAME` 中的未知成员，或传递性 `a::b::X` 访问 |

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 在 `lang_lex` 之前做文本拼接 | 破坏逐文件行号、注释/块边界与 AST 级诊断 |
| 不带 `#` 前缀的裸 `import` | 破坏 `lang`「`#` 表示元语句 / 裸名表示汇编」的清晰边界，使 `#if (...) { #import ... }` 条件导入复杂化，且需要上下文相关的向前查看以避免与 `import:` 标签或 `extern import` 冲突 |
| `$import` 前缀 | `$` 已被当前地址 `$`、节基址 `$$`、NASM 十六进制 `$1234` 以及 ASM86 `$TITLE` 占用 |
| 免目录的 `#namespace` 自动扫描 | 需要多文件 CLI 输入或目录扫描/清单，破坏单命令零配置的 `tatum main.tasm` |
| 带符号改写的完整 Package/Module 系统 | 违反汇编器 ABI 透明性（精确的链接器符号名）与 `INV-05` 零依赖简洁性 |

## 4. 影响

**正面**

- `--frontend=lang` 对真实的多文件汇编项目变得可用，具备精确的逐文件诊断、列表、调试信息与 `-M` 依赖生成。
- `#import` 消除 `#ifndef` 包含守卫，防止 `#const`/`#macro` 全局污染，并使 `alias::NAME` 对齐 `matum` ADR-0017。
- 拆分为 M1a（`#include` + 多文件基础设施 + `-M`）与 M1b（`::` + `#import`）使每个批次小、可测试、可独立验证，且所有边界情况都已钉死，任何贡献者都可无歧义地实现任一切片。

**负面**

- `#import` 通过路径字符串定位文件（经当前目录/`-I` 解析），因此移动文件需要更新 `#import` 路径行（尽管正文中对 `alias::...` 的引用保持不变）。
- `LangIrStmt` 增加一个指针（`const char *file`），`lang_exec` 获得文件 I/O 职责（此前是纯内存 AST 执行）。
- 在 M1b 中新增 `LANG_TOK_SCOPE`（`::`）会触及 `tools/lexer-dfa.json`，并需要重新生成词法器 DFA 文档/JS，且通过 `check_lexer_dfa.py` + `lexer_dfa_diff`。

## 5. 复审触发条件

- 对 `#import "path" { A, B }` 选择性非限定导入出现反复的真实需求 → 开启一个增量 L2 ADR。
- 若多文件 `lang` 项目超出单命令、基于路径的 `#import` 易用性并需要专用命名空间索引 → 重新评估免目录的 `#namespace` 映射。
- 若 `lang` 嵌入到需要拦截 `lang_exec` 期间文件系统读取的沙箱环境 → 为 `TatumOptions` 增加虚拟文件加载回调。

## 6. 依据

- `docs/syntax-v0.1.md` §2.1、§2.4、§2.5、§9.5
- `src/lang_parser.c`（`parse_meta_stmt`）、`src/lang_exec.c`、`src/lang_run.c`（对 `-M` 的 `CL007`）、`src/preproc_directive.c`（包含搜索顺序）、`src/preproc_dep.c`（`dep_escape` / `dep_default_target`）
- `matum/documents/adr/0016-four-layer-package-architecture.md`、`matum/documents/adr/0017-namespace-and-member-separators.md`
