---
card_id: TC-270
title: 把 preproc_string.c 的预处理器函数族拆成独立编译单元
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-270 把 `preproc_string.c` 的预处理器函数族拆成独立编译单元

## 目标

`src/preproc_string.c`（1907 行）同时承载字符串工具和 26 个预处理器
函数。把 `pf_take`（L510）到 `ppfunc_expand`（L1907）整段——输出记号
辅助、实参求值/取文本/元数校验、全部 `pf_*` 函数、`PP_FUNCS` 表与
查找/展开——原样搬进新文件 `src/preproc_func.c`；原文件只留字符串
解码/编码、字符串化与 `%defstr`/`%deftok`/`%strcat`/`%strlen`/
`%substr`。诊断码/文案、输出与展开顺序不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`preproc` 模块拆分口径，
  TC-261 同模式）；`docs/macro-system.md`（ADR-0077 预处理器函数）。
- 不变量：INV-01、INV-05、INV-08。
- 级别：L1（内部搬移，不改预处理输出）。

## 设计方案

### 1. 改动点与文件

- `src/preproc_func.c`（新增）：承接原 L508–L1907，含
  `pf_take`/`pf_push`/`pf_num`/`pf_unum`/`pf_str`/`pf_comma`、
  `pf_fix_lead`/`pf_fix_lead_empty`、`pf_arg_value`/`pf_arg_text`/
  `pf_arity`/`pf_pick`、`pf_abs` 起的全部函数族、`PP_FUNCS` 表、
  `ppfunc_lookup`、`ppfunc_expand`。函数体原样搬移。
- `src/preproc_string.c`：保留 `string_decode`、`string_encode`、
  `stringize_tokens`、`define_str_macro`、`%limit` 辅助、
  `%defstr`/`%deftok`/`%strcat`/`%strlen`/`%substr` 与
  `expr_field_end`/`str_tok_content`；文件头注释同步为新职责。
- `src/preproc_internal.h`：`pf_fix_lead`/`pf_fix_lead_empty`/
  `ppfunc_lookup`/`ppfunc_expand` 的既有声明移入
  「---- preproc_func.c ----」段；其余保持不动。
- `src/CMakeLists.txt`：`tatum_core` 增 `preproc_func.c`。
- `docs/05-high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 切片放在 `pf_take` 之前：它之后的 `pf_arg_*`/`pf_*` 全部只在本段
  使用（已全仓核对），留在一起可避免把十几个内部 helper 提升为跨
  文件可见。
- 留在原文件的 `string_encode` 与 `stringize_tokens` 由新文件通过
  `preproc_internal.h` 的既有声明调用，不新增接口。
- 新文件只 include `preproc_internal.h`，沿用 `PP`/`TokVec`/`ArgList`/
  `PpFuncEntry` 等既有类型。

### 3. 兼容性与影响面

- 不改公共头 `preproc.h`、诊断码/文案、`-E` 输出、清单与 `-M` 输出。
- 函数展开顺序、惰性求值口径（ADR-0077 D3）与输出记号空白规则不变。
- 仅内部符号所在编译单元变化。

### 4. 被否决的方案

- **按「字符串族 / 数值族 / 选择族 / 环境族」拆成多份**：会一次引入
  多组跨文件 helper 声明，且这些族共用 `pf_arg_*`/`pf_pick`，边界不
  稳定；先按「字符串工具 vs 预处理器函数」拆一刀，否决多文件方案。
- **把字符串化与解码也搬走**：`%defstr`/`%substr` 与它们同源，搬走会
  让原文件只剩骨架，收益不抵搬移量，否决。
- **新开公共头**：内部模块不需要对外暴露，沿用内部头，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 各 286/286。
- 拆分后：`test_lang_exec`（146 检查）、宏/预处理器相关 Python 用例
  （`test-cases.cmake` 宏标签）与全部 `-E`/清单/`-M` golden 全绿；
  Debug/Release 全量 CTest 各 286/286。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（902/902）、`check_docs.py`、
  `doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/preproc_func.c`
- `src/preproc_string.c`
- `src/preproc_internal.h`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-270-preproc-func-split.md`

## 明确禁止

- 不得改公共头、诊断码/文案、CLI 契约、Golden 与测试用例。
- 不得改任何函数判据、诊断触发顺序或输出空白规则。
- 不得改动本段之外的函数。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] `-E` 输出、诊断文案与位置逐字节一致
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-270`

## 实际改动 / 偏离项（完成后填写）

- 实际新增 `src/preproc_func.c`，承接原 L508–L1907（1400 行）：输出
  记号辅助、实参求值/取文本/元数校验、全部 `pf_*`、`PP_FUNCS` 表与
  `ppfunc_lookup`/`ppfunc_expand`。
- `src/preproc_string.c` 只留 `string_decode`/`string_encode`/
  `stringize_tokens`/`define_str_macro`、`%limit` 辅助与
  `%defstr`/`%deftok`/`%strcat`/`%strlen`/`%substr`；文件头注释同步。
- `src/preproc_internal.h` 把 `pf_fix_lead`/`pf_fix_lead_empty`/
  `ppfunc_lookup`/`ppfunc_expand` 移入新的 `preproc_func.c` 段。
- 无偏离。
- 验证：Debug/Release 全量 CTest 各 **286/286**；五个检查脚本通过，
  无新增警告。
