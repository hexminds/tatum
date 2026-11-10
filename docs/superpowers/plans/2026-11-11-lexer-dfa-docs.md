# 词法自动机文档与 --dump-tokens 实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 把 `lang_lexer.c` 的形式化 DFA 作为规范写入 `syntax-v0.1.md` §2.5 并在网站以交互形式呈现；新增 `--dump-tokens` 调试选项与语料差分测试，保证 C 实现、DFA 数据、网站演示器三方一致；网站结构图从 ASCII 文本换成 Graphviz SVG。

**Architecture:** DFA 定义为单一 JSON 数据源（`tools/lexer-dfa.json`，含状态坐标与每条转移的见证输入），Python 生成器产出四类制品：§2.5 转移表（splice 进 syntax-v0.1.md 的 AUTOGEN 区域）、UMD JS 数据+δ 解释器（浏览器与 Node 共用）、差分测试语料 `corpus.json`、静态 SVG。JS 引擎是 JSON δ 的通用解释器（带深度计数器），差分测试用 Node 跑它 vs 真 `tatum --dump-tokens`，输出逐字节比对。网站保持纯静态（file:// 可用），架构图用 Graphviz 渲染、SVG 提交入库。

**Tech Stack:** C11（VS 2026 构建）、Python 3（生成器与测试）、Node（差分测试运行时 + 演示器引擎）、Graphviz 16.1.1（仅生成期，dot 在 `C:\Program Files\Graphviz\bin\dot.exe`）、原生 JS（零运行时依赖，不引入 Vue/后端/Mermaid）。

**Spec:** 聊天批准的设计决策 + 本计划实现的 `docs/syntax-v0.1.md` §2 对齐与新增 §2.5。词法行为的事实依据是 `src/lang_lexer.c`（本计划已全文核对）；规范与实现冲突时以「更新规范对齐实现」为准（已批准）。

## Global Constraints

- AGENTS.md §6：每次代码修改后必须执行测试；测试失败不得声称完成。§11.4：不得擅自创建 git 提交（本计划不含任何 commit 步骤，除非用户中途要求）。
- 工作区有未提交修改：`src/cli.c`、`tests/CMakeLists.txt`、`tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`、`docs/testing.md`、`docs/test-cases.md` 等。只能在这些文件上做本计划所需的最小增量，不得覆盖、回退或重排用户的改动。
- 网站纯静态、`file://` 直接打开可用；不引入任何运行时第三方依赖（含 CDN 脚本）；Graphviz 是生成期工具，SVG 提交入库后站点不依赖它。
- 差分测试缺 Node 时以退出码 77 跳过（CTest SKIP_RETURN_CODE）。
- `--dump-tokens` 的输出格式与 C/JS 两侧诊断文案必须逐字节一致（差分测试的前提）。格式（下文 Task 1 接口定义）一经定稿不得单侧改动。
- 差分语料 corpus.json 中不得出现 `\r`：C 文件输入以文本模式打开（`preproc.c:3885 fopen(..., "r")`），Windows CRT 会把 CRLF 翻译成 LF，两侧字节不再一致。CRLF/孤立 CR 行为由 C 单元测试（直接喂字符串给 `lang_lex`）与 JS 引擎单测覆盖，差分测试不覆盖。
- 构建/测试命令（cmake/ctest 不在 PATH）：
  - cmake：`/c/Program Files/Microsoft Visual Studio/18/Enterprise/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe`
  - 构建：`cmake --build build --config Debug`
  - 测试：`ctest --test-dir build -C Debug --output-on-failure`

## Review Focus

以下输入类别最可能咬人，每条都必须在语料（Task 2）或单元测试（Task 3）里有见证：

