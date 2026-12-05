---
card_id: TC-153
title: 粘贴按行排队：多行粘贴切分为逐行提交
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0109]
related_task: [P17]
related_inv: [INV-01]
---

# TC-153 粘贴按行排队：多行粘贴切分为逐行提交

## 目标

在 `tatum-dbg` 的 raw 行编辑里，把三行汇编粘进 `A` 模式后，缓冲区只显示
**第一行**、其余两行排队；按三次 Enter 后三条指令依次原样汇编。改完后
`insert_cp()` 不再把粘贴内的换行改写成空格，粘贴内容不再失真，且任何
一行仍必须由用户按 Enter 才提交。

## 依据

- ADR：ADR-0109（`Proposed`，本卡 `Confirmed` 前需先 `Accepted`）
- 前序：ADR-0104 §D4（括号粘贴）、§「另外两处实现选择」（换行落空格
  属「D4 没写细」）；ADR-0108 §9.1（两平台共用字节解析器）
- 代码：`src/lineedit.c:300`（`insert_cp()` 控制符→空格）、
  `src/lineedit.c:816`（`ESC[201~` 只翻状态）、`src/lineedit.c:1300`
  （`le_read_line` 的循环）
- 规范：`docs/reference/tatum-dbg.md` §9（`A` 模式 `;` 分隔语句）
- 上游：`docs/plan/roadmap.md` §12 P17（交互式调试器体验，在办）

## 变更级别与理由

