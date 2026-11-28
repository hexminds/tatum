---
title: 多行粘贴按行排队，不再合并为一行
adr_id: ADR-0109
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-28
source_of_truth: false
---

# ADR-0109 多行粘贴按行排队，不再合并为一行

- **状态**：Accepted（2026-11-28，用户在草稿审阅后选
  「Accept + Confirm 并开工」；实施结论见 §9）
- **日期**：2026-11-28
- **影响范围**：`src/lineedit.{c,h}`（键模型、编辑器核心、读行入口）、
  `tests/unit/test_lineedit.c`、`docs/reference/tatum-dbg.md` §9、
  ADR-0104 §D4 的粘贴换行条款
- **相关**：ADR-0104（raw 行编辑器，D2 键模型 / D4 括号粘贴）、
  ADR-0108（Windows VT 字节流，让 Windows 也能收到括号标记）、TC-152

## 1. 背景与问题

TC-152 之后，Windows 与 POSIX 都能收到 `ESC[200~` / `ESC[201~`，粘贴内的
换行不再被误当成 Enter。但「收到标记之后怎么处理换行」这一环，ADR-0104
的 D4 只写了「当普通字符插入」，实现时落在 `insert_cp()`：

```c
/* src/lineedit.c:300 */
if (cp < 0x20 || cp == 0x7F) {
    cp = ' ';
}
```

也就是说，三行粘贴进 `A` 模式会得到一行
`mov ax, 1 mov bx, 2 add ax, bx`——既不是用户粘的内容，也不是合法语句
（tatum 里同一行多条语句要用 `;` 分隔，见 `docs/reference/tatum-dbg.md`
的 `A` 模式说明）。ADR-0104 §「另外两处实现选择」自己记着这条属于
「D4 没写细」，是单行缓冲下的顺手默认值，不是权衡过的用户策略。

问题的实质：两条**都对**的约束发生了交叉——「粘贴不能触发提交」（安全）
与「缓冲区里不能有 `\n`」（单行渲染契约）。当时的实现为了同时满足它们，
牺牲了第三条不该牺牲的属性：**内容保真**。而保真与前面两条并不冲突：
分行可以只存在于「待提交队列」里，不必进缓冲区。

## 2. 决策

把粘贴内的换行当作**行边界**处理，切成多行；第一行进缓冲，其余进
会话内 FIFO 队列，每次 Enter 提交一行，下一条在下次读行时自动填入。

1. **键模型新增两个事件**（`src/lineedit.h`）：
   - `LE_KEY_PASTE_LINE`：粘贴态下的 `\r` 或 `\n`。`\r\n`/`\n\r` 这类
     成对序列合并成一个边界（不产生空行）。
   - `LE_KEY_PASTE_END`：`ESC[201~`。此前该序列只翻转 `g_paste`、不产键，
     现在产一个键，让编辑器核心知道「这次粘贴结束了」。
   其余键语义不变；粘贴态下 ESC 仍先喂 `esc_feed()`（防止粘贴内容伪造
   控制序列），DEL 仍丢弃。
2. **编辑器核心**（`le_apply`）：
   - `LE_KEY_PASTE_LINE`：把当前缓冲整行压入队尾，缓冲区清空、光标归零。
   - `LE_KEY_PASTE_END`：若队列非空，先把当前缓冲（粘贴的最后一段）压入
     队尾，再弹出队首放回缓冲。于是粘贴结束时缓冲显示**第一行**，其余
     按原序待提交。
   - `LE_EVENT_SUBMIT` 不变（提交的是缓冲）。
   - `LE_EVENT_CANCEL` / `LE_EVENT_EOF`：清空队列（剩余行丢弃，与 Ctrl-C
     丢弃当前行同一语义）。
3. **读行入口**（`le_read_line`）：进入循环前，若缓冲为空且队列非空，取
   队首填入缓冲（整行替换、光标落行尾，与翻历史回填同一视觉）。因此
   粘贴后按 Enter → 提交第一行 → 主循环再次读行 → 第二行已就位。
4. **队列边界**：上限 256 行（`LE_PEND_MAX`），每行仍受 `LeState.cap`
   限制。队列满后的粘贴换行退回旧行为（落空格），**不丢内容、不新增
   诊断码**——256 行远超单行编辑器的正常粘贴量，退化路径只需可解释。
