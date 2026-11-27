---
card_id: TC-143
title: tatum-dbg raw-mode 行编辑器与实时语法高亮
level: L2
status: Completed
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
> 后本卡。设计固化为 ADR-0104，本卡已 `Completed`——实施结论与四处
> 偏离见文末「实际改动 / 偏离项」与 ADR-0104 §7。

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

- [x] ADR-0104 `Accepted`、本卡 `Confirmed`、ADR-0103 D7 加取代指针
- [x] 红阶段：**只能记「不足」**——实现全在新文件里，旧树没有
      `test_lineedit` 这个目标，所以「红」等于「目标不存在」；两条新增黑盒
      断言（管道无重绘序列、`0x03` 是普通字节）在旧二进制上本来就成立，
      它们守的是「降级不许倒退」。没有可先红后绿的既有断言（见 ADR §7 末）
- [x] 绿阶段：`test_lineedit` 96 项、`unit_tests_dbg.py` 45/45、
      `unit_tests.py` 414/414、Debug/Release CTest 各 282/282
- [x] 管道模式输出与改动前逐字节相同；`--color=never` 无 `ESC`
- [ ] ~~宽字符列宽与折行、括号粘贴不提交、历史翻页均有单测~~
      前两项与历史翻页已覆盖（`render_wraps_wide_chars_whole`、
      `control_chars_become_spaces`、`history_navigation`）；
      **「粘贴不提交」在平台层，没有单测**——`le_read_line` 只会因
      `LE_KEY_ENTER` 提交，而粘贴态的换行被平台层映射成 `LE_KEY_CHAR`，
      这条靠代码走查确认，未做自动化覆盖
- [x] 终端状态在三条退出路径上恢复（代码走查：`cmd_loop` 返回后
      `le_restore()` + `atexit` 兜底 + `le_restore` 幂等）
- [x] Windows Terminal 人工验证（2026-11-27 用户回执「正常变色了」→
      TC-144 修 Tab 制表位与助记符默认色后「工作正常」）：raw 路径生效、
      边敲边变色、Tab 按制表位推进
- [ ] conhost / Linux xterm 未跑；清单 15 项里宽字符 `Del` 删整字、
      多行粘贴不提交、退出后 shell 回显三项没有逐条回执（见下文「回执记录」）
- [x] 三判据与七道门禁全绿（诊断码 495 不变，调用点 805→818）
- [x] 受控文档、状态、编年与 ADR 索引同步

## 实际改动 / 偏离项

### 实际改动（按文件）

| 文件 | 改动 |
| --- | --- |
| `src/lineedit.h`（新增） | `LeKeyKind`/`LeKey`/`LeEvent`/`LeLineStatus`、`LeHistory`、`LeState`；核心 API `le_init`/`le_free`/`le_clear`/`le_apply`/`le_render`/`le_char_width`/`le_text_width`；平台 API `le_term_init`/`le_restore`/`le_read_key`/`le_read_line`。一个平台头都不引 |
| `src/lineedit.c`（新增，约 1000 行） | 历史环形缓冲（100 条、去重、草稿回填）；UTF-8 编解码与码点边界编辑；东亚宽度表（20 段宽 + 16 段零宽）；`le_apply` 的按键语义；`layout`/`seg_end`/`emit_text`/`le_render` 的整行重绘；ESC 序列匹配表与回填队列；Windows 分支（`ReadConsoleInputW`、控制台模式、`GetConsoleScreenBufferInfo`）与 POSIX 分支（`termios`、`read(2)`、`ioctl(TIOCGWINSZ)`） |
| `src/dbg.c` | `trim_line` 抽出；`Dbg` 增 `raw`/`le`/`hist_cmd`/`hist_src`；新增 `dbg_read_line`（raw 与否的唯一入口，raw 时提示符由重绘输出）；`cmd_loop` 与 `cmd_assemble` 改用它；`Ctrl-C` 只丢当前行；启动时 `tty && color_out && le_term_init()` 才进 raw；退出时 `le_restore` + 释放 |
| `src/CMakeLists.txt` | `lineedit.c` 进 `tatum_core` |
| `tests/unit/test_lineedit.c`（新增） | 17 个用例 / 96 项：历史、宽度表、码点边界编辑、Ctrl-K/U/W、提交/EOF/取消、撞上限、控制符、五类重绘形态、命令字着色 |
| `tests/unit/CMakeLists.txt`、`tests/test-cases.cmake` | 注册 `test_lineedit`（CTest 281→282，用例说明 282 条） |
| `tests/unit_tests_dbg.py` | 新增 2 条：管道下无任何重绘序列、`0x03` 在管道里只是普通字节；43→45 |