**L2**：改变交互式输入的可观察行为（粘贴一行变多行、多出两个键事件、
`LeState` 增加队列），需 ADR + 任务卡；不触碰产物的字节、CLI 选项、
诊断码与 `le_read_line` 的对外签名，故不升 L3。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lineedit.h`：`LeKeyKind` 增加 `LE_KEY_PASTE_LINE` /
     `LE_KEY_PASTE_END`；`LeState` 增加待提交队列字段；声明
     `bool le_pending_prefill(LeState *st)` 与 `int le_pending_count(const LeState *st)`。
   - `src/lineedit.c`：解析器在粘贴态把 `\r`/`\n` 变为 `LE_KEY_PASTE_LINE`
     （成对序列合并）、把 `ESC[201~` 变为 `LE_KEY_PASTE_END`；`le_apply`
     增两个分支；`le_read_line` 入口调用预填；`le_free` 释放队列；
     `le_clear` **不动**队列。
   - `tests/unit/test_lineedit.c`：改 `stream_bracketed_paste_keeps_lines`
     的期望（`\r` → `LE_KEY_PASTE_LINE`）并新增排队/预填/上限/清空用例。
2. **取向**：队列是 `SBuf` 环形数组（`LeState.pend`/`pend_n`/`pend_cap`/
   `pend_head`）+ 三个静态辅助（push/pop/flush），放在编辑器核心一侧而非
   解析器一侧——解析器只负责把「粘贴内换行」识别成键，行怎么排是编辑器的
   事，这样 `le_read_key_stream` 仍是无状态（除粘贴态）的字节→键映射。
   预填复用 `replace_all()`，与翻历史回填同一路径。
3. **兼容性与影响面**：缓冲区仍不含 `\n`，`le_render` 的单行折行、擦除、
   `rows`/`cur_row`/`cur_col` 协议不变，现有 170 项渲染断言应逐字节不变；
   `le_read_line` 签名、`LeLineStatus`、`LeEvent` 取值、CLI、诊断码、
   配置键、产物字节均不变。唯一可观察变化：粘贴不再落空格、`ESC[201~`
   之后多一个「粘贴结束」键（只在编辑器核心内部消费）。native 回退路径
   无标记、行为不变（实测 conhost 也走 VT 路径，见验收段）。
4. **被否决的方案与理由**
   - 换行落 `;`：只在 `A` 模式对，命令模式里 `;` 无意义，且 `//` 注释会
     吞掉续行；仍是模式特例。
   - 多行缓冲 + 多行重绘（bash 式）：要重做折行/光标/擦除/历史的行列
     模型，170 项渲染断言全部受影响；本卡痛点是内容失真，队列已解决。
   - 粘贴后逐行自动提交：粘贴可触发执行（注入面），违背 D4 安全属性。
   - 丢弃换行不补空格：粘连成 `mov ax,1mov bx,2`，比空格更差。
5. **验证方式**
   - 期望值来源：本卡与 ADR-0109 §7 的语义表（无外部参照，属交互契约）。
   - 字节流用例 `stream_paste_line_and_crlf`：`ESC[200~a\r\nb\r\nc ESC[201~`
     → `a` / LINE / `b` / LINE / `c` / END；`\r\r` 产生两个边界。
   - 合成键用例 `paste_queue_and_prefill`：`le_apply` 顺序喂
     CHAR/LINE/CHAR/LINE/CHAR/END → 缓冲 `a`、`le_pending_count()==2`、
     `le_pending_prefill()` 依次给 `b`、`c`；`SUBMIT` 不动队列。
   - 负例：`CANCEL`/`EOF` 后队列为 0；`LE_PEND_MAX` 满后换行落 `' '`。

## 允许改动的文件（白名单）

- `src/lineedit.h`
- `src/lineedit.c`
- `tests/unit/test_lineedit.c`
- `docs/reference/tatum-dbg.md`
- `docs/adr/0109-multiline-paste-line-queue.md`
- `docs/adr/0104-dbg-raw-mode-line-editor.md`（仅在「另外两处实现选择」
  加一行指向 0109 的修订说明）
- `docs/adr/README.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/bug-log.md`（若过程中发现新缺陷）
- `.ai/task-cards/TC-153-paste-line-queue.md`
- `.ai/sessions/`

## 明确禁止

- 不得改 `le_render` 的单行渲染协议、`LeState` 的行列模型（多行缓冲另行立卡）
- 不得改 `le_read_line` 签名、`LeLineStatus`、`LeEvent` 既有取值
- 不得新增诊断码、CLI 选项或配置键
- 不得改动老 conhost/native 回退路径的行为
- 通用禁止项见 `AGENTS.md` §8

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/unit/test_lineedit.c`
  - 改 `stream_bracketed_paste_keeps_lines`：`\r`/`\n` 期望改为
    `LE_KEY_PASTE_LINE`，末尾补 `LE_KEY_PASTE_END`
  - 新增 `stream_paste_line_crlf_and_end`、`paste_queue_and_prefill`、
    `paste_queue_cap_falls_back_to_space`、`cancel_and_eof_flush_queue`
- 红阶段命令与预期失败：`bash tools/build.sh -c debug -t test_lineedit`
  后运行 `build/tests/unit/Debug/test_lineedit.exe`，预期在原 170 项基础上
  新增用例失败（键类型不匹配、`le_pending_count` 未定义导致链接失败——
  先加空实现再跑，确保失败是断言而非链接）
- 失败路径：队列满、粘贴未收尾就 EOF、`ESC[201~` 后紧跟 Enter

## 验收

- [x] ADR-0109 由用户确认升为 `Accepted`
- [x] 本卡由用户确认升为 `Confirmed`
- [x] 红阶段：先写测试并看到失败（`bash tools/build.sh -c debug -t test_lineedit`
      → `34 of 220 checks failed`）
- [x] 绿阶段：实现后相关测试全绿（`test_lineedit` → `220 checks passed`）
- [x] 按 `AGENTS.md` §2.2「编码器/词法/解析器/执行器核心代码」行执行完整
      验证（Debug/Release 全量 CTest 各 283/283 + 三道文档门禁）
- [ ] 生成物：本卡不涉生成物
- [x] 受控文档按本卡仅一轮 `+0.1` 升版
- [x] 提交信息含 type 前缀与 TC/ADR 锚点
- [x] 无新增编译警告
- [x] 真终端回执 · Windows Terminal + pwsh（2026-11-28T23:17 用户回执
      「工作正常」：三行粘贴第一行进缓冲、三次 Enter 逐行原样汇编）
- [x] 真终端回执 · Linux 终端（2026-12-05 用户回执「显示正常」，清单 1–6
      全部通过：含 3 行粘贴排队、粘贴含空行与 `Ctrl-C` 丢弃剩余行；终端名/版本未提供）

## 需要同步的文档

- [x] `docs/adr/0109-*.md`（Accepted + 实施结论）
- [x] `docs/adr/README.md`（索引状态与影响范围）
- [x] `docs/adr/0104-*.md`（D4 的换行条款指向 0109）
- [x] `docs/reference/tatum-dbg.md` §9（粘贴行为改为「逐行排队」）
- [x] `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

**落地**
- `src/lineedit.h`：`LE_KEY_PASTE_LINE` / `LE_KEY_PASTE_END` 两个键事件；
  `LeState` 增 `pend` / `pend_n` / `pend_cap` / `pend_overflow`；
  `LE_PEND_MAX = 256`；`le_pending_prefill()` / `le_pending_count()` 声明。
- `src/lineedit.c`：`pend_push` / `pend_pop` / `pend_flush` / `buf_reset`
  四个静态辅助；`le_apply` 增两个分支并在 `Ctrl-C` / `Ctrl-D`（空行）/
  `LE_KEY_EOF` 出口清队列；`le_read_line` 入口预填、读失败与 EOF 清队列；
  解析器新增 `g_paste_nl` 配对标记、`ESC[201~` 产键、ESC 起头处复位标记。
- `tests/unit/test_lineedit.c`：改 `stream_bracketed_paste_keeps_lines`
  的期望；新增 `stream_paste_line_boundaries`、`paste_queue_and_prefill`、
  `paste_drops_blank_lines`、`paste_queue_cap_falls_back_to_space`、
  `cancel_and_eof_flush_queue`。

**红/绿证据**：红 `34 of 220 checks failed`；绿 `220 checks passed`
（170 → 220）；最终代码 Debug/Release 全量 CTest 各 **283/283**；三道门禁绿。

**偏离**：两条见 ADR-0109 §9.2（空行不入队；队满时置 `pend_overflow` 并
跳过队首回填）。另有一处代码整理：`PASTE_END` 原写「压不进去就置
`pend_overflow`」，但该标志随后无条件复位，属死赋值，收尾改为「压不进去
就保持当前行不动」。

**未解决**：Windows Terminal 已回执（2026-11-28T23:17「工作正常」）；老
conhost 也已回执按行排队（2026-11-28T23:22）；Linux 真终端主路径已于
2026-12-05 回执「显示正常」，含粘贴含空行与 `Ctrl-C` 丢弃剩余行两个边界
（终端名/版本未提供）。native 回退路径保留，但本轮没有实测终端触发。
