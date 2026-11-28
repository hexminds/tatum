---
card_id: TC-156
title: 粘贴队列饱和时整行丢弃并显式告知
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-29
related_adr: [ADR-0111]
related_task: [P17]
related_inv: [INV-01]
---

# TC-156 粘贴队列饱和时整行丢弃并显式告知

## 目标

粘贴超过 256 行时，现在的收尾既错序又变形且无声：第 257 行之后的全部内容
被空格连成一行、抢在那 256 行之前提交。改成**整行丢弃 + 顺序不变 + 一条
`DB011` warning 说明丢了多少行**。

## 依据

- ADR：ADR-0111（`Accepted`，取代 ADR-0109 §2.4「退回落空格」与
  ADR-0110 D1 末句）
- 缺陷记录：`.ai/bug-log.md` BUG-030
- 前序：ADR-0109（队列结构）、ADR-0110（`n/total` 与 D7 擦除）、ADR-0104
  §D3（整行重绘）
- 代码：`src/lineedit.c` 的 `pend_push` / `PASTE_LINE` / `PASTE_END` /
  `pend_flush`、`src/lineedit.h` 的 `LeState`、`src/dbg.c` 的
  `dbg_read_line`、`src/diag_codes.def`
- 规范：`docs/reference/tatum-dbg.md` §9「排版与粘贴」
- 上游：`docs/plan/roadmap.md` §12 P17（交互式调试器体验，在办）

## 变更级别与理由

**L2**：改变交互式输入的可观察行为（粘贴超限时的内容归属、新增一条
警告输出、`LeState` 换字段、诊断码空间 +1），需 ADR + 任务卡；不触碰
产物字节、CLI 选项与 `LeReadLine` 对外签名，故不升 L3。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lineedit.h`：`LeState.pend_overflow` 换成 `int pend_dropped;`；
     声明 `int le_pending_take_dropped(LeState *st);`。
   - `src/lineedit.c`：
     - `PASTE_LINE`：`pend_push()` 失败 → `st->pend_dropped++; buf_reset(st);`
       （不再 `insert_cp(' ')`；饱和标志取消，因为「队列满」就等于
       「`pend_n >= LE_PEND_MAX`」，不需要第二个状态）。
     - `PASTE_END`：去掉 `!st->pend_overflow` 前置条件，只要 `pend_n > 0`
       就回填队首。
     - `pend_flush()`：`pend_dropped = 0`。
     - `le_pending_take_dropped()`：读后清零。
   - `src/diag_codes.def`：`DIAG_CODE(DB011, warning, …)`；用
     `tests/gen_diag_codes.py` 重新生成 `src/diag_codes_table.h`。
   - `src/dbg.c`：`dbg_read_line()` 的 `LE_LINE_OK` 出口取一次丢弃计数，
     大于 0 时 `diag_warn_c("DB011", NULL, 0, …)`。
   - `tests/unit/test_lineedit.c`：改写队满用例，新增计数与 take 语义用例。
2. **取向**：`lineedit` 不打诊断（它不知道 sink 上下文），只把计数交出去；
   诊断落到 dbg 一处，与 `DB001` 的既有形态一致。
3. **兼容性与影响面**
   - 缓冲区仍不含 `\n`；`le_read_line` 签名、`LeLineStatus`、`LeEvent` 不变。
   - 饱和前的行为（空行不入队、`n/total`、D7 擦除）零变化。
   - 管道/重定向路径不经过行编辑器，`DB011` 不会出现在那里。
4. **被否决的方案与理由**：见 ADR-0111 §3（维持空格合并、静默丢弃、
   抬上限、整批拒绝、无上限增长）。
5. **风险与缓解**：饱和场景只有单测覆盖（粘 300 行到真终端由用户按需
   验证，不进本卡验收）；`DB011` 恒输出（交互前端无 `-w` 入口），若将来
   觉得吵，加抑制入口是另一个决策。

## 验收

- [x] `test_lineedit`：饱和后不再出现空格合并，缓冲区为空，`pend_dropped`
      递增
- [x] `test_lineedit`：饱和时 `PASTE_END` 回填队首，提示从 `1/256` 起，
      提交顺序与粘贴顺序一致
- [x] `test_lineedit`：`le_pending_take_dropped()` 读后清零；`Ctrl-C` /
      `EOF` 之后读回 0
- [x] `DB011` 在 `diag_codes_check` 与码表里可见，且在 `src/dbg.c` 有一个
      调用点（`tatum-dbg` 无 `-w` 入口，恒输出，收窄为「码可见 + 有调用点」）
- [x] Debug/Release 全量 CTest 各 283/283（或以上），`unit_tests.py` /
      `unit_tests_dbg.py` 数字不退化
- [x] 两配置构建日志零 warning
- [x] 三道文档门禁绿

## 需要同步的文档

- [x] `docs/adr/0111-paste-queue-saturation.md`（Accepted + 实施结论）
- [x] `docs/adr/README.md`（索引状态与影响范围）
- [x] `docs/reference/tatum-dbg.md` §9（饱和收尾与 `DB011`）
- [x] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`
- [x] `.ai/bug-log.md`（BUG-030）

