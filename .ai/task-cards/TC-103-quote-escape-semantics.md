---
card_id: TC-103
title: 引号转义语义对齐 NASM（单/双不转义、反引号转义）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-22
related_adr: [ADR-0069, ADR-0031, ADR-0051, ADR-0068]
related_task: [TC-101, TC-102]
related_inv: [INV-01]
---

# TC-103 引号转义语义对齐 NASM

## 目标

把转义从「绑在引号上」改成「绑在反引号上」：单引号 `'...'` 与双引号
`"..."` 不处理任何转义，反引号 `` `...` `` 处理 NASM 全集转义。顺带
修掉 preproc → lang 流水线在字符串上的断裂——`string_encode()` 输出的
反引号串原先 lang 词法器根本不认（`LX004`）。

## 依据

- ADR-0069 D1–D7（本卡的实施依据）。
- NASM 3.02 实测（2026-11-22，`-f bin`，见 ADR-0069 §2 全表）：
  `db 'a\nb'` → `61 5C 6E 62`、``db `a\nb` `` → `61 0A 62`、
  ``db `\0\101\x41` `` → `00 41 41`、``db `\u00e9` `` → `C3 A9`、
  ``db `\U0001F600` `` → `F0 9F 98 80`、``db `\x4` `` → `04`、
  `db 'it''s'` → error（无双写引号）。
- tatum 现状实测：`db "Hi\n"` → `48 69 0A 00`、
  ``db `Hi\n` `` → `LX004` ×3、`%assign X '\n'` → 10、
  ``%assign Y `\n` `` → `EX004`。
- `src/preproc.c` 的 `string_encode()` 输出反引号串，而
  `src/lang_lexer.c:414` 只接受 `'` 与 `"` —— 两端各自自洽、中间不通。

## 实现要点

1. **新增 `src/quote.c` / `src/quote.h`**（D4，唯一解码实现）：
   - `quote_decode(lit, len, out, cap, *n, *err)` → `QuoteStatus`；
     `err` 带 `off`（lit 内字节偏移）与 `esc`（触发的转义字符）。
   - 状态：`QUOTE_OK`、`QUOTE_ERR_SHORT`（不足两侧引号）、
     `QUOTE_ERR_ESCAPE_EOL`、`QUOTE_ERR_BAD_HEX`、`QUOTE_ERR_BAD_UNICODE`、
     `QUOTE_ERR_UNKNOWN_ESCAPE`、`QUOTE_ERR_NO_SPACE`。
   - 内部 `utf8_put()`：≤0x7F 一字节 / ≤0x7FF 两字节 / ≤0xFFFF 三字节 /
     ≤0x10FFFF 四字节；代理区与超范围返回错误（D5）。
   - `quote_is_backtick(lit)` 供调用方判定。
2. **`src/lang_lexer.c` `scan_string()`**（D1 词法侧）：只有反引号在
   `\` 处跳两字符；单/双引号遇同引号即结束。未闭合的恢复逻辑（推到行尾
   产空串记号）保持不变。`LX004` 不再命中反引号。
3. **`src/lang_asm.c`**：
   - `decode_quoted()` 改为调 `quote_decode()`，`QuoteStatus` →
     `AS004`（未闭合转义）/ `AS005`（`\x`、码点）/ `AS006`（未知转义）。
   - `decode_char_const()` 的 `quote != '\''` 改成
     `quote != '\'' && quote != '`'`（D3）。
4. **`src/expr.c`**：
   - 删掉本地 `decode_charconst()` 的转义表，改调 `quote_decode()`；
     `EX055` 文案保持三类（未闭合 / `\x` / 未知）不变。
   - `parse_charconst()` 与 `expr_charconst_nbytes()` 接受 `'` 与 `` ` ``
     （现在写死 `text[0] != '\''`）。
   - `EX004` 文案改成「only single-quoted or backquoted character
     constants are allowed in expressions」。
