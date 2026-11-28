---
card_id: TC-150
title: 修复折行重绘时旧行残影（BUG-027）
level: L1
status: Completed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0104]
related_task: [BUG-027 / TC-143]
related_inv: [INV-01, INV-05]
---

# TC-150 修复折行重绘时旧行残影（BUG-027）

## 目标

`tatum-dbg` 在真终端的 raw 行编辑路径里，先输入占两行以上的长行、
再用退格/`Ctrl-U` 删短，屏幕不再重复显示旧行；同一行编辑期间拉窄窗口后，
下一次重绘按新列宽排版，不再出现残影或重复行。提交内容、产物字节与
退出码不变；管道/`--color=never` 路径仍逐字节不变、无 `ESC`。

## 依据

- `.ai/bug-log.md` BUG-027（2026-11-28T15:52:26+08:00 真终端回执、根因、
  影响面与候选取向）。
- `docs/adr/0104-dbg-raw-mode-line-editor.md` D3：整行擦除 + 重打，
  不追踪增量；`ESC[K` 擦行尾；列宽与终端一致。
- `.ai/task-cards/TC-143-dbg-live-highlight.md` 手工清单第 4 项
  （2026-11-28 回执：不通过 → BUG-027）。
- INV-01（规范/实现/测试一致）、INV-05（零第三方依赖）。

## 变更级别与理由