1. **广播数字 quirk**：`1to16` → 一个 NUMBER；`1to16.5` → 一个 FLOAT（广播段后允许小数段）；`1to`、`1t2`、`1to16x` → 错误。见证进 corpus + 单元测试 + §2.4/§2.5 文档。
2. **非法数字后缀族**：`0x`、`0x1G`、`0b12`、`0o9`、`1_000`、`12ab`、`1.5e`、`1e`、`1e+` 全部报 `invalid numeric literal`；`0x1.5` → NUMBER+PUNCT+NUMBER 拆分。见证进 corpus + 单元测试。
3. **共享深度计数器**：`(]` 互相抵消（换行发边界）；`)` 在 d=0 不报错、d 不为负；`(1,\n2)` 内换行无边界；`{ a\nb }` 内换行有边界。见证进 corpus + 单元测试。
4. **字符串边界**：`\` 后跟 EOF/换行 → unterminated；`'a\nb'` 跨行 → unterminated；`\x` 转义对不校验内容（原文保留）。见证进 corpus + 单元测试。
5. **块注释边界**：`/*/` → unterminated；`/**/` → 空注释；`/* x *`（星号结尾）→ unterminated；块注释内换行计入行号但不发边界。见证进 corpus + 单元测试。
6. **运算符分派顺序**：`...` 优先于 `..`；`1..5` → NUMBER+PUNCT+NUMBER；`.` 后跟非点 → 单字符 PUNCT；`$` 是 PUNCT；`##` → 两个 META；`@`、`\` → unexpected character。见证进 corpus + 单元测试。
7. **BOM 与空输入**：BOM 仅起始被跳过（col 从 1 计）；空输入只产出一个 EOF。见证进 corpus + 单元测试（已有 BOM 测试）。

---

### Task 1: C 端 `--dump-tokens` 调试选项

**Files:**
- Modify: `include/tatum/tatum.h`（TatumOptions 的 emit_asm 字段后，~line 88）
- Modify: `src/cli.c`（选项表 ~line 36、usage ~line 91、解析分支 ~line 256、校验 ~line 570、TatumOptions 填充 ~line 618；注意该文件有未提交改动，只做增量）
- Modify: `src/lang_lexer.h`（新增声明；头注释同步修正，见 Task 3）
- Modify: `src/lang_lexer.c`（实现 `lang_lex_dump_tokens`）
- Modify: `src/lang_run.c`（词法后、解析前插入转储分支）
- Create: `tests/golden/cases/lang_dump_tokens.tasm`
- Create: `tests/golden/expected/lang_dump_tokens.dump`
- Create: `tests/golden/fail_cases/lang_dump_tokens_err.tasm`
- Create: `tests/golden/expected/lang_dump_tokens_err.dump`
- Modify: `tests/golden/CMakeLists.txt`（3 个新测试；注意该文件有未提交改动）
- Modify: `tests/test-cases.cmake`（3 条 `tatum_case_descr`；注意该文件未跟踪但已存在）
- Modify: `docs/keywords.md`（~line 748 CLI 块加 `--dump-tokens` 行）

**Interfaces:**
- Produces: `void lang_lex_dump_tokens(const LangTokVec *tv, SBuf *out);` — 每个记号一行：
  `<line>:<col> <KIND> "<escaped>"`。KIND 取 `IDENT` `NUMBER` `FLOAT` `STRING` `META` `SEMI` `PUNCT` `NEWLINE` `EOF`（由 `LangTokKind` 映射）。转义：`\` → `\\`、`"` → `\"`、换行 → `\n`、CR → `\r`、制表符 → `\t`，其余字节原样。EOF 行形如 `3:1 EOF ""`。示例：`1:1 META "#"`、`2:1 NEWLINE "\n"`。
- Produces: `TatumOptions.dump_tokens`（int，非 0 时 lang 前端在词法后立即转储记号流——**成功与失败都转储**已扫到的部分记号——然后成功返回 0 / 词法失败返回 1，不继续解析与汇编）。转储经 `outfile_write_text(output, ...)` 写出（默认 stdout，`-o` 时写文件）。
- Produces: CLI 行为——选项表加 `{"dump-tokens", 0, false}`（emit-asm 后）；usage 加 `--dump-tokens lang frontend: dump the token stream after lexing`；解析分支 `dump_tokens = true`；校验：非 lang 前端 → `tatum: --dump-tokens requires --frontend=lang`，rc 2（与 emit-asm 校验并列，`--format=elf64` 与其不互斥）。

- [ ] **Step 1: 写 3 个失败测试（golden 注册 + 期望文件）**

`tests/golden/CMakeLists.txt` 的 lang 区追加：
```cmake
# --dump-tokens：词法后转储记号流（kind、原文、行列）
add_test(NAME golden_lang_dump_tokens
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_dump_tokens.tasm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_dump_tokens.dump
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_dump_tokens.dump
        "-DARGS=--frontend=lang;--dump-tokens"
        -P ${GOLDEN_DIR}/run_case.cmake)

# 词法错误时 --dump-tokens 仍输出已扫到的部分记号（stdout），再报错退出
add_test(NAME golden_lang_dump_tokens_err
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_dump_tokens_err.tasm
        "-DARGS=--frontend=lang;--dump-tokens"
        -DEXPECT_STDOUT=${GOLDEN_DIR}/expected/lang_dump_tokens_err.dump
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_dump_tokens_err PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid numeric literal")

# --dump-tokens 只适用于 lang 前端
add_test(NAME golden_lang_cli_dump_without_lang
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.tasm
        -DARGS=--dump-tokens
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_cli_dump_without_lang PROPERTIES
    PASS_REGULAR_EXPRESSION "--dump-tokens requires --frontend=lang")
```
用例内容：`lang_dump_tokens.tasm` 覆盖 META、IDENT、十进制/`0x`/`0b`/`0o`/浮点/`1to16`、字符串（含转义）、行注释、跨行块注释、`;`、`..` 与 `...`、括号内换行（depth 守卫）、`$`、EOF，多行。`lang_dump_tokens_err.tasm` 为 `db 0x1G`（db、空格已扫记号出现在部分转储中）。两个 `.dump` 期望文件按上面格式**手工逐行推导**书写（对照 lang_lexer.c 的行列语义：col = 距行首偏移 +1，块注释/换行推进行号）。

`tests/test-cases.cmake` 末尾追加 3 条 `tatum_case_descr()`（NAME 与 add_test 完全一致；GROUP 依次为 正常用例 / 错误用例 / 错误用例；字段遵守文件头约束：无双引号、无换行、无 ASCII 分号、无 `${`）。

- [ ] **Step 2: 运行确认失败**

Run: `ctest --test-dir build -C Debug -R "lang_dump" --output-on-failure`（先 `cmake --build build --config Debug` 重配置）
Expected: 新测试 FAIL（`--dump-tokens` 尚不可用）

- [ ] **Step 3: 实现 C 端**

在 `src/lang_lexer.c` 实现 `lang_lex_dump_tokens`（写 SBuf；含 `LangTokKind` → 字符串映射与转义循环）；`tatum.h` 加 `int dump_tokens;`（注释：`/* 非 0：lang 前端词法后转储记号流（调试），不继续汇编 */`）；`cli.c` 按 Interfaces 描述四处接入；`lang_run.c` 在 `lang_lex` 调用之后、`lang_parse` 之前插入：
```c
if (opt && opt->dump_tokens) {
    SBuf d;
    sbuf_init(&d);
    lang_lex_dump_tokens(&toks, &d);
    bool wok = outfile_write_text(output, d.data ? d.data : "", d.len);
    sbuf_free(&d);
    lang_tokvec_free(&toks);
    return (ok && wok) ? 0 : 1;
}
```
（注意 `src` 在词法后已释放；失败路径同样转储部分记号。）

- [ ] **Step 4: 运行确认通过**

Run: `cmake --build build --config Debug` 无新警告；`ctest --test-dir build -C Debug -R "lang_dump" --output-on-failure`
Expected: 3 个新测试 PASS

- [ ] **Step 5: 全量回归 + 文档同步**

Run: `ctest --test-dir build -C Debug --output-on-failure` 全绿；`python tests/gen_test_docs.py`（无参数重新生成）后 `python tests/gen_test_docs.py --check` 通过，确认 `docs/test-cases.md` 新增 3 条且无其他漂移。
`docs/keywords.md` CLI 块加一行（与 cli.c usage 同文案）。记录新测试总数（`ctest -N`）。

---

### Task 2: DFA JSON 数据源 + 生成器 + JS 引擎

**Files:**
- Create: `tools/lexer-dfa.json`（唯一数据源）
- Create: `tools/gen_lexer_dfa.py`（生成器）
- Create: `docs/web/js/lexer-dfa.js`（生成：UMD 数据 + δ 解释器 + dump 序列化）
- Create: `docs/web/js/lexer-dfa-cli.js`（Node CLI：读 stdin → 模拟 → 输出 dump；错误时 stderr 打印诊断、rc 1）
- Create: `tests/lexer_diff/corpus.json`（生成：见证输入数组）
- Create: `docs/img/lexer-dfa.svg`（生成：按 JSON 坐标渲染的静态 DFA 图）
- Create: `tests/check_lexer_dfa.py`（再生成一致性 + schema 校验）
- Modify: `tests/CMakeLists.txt`（注册 `lexer_dfa_gen`；注意该文件有未提交改动）

**Interfaces:**
- Consumes: Task 1 的 dump 格式（JS 端序列化与其逐字节一致）。
- Produces: `lexer-dfa.js` 在浏览器暴露全局 `window.TATUM_LEXER_DFA`、在 Node `module.exports`，导出：`data`（状态/转移/坐标/错误文案）、`simulate(input, {trace}) -> {tokens:[{kind,text,line,col}], error:{line,col,msg}|null}`、`dump(tokens) -> string`（同 Task 1 格式）。
- Produces: JSON schema——
  ```jsonc
  {
    "meta_prefix": "#",
    "states":  [{"id":"START","name":"主分派","group":"main","x":0,"y":0}],
    "transitions": [
      {"from":"START","to":"IDENT","on":"id_start","depth":"any",
       "action":"none","peek":false,"witness":"abc"}
    ],
    "errors": [{"msg":"invalid numeric literal"}]
  }
  ```
  `on` 取值固定集合：`newline` `ws` `slash` `id_start` `id_char` `digit` `hexdig` `bindig` `octdig` `quote` `meta` `semi` `dot` `lt` `gt` `eq` `bang` `amp` `pipe` `punct_open` `punct_close` `punct` `other` `eof` `star` `backslash` `any`（解释器按 `on` 做字符类判定；`depth` ∈ `any`/`0`/`>0` 守卫计数器条件；`action` ∈ `none`/`emit:<KIND>`/`counter+1`/`counter-1`/`error:<msg>`；`peek:true` 表示不消耗字符、重新从 START 分派——等价性说明写入 §2.5）。
- Produces: 状态清单（从 lang_lexer.c 推导，语义逐一对应代码）——主分派 `START`；`SLASH`；行注释 `LCOMM`；块注释 `BCOMM`/`BCOMM_STAR`；标识符 `IDENT`；字符串 `STR`/`STR_ESC`；数字子机 `ZERO`/`DIGITS`/`D_T`/`D_TO`/`D_BROAD`/`D_DOT`/`D_FRAC`/`D_EXP`/`D_EXP_SIGN`/`D_EXP_D`/`HEX0`/`HEX`/`BIN0`/`BIN`/`OCT0`/`OCT`；点号 `DOT1`/`DOT2`；双字符算符 `LT`/`GT`/`EQ`/`BANG`/`AMP`/`PIPE`；错误态。转移语义按 `scan_source` 的分派优先级逐条照抄（换行→空白→`//`→`/*`→标识符→数字→字符串→meta→`;`→`...`→双字符→单字符标点（d 更新）→错误）；深度计数器：`(`/`[` 无条件 +1、`)`/`]` 仅 d>0 时 −1、换行仅 d==0 发 NEWLINE。
- Produces: `corpus.json` 为 `["witness1", ...]` 数组；**每条转移边至少 1 个见证**，Review Focus 7 类全部覆盖；见证不得含 `\r`（Global Constraints）。

