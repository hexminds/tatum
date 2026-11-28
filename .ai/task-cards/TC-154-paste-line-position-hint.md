---
card_id: TC-154
title: 粘贴排队行显示行首位置提示（1/3）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0110]
related_task: [P17]
related_inv: [INV-01]
---

# TC-154 粘贴排队行显示行首位置提示（1/3）

## 目标

多行粘贴按行排队之后（TC-153），在**当前排队行的行首**（提示符之后、
内容之前）显示灰色 `n/total`，如 `1/3` `2/3` `3/3`；提交一行递增一次，
最后一行提交后消失。用户自己敲的行、历史回填的行、单行粘贴一律不显示。

## 依据

- ADR：ADR-0110（`Proposed`，本卡 `Confirmed` 前需先 `Accepted`）
- 前序：ADR-0109（队列结构、`pend_overflow`、生命周期）、ADR-0104 §D3
  （整行重绘与 `prompt_cols` 起点列）、ADR-0103（角色键表）
- 代码：`src/lineedit.c` 的 `le_render` / `layout` / `seg_end`（起点列同源）、
  `le_pending_prefill()`（预填入口）、`le_apply()` 的 `PASTE_LINE` /
  `PASTE_END` / `CANCEL` / `EOF` 分支；`src/theme.c` 的 `ROLE_NAMES` /
  `ROLE_DEFAULT`
- 规范：`docs/reference/tatum-dbg.md` §9
- 上游：`docs/plan/roadmap.md` §12 P17（交互式调试器体验，在办）

## 变更级别与理由