**L1**。修 bug 且符合既有定义（AGENTS §5 的 L0 触发），但改动涉及
渲染协议字节流与平台输入循环两处内部实现，按「判断不清按高一级」
取 L1；不改语言行为、CLI 契约、公共 API、诊断码与生成物契约，
故无需新 ADR（沿用 ADR-0104 D3）。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lineedit.c`：`le_render()` 在回到旧画面首行之后、画新内容
     之前，按上次渲染的 `st->rows` 把旧画面每一行都用 `ESC[K` 清除；
     `le_read_line()` 把列宽重取从进入时一次改为每轮读键前一次
     （仅当 `term_cols_now() > 0` 时覆盖）。
   - `tests/unit/test_lineedit.c`：新增「旧 2 行 → 新 1 行」的输出
     序列断言与「单行 → 单行字节流不变」的锁定断言；同步更新受影响的
     既有重绘期望串（多行重绘新增前置清行序列）。列宽重取在平台层，
     靠真终端回执覆盖。
   - `.ai/bug-log.md`：回填 BUG-027 的修复字段（原文 append-only，
     只改该条「修复」行并标时间/卡号）。
   - `docs/development-status.md`：`tatum-dbg` 跨终端覆盖行与版本
     同步；`docs/development-log.md` 追加本批条目。
   - `.ai/task-cards/TC-150-*.md`（本卡）、`.ai/sessions/` 新交接记录。
2. **取向**：
   - 保留 ADR-0104 D3 的整行重绘；不做增量重绘，不改 `LeState` 的
     公开字段与 API。
   - 清除序列只在**旧画面 `st->rows > 1`** 时发出：流程为
     `ESC[<cur_row>A` → `\r` → 逐行 `ESC[K`（行间 `\r\n`）→
     `ESC[<rows-1>A` → `\r` → 原绘制流程。单行重绘的字节流保持原样，
     降低对既有固定期望串的影响。
   - 列宽重取放在平台层的 `le_read_line()` 循环，而不是 `le_render()`：
     `le_render()` 仍只读 `st->term_cols`，单测用 `le_set_term_cols()`
     模拟宽度，不受测试宿主终端真实宽度污染。
   - 全屏重绘（`Ctrl-L`）已由 `\x1b[2J\x1b[H` 清屏，其后
     `st->rows = 1`，不重复发清行序列。
3. **兼容性与影响面**：
   - 不改 `st->buf`、光标语义、提交字节、退出码、CLI 选项、配置键、
     主题角色与诊断码；`tatum` 批处理二进制零改动。
   - 管道/`--color=never` 不进入 raw 路径，零 `ESC`（既有黑盒断言守住）。
   - 多行重绘的输出字节流**有意改变**（新增前置清行序列）；受影响的
     `test_lineedit` 固定期望串同步更新，Golden 与产品字节不受影响。
   - 真终端人工项需要用户在 Windows pwsh 复现 BUG-027 的同一序列回填；
     本机只有管道，无法替代证据级验收。
4. **被否决的方案与理由**：
   - 在 `le_render()` 内直接取终端宽度：单测在真控制台里跑时会被宿主
     宽度覆盖，破坏固定宽度用例的可重复性。
   - 用 `ESC[2K` 或整屏 `\x1b[2J` 每次重绘：ADR-0104 D3 已否决
     （部分 conhost 会闪、整屏重绘代价高）。
   - 增量重绘只擦变化行：ADR-0104 D3 已否决，且无法处理宽度变化。
   - 用按键计时猜测粘贴（BUG-028）：与残影无关，且会误判快速手输，
     按 bug-log 结论不引入。
5. **验证方式**：
   - 红阶段：先写新用例并跑 `test_lineedit`，预期 1 项失败（旧行清除
     序列缺失）；列宽重取在平台层，无法在管道单测里复现，靠真终端
     回执覆盖；记命令与失败数。
   - 绿阶段：`test_lineedit` 全绿；`unit_tests_dbg.py` 全绿；
     Debug/Release 完整 CTest 各 283/283；三道文档门禁全绿。
   - 真终端人工项（由用户回填）：`tatum-dbg` → `a` → 拉窄窗口 →
     输入 `mov ax, 111111111111111111111` → `Ctrl-U` → 再输入短行；
     期望屏幕只剩当前行，无重复、无残影。终端名与版本号一并记录。

## 允许改动的文件（白名单）

- `src/lineedit.c`
- `tests/unit/test_lineedit.c`
- `.ai/bug-log.md`、`.ai/task-cards/TC-150-*.md`、`.ai/sessions/`
- `docs/development-status.md`、`docs/development-log.md`

## 明确禁止

- 不改 CLI 选项、配置键、主题角色、诊断码与任何生成物契约。
- 不改 `tatum` 批处理二进制行为；不让管道路径出现任何 `ESC`。
- 不改 ADR-0104 的状态；不改 BUG-028 的结论（平台限制，另案调研）。
- 不为通过测试放宽既有断言或只改期望值掩盖实现缺陷；通用禁止项见
  `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lineedit.c` 新增
  `render_clears_stale_rows_when_shorter`；同步更新 1 处既有
  多行重绘期望串（`render_moves_up_by_previous_rows`）。
- 红阶段命令与预期失败：构建并运行 `test_lineedit`，预期新用例
  1 项失败（输出序列断言不匹配）。
- 失败路径：旧 1 行 → 新多行不得误发清行序列；全屏重绘后不得重复清行；
  `term_cols_now()` 返回 0 时保留上一次有效列宽。

## 验收

- [x] 红阶段：构建 `--target test_lineedit` 后运行
      `build/tests/unit/Debug/test_lineedit.exe`，**1 of 115 checks failed**
      （`temp/red-test-lineedit.log`）
- [x] 绿阶段：同一目标与可执行文件 **115 checks passed**
      （`temp/green-test-lineedit.log`）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行
      执行完整验证：Debug/Release 全套 CTest 各 **283/283**
      （`temp/ctest150-debug.log`、`temp/ctest150-release.log`）
- [x] 生成物：本卡不涉生成物，无需重生成
- [x] 受控文档按本卡仅一轮 `+0.1` 升版（状态 2.32、编年 0.218）
- [x] 提交信息含 type 前缀与编号锚点（`fix(lineedit): TC-150 ...`）
- [x] 无新增编译警告（三份构建日志 `warning` 计数均为 0）
- [x] 真终端人工项已回填：**通过，无残影**（2026-11-28 用户回执；
      沿用上次 Windows pwsh 环境，具体版本号未提供）

## 需要同步的文档

- [x] `docs/development-status.md`（快照 + 未完成事项）
- [x] `docs/development-log.md`（编年条目）
- [x] `.ai/bug-log.md`（BUG-027 修复字段）

## 实际改动 / 偏离项

| 文件 | 改动 |
| --- | --- |
| `src/lineedit.c` | `le_render()` 按 `st->rows` 先清旧画面再绘制（单行跳过）；`le_read_line()` 每轮重绘前重取终端列宽 |
| `tests/unit/test_lineedit.c` | 新增 `render_clears_stale_rows_when_shorter`；更新 `render_moves_up_by_previous_rows` 的多行重绘期望串 |
| `.ai/bug-log.md` | 回填 BUG-027 修复与验证字段 |
| `docs/development-status.md` | 新增完成条目 114、更新跨终端覆盖行与 `test_lineedit` 数字 |
| `docs/development-log.md` | 追加 2026-11-28T16:16:15+08:00 条目 |

**偏离项**：

1. 列宽重取放在 `le_read_line()` 平台层而不是 `le_render()` 入口：
   后者会让单测被宿主终端宽度覆盖，破坏固定宽度用例；效果对真终端
   相同（每轮重绘前取一次），但无法用管道单测覆盖，留真终端回执。
2. 清行序列只在旧画面 `st->rows > 1` 时发出：单行重绘字节流完全不变，
   降低对既有固定期望串的影响；旧画面多行、新画面单行时已足够清除残影。
3. 真终端复现由用户在本机执行（本机只有管道环境），回执已通过；
   BUG-028 按 bug-log 结论维持不修。

### 真终端回执（2026-11-28）

- 操作：`tatum-dbg` → `a` → 拉窄窗口 → 输入
  `mov ax, 111111111111111111111`（不回车）→ `Ctrl-U` → 输入 `mov ax, 1`。
- 结论：**通过，无残影**；终端沿用 2026-11-28 的 Windows pwsh 回执
  环境，具体版本号未提供。机器侧证据见上文红/绿阶段记录。
