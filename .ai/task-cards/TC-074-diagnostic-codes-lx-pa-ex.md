---
card_id: TC-074
title: 诊断码推进第二批：LX / PA / EX 直接调用点
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0056]
related_task: [TC-073 延续]
related_inv: [INV-06]
---

# TC-074 诊断码推进第二批：LX / PA / EX 直接调用点

## 目标

在 ADR-0056 既有框架内推进三个前缀，行为零变化（除诊断行多出 `[码]`）：

- `LX`（词法）：9 处 → 4 个码
- `PA`（语法）：4 处直接调用点 → 3 个码
- `EX`（执行与求值）：18 处直接调用点 → 15 个码

改完后覆盖率从 **49/496（9.9%）** 升到约 **78/496（15.7%）**，码表从 19 条
增至 41 条，完整 ctest 仍应全绿。

## 依据

- `docs/adr/0056-diagnostic-codes.md` D2（码是可选契约，按前缀分批）与 D7
  （本批即「其余模块按批推进」的第一次）
- 已完成批次：TC-073（机制 + `CL`/`IO`，19 个码）
- 上游：用户 2026-11-21 在「下一步」卡片中选择「继续推进诊断码」

## 变更级别与理由

L2（语言可见行为：诊断行多出 `[码]`）。**不新立 ADR**——ADR-0056 的 D1/D2/D7/D8
已经把码空间、可选契约与推进方式定死，本卡只是按前缀执行。任务卡本身即授权。

## 设计方案（编码前必填）

1. **范围边界（重要）**：只打**直接调用点**（`diag_error/warn/note(_at)` 本身）。
   三个模块里各有一个「格式化辅助出口」——`lang_parser.c` 的 `fail()`、
   `lang_exec.c` 的 `exec_fail()`、`expr.c` 的 `perr()`——它们共承载 93 个调用点，
   给它们打码需要给辅助函数加参数并改动全部调用者，属独立的结构性改动，
   留给下一批。因此 `lang_parser.c:84`、`lang_exec.c:169`、`expr.c:25` 三处
   **本批不打码**（D2 允许）。
2. **码族划分**（D8：按修复动作分族，同语义跨文件共用）：
   - `LX001` 未结束的字符串（`lexer.c` 与 `lang_lexer.c` 共用）
   - `LX002` 未结束的块注释（同上共用）
   - `LX003` 数值字面量非法（`lang_lexer.c` 四处同文案）
   - `LX004` 不能构成记号的字符
   - `PA001` 输入为空（无记号流）
   - `PA002` 期望表达式
   - `PA003` 期望语句
   - `EX001`–`EX015`：数值字面量三种（非法数字/溢出/无数字）、字符常量三种
     （非单引号/空/过长）、未定义标识符、意外记号、尾部多余记号、空表达式、
     移位计数越界（`expr.c` 与 `lang_eval.c` 共用）、除零、除法溢出、
     不支持的运算符、宏展开回溯附注（note 级）
3. **必要连带改动**：`tests/lexer_diff/diff_lexer_dfa.py` 的 `C_ERR_RE` 要求
   `error: ` 后直接跟消息，打码后会失配。改为兼容 `error[LX003]: ` 并把码
   剥离后再与 JS 侧比对（JS 演示器不带码，剥掉才可比）。
4. **验证方式**：`gen_diag_codes.py --check`（覆盖率上升、码表同步）；
   `lexer_dfa_diff` 必须仍绿（差分口径不变）；完整 Debug/Release ctest。

## 允许改动的文件（白名单）

- `src/diag_codes.def`
- `src/lexer.c`、`src/lang_lexer.c`、`src/lang_parser.c`、`src/expr.c`、
  `src/lang_exec.c`、`src/lang_eval.c`（仅把 `diag_*` 换成 `diag_*_c`）
- `tests/lexer_diff/diff_lexer_dfa.py`（正则兼容带码并剥离）
- `docs/diagnostics.md`（生成物）、`docs/development-status.md`、
  `docs/development-log.md`
- `.ai/task-cards/TC-074-diagnostic-codes-lx-pa-ex.md`
- `.ai/sessions/SESSION-20261121-*.md`

## 明确禁止

- 不得改任何诊断文案、级别或退出码——本批只加码。
- 不得给 `fail()`/`exec_fail()`/`perr()` 三个辅助出口加码（见范围边界）。
- 不得动 `lang_asm.c` / `preproc.c`（下一批）。
- 不得手改 `docs/diagnostics.md`。

## 测试计划（先于实现填写）

- 复用 `diag_codes_check` 门禁：覆盖率与码表同步自动校验。
- `lexer_dfa_diff` 是这批的关键回归——它是唯一逐字节比对诊断文本的用例，
  正则不改必红。
- 无需新增 Golden：现有失败用例匹配消息正文，加码不影响；`run_fail` 的
  `EXPECT_ERRORS` 正则已在 TC-073 放宽。

## 验收

- [x] `gen_diag_codes.py --check` 绿，覆盖率 49 → **77/496（15.5%）**，码表 19 → 41
- [x] `lexer_dfa_diff` 通过（100 条语料，正则已兼容带码并剥离）
- [x] Debug + Release 完整 ctest 全绿（各 249/249）
- [x] 无新增编译警告（Debug / Release 均 0）
- [x] 受控文档升版（本轮 `+0.1`）
- [x] 提交信息含 type 前缀与编号锚点

## 实际改动 / 偏离项（完成后填写）

**改动清单**

- `src/diag_codes.def`：新增 22 个码（`LX001`–`LX004`、`PA001`–`PA003`、
  `EX001`–`EX015`），码表 19 → 41。
- `src/{lexer,lang_lexer,lang_parser,expr,lang_exec,lang_eval}.c`：28 处
  `diag_*` → `diag_*_c`（脚本 `temp/add_codes_lx_pa_ex.py` 按行号定位，
  先 dry-run 逐条打印）。
- `tests/lexer_diff/diff_lexer_dfa.py`：`C_ERR_RE` 兼容 `error[XXnnn]:`。
- `docs/diagnostics.md`（生成物重生成）、`development-status.md`、
  `development-log.md`、本卡。

**与设计方案的差异**

1. 码表里的 `EX012`/`EX013`（除零、除法溢出）只在 lang 前端生效——
   验证时发现 `%if 1/0` 走的是 `expr.c` 的 `perr()` 出口。已在描述里注明
   适用范围，避免码表看起来覆盖了两侧。
2. 实际替换 28 处而非卡里写的 31 处：差额正是三个辅助出口（`fail`/`exec_fail`/
   `perr`），按范围边界设计跳过。

**未解决问题**：三个辅助出口的 93 个调用点；`SY`/`OB`/`PP`/`AS`/`DS`/`DB`。
