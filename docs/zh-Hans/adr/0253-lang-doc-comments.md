---
title: "为 lang 前端添加 Javadoc 风格文档注释（L2）"
adr_id: ADR-0253
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-21
category: decision
source_of_truth: false
---

# ADR-0253 为 lang 前端添加 Javadoc 风格文档注释（L2）

- **状态**：Accepted（2026-12-20）
- **日期**：2026-12-20
- **范围**：仅 lang 前端 —— `src/lang_lexer.{c,h}`、新增 `src/lang_doc.{c,h}`、`src/lang_run.c`、`src/cli_args.c`、`src/cli_run.c`、`src/cli_internal.h`、`include/tatum/tatum.h`、`src/CMakeLists.txt`、`src/diag_codes.def`。
- **相关**：`docs/syntax-v0.1.md` §2.2 / §4.1–§4.4 / §9.1、`docs/high-level-design.md` §2、`AGENTS.md` §2.1 / §5、`docs/process/change-control.md` §1、INV-05、INV-08、ADR-0003。经用户于 2026-12-20 依 [`README.md`](README.md) §2 明确确认接受。

## 1. 背景与问题

lang 前端丢弃每一条注释。无法把 `.tasm` 翻译单元中书写的声明 —— `#const`、`#var`、`#expr`、`#macro` 与普通标签 —— 转成 API 参考。开发者目前把这类描述放在源之外，随之漂移。

类 Javadoc 设施必须满足三个项目特定约束：

1. 它**仅限 lang**。preproc 前端已有自己的可配置注释表（`;` / `;;` / `/* */` / `/** **/`）；改动该表会把范围扩进 NASM/MASM 方言行为与 `comments` 配置契约。
2. 文档注释**不是语句语义**。新增 token 种类会改变 `--dump-tokens`、`syntax-v0.1.md` §2.5 的形式 DFA、`lexer-dfa.json` 与 C/JS 差分语料，尽管汇编器仍发射相同字节。
3. 生成器必须是 **tatum 自身**且只用 C11 / CMake（INV-05）；无新运行时依赖，无单独发布的二进制。

## 2. 决策

采用词法器旁路通道的文档模型：lang 词法器保持可观测 token 流逐字节不变，但为新的 CLI 转储模式记录文档 span 以渲染。

- **D1 —— 语法。** 仅在 lang 前端把 `/** … */` 识别为块文档注释、`///` 识别为行文档注释。普通 `/* */` 与 `//` 保持现有含义。两种文档形式与任何其他注释一样从 token 流丢弃。
- **D2 —— 词法器旁路通道。** 给 `LangLexOptions` 增加可选 `LangDocVec *docs` 字段（默认 `NULL`，现有调用者不受影响）。`src/lang_lexer.c` 在现有 `//` 与 `/*` 分支之前检测 `///` 与 `/**`，记录一个 `LangDoc` span（文件、起止行列、原始内文、块/行种类），然后用现有换行计账路径消费该注释。未终止的文档块复用 `LX002`。不压入 token，不新增 DFA 转移。
- **D3 —— 文档模型与绑定。** 新增 `src/lang_doc.{c,h}`，从 span 加现有 `LangModule` AST 构建 `LangDocItem` 记录。默认按相邻绑定（下一个顶层可文档化语句，跳过空行与普通注释）；`@target <name>` 显式绑定到同文件声明。可文档化种类为 `#const`、`#var`、`#expr`、`#macro` 与普通 `name:` 标签。`LangStmt` 本身不改；结果放在单独持有的 `LangDocModel` 中，故 AST 生命周期与现有测试不受影响。
- **D4 —— 标签与校验。** 支持 `@brief`、`@param <name>[: <class>] <desc>`、`@return <type> <desc>`、`@type <type> <desc>`、`@clobber`、`@writes`、`@emits`、`@note`、`@see`、`@deprecated`、`@author`、`@version`、`@since`、`@license`、`@copyright`、`@commit`、`@tag`、`@branch`、`@ci`、`@todo`、`@bug`、`@warning`、`@example`、`@repo`、`@url`、`@issue`、`@pr`、`@workflow`、`@job`。参数类别是现有 `LangParamClass` 名（`tokens` / `ident` / `value` / `stmt` / `reg` / `mem` / `imm`）；`#expr` 文档化的结果类型为 `int64`、`bool`、`address`（文档细化，非类型系统）。未知标签原样保留。新增非致命警告：`DC001` 孤儿文档、`DC002` 未知参数名或类别不匹配、`DC003` 对无返回值的声明（尤指 `#macro`）使用 `@return`。这些仅针对 AST 名/类别做一致性检查。
- **D5 —— CLI。** 新增 `--emit-doc <html|markdown|json>` 及 `TatumOptions` 中相应附加字段。该模式要求 `--frontend=lang`（默认），与 `--assemble`、`--emit-asm`、`--dump-tokens`、`-E`、`--list`、`--disasm`、`--dependencies`、`--format` 互斥，且不派生输出文件名。除非给出 `-o`，否则写到 stdout。它在解析后、执行/汇编前返回，且不跟随 `#include`。
- **D6 —— 不变式。** 现有 `--dump-tokens` Golden 输出、`lexer-dfa.json`、网站词法器演示与所有汇编字节必须逐字节不变。唯一有意新增的可观测面是 `--emit-doc` 输出与三个 `DC` 警告。
- **D7 —— 范围外。** 无跨文件索引、无 `#include` 展开、无本地标签文档、无宏体文档、无在表达式求值中强制执行文档化类型。