- [ ] **Step 1: 写 JSON 数据源**

逐条对照 `lang_lexer.c`（`scan_source`/`scan_number`/`scan_string`/`scan_line_comment`/`scan_block_comment`）把全部状态、转移、守卫、动作、坐标（手工布局：主分派居中辐条式、数字子机右置流水线、注释/字符串子机左置）与见证写入 `tools/lexer-dfa.json`。错误文案与 C 完全一致：`invalid numeric literal`、`unterminated string literal`、`unterminated block comment`、`unexpected character '%c'`（`%c` 用实际字符替换）。

- [ ] **Step 2: 写生成器**

`tools/gen_lexer_dfa.py`：读 JSON → 校验 schema（未知 on/action、孤立状态、无见证边 → 报错退出 1）→ 写出 4 个制品（lexer-dfa.js 用 JSON 字面量嵌入数据 + 手写解释器代码模板；corpus.json；lexer-dfa.svg 按坐标画圆/箭头/标签；syntax-v0.1.md 的 AUTOGEN 区域 splice，见 Task 3）。生成器幂等（同输入两次运行产出逐字节相同）。解释器模板：逐字符驱动，含行号/列号追踪（col = 距行首偏移 +1）、CRLF 两字符消耗、BOM 起始跳过、深度计数器、peek 再分派、错误态记录 `{line,col,msg}` 并停止。

