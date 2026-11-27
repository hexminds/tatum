---
card_id: TC-143
title: tatum-dbg raw-mode 行编辑器与实时语法高亮
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-27
related_adr: [ADR-0104]
related_task: [TC-142]
related_inv: [INV-05, INV-07]
---

# TC-143 tatum-dbg raw-mode 行编辑器与实时语法高亮

> **依赖 TC-142 先落地**：实时高亮的唯一着色入口是 ADR-0103 的
> `theme_text()` 显示级分类器；TC-142 未完成时本卡没有可复用的角色表。
>
> 2026-11-27 用户确认四项范围：Windows + POSIX 双平台、完整行编辑
> （含括号粘贴与 UTF-8 宽字符）、命令态与 A 模式都高亮、先 TC-142
> 后本卡。设计固化为 ADR-0104（Accepted），本卡 `Confirmed`。

## 目标

改完后（仅在 `stdin` 与 `stdout` 都是终端、且颜色判定开启时）：

- 命令态与 `A` 模式的输入行**边敲边着色**：助记符、寄存器、立即数、
  关键字、标签、字符串、注释按 `tatum-theme.jsonc` 的角色显示。
- 行编辑可用：`←`/`→`、`Home`/`End`、`Delete`、`Backspace`、
  `Ctrl-A/E/B/K/U/W`、`Ctrl-L` 重绘、`↑`/`↓` 历史、`Ctrl-C` 丢弃当前行、
  `Ctrl-D` 空行时结束。
- 东亚宽字符按 2 列排版；长行按终端宽度自行折行并正确多行重绘；
  括号粘贴不会把多行内容的换行当成提交。
- 任一前置条件不满足（管道、`--color=never`、raw 启用失败）时，
  退回现有 `fgets()` 路径，输出与今天**逐字节相同**、无 `ESC`。
- 终端状态在正常退出、`Ctrl-D`、读错误三条路径上都被恢复。

## 依据

- ADR-0104 全文（键模型、重绘协议、宽字符、IME、历史、可测性）。
- ADR-0103 D3/D6（角色表与显示级分类器）、D7（被本卡取代）。
- ADR-0052 D1/D6（独立二进制、提示符只在 TTY 出现）。
- INV-05（零第三方运行时依赖）、`docs/08-security-privacy.md` §5（T-07）。

## 变更级别与理由

**L2**。理由：`tatum-dbg` 的输入路径从「行缓冲」变为「raw mode 自管」，
新增平台相关代码与终端状态管理；新增公开头 `src/lineedit.h`；
不改 `tatum` 的任何契约、不改产物字节、不新增诊断码。

## 设计方案（五要素）

1. **改动点与文件**：
   - 新增 `src/lineedit.{c,h}`（进 `tatum_core`）：
     - 纯核心：`LeState`（UTF-8 缓冲 + 光标 + 历史 + 渲染起点）、
       `le_apply(LeState *, LeKey)`、`le_render(LeState *, SBuf *)`；
     - 平台层：`le_term_init/restore`、`le_read_key`，Windows 走
       `ReadConsoleInputW`，POSIX 走 `termios` + `read(2)`；
     - 宽字符表：`le_char_width(uint32_t)`，East Asian W/F 区间；
   - `src/dbg.c`：把 `read_line()` 换成 `le_read_line()`；提示符与
     `A` 模式回显改由 `le_render` 输出；`dbg_sink` 与其余输出沿用
     TC-142 的角色；
   - `src/CMakeLists.txt`：`lineedit.c` 加入 `tatum_core`；
   - `tests/unit/test_lineedit.c`（新增）：合成键事件驱动
     `le_apply` + `le_render`，断言缓冲、光标与字节流；
   - `tests/unit/CMakeLists.txt`、`tests/test-cases.cmake`：注册新单测；
   - `tests/unit_tests_dbg.py`：管道降级（无 `ESC`）、`--color=always`
     回显、`Ctrl-C`/`Ctrl-D` 在管道下的等价行为；
   - 文档：`docs/reference/tatum-dbg.md`、`docs/guide-user-manual.md`
     第 2 章、`docs/09-operations.md` §3（终端状态没恢复的排查）、
     `README.md` 一句。

2. **取向**：
   - 实时高亮**只调用** `theme_text()`，不新增角色、不新增配置键、
     不新增 CLI 选项（`--color`/`--theme`/`--no-theme` 沿用 TC-142）。
   - 重绘是「擦整行 + 重打」，不做增量；每次键事件重算列宽与折行。
   - 编辑器核心零平台依赖、零分配（`SBuf` 由调用方持有），平台层只做
     读键与写字节。
   - 降级是**整条**的：一旦判定不可用，就走原来的 `fgets`，不在
     半途切换；判定只在会话开始时做一次。
   - 终端状态恢复优先于一切：`le_restore` 幂等，`atexit` 兜底。

3. **兼容性与影响面**：
   - 管道/重定向：不进入 raw 路径，`unit_tests_dbg.py` 现有 40 余个
     用例零改动即通过（默认 `auto` 判定为关闭）。
   - `--color=never`：即使 TTY 也不进 raw 路径（不产生任何 `ESC`）。
     与 TC-142 的开关同源，不做第二个判据。
   - `tatum` 二进制：零改动（本卡不碰 `cli.c`）。
   - 性能：交互输入无吞吐指标；重绘每键一次，量级为「一行字符数 ×
     常量」，与人手输入速度相比可忽略。