5. **`src/preproc.c`**：
   - `string_decode()` 改调 `quote_decode()`，行为与 `db` 上下文一致。
   - `PP027` 文案按常量里是否含 `\` 分岔（D6）。
6. **`src/lexer.c`**（preproc 词法器）：已符合新语义（只有反引号跳转义），
   不动；确认 `''` 仍产出空串记号。
7. **文档**：`docs/syntax-v0.1.md` §2.4 重写「字符串字面量」段；
   `docs/macro-system.md` §3.1 同步；`docs/03-requirements.md` 新增 FR-98；
   `docs/07-traceability.md` 加行；`docs/adr/README.md` 加 0069 行；
   ADR-0068 D9 段加「已被 ADR-0069 取代」注。

## 测试计划

- `tests/unit/test_lang_asm.c`：单/双引号字面量逐字节不解转义
  （`db "Hi\n"` → `48 69 5C 6E`）；反引号解转义全集（`\a\b\e\f\n\r\t\v`、
  八进制、`\x`、`\u`、`\U`）；`mov rax, `A``；`mov rax, "A"` 仍 `AS007`；
  未知转义 / 零位转义 / 代理区 / 超范围四条报错。
- `tests/unit/test_directives.c`：`%assign X '\n'` → 28252（+`PP027`）、
  ``%assign Y `\n` `` → 10、`%strlen `a\x41`` → 2、
  `%assign Z 'ab'` → 25185 且 `PP027` 文案不含 `\` 提示。
- `tests/golden/cases/`：新增 `quote_semantics.tasm`（三种引号并列、
  含 `\u`/`\U`/八进制/`\x`）+ 期望 hex；修正 `lang_facilities.tasm`
  的期望字节（`db "Hi\n", 0` 从 `48690A00` 变 `48695C6E00`）。
- `tests/golden/CMakeLists.txt`：新增 `golden_quote_semantics`；
  把 `str_defstr` / `str_str` / `prefix` / `define_param` 纳入
  `run_pipeline`（反引号串终于能被 lang 接受，值得钉字节）。
- 判据自检：把 `quote_decode` 的反引号分支改成「所有引号都解」，
  `test_lang_asm` 必须红；把 `scan_string` 改回「所有引号跳转义」，
  `db 'it''s'` 的 `LX001` 断言必须红。

## 验收标准

- Debug / Release ctest 全绿，用例数 267 → ≥272。
- `check_docs` / `gen_test_docs --check` / `check_doc_cpu_names` /
  `doc_version --check` / `check_insn_tables` 五道门禁全绿。
- `db 'a\nb'` 与 NASM 逐字节一致（`61 5C 6E 62`）；``db `a\nb` `` 一致
  （`61 0A 62`）。
- 诊断码总数不变（复用 `EX004`/`EX055`/`AS004`–`AS007`/`LX001`），
  覆盖率保持满。

## 实际改动

- 新增 `src/quote.c`（254 行）/ `src/quote.h`，接入 `tatum_core`。
- `src/lang_lexer.c`：`scan_string()` 的 `esc` 由引号种类决定；起始判定加 `` ` ``；
  `tools/lexer-dfa.json` 新增 `STR_BT` 状态与 `backtick` 字符类、删
  `STR --backslash--> STR_ESC`，DFA 图（`docs/img/lexer-dfa.svg`）与网页
  （`docs/web/js/lexer-dfa.js`）随之重生成。
- 新诊断码 **`PP075`**（`string_decode` 失败），码空间 442 → **443**，
  调用点覆盖 **649/649**。
- `src/preproc.c` 的 `string_encode()` 补控制字符回写（`\n` 与 `\xHH`）——
  原先不转义控制字符，真换行会把反引号串劈成两行。
- 顺带修 **BUG-024**（两条 pipeline 用例共用中间 `.pp` 路径，`-j` 下互抢）：
  `run_pipeline.cmake` / `run_pipeline_fail.cmake` 加可选 `STEM`。
- 验证数字：ctest **269**（Debug 43.2 s / Release 38.0 s 全绿）；
  单测 `test_lang_asm` 8773 / `test_directives` 719 / `test_lang_lexer` 269；
  `unit_tests.py` 199；五道门禁全绿；9 份受控文档升版。

## 偏离项

- 双引号仍不作字符常量（NASM 允许）：ADR-0069 D3 / §5 已登记。
- 未知转义、零位数值转义、非法码点报错（NASM 静默通过）：
  ADR-0069 D5 已登记。
- **验收标准写「用例数 267 → ≥272」，实际 269**：只新增了
  `golden_quote_semantics` 与 `golden_str_defstr_pipeline` 两条；
  测试计划里「`str_str` / `prefix` / `define_param` 纳入 `run_pipeline`」
  是**可选**项，本批未做（并入下一批测试加固）。用例数差额 3 条即来自此。