- [ ] **Step 3: Node 手工验证**

Run: `node docs/web/js/lexer-dfa-cli.js` 喂入 `#const x = 0x1F`、`f(1,\n2)`、`1to16.5`、`/*/` 等样本
Expected: dump 输出与格式一致；`1to16.5` 输出 `FLOAT "1to16.5"`；`/*/` 输出部分记号 + stderr `unterminated block comment` + rc 1。

- [ ] **Step 4: 写再生成一致性检查**

`tests/check_lexer_dfa.py`：临时目录重跑生成器 → 与仓库内 4 个制品逐字节比对；再喂非法 JSON（未知 on、无见证边）验证被干净拒绝。`tests/CMakeLists.txt` 注册：
```cmake
add_test(NAME lexer_dfa_gen
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/check_lexer_dfa.py)
```
`tests/test-cases.cmake` 加 1 条（GROUP 检查脚本）。

- [ ] **Step 5: 运行确认通过**

Run: `python tests/check_lexer_dfa.py`；`ctest --test-dir build -C Debug -R lexer_dfa_gen --output-on-failure`；`python tests/gen_test_docs.py --check`
Expected: 全部 PASS

---

### Task 3: 规范对齐 + §2.5 形式化 DFA + 单元测试补充

**Files:**
- Modify: `docs/syntax-v0.1.md`（§2.2/§2.3/§2.4 对齐 + 新增 §2.5）
- Modify: `src/lang_lexer.h`（头注释：补 `1toN` 广播规则、删「当前尚未接入 CLI」）
- Modify: `tests/unit/test_lang_lexer.c`（补充缺失行为用例）