5. **不动的部分**：缓冲区仍不含 `\n`，`le_render` 的单行折行与擦除协议、
   `LeState` 的列宽/行数模型、`le_read_line` 的签名与 `LeLineStatus`
   都不变；粘贴仍**不触发提交**（D4 的安全属性保留）；命令模式与
   `A` 模式同一套行为。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 维持现状（换行落空格） | 内容失真：`A` 模式拿到的是非法语句，用户改比重打还慢；ADR-0104 已自认「D4 没写细」，这是未定案默认值而非决策 |
| 换行落 `;` | 只在 `A` 模式语义正确：命令模式里 `;` 不是分隔符；且 `//` 行注释会吞掉后续所有续行。仍是模式特例，不是规则 |
| 多行缓冲 + 多行重绘（bash 式） | 需要重做折行、光标定位、擦除与历史的行列模型，现有 170 项渲染断言全部受影响；本问题的痛点是「内容被改」，队列已解决，不值得付这个回归面。留作 §5 的复审触发 |
| 粘贴后逐行自动提交（BUG-028 之前） | 粘贴可触发执行：网页上复制一段带换行的文本即可让 `q`/`w`/`o` 跑掉。违背 D4 的安全属性，等于把修好的洞再开一次 |
| 丢弃换行、不补空格 | `mov ax,1mov bx,2` 直接粘连，比落空格更差 |

## 4. 后果

**正面**

- 粘贴内容保真：三行进来还是三行，`A` 模式一指令一行，符合「粘一
  段汇编然后逐条汇编」的实际用法。
- 安全属性不变：任何一行都要用户按 Enter 才提交。
- 命令模式同样受益（粘一段命令序列，逐条确认）。
- 不新增 CLI 选项、配置键、诊断码与运行时依赖；单行渲染契约不变。

**负面**

- 3 行粘贴要按 3 次 Enter。这是「提交才执行」的代价，换来的是可控性；
  但它确实比「一次回车全跑完」多几次按键，需要在参考手册写清。
- 队列是隐藏状态：用户看不见还有几行待提交，只能用 Ctrl-C 丢弃剩余。
  本版不加视觉标记（与历史回填同视觉），若实际使用中造成困惑，按 §5 复审。
- 队列非空时再次粘贴，新行按 FIFO 排到已有待提交行之后，不按视觉顺序
  重排——少见路径，行为可解释但不「聪明」。
- native 回退路径没有括号标记，仍是逐行提交，不受益；**实测修正
  （2026-11-28T23:22）**：老 conhost 走的是 VT 路径、3 行粘贴也按行排队，
  回退路径在本机无终端可触发。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 用户要求「整块编辑后一次提交」（即需要多行缓冲），届时按 bash 式方案重开 ADR；
- 真实使用中 256 行上限被踩到 2 次以上（说明粘贴规模超出本假设）；
- 队列的「看不见还剩几行」被反馈为困惑 2 次以上，需要加视觉标记或跳行编辑；
- `LeKey` / `LeEvent` / 重绘协议被后续改动替换。

## 6. 依据

- `src/lineedit.c:300`（`insert_cp()` 把控制符落成空格）、`src/lineedit.c:856`
  （粘贴态按字符返回）、`src/lineedit.c:816`（`ESC[201~` 只翻状态不产键）。
- `docs/adr/0104-dbg-raw-mode-line-editor.md` §D4（括号粘贴）、
  §「另外两处实现选择」（换行落空格属「D4 没写细」）。
- `docs/adr/0108-windows-vt-input-bracketed-paste.md` §9.1（两平台共用
  字节解析器，故本决策只需改一处解析点）。
- `docs/reference/tatum-dbg.md` §9（`A` 模式 `;` 分隔语句的说明）。

## 7. 验证策略

- 单测（`tests/unit/test_lineedit.c`）：
  - 字节流：`ESC[200~a\r\nb\r\nc ESC[201~` → `a` / `PASTE_LINE` / `b` /
    `PASTE_LINE` / `c` / `PASTE_END`（CRLF 只产生一个边界）；
    `ESC[201~` 之后的 `\r` 恢复 `LE_KEY_ENTER`。
  - 合成键：`le_apply` 走完粘贴后断言缓冲为第一行、队列长度 2；
    `le_pending_prefill()` 逐次取行顺序正确；`CANCEL`/`EOF` 清空队列；
    队列满后换行退回空格（缓冲里出现 `' '`，队列长度停在 256）。
  - 现有 170 项渲染/编辑断言必须逐字节不变。