### 偏离项

1. **`le_render` 写 `FILE*`，不是 `SBuf`**（ADR-0104 D6 原文要求写 `SBuf`）。
   唯一的着色入口 `theme_text()` 是 `FILE*` 接口；改成 `SBuf` 要么在
   `lineedit.c` 里复制一遍 SGR 发射逻辑，要么改 `theme.c`——后者不在本卡
   白名单。单测用 `tmpfile()` 读回，断言的字节流与真实终端一致。
2. **光标回位用「`\r` + `ESC[<n>C`」**，不是 D3 第 4 条的「从行尾
   `ESC[<n>D` 左移」：满行时终端处于待折行状态，行尾列并不可靠；
   从第 0 列右移是幂等的。
3. **折行后的续段按纯文本渲染**（不重新分类）：无状态分类器重跑会把长
   注释的尾巴染成代码色、把字符串尾巴染成标签；保持纯文本比染错可接受。
   代价是超过终端宽度的源码行从第二段起没有颜色。
4. **Windows 的 `Ctrl-Z` 也当 EOF**（D8 只写了 `Ctrl-D`）：Windows 没有
   `Ctrl-D` 习惯，`cmd.exe` 用 `Ctrl-Z` 表示输入结束。不新增选项。
5. **粘贴进来的换行/制表/控制符按空格插入**：单行编辑器没有别的落点，
   逐行提交又会把一次粘贴拆成多条语句。
6. **Windows 的括号粘贴靠「键流里出现字面 `ESC[200~`」检测**，与 POSIX
   共用同一个匹配器；终端不发标记时退化成逐行提交，正是 D4 写明的最坏
   情况。**「粘贴不提交」没有自动化覆盖**（平台层），只有代码走查。
7. **真终端人工验证未做**：本会话只有管道环境（`isatty` 恒假），
   `conhost` / Windows Terminal / xterm 上都没有跑过。替代证据是 96 项
   单测固定的重绘协议与 45 条黑盒断言守住的降级路径。该项留在验收清单
   未勾，已记入状态快照的未完成事项。
8. **`src/lineedit.c` 1228 行，踩到 ADR-0104 §5 的 1200 行复审触发线**：
   决定暂不拆成 `lineedit_win.c`/`lineedit_posix.c`——平台层已集中在文件
   末尾两个互斥的 `#if` 分支里，拆开会让两套实现不再能上下对照，且改动
   跨平台代码时要在两个文件里找对应位置。触发条件保留，下次改平台层时
   再评估（若加第三套终端则必须拆）。
9. **`docs/guide-user-manual.md` 未改**：那份手册只讲 `tatum` 的选项，
   没有 `tatum-dbg` 的章节（交互前端在 `reference/tatum-dbg.md`）。本卡
   也没给 `tatum` 加任何东西，所以没有可写的位置。

---

## 手工验证清单（真终端，待回执）

两条未勾的验收（TC-142 的「真终端配色」与 TC-143 的「真终端行编辑」）都在
这里一次跑完。**本会话只有管道环境（`isatty` 恒假），所以下面每一条都
未经机器验证**；跑完把「实际现象」逐条回执即可勾掉。

二进制：Debug 树 `temp/build137-dbg/bin/Debug/tatum{,-dbg}.exe`；Release 树
`temp/build137-rel/bin/Release/`（仓库标准布局是 `build/bin/<Config>/`，
换树后路径同理）。

### A. Windows Terminal / conhost（在 Windows 的 shell 里直接跑，别走管道）

1. **边敲边变色**（本卡主功能）
   ```text
   tatum-dbg
   a
   mov ax, 0x1234          ← 打到最后一个字符也**别按回车**
   ```
   期望：`mov` 加粗、`ax` 青色（`36`）、`0x1234` 品红（`35`），
   **在敲的过程中就变色**（不是回车之后）。若只在回车后变色，说明走了
   `fgets` 降级路径——先查 `--color=never`/`NO_COLOR`/是否真的在终端里。
2. **行编辑**：`←`/`→`/`Home`/`End`、行中退格、`Del`、`Ctrl-U`/`Ctrl-K`/
   `Ctrl-W`/`Ctrl-L`。期望：光标与文本一致、删除落在整字上、
   `Ctrl-L` 清屏后重绘当前行且内容不丢。
3. **宽字符对齐**：输入 `; 中文注释测试 abc`。期望：光标紧跟最后一个字符，
   不左右漂；把光标移到汉字之间按 `Del`，删掉的是**整个汉字**而不是半个。