## 实际改动 / 偏离项（完成后填写）

**改动**（与设计方案一致）：

- `src/lineedit.h`：`LeState.pend_overflow` → `int pend_dropped`；新增
  `le_pending_take_dropped()` 声明。
- `src/lineedit.c`：`PASTE_LINE` 在 `pend_push()` 失败时
  `pend_dropped++; buf_reset(st);`（不再 `insert_cp(' ')`）；`PASTE_END`
  去掉 `!pend_overflow` 前置条件，只要 `pend_n > 0` 就回填队首；
  `pend_flush()` 把计数清零；新增 `le_pending_take_dropped()`
  （NULL 安全、读后清零）。
- `src/dbg.c`：`dbg_read_line()` 的 `LE_LINE_OK` 出口取一次计数，
  大于 0 时 `diag_warn_c("DB011", NULL, 0, …)`。
- `src/diag_codes.def` + 重新生成的 `src/diag_codes_table.h` /
  `docs/diagnostics.md`：新增 `DB011`（warning，496 个码 / 819 调用点）。
- `tests/unit/test_lineedit.c`：`paste_queue_cap_falls_back_to_space` 换成
  `paste_queue_cap_drops_rest_keeps_order`，新增
  `paste_queue_dropped_cleared_by_cancel`（242 → 256 项）。

**偏离 1（收窄）**：起草时写「`warning` 可按码抑制（`-w DB011`）」。实现后
核对发现 `tatum-dbg` 的 `parse_args` 没有 `-w` 一族、`Diag` 也不装抑制表，
`DB011` 实际恒输出。级别仍取 `warning`（语义：会话可用），但 ADR、卡与
`tatum-dbg.md` 都改成「恒输出、无抑制入口」，不承诺不存在的开关。

**偏离 2（顺带订正文档）**：`tatum-dbg.md` §6 原写「DB 码全是 `error`，不可
抑制」，但 `DB010` 起就有 `warning` 了。改为「九个 `error` + 两个 `warning`
（`DB010`/`DB011`），交互前端无抑制入口」。

**验证**：红阶段 `2 of 242 checks failed`（`""` / `"x"` vs `"y "`）→ 绿阶段
**256 checks passed**；Debug/Release 全量 CTest 各 **283/283**；
`unit_tests.py` **417**、`unit_tests_dbg.py` **46/46**；两配置构建 warning
计数 **0/0**；`gen_diag_codes.py --check` 496/819 覆盖率 100%；
`check_docs` 166 docs / 3400 ID 引用 / 111 ADR。

**未做（有意）**：饱和场景的真终端回执——要粘 300 行才触发，且 `DB011`
的渲染形态由 `dbg_sink` 的既有工具级分支保证（与 `DB001` 同源），故不进
本卡验收。卡保持 `Confirmed`（与 TC-152/153/154 的 L2 dbg 卡同口径）。