4. **被否决的方案与理由**：
   - `_getch()`：拿不到 IME 结果与 Ctrl 组合，方向键会退化成两个字符。
   - 只做 Windows / 只做命令态：用户明确否决。
   - 增量重绘、整屏重绘：见 ADR-0104 §3。
   - 引 readline/linenoise/ncurses：违反 INV-05，且解决不了宽字符。
   - 历史落盘：泄漏用户键入的文件路径，且与可定位坐标无关。
   - 新增诊断码：raw 失败静默降级即可，新增码会拉低覆盖率且无可操作信息。

5. **验证方式**：
   - 红阶段：先写 `test_lineedit` 的键序列断言与黑盒的「管道无 `ESC`」
     断言，未实现时失败，记录失败数。
   - 绿阶段：`test_lineedit` 全绿；`unit_tests_dbg.py` 全绿；
     `unit_tests.py` 与 Debug/Release CTest 全绿。
   - 版式：`le_render` 对同一次重绘的输出逐字节可比（单测固定期望）；
     宽字符行断言列数与折行位置。
   - 证据级（人工）：Windows Terminal、conhost、Linux xterm 各跑一遍：
     边敲边变色、宽字符不错位、`↑` 历史、粘贴多行不提交、退出后
     shell 回显正常。

## 设计细节

### D1 状态结构

```c
typedef struct {
    SBuf    buf;        /* UTF-8，无结尾 NUL 依赖 */
    size_t  cursor;     /* 字节偏移，恒在码点边界 */
    int     rows;       /* 上次渲染占用的行数，用于擦除 */
    int     prompt_cols;/* 提示符显示列数（SGR 零宽） */
    int     term_cols;  /* 终端宽度，0 = 未知按 80 */
    ...
} LeState;
```

### D2 键处理约定

| 键 | 行为 |
| --- | --- |
| 可打印码点 | 在光标处插入，`cursor` 前进一个码点 |
| Backspace / Delete | 删光标前 / 处的一个**码点** |
| ← / → | 移一个码点；`Ctrl-B`/`Ctrl-A` 等同 |
| Home / End | `cursor = 0` / `cursor = buf.len` |
| Ctrl-K / Ctrl-U | 删到行尾 / 删到行首 |
| Ctrl-W | 删前一个「词」（空白分隔） |
| Ctrl-L | 清屏并按新宽度重绘 |
| ↑ / ↓ | 历史前进/后退（含草稿回填） |
| Ctrl-C | 丢弃当前行，缓冲清空，光标归零，返回「取消」 |
| Ctrl-D | 缓冲为空时返回 EOF；非空时等同 Delete |

### D3 渲染契约（单测锁定的形态）

单行、无 SGR 时输出必须形如 `\r ESC[K <prompt><text> ESC[<n>D`；
多行时先 `ESC[<rows-1>A` 回到首行，再逐行 `ESC[K`。行尾不写多余空白，
光标定位用相对左移。关闭颜色时该序列只含光标控制，**不含** SGR；
但整条路径不进入（因为关闭颜色就退回 `fgets`），单测仍要固定住这个形态，
防止将来把 raw 路径接到管道上。

### D4 终端状态恢复

- `le_term_init` 保存原 `termios` / 控制台模式；
- `le_restore` 幂等，`atexit` 注册一次；
- 三条退出路径（正常 `Q`、`Ctrl-D`、读错误）都显式调用一次；
- 关闭括号粘贴（`ESC[?2004l`）与恢复光标可见性在 `le_restore` 里一并做。

## 允许改动的文件（白名单）

- `src/lineedit.c`（新增）、`src/lineedit.h`（新增）
- `src/dbg.c`、`src/CMakeLists.txt`
- `tests/unit/test_lineedit.c`（新增）、`tests/unit/CMakeLists.txt`
- `tests/unit_tests_dbg.py`、`tests/test-cases.cmake`
- `docs/reference/tatum-dbg.md`、`docs/guide-user-manual.md`、
  `docs/09-operations.md`
- `docs/development-status.md`、`docs/development-log.md`、
  `docs/adr/0103-*.md`（仅 D7 加取代指针与版本）、`docs/adr/README.md`
- `README.md`
- `.ai/task-cards/TC-143-*.md`、`.ai/sessions/`、`.workbuddy/memory/`

## 明确禁止

- 不改 `tatum` 的任何行为、选项与产物（本卡不碰 `cli.c`）。
- 不新增 CLI 选项、配置键、角色与诊断码（沿用 TC-142）。
- 不引第三方库；不在任何 `.h` 里引入 `windows.h` / `termios.h` / `conio.h`。
- 不做多行编辑、语法补全、vi 键位、历史落盘。
- 不让管道路径出现任何 `ESC` 或重绘序列。

## 验收

- [ ] ADR-0104 `Accepted`、本卡 `Confirmed`、ADR-0103 D7 加取代指针
- [ ] 红阶段：`test_lineedit` 与「管道无 ESC」断言在未实现时失败，
      记录失败数
- [ ] 绿阶段：`test_lineedit`、`unit_tests_dbg.py`、`unit_tests.py`
      与 Debug/Release CTest 全绿
- [ ] 管道模式输出与改动前逐字节相同；`--color=never` 无 `ESC`
- [ ] 宽字符列宽与折行、括号粘贴不提交、历史翻页均有单测
- [ ] 终端状态在三条退出路径上恢复（人工验证 + 代码走查）
- [ ] Windows Terminal / conhost / Linux xterm 各人工验证一次
- [ ] 三判据与七道门禁全绿（本卡不新增诊断码，覆盖率不变）
- [ ] 受控文档、状态、编年与 ADR 索引同步

## 实际改动 / 偏离项

尚未开工；实施后填写。