**L2**：改变交互式输入的可观察行为（行首多一段带颜色的文本、影响列宽与
折行点、`LeState` 增两个计数、主题增一个角色键），需 ADR + 任务卡；不触碰
产物字节、CLI 选项、诊断码与 `LeReadLine` 对外签名，故不升 L3。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lineedit.h`：`LeState` 增 `int pend_total;`（本次粘贴已入队行数）
     与 `int pend_shown;`（当前缓冲行在粘贴中的序号，0 = 非排队行）。
   - `src/lineedit.c`：
     - `pend_push` 成功后 `st->pend_total++`（`PASTE_LINE` 与 `PASTE_END`
       的最后一段都走这里，只此一处累加）。
     - `PASTE_END` 回填队首后置 `st->pend_shown = 1`。
     - `le_pending_prefill()`：pop 成功则 `pend_shown++`；`pend_n == 0` 时
       `pend_total = pend_shown = 0`（提示消失）。
     - `CANCEL` / `EOF` 出口：与 `pend_flush` 同处清零两个计数。
     - `le_render`：按 §D4 拼 `hint`、把宽度加进前缀列，首段用
       `TATUM_ROLE_HINT` 输出。
   - `src/theme.h` / `src/theme.c`：`TATUM_ROLE_HINT` 追加在枚举末尾
     （现有角色数值不变）；`ROLE_NAMES` 加 `"hint"`、`ROLE_DEFAULT` 加
     `"90"`，两者同序。
   - `tests/unit/test_lineedit.c`、`tests/unit/test_theme.c`。
2. **取向（渲染接入）**：`le_render` 现有的 `prompt_cols` 是 `layout()` 与
   `seg_end()` 共用的起点列，提示只是在 prompt 之后多输出一段文本并把宽度
   加进这个变量（重命名为 `prefix_cols`，语义更准）。**不改** `layout` /
   `seg_end` 的算法、不改 `rows`/`cur_row`/`cur_col` 的语义——擦除与折行
   自动一致，170 项渲染断言的既有期望应全部保持。
3. **兼容性与影响面**
   - 缓冲区仍不含 `\n`；`le_read_line` 签名、`LeLineStatus`、`LeEvent` 取值、
     CLI、诊断码、产物字节均不变。
   - 颜色关闭（`--no-theme` / `NO_COLOR` / 管道）时只留纯文本 `1/3 `，
     `strip_sgr` 后的字节流仍可断言行首文本。
   - 主题文件缺 `hint` 键时回落默认 `90`；旧主题文件无需迁移。
   - 显示条件：`pend_total >= 2 && pend_shown > 0` 且
     `prompt_cols + hint 宽 < term_cols`（窄终端防御，见 ADR §D4）。
4. **被否决的方案与理由**
   - 行尾提示：内容长短变化时左右漂移，折行后落到续段末尾；用户明确要行首。
   - 独立状态行：多占一行，破坏单行渲染与折行擦除的既有断言。
   - 复用 `note`：`note` 默认 `1;36` 亮青不是灰，且会连带改诊断附注颜色。
   - 只显示 `+2`（剩余行数）：看不出自己在第几行。
5. **验证方式**
   - 期望值来源：ADR-0110 §D2/§D6 的语义表（交互契约，无外部参照）。
   - 渲染用例：粘贴 3 行 → 首行 `strip_sgr` 后含 `1/3 `；提交后 `2/3 `、
     `3/3 `；最后一行提交后不含 `n/m`。
   - 负例：单行粘贴、`↑` 回填历史、用户自输入 → 均不含 `n/m`。
   - 列宽用例：同一 `term_cols = 20` 下，带提示时的首行可容纳字节数比无提示
     少 4。
   - 窄终端用例：`term_cols = 12`、prompt 宽 10 → 不显示提示且渲染返回。

## 允许改动的文件（白名单）

- `src/lineedit.h`
- `src/lineedit.c`
- `src/theme.h`
- `src/theme.c`
- `tests/unit/test_lineedit.c`
- `tests/unit/test_theme.c`
- `docs/reference/tatum-dbg.md`
- `docs/adr/0110-paste-line-position-hint.md`
- `docs/adr/README.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-154-paste-line-position-hint.md`
- `.ai/sessions/`

## 明确禁止

- 不得改 `layout()` / `seg_end()` 的算法与 `rows`/`cur_row`/`cur_col` 语义
- 不得改 `le_read_line` 签名、`LeLineStatus`、`LeEvent` 既有取值
- 不得给提示加 CLI 选项或配置键（`hint` 是主题角色，不是开关）
- 不得在缓冲区里插入提示文本（提示只在渲染层）
- 不得改动 native 回退路径的行为
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 新增用例（`tests/unit/test_lineedit.c`，复用 `render()` / `strip_sgr`）：
  - `render_hint_counts_and_clears`：3 行粘贴 → `1/3 ` → 提交 → `2/3 ` →
    提交 → `3/3 ` → 提交 → 无提示
  - `render_hint_absent_for_single_line`：1 行粘贴 → 无提示
  - `render_hint_absent_for_manual_input`：无粘贴，自输入 → 无提示
  - `render_hint_absent_after_history_recall`：`↑` 回填 → 无提示
  - `render_hint_narrow_term_falls_back`：窄终端不显示且不死循环
  - `render_hint_counts_toward_wrap`：列宽被提示占掉 4 列
- `tests/unit/test_theme.c`：`ROLE_COUNT` 17 → 18；`theme_print` 往返含
  `"hint": "90"`。
- 红阶段命令与预期失败：先加枚举/字段与空渲染（`hint` 不输出），
  `bash tools/build.sh -c debug -t test_lineedit` 后运行，
  预期新增用例失败、原有 220 项仍绿；`test_theme` 因 `ROLE_COUNT` 断言
  在改枚举后即需同步（先改断言再跑）。
- 失败路径：队满（`N/N` 到顶）、粘贴未收尾就 EOF、窄终端、`total` 跨 10。

## 验收

- [x] ADR-0110 由用户确认升为 `Accepted`
- [x] 本卡由用户确认升为 `Confirmed`
- [x] 红阶段：先写测试并看到失败 —— 计数与枚举就位、渲染留空桩，
      `bash tools/build.sh -c debug -t test_lineedit` 后
      `build/tests/unit/Debug/test_lineedit.exe` 报 `7 of 242 checks failed`
- [x] 绿阶段：实现后相关测试全绿 —— `test_lineedit` **242 checks passed**
      （220 → 242）；`test_theme` **162 checks passed**（`ROLE_COUNT` 17→18）
- [x] 按 `AGENTS.md` §2.2「核心代码」行执行完整验证（Debug/Release 全量
      CTest + 三道文档门禁）—— 各 **283/283**；门禁绿
- [x] 生成物：本卡不涉生成物
- [x] 受控文档按本卡仅一轮 `+0.1` 升版（落地轮与回执轮各一次）
- [x] 提交信息含 type 前缀与 TC/ADR 锚点
- [x] 无新增编译警告（Release 仅既有的 `preproc.c:2944` C4090、
      `test_diag.c:221` C4456）
- [x] 真终端回执（Windows Terminal 与 conhost 各粘 3 行：灰色 `1/3` 出现在
      地址之后、提交后递增、最后一行后消失）—— 2026-11-29T00:20 用户回执
      「工作正常」，两种终端均含 D7 的「已提交行不残留序号」

## 需要同步的文档

- [x] `docs/adr/0110-*.md`（Accepted + 实施结论）
- [x] `docs/adr/README.md`（索引状态与影响范围）
- [x] `docs/reference/tatum-dbg.md` §9（排队提示与主题键 `hint`）
- [x] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

**落地**
- `src/lineedit.h`：`LeState` 增 `pend_total` / `pend_shown`；头注释声明
  `hint` 是唯一的角色例外。
- `src/lineedit.c`：`pend_flush()` 一并清两个计数（取消 / EOF / 释放同源）；
  `PASTE_LINE` 与 `PASTE_END` 入队成功后累加 `pend_total`（队满不累加，
  分母只数真正入队的行）；`PASTE_END` 回填队首后置 `pend_shown = 1`；
  `le_pending_prefill()` pop 成功递增、队空清零；`le_render` 生成
  `"n/total "`、把宽度并入 `prefix_cols`（`layout()` 形参由 `prompt_cols`
  改名 `prefix_cols`，算法未变），首段以 `TATUM_ROLE_HINT` 输出。
- `src/theme.{h,c}`：`TATUM_ROLE_HINT` 追加在枚举末尾，`ROLE_NAMES` /
  `ROLE_DEFAULT` 同序加 `"hint"` / `"90"`。
- `tests/unit/test_lineedit.c`：新增 `render_hint_counts_and_clears`、
  `render_hint_absent_for_single_line`、`render_hint_absent_for_manual_input`、
  `render_hint_absent_after_history_recall`、`render_hint_counts_toward_wrap`、
  `render_hint_narrow_term_falls_back`。
- `tests/unit/test_theme.c`：`ROLE_COUNT` 17 → 18，断言 `hint` 默认 `90`。
- `src/lineedit.c`（**D7，用户实测后补充**）：`le_read_line` 的 `SUBMIT` /
  `EOF` / `CANCEL` 三个出口先调 `render_without_hint()` 重绘一次无提示的行，
  再换行 / 输出 `^C`；`pend_flush()` 改为只清 `pend_total`、保留 `pend_shown`
  供「刚才带过提示」的判断。

**红/绿证据**：红 `7 of 242 checks failed`（渲染留空桩）；绿
`test_lineedit` **242 checks passed**（220 → 242）、`test_theme`
**162 checks passed**。

**偏离**：窄终端防御、队满分母、`le_clear()` 不动提示均按 ADR §2 实现。
**D7 是设计外补充**：首轮真终端实测用户回执「回车以后，清掉前面的 `1/3`」
——已提交的行不该带提示。ADR-0110 §D7 记录，`pend_flush()` 的清零点相应
调整（只清 `pend_total`）。

**真终端回执（2026-11-29T00:20，用户「工作正常」）**：Windows Terminal 与老
conhost 各粘 3 行，灰色 `1/3` 出现在地址之后、三次 `Enter` 逐行递增到 `3/3`、
末行提交后消失，**已提交行不残留序号**（D7 生效）。本卡验收项全部勾选；仍有意的
空白是未验的两个边界（粘贴含空行、`Ctrl-C` 丢弃剩余行）与 Linux xterm 15
（待环境），不影响本卡收口。