4. **折行**：粘一段超过一屏宽的注释（或把窗口拉窄再打长行）。
   期望：折行处不错位，`↑` 之后重绘仍对齐；从第二段起没有颜色（已知取舍）。
5. **历史**：回车提交 3 条不同语句，`↑` 逐条翻、`↓` 回到刚才打的草稿；
   命令态与 `A` 模式的历史互相独立。
6. **括号粘贴**：复制 3 行汇编，粘贴进 `A` 模式。期望：**不逐行提交**，
   换行变成空格（单行编辑器的取舍）。若逐行提交了，说明终端没发
   `ESC[200~` 标记——记下终端名与版本，这是 ADR-0104 D4 写明的最坏情况。
7. **`Ctrl-C` / `Ctrl-D`**：`Ctrl-C` 丢弃当前行并给新提示符（进程不退出）；
   空行 `Ctrl-D`（Windows 也接受 `Ctrl-Z`）结束会话。
8. **退出后回显**：`q` 或 `Ctrl-D` 退出后，在当前 shell 里敲字。
   期望：**正常回显**。若没回显，敲 `reset` 恢复，并记下是哪条退出路径。
9. **关闭颜色即退回行模式**：`tatum-dbg --color=never`。
   期望：有提示符但**没有行编辑**（方向键会打出 `^[[D` 这类字面序列）、
   输出里没有任何 `ESC`。这是 D1 的刻意设计，不是 bug。
10. **配色本体**：`tatum-dbg --show-colors` 打印 17 个角色；把它存成
    `tatum-theme.jsonc` 再 `--theme tatum-theme.jsonc` 重进，颜色应一致。

### B. `tatum` 批处理（同一个终端）

11. `tatum --disasm --disasm-bits 64 --base 0x1000 some.bin | more`
    期望：地址灰、字节默认无色、助记符/寄存器/立即数按角色。
12. `tatum --color=never --disasm ... | cat -v` 期望：无 `^[` 出现。
13. 故意写坏一行：`echo 'mov ax,' > bad.asm; tatum bad.asm`
    期望：`error[AS0xx]` 的 `error` 与码上色，消息正文不出格。

### C. 老 conhost 上的降级（可选，有环境才做）

14. 在**关闭 VT** 的老 conhost 里跑 `tatum bad.asm --color=always`。
    期望：一条 `warning[CL024]`（`tatum-dbg` 是 `warning[DB010]`），
    随后是纯文本输出、退出码不变。

### D. POSIX xterm / Linux 终端

15. 重复 A 的 1–8 与 B 的 11–13。额外确认 `↑` 与 `Ctrl-C` 在
    常见 shell 习惯下不打架（`ISIG` 已关，`^C` 由程序自己打）。

### 回执格式

按编号给「通过 / 不通过 + 现象 + 终端名与版本」，我据此勾掉卡里的两条
验收并更新 `docs/development-status.md` 的未完成事项；不通过的条目按
现象定位（`fgets` 降级误判、宽度表缺段、VT 未启用、终端不发粘贴标记）。

### 回执记录

**2026-11-27（Windows Terminal，用户实测）**

| 清单项 | 结论 | 依据 |
| --- | --- | --- |
| 1 边敲边变色 | 通过 | 用户回执「正常变色了」；但 `mov eax` 的 `mov` 当时看不出色，定位为 `mnemonic` 默认值 `1`（只加粗），TC-144 改 `1;94` 后「工作正常」 |
| 2 行编辑 | 部分通过 | Tab 只前进一格是个真问题，TC-144 改为「推进到下一个制表位」+ 主题文件 `"tab"` 键；其余按键未见逐条回执 |
| 3–8（宽字符 / 折行 / 历史 / 粘贴 / Ctrl-C·D / 退出回显） | 未逐条回执 | 用户只给了总体「工作正常」，没有按编号给现象 |
| 9 `--color=never` 退回行模式 | 未回执 | — |
| 10 `--show-colors` 与主题覆盖 | 通过（间接） | TC-144 验证时用过 `--theme` 与 `--show-colors` |
| 11–13 `tatum` 批处理配色 | 未回执 | — |
| 14 老 conhost 的 `CL024`/`DB010` 降级 | 未跑 | 无环境 |
| 15 POSIX xterm | 未跑 | 无环境 |

结论：**主路径（Windows Terminal 上的实时高亮 + 行编辑）确认可用**，
这是本卡最核心的一条；证据级细项与跨终端覆盖仍为空，已记入
`docs/development-status.md` 未完成事项，不作为本卡未完成项。