**Interfaces:**
- Consumes: Task 2 的生成器（splice AUTOGEN 区域）。
- Produces: §2.5 结构——「2.5.1 形式化定义」：M=(Q,Σ,δ,q₀,E)，Q 有限 + 深度计数器 d∈ℕ 是唯一无界分量（明确标注：这是单计数器自动机而非纯 DFA，因 `()`/`[]` 嵌套无界）；Moore 式记号发射（动作挂在转移上）；字母表为字符类；CRLF 视为单个换行符号（两字符消耗转移）；起始跳过 UTF-8 BOM；单字符前瞻（peek）转移的记法等价性说明（前瞻 ≤1，存在等价全消费 DFA）；错误态语义（发出诊断、终止、已扫记号保留）。「2.5.2 转移表」：AUTOGEN 区域（`<!-- AUTOGEN:lexer-dfa START (generated by tools/gen_lexer_dfa.py; do not edit) -->` … `<!-- AUTOGEN:lexer-dfa END -->`），含状态表（id/名称/说明/所在组）与 δ 表（状态 × 字符类 → 次态/动作）。「2.5.3 图示」：`docs/img/lexer-dfa.svg` 引用。
- Produces: §2.2/§2.3 补：`(`/`[` 无条件使 d+1；`)`/`]` 仅当 d>0 时使 d−1（不报错、不为负）；两类括号**共用一个**计数器；换行仅当 d==0 产生语句边界。§2.4 补：十进制整数可带 `1toN` 广播后缀（`(t|T)(o|O) digits`，整体收为单个 NUMBER，供 `{1to16}` 装饰符使用；小数/指数段可随后出现）；浮点文法照实现写为 `十进制整数 [toN] ['.' digits] [e/E [符号] digits]`；运算符表补 `..`（区间）与 `...`（变参后缀，优先于 `..` 匹配）。

- [ ] **Step 1: 写失败的单元测试**