## 3. 替代方案与拒绝理由

| 方案 | 拒绝理由 |
| --- | --- |
| 把 `LANG_TOK_DOC` 作为一等 token 加入并在解析器中作为 token 驱动元数据附着 | 对一个无语句语义的构造改变 `--dump-tokens` Golden、§2.5 DFA 表、`lexer-dfa.json` 与 C/JS 语料；D2 以零代价获得相同源位置。 |
| 交付单独的 Python/C `tatum-doc` 扫描器 | 复制 lang 词法器的字符串、转义与换行规则，源位置更弱，且违背 tatum 自身扫描源码的要求。 |
| 复用 preproc `/** … **/` 规则并跨前端提供 | 触及 `comments` 配置表与 `comment-priority` 行为，扩进 NASM/MASM 方言奇偶与 `--show-config` Golden churn，超出 lang-only 范围。 |
| 跟随 `#include` 并文档化展开声明 | 把特性移进执行器，把「源 API」的含义改为生成代码，并需要对宏生成名做第二次决策。 |
| 把 `@param` / `@return` 类型视为强制语言类型 | 改变表达式语义与 `LangParamClass` 契约；那是单独的语言级决策，非文档生成。 |
| 只发 JSON 并把渲染留给外部站点工具 | 增加第二件产物且编译器不给出直接类 Javadoc 输出；三个渲染器小而共享一个模型。 |

## 4. 影响

**正面**

- `tatum --emit-doc html file.tasm` 从被汇编的同一源产出自包含 API 页，带常量、变量、表达式、宏与标签的锚点。
- 现有汇编字节、token 转储、DFA 文档与 Golden 期望保持不变；回归风险局限于新模式。
- 文档化参数类别与 `#expr` 结果类型对照 AST 校验，因此最常见的文档漂移在生成期即被捕获。

**负面**

- `TatumOptions` 增加公开字段，库消费者必须重编译（附加但可观测）。
- 三个新诊断码必须在 `src/diag_codes.def` 注册并重新生成进 `docs/diagnostics.md`；「每个调用点都带码」的硬门禁不受影响。
- 三个渲染器须与一个模型保持一致，Markdown/HTML 转义须针对 UTF-8 与 CRLF 输入测试。
- 文档级检查无法证明描述属实；只校验名与类别。

## 5. 复审触发条件

观察到以下任一情况时重开本决策：

- 出现两处独立请求要文档化来自 `#include` 展开或宏生成名的声明（重审 D7 与执行器边界）。
- 确认相邻绑定把文档块附着到错误声明且 `@target` 不是可接受绕行（重审 D3）。
- 第二个前端要求同样的 `/** … */` 语法（重审 D1 与 §3 的跨前端拒绝）。
- 请求在表达式求值期强制执行文档化类型（开新语言级 ADR 而非改 D4）。

## 6. 依据

- `docs/syntax-v0.1.md` §2.2 定义当前 `//` / `/* */` 注释；§4.1–§4.4 定义 `#const`、`#expr`、`#macro` 与参数类别；§9.1 定义普通标签。
- `src/lang_lexer.c` 注释分支与 `src/lang_lexer.h` `LangLexOptions` / `LangTokVec` 是 D2 的插入点。
- `src/lang_ast.h` `LangStmt` / `LangParam` / `LangModule` 提供 D3 与 D4 所用的名与类别，无需改 AST。
- `AGENTS.md` §2.1 要求编码前有此五部分设计；§5 与 `docs/process/change-control.md` §1 把新 CLI 选项与公开 API 字段归类为 L2；INV-05 禁止新运行时依赖；INV-08 与 ADR-0003 是 D6 字节稳定不变式的动因。