- 整体：Debug/Release 全量 CTest + 三道文档门禁（`check_docs` /
  `gen_test_docs --check` / `doc_version --check`）。
- 真终端（用户回执）：Windows Terminal 与 POSIX xterm 各粘 3 行，确认
  三行都在、每行一次 Enter 后原样进入 `A` 模式（Windows Terminal 与
  老 conhost 均已回执）。

## 8. 当前状态

`Accepted`（2026-11-28），实施结论见 §9；任务卡 TC-153 已 `Confirmed` 并
落地。真终端回执：**Windows Terminal 的 3 行粘贴已通过**（2026-11-28T23:17，
第一行进缓冲、三次 `Enter` 逐行原样汇编）；POSIX xterm 仍空，在 xterm 回执
到齐前不宣称交互改动已在所有终端生效。

## 9. 实施结论

### 9.1 落地内容

- `src/lineedit.h`：`LeKeyKind` 增加 `LE_KEY_PASTE_LINE` / `LE_KEY_PASTE_END`；
  `LeState` 增加 `pend`（每行一份 `malloc` 副本）、`pend_n`、`pend_cap`、
  `pend_overflow`；新增 `LE_PEND_MAX`（256）与 `le_pending_prefill()` /
  `le_pending_count()` 两个声明。
- `src/lineedit.c`：`pend_push` / `pend_pop` / `pend_flush` / `buf_reset` 四个
  静态辅助；`le_apply` 增 `LE_KEY_PASTE_LINE` / `LE_KEY_PASTE_END` 两个分支，
  并在 `Ctrl-C` / `Ctrl-D`（空行）/ `LE_KEY_EOF` 出口清队列；`le_free` 释放
  队列；`le_read_line` 入口调 `le_pending_prefill()`，读失败与 EOF 路径也
  清队列。解析器新增 `g_paste_nl`（CRLF/LFCR 配对），`ESC[201~` 改为产出
  `LE_KEY_PASTE_END`；ESC 起头处复位配对标记，防止粘贴里夹 ESC 时误吞后续 LF。
- `le_clear()` **不动**队列：它清的是「当前行」，队列属于「后面还没轮到
  编辑的行」，两者生命周期不同。
- 测试：`stream_bracketed_paste_keeps_lines` 期望改为行边界 + `PASTE_END`；
  新增 `stream_paste_line_boundaries`（`\r\n` / `\n\r` 合并、`\r\r` 计两个）、
  `paste_queue_and_prefill`、`paste_drops_blank_lines`、
  `paste_queue_cap_falls_back_to_space`、`cancel_and_eof_flush_queue`。

### 9.2 与设计的偏离（两处，均已在卡里记录）

1. **空行不入队**（§2.2 没写）：缓冲为空时收到行边界不压队列。理由是
   `A` 模式里「一次空提交」等于退出汇编，粘贴自带的空行若成为一次提交，
   粘一段带空行的汇编会中途掉出 `A` 模式——这比丢一个空行糟得多。
2. **队满的收尾比 §2.4 更保守**：`pend_push` 失败时置 `pend_overflow`，本次
   粘贴**后续所有**换行都落空格（不再反复尝试切分），`LE_KEY_PASTE_END`
   也跳过「队首回填」，让当前行留在缓冲里。这样顺序不会被打乱，内容也
   不丢；代价是队满那段的后半截重新变成空格合并。

### 9.3 验证

- 红阶段：新增用例对着空实现报 `34 of 220 checks failed`（缓冲被粘贴内容
  堆到上限，队列长度恒 0）。
- 绿阶段：`test_lineedit` **220 checks passed**（170 → 220）；Debug/Release
  全量 CTest 各 283/283；三道文档门禁全绿。
- 真终端：Windows Terminal 已回执（2026-11-28T23:17「工作正常」：3 行粘贴
  → 三次 Enter，逐行原样进 `A` 模式）；xterm 待环境，粘贴含空行与
  `Ctrl-C` 丢弃剩余行两个边界未单独回执。
