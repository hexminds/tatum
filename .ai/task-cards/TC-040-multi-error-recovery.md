---
card_id: TC-040
title: 多错误恢复：四层各就地继续，新增 --max-errors
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0039]
related_task: [T3]
related_inv: [INV-01]
---

# TC-040 多错误恢复

> **定为 L2 的依据**（`change-control.md` §1）：①诊断行为——用户可见输出
> 从「首个错误即止」变成「层内报全」；②公共接口——`TatumOptions` 增
> `max_errors`、新增命令行选项。字节生成与合法输入的渲染**零变化**。

## 目标（ADR-0039 D1–D6）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| 词法 | 首个非法字符/未结束串即止 | 就地跳过或截断，继续扫描 |
| 语法 | 首个失败语句即止 | 同步到下一条语句起点，丢弃该语句后继续 |
| 执行 | 首个失败语句即止 | 跳过该语句继续（失败路径已解退宏帧） |
| 汇编 | 首趟首个错误即止 | 首趟收全，之后整体终止（不重跑松弛轮） |
| 错误上限 | 无 | `--max-errors <n>`，内置默认 20，`0` 表示不限 |
| 声明校验 | 首错返回 | 累计报全 |

## 不变式

1. **合法输入零变化**：字节、清单、`--emit-asm`、`--dump-tokens` 渲染、
   退出码全不变；golden 与既有断言一条不改。
2. **层间不级联**：上一层有错则下一层不执行（AST/IR 结构不可靠）。
3. **一条失败语句只报一条错误**：同步过程不产生次生诊断。
4. **恢复必须前进**：词法每次至少消耗一个字符，语法同步至少跳过一个记号，
   `exec_list` / `asm_pass` 的循环下标必然递增——否则死循环。
5. **汇编只有一个终止点**：在松弛循环之后判 `diag_error_count()`，避免
   N 轮重复报同一批错误。

## 改动清单

- `src/diag.{h,c}`：`Diag` 增 `max_errors` / `over_limit`；`diag_error*`
  达上限后只计数不输出，并补 `too many errors (limit N), stopping`；
  新增 `diag_over_limit()`、`diag_set_max_errors()`；`diag_reset` 复位。
- `include/tatum/tatum.h`：`TatumOptions.max_errors`（0=默认 / -1=不限 /
  N>0=上限）、`TATUM_DEFAULT_MAX_ERRORS`。
- `src/cli.c`：`--max-errors <n>` 解析与帮助文本；`--max-errors 0` → `-1`。
- `src/preproc.c` 的 `bind_diag`：把 `opt->max_errors` 传到 `Diag`。
- `src/lang_lexer.c`：`scan_number`/`scan_string`/`scan_block_comment`/
  `scan_source` 四处恢复。
- `src/lang_parser.c`：新增 `sync_stmt`；`parse_stmt_list` 失败后同步继续；
  `lang_parse` 以错误计数决定返回值。
- `src/lang_exec.c`：`exec_list` 失败即跳过继续。
- `src/lang_asm.c`：`asm_pass` 继续；`lang_asm_assemble` 在松弛循环后判错
  终止；`asm_validate_decls` 累计错误。
- 测试：`tests/golden/run_fail.cmake` 增 `EXPECT_ERRORS`；
  `tests/golden/CMakeLists.txt` 增**四条** lang 多错误用例（词法/语法/执行/
  汇编各一）与**两条** `--max-errors` 用例（`2` 与 `0`）；
  `tests/unit/test_lang_lexer.c`、`test_lang_parser.c`、`test_lang_exec.c`、
  `test_lang_asm.c`、`test_diag.c` 增恢复与上限断言；
  `tests/lexer_diff/diff_lexer_dfa.py` 出错见证改比「出错前前缀」。
- 文档：ADR-0039、`adr/README.md`、`syntax-v0.1.md` 诊断小节、
  `guide-user-manual.md` / `.tex` / `web/index.html` 的选项表、
  `09-operations.md`（如列选项）、FR-88、`07-traceability.md`、
  `development-{status,log}`、`test-cases.md`（生成）。

## 验收

- [x] 合法输入零变化（golden + 既有断言零修改，Debug/Release ctest 各
      **239/239**）。
- [x] 词法：两个未结束字符串 + 一个非法字符 → **3** 条错误
      （`golden_lang_multi_lex` + `test_lang_lexer` 的 `check_fail_n`）。
- [x] 语法：三条失败语句 → **3** 条错误，且不超过 3 条
      （`golden_lang_multi_parse`；单测另证好语句仍进 AST）。
- [x] 执行：三处宏元数/定义错误 → **3** 条错误（`golden_lang_multi_exec`；
      单测第四条失败语句证明遍历未中断）。
- [x] 汇编：三个坏助记符 + 一个未定义符号 → **4** 条错误
      （`golden_lang_multi_asm`；单测 `asm_fail_n(..., 4)`）。
- [x] `--max-errors 2` 对含 5 处错误的文件 → **2** 条 error + 1 条
      `too many errors`（`golden_lang_max_errors`，`EXPECT_ERRORS=3`）；
      `--max-errors 0` → 5 条（`golden_lang_max_errors_off`）。
- [x] 五道文档门禁全绿（`check_docs` 86 docs / 1347 ID 引用 / 40 ADR、
      `gen_test_docs --check` 239 用例、`check_doc_cpu_names`、
      `doc_version --check`、`check_insn_tables`）。

## 实际结果

实现期发现并修掉三处，详见 `docs/development-log.md` 2026-11-19 TC-040 条目：

1. **清单段错误**（`test_lang_asm` SEGFAULT）：`LstRec.sec` 用 `memset` 归零，
   而 0 是合法段号；第一趟失败的语句记录停在那里，渲染清单时按段号 0 取段名
   会解引用空段表。改为 `list_new()` 置 `sec = -1` + 渲染端范围判定。
2. **次生诊断**：未结束字符串以尾部反斜杠结束时，恢复只把游标留在 `\` 上，
   会再报一条 `unexpected character '\\'`。改为真的推到行尾。
3. **对拍装置的既有缺陷**：`diff_lexer_dfa.py` 的诊断正则 `.*$` 缺
   `re.MULTILINE`，取到的「第一条错误」其实是**最后一条**；单错误语料掩盖了它。
   改为多行模式 + 出错见证只比前缀。

**与 ADR 原文的偏离（已回写 ADR-0039 v0.2）**：D5 原写「第一趟出错则连第二趟
一起跳过」，实现改为**仍跑第二趟**——未定义符号只在第二趟求值时暴露，跳过它
等于把最高频的错误藏到第一趟错误全改完。集成用例 `golden_lang_multi_asm` 的
4 条正是这条口径的钉子。