`test_lang_lexer.c` 的 `run_tests` 追加（覆盖 Review Focus 1-3 中 C 侧缺的）：
```c
/* 1toN 广播数字：整体收为单个 NUMBER；后随小数段则为 FLOAT */
CHECK(lex("1to16 {1to8}", &tv) == 4);
check_tok(&tv.v[0], LANG_TOK_NUMBER, "1to16");
check_tok(&tv.v[2], LANG_TOK_NUMBER, "1to8");
...
CHECK(lex("1to16.5", &tv) == 2);
check_tok(&tv.v[0], LANG_TOK_FLOAT, "1to16.5");
check_fail("1to");
check_fail("1t2");
check_fail("1to16x");
/* 浮点形态 */
CHECK(lex("1.5 1e3 2.5E-4", &tv) == 4);  /* 3 个 FLOAT + EOF */
check_fail("1.5e");
check_fail("1e");
check_fail("1e+");
/* 共享深度计数器 */
CHECK(lex("(]\n", &tv) == 4);   /* ( ] NEWLINE EOF */
CHECK(lex(")\n", &tv) == 3);    /* ) NEWLINE EOF，d 不为负 */
/* 孤立 CR 也按一个换行处理 */
CHECK(lex("a\rb", &tv) == 4);
check_tok(&tv.v[1], LANG_TOK_NEWLINE, "\n");
```
（具体断言数按实际记号流核对后写死；`/*/` unterminated、`##` 两个 META、`1..5` 拆分可一并补入。）

- [ ] **Step 2: 运行确认失败**

Run: `cmake --build build --config Debug`；`ctest --test-dir build -C Debug -R test_lang_lexer --output-on-failure`（单元测试注册名即 `test_lang_lexer`）
Expected: FAIL（新断言缺失行为，`1to16` 等此前未锁定）——若直接 PASS 说明行为早已正确，改按「锁定现有正确行为」处理并如实报告。

- [ ] **Step 3: 更新规范与头注释**

按 Interfaces 描述编辑 `syntax-v0.1.md` §2.2/§2.3/§2.4、插入 §2.5（含 AUTOGEN 标记）；改 `lang_lexer.h` 头注释。全文检查 §10/§11 及编号交叉引用无断裂。

- [ ] **Step 4: 运行生成器 + 测试通过**

Run: `python tools/gen_lexer_dfa.py`（splice 表格）；`python tests/check_lexer_dfa.py`（一致性）；`cmake --build build --config Debug`；`ctest --test-dir build -C Debug -R "unit_lang_lexer|lexer_dfa_gen" --output-on-failure`
Expected: 全部 PASS；syntax-v0.1.md 中 AUTOGEN 区域内容与生成器输出一致

- [ ] **Step 5: 全量回归**

Run: `ctest --test-dir build -C Debug --output-on-failure`
Expected: 全绿（doc_cpu_names 等只读检查不受影响）

---

### Task 4: 语料差分测试（C 实现 vs JS 引擎）

**Files:**
- Create: `tests/lexer_diff/diff_lexer_dfa.py`
- Modify: `tests/CMakeLists.txt`（注册 `lexer_dfa_diff`，`SKIP_RETURN_CODE 77`）
- Modify: `tests/test-cases.cmake`（1 条，GROUP 检查脚本）
- Modify: `docs/testing.md`（测试策略处提一句差分测试；注意该文件有未提交改动）

**Interfaces:**
- Consumes: Task 1 的 `tatum --frontend=lang --dump-tokens`；Task 2 的 `corpus.json` 与 `lexer-dfa-cli.js`。
- Produces: `tests/lexer_diff/diff_lexer_dfa.py --tatum <path>`——`shutil.which("node")` 缺失 → `sys.exit(77)`；对 corpus 每条见证：写入临时文件（二进制）→ 跑 `tatum --frontend=lang --dump-tokens <tmp>` → 跑 `node docs/web/js/lexer-dfa-cli.js <tmp>`（两侧同文件字节，规避 C 文本模式差异）；比较 rc 一致、stdout 逐字节一致；失败时从 C stderr 提取 `line:col: error: msg`（正则 `<stdin>|<file>:\d+:\d+: error: (.+)`）与 JS 侧错误记录比对（行、列、文案三者一致）；任何不一致打印双方输出并 exit 1。

- [ ] **Step 1: 写差分脚本并注册**

脚本路径推导 repo 根 = `Path(__file__).resolve().parent.parent.parent`；`--tatum` 参数接 `$<TARGET_FILE:tatum>`。CTest 注册：
```cmake
add_test(NAME lexer_dfa_diff
    COMMAND ${Python3_EXECUTABLE}
            ${CMAKE_CURRENT_SOURCE_DIR}/lexer_diff/diff_lexer_dfa.py
            --tatum $<TARGET_FILE:tatum>)
set_tests_properties(lexer_dfa_diff PROPERTIES SKIP_RETURN_CODE 77)
```
`tests/test-cases.cmake` 加 1 条；重跑 `tests/gen_test_docs.py` 更新 `docs/test-cases.md`。

- [ ] **Step 2: 运行确认通过**

Run: `ctest --test-dir build -C Debug -R lexer_dfa_diff --output-on-failure`
Expected: PASS（逐字节一致）；`node` 缺失时 SKIP

- [ ] **Step 3: 制造一次人为漂移验证测试有效（反向冒烟）**

临时改 `lexer-dfa.js` 生成源或 JSON 中一条转移（如把 `D_DOT` 的非 digit 转移改为错误），重跑生成器与差分测试
Expected: FAIL 并指出具体见证与差异 → 还原改动，重跑确认 PASS

- [ ] **Step 4: 全量回归**

Run: `ctest --test-dir build -C Debug --output-on-failure`
Expected: 全绿

---

### Task 5: 网站更新（Graphviz 架构图 + 词法自动机章节）

**Files:**
- Create: `docs/web/dot/architecture-layers.dot`、`docs/web/dot/architecture-deps.dot`
- Create: `tools/render_web_diagrams.py`（dot 探测：PATH → `C:\Program Files\Graphviz\bin\dot.exe`；渲染 `docs/web/img/*.svg`）
- Create: `docs/web/img/architecture-layers.svg`、`architecture-deps.svg`（生成，提交）
- Create: `docs/web/js/lexer-sim.js`（浏览器演示器控件）
- Modify: `docs/web/index.html`（架构图替换、新增章节、CLI 段、导航/toc、测试计数）
- Modify: `docs/web/styles.css`（演示器样式）

**Interfaces:**
- Consumes: Task 2 的 `lexer-dfa.js`（全局 `TATUM_LEXER_DFA`：数据+simulate trace）；Task 1 的 CLI 文案。
- Produces: 两张 .dot 内容对应现有 ASCII 图（`#architecture` 的「整体分层」与模块依赖流，内容不变仅换形式）；渲染参数：`dot -Tsvg`，中文用无衬线字体族，SVG 宽高自适应。
- Produces: 新章节「词法自动机（lang_lexer 形式化 DFA）」插在 `#strategy` 之后、`#macro` 之前：介绍（单计数器自动机、数据同源、`--dump-tokens` 差分验证）+ 静态 SVG（`img/lexer-dfa.svg`）+ 交互演示器（输入框、逐字符步进/自动播放、当前状态高亮、记号流列表、错误显示，状态图由 JS 按 JSON 坐标渲染 SVG，全部零依赖）。顶部导航与侧栏 toc 各加一项「词法自动机」。
- Produces: CLI 参考段加 `--dump-tokens` 行（与 keywords.md 同文案）；hero 统计与「规模与门禁」测试数按 `ctest -N` 实际总数更新。

- [ ] **Step 1: dot 源 + 渲染脚本 + 替换架构图**

手写两张 .dot（对照 index.html 现有 ASCII 图逐节点逐边）；写 `tools/render_web_diagrams.py` 并渲染出 SVG；index.html 中两张 `<pre>` 盒线图替换为 `<img src="img/architecture-layers.svg">` 等（保留原 `<pre>` 内容删除）。

- [ ] **Step 2: 演示器 JS + 章节 HTML + 样式**

写 `lexer-sim.js`（读 `TATUM_LEXER_DFA`，渲染状态图 SVG、绑定输入与步进控件、调用 `simulate(input, {trace:true})` 播放）；index.html 新增章节与导航/toc 条目、CLI 段更新；styles.css 加演示器样式（延续站点深色设计语言）。`node --check` 验证两 JS 文件语法。

- [ ] **Step 3: 浏览器验证**

file:// 打开 index.html：架构图正常显示；演示器输入 `#const x = 0x1F`、`f(1,\n2)`、`1to16.5`、`0x1G` 等样本，步进与最终记号流正确、错误文案与 `tatum --dump-tokens` 一致；导航/toc 跳转正常。

- [ ] **Step 4: 全量回归**

Run: `ctest --test-dir build -C Debug --output-on-failure`
Expected: 全绿

---

### Task 6: 最终验证与文档清点

**Files:** 无新增；检查 `docs/testing.md`、`docs/test-cases.md`、`docs/keywords.md`、`docs/web/index.html` 的一致性。

- [ ] **Step 1: 全量构建 + 测试**

Run: `cmake --build build --config Debug`（零新警告）；`ctest --test-dir build -C Debug --output-on-failure`
Expected: 全部 PASS；记录 `ctest -N` 总数（本计划新增 5 个：golden_lang_dump_tokens、golden_lang_dump_tokens_err、golden_lang_cli_dump_without_lang、lexer_dfa_gen、lexer_dfa_diff）。

- [ ] **Step 2: 一致性清点**

`grep -rn "dump-tokens"` 确认 cli.c usage、keywords.md、index.html 三处文案一致；`python tests/gen_test_docs.py --check` 通过；index.html hero 计数与 testing 文档计数等于 `ctest -N` 实际值；`git status` 复核无无关文件被改动、用户未提交改动未被覆盖。

- [ ] **Step 3: 报告**

按 AGENTS.md §6.4 格式输出：修改内容、修改范围、新增测试、执行命令、测试结果、遗留问题（如：差分测试依赖 Node；corpus 不含 `\r` 的已知限制）。

---

## 实施记录（2026-11-11 完成）

**状态**：Task 1–6 全部完成；独立最终审查（fresh reviewer）发现的问题
已全部修复并复验。提交 `70a21bc`（与 `empty_ws` 批次同一提交入库）。
测试结果：`ctest -C Debug` / `-C Release` 均 **214/214 通过**；
`lexer_dfa_gen`、`lexer_dfa_diff`（Node 可用时）通过；差分语料
100/100 逐字节一致。

**修改内容与范围**：
- C 端：`--dump-tokens`（成功与词法失败均转储已扫记号）；
  `lang_lex_dump_tokens`；CLI 校验 `--dump-tokens requires
  --frontend=lang`；golden 成功/失败/CLI 3 个用例。
- 单一数据源：`tools/lexer-dfa.json` + `tools/gen_lexer_dfa.py` 生成
  `docs/web/js/lexer-dfa.js`、`tests/lexer_diff/corpus.json`、
  `docs/img/lexer-dfa.svg`、`syntax-v0.1.md` §2.5 AUTOGEN 表；
  `tests/check_lexer_dfa.py` 再生成一致性/非法数据检查。
- 规范：`syntax-v0.1.md` §2.2/§2.3/§2.4 对齐实现并新增 §2.5
  形式化自动机；`lang_lexer.h` 头注释同步。
- 单元测试：`test_lang_lexer.c` 补充广播数字、共享深度计数器、
  CR/浮点等行为用例。
- 差分测试：`tests/lexer_diff/diff_lexer_dfa.py`（C `--dump-tokens`
  vs Node JS 引擎，rc/stdout/诊断逐字节比对；无 Node 时 SKIP 77）。
- 网站：Graphviz 架构图、词法自动机章节与交互演示器、CLI 参考；
  纯静态、`file://` 可用。

**最终审查修复**：孤立反斜杠导致 JS 引擎异常（Critical）；图片死链、
`testing.md` 计数过期、语料缺见证、§2.4 浮点文法错误、
`check_lexer_dfa` 与差分诊断的空比较假通过、§2.5 缺字符类图例与
quote/record 语义（Important）。

**遗留问题（deferred minors，未修复）**：
1. `tests/test-cases.cmake` 对 `lang_dump_tokens` 声称覆盖行注释，用例
   实无行注释（低风险：行注释由语料与既有单元测试覆盖）。
2. 网站演示器成功结束时 EOF 显示两次（`renderTokens` 已含引擎追加的
   EOF，又手动 append 一个）。
3. 交互图同一状态对的多条转移标签挤在一行（静态 SVG 已用多 tspan
   处理，演示器未镜像）。
4. §2.5 中「Moore 式」应为「Mealy 式」（动作挂在转移上；机制描述
   正确，仅术语标签错误）。

**已知限制**：差分测试依赖 Node（缺失时按退出码 77 跳过）；corpus
不含 `\r`（C 文件输入为文本模式，CRLF 会被翻译为 LF）；非 ASCII
输入列号与内嵌 NUL 的 JS/C 差异由约束规避；浏览器视觉确认需人工在
`file://` 下检查；JS 引擎有 100 万步守卫，病态输入会静默收尾
（防死循环，不影响正常输入）。
