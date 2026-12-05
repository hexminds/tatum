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
- [x] Linux 真终端人工验证（2026-12-05 用户回执「显示正常」）：宽字符
      `Del` 删整字、多行粘贴不提交、退出后 shell 回显三项均已回执
- [ ] conhost 第二终端同序列与清单 4/9/10/11–13 未逐项回执
      （见下文「回执记录」）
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

## 手工验证清单（真终端，逐条可回填）

> 卡已 `Completed`，但证据级细项与跨终端覆盖仍缺。本会话是管道环境
> （`isatty` 恒假），下列每项都**未经机器验证**。按编号把「状态」从
> 待回执改成通过，并在最后一列填「实际现象 + 终端名与版本」即可。
> 2026-11-27 已有回执见下一节，不重复填。

**二进制**：`build/bin/Debug/tatum-dbg.exe` /
`build/bin/Release/tatum-dbg.exe`（均已构建，含 TC-144 的 Tab 制表位与
`mnemonic` 默认色修订，以及 dbg 帮助里的注释提示）。旧树
`temp/build137-*` 仍在，但以标准布局为准。

**两个先决条件**（否则会得到假阴性）：

- tatum 方言里 `;` 是**同行语句分隔符**、不是行注释；第 3 项必须输入
  `// 中文注释测试 abc`。`tatum-dbg` 没有 `--syntax` 选项（实测 DB007）。
- 必须在真终端里跑：不是管道、`--color=never` 未开、`NO_COLOR` 未设。
  否则走 `fgets` 降级，看不到实时高亮（这是设计，不是 bug）。

### A. Windows Terminal / conhost（1–10）

| # | 操作 | 期望 | 状态 | 实际现象 / 终端名与版本（待填） |
| --- | --- | --- | --- | --- |
| 1 | `tatum-dbg` → `a` → 输入 `mov ax, 0x1234`，**最后一个字符后别按回车** | 打字过程中 `mov` 加粗、`ax` 青、`0x1234` 品红；只在回车后变色说明走了降级 | 有颜色（2026-11-28 回执）；加粗观感待确认 | Windows pwsh：`mov` 呈蓝色、看不出加粗。默认 `mnemonic=1;94`，`94` 就是亮蓝、蓝色符合当前设计；`1` 序列确实发出，字重是否明显取决于终端/字体。非回归 |
| 2 | `←`/`→`/`Home`/`End`、行中退格、`Del`、`Ctrl-U/K/W/L` | 光标与文本一致、删除落在整字上、`Ctrl-L` 清屏后当前行不丢 | 通过（2026-11-28 回执） | 逐项操作后光标与文本一致、删除落点正确、`Ctrl-L` 后当前行保留；沿用 Windows pwsh，版本未提供 |
| 3 | 输入 `// 中文注释测试 abc`，把光标移到汉字之间按 `Del` | 光标不漂；`Del` 删掉**整个汉字**而非半个 | 通过（2026-11-28 回执） | 汉字间按 `Del` 删除整个汉字、光标不漂；沿用 Windows pwsh，版本未提供 |
| 4 | 粘一段超屏宽注释，或拉窄窗口打长行；再按 `↑` | 折行不错位、重绘仍对齐；第二段起无颜色（已知取舍） | 已修复并通过（TC-150） | 初次回执出现 3 行重复；TC-150 修复后按同一序列复测：**通过，无残影**（Windows pwsh，版本未提供；见下方回执） |
| 5 | 回车提交 3 条语句，`↑` 逐条翻、`↓` 回到草稿 | 命令态与 `A` 模式历史各自独立 | 通过（2026-11-28 回执） | 3 条语句提交后 `↑`/`↓` 正常翻历史，命令态与 `A` 模式历史独立 |
| 6 | 复制 3 行汇编粘进 `A` 模式 | **不逐行提交**，换行变空格；若逐行提交，记下终端名与版本（未发 `ESC[200~`） | **不通过（BUG-028，平台限制）** | Windows pwsh 下复制 3 行粘贴：逐行提交，停在第 3 行、前两行已提交。`ReadConsoleInputW` 收到的是逐字符 `KEY_EVENT`，终端未发 `ESC[200~`/`ESC[201~`，`g_paste` 恒假 |
| 7 | `Ctrl-C`；空行 `Ctrl-D`（Windows 可用 `Ctrl-Z`） | `Ctrl-C` 只丢当前行、进程不退出；空行结束会话 | 通过（2026-11-28 回执） | `Ctrl-C` 只清当前行、会话继续；空行 `Ctrl-Z` 正常结束 |
| 8 | `q` 或 `Ctrl-D` 退出后，在当前 shell 里敲字 | **正常回显**；若无回显，敲 `reset` 并记下是哪条退出路径 | 通过（2026-11-28 回执） | `q` 退出后 shell 敲字正常回显，终端状态已恢复 |
| 9 | `tatum-dbg --color=never` | 有提示符但**无本程序行编辑**，输出无任何 `ESC`；Windows cooked 模式下 `↑`/`↓` 可由 conhost 翻历史，POSIX 下方向键按原文交给应用 | 已澄清（平台差异） | 用户确认确实带 `--color=never`；`color_out=false → raw=false → fgets` 无误。`↑` 的历史来自 conhost（Windows Terminal 下为 OpenConsole）为 cooked 输入提供的行编辑/DOSKEY，不是本程序历史；清单原期望按 POSIX 口径写错，已改 `docs/reference/tatum-dbg.md` §9 |
| 10 | `tatum-dbg --show-colors > tatum-theme.jsonc` → `tatum-dbg --theme tatum-theme.jsonc` | 17 个角色；主题覆盖前后颜色一致 | 清单命令勘误 | 用户用 `--show-colors \| tatum-dbg --theme -`，报不认。`--theme` 只接受文件路径、不支持 `-`（`theme_load_file` 按文件名打开）；已把第 10 项操作改为先重定向到文件 |

### B. `tatum` 批处理（同一终端，11–13）

| # | 操作 | 期望 | 状态 | 实际现象 / 终端名与版本（待填） |
| --- | --- | --- | --- | --- |
| 11 | `tatum --disasm --disasm-bits 64 --base 0x1000 some.bin`（如需分页加 `--color=always`；单纯 `\| more` 在 auto 下会关色） | 地址灰、字节默认色、助记符/寄存器/立即数按角色 | 通过（2026-11-28 回执） | 按角色着色正确；`temp\sample.bin` = `b8 01 00 00 00 c3` |
| 12 | `tatum --color=never --disasm ... \| cat -v` | 无 `^[` | 通过（2026-11-28 回执） | `cat -v` 下无任何 `^[`（ESC），输出纯文本 |
| 13 | `echo 'mov ax,' > bad.asm; tatum bad.asm` | `error[AS0xx]` 的 `error` 与码上色，消息正文不出格 | 通过（2026-11-28 回执） | `error[AS024]` 的 `error`/码按角色着色，消息正文格式正确 |

### C/D. 老 conhost 与 POSIX xterm（14–15，有环境才做）

| # | 操作 | 期望 | 状态 | 实际现象 / 终端名与版本（待填） |
| --- | --- | --- | --- | --- |
| 14 | 老 conhost（VT 启用失败时）跑 `tatum bad.asm --color=always` | **只有 VT 启用失败**才出一条 `warning[CL024]`（`tatum-dbg` 为 `warning[DB010]`）后转纯文本；VT 启用成功则按角色着色、无 warning；两种分支退出码均不变 | 两分支均已覆盖 | **VT 可用**（用户真终端）：`error` 红、`AS024` 灰、无 warning；版本未提供。**VT 失败**（确定性探针）：把 stdout 换成只读 `CONOUT$`（`GetConsoleMode` 成功、`SetConsoleMode` 失败），`tatum --color=always` 得 `warning[CL024]` + 纯文本 `error[AS024]`、rc=1；`tatum-dbg --color=always` 得 `warning[DB010]`、rc=0。探针源码只留在 `temp/`，未入库 |
| 15 | xterm / Linux 终端重复 1–8 与 11–13 | 同 A/B；另确认 `↑` 与 `Ctrl-C` 在常见 shell 习惯下不打架（`ISIG` 已关） | 通过（2026-12-05） | 用户回执「AB 都工作正常」：主路径 6 项 + 清单 4/9/10/11–13 全部正常；终端名/版本未提供，不冒称 xterm。清单 14 的 `auto`/`DB010`/`CL024` 真终端分支无环境，保持未实测 |

### 2026-11-28 回执（Windows pwsh，逐条）

| # | 结论 | 现象 / 定位 |
| --- | --- | --- |
| 1 | 有颜色、加粗观感不符 | `mov` 蓝色、看不出加粗；默认 `mnemonic=1;94` 的 `94` 即亮蓝，属当前设计，不是 TC-144 回归。若想要更醒目的角色色，改主题文件即可，不另开卡 |
| 2 | 通过 | ←/→/Home/End、行中退格、Del、Ctrl-U/K/W/L 均符合预期；Ctrl-L 清屏后当前行保留 |
| 3 | 通过 | `// 中文注释测试 abc` 汉字间 Del 删整字、光标不漂 |
| 5 | 通过 | 3 条语句提交后 ↑/↓ 正常翻历史；命令态与 A 模式历史独立 |
| 7 | 通过 | Ctrl-C 只丢当前行、进程不退出；空行 Ctrl-Z 正常结束会话 |
| 8 | 通过 | q 退出后 shell 敲字正常回显，无终端残留 |
| 11 | 通过 | --disasm 的地址/字节/助记符/寄存器/立即数按角色着色 |
| 12 | 通过 | --color=never + cat -v 下无 `^[` |
| 13 | 通过 | `error[AS024]` 的 error 与码着色，消息正文格式正确 |
| 4 | 修复后复测通过（TC-150） | 同一序列（拉窄窗口 → 超长行 → `Ctrl-U` → 短行）回执「通过，无残影」；沿用 Windows pwsh 环境，版本未提供 |
| 6 | 不通过 → BUG-028 | 复制 3 行逐行提交；Windows `ReadConsoleInputW` 收不到括号粘贴标记，`g_paste` 恒假 |
| 9 | 已澄清：平台差异，不改代码 | 确实带 `--color=never`；`↑`/`↓` 历史由 conhost cooked 模式提供，非 raw 路径。清单与参考手册口径已修正 |
| 10 | 清单勘误 | `--theme` 不支持 `-`；第 10 项操作已改为先重定向到文件 |

### 2026-12-05 回执（Linux 真终端 + 老 conhost 第二终端）

| 范围 | 结论 | 现象与边界 |
| --- | --- | --- |
| A. Linux 真终端清单 4/9/10/11–13 | 通过 | 用户回执「AB 都工作正常」：折行重绘无残影；`--color=never` 无 `ESC`；`--show-colors` → 文件 → `--theme` 的 17 个角色覆盖前后一致；`tatum` 反汇编着色、`--color=never \| cat -v` 无 `^[`、`error[AS024]` 着色均正常。第 11–13 项用 `tatum` 而非 `tatum-dbg`（后者不接受 `--disasm`，报 `DB007` 属预期）。终端名/版本未提供，不冒称 xterm |
| B. 老 conhost 第二终端同 6 项主路径序列 | 通过 | 用户回执「AB 都工作正常」：着色、行编辑、中文 `Del`、3 行粘贴排队、`↑`/`↓` 历史、`Ctrl-C`/退出恢复均正常。终端版本未提供 |
| C. `auto` 降级 / `DB010` / `CL024` 真终端分支 | 未实测 | 用户回执「C 没有测试环境」；沿用确定性探针（只读 `CONOUT$` 使 `SetConsoleMode` 失败）已覆盖 `CL024`/`DB010` 的字节证据，不宣称真终端回执 |

### 已有回执（2026-11-27，Windows Terminal）

| 清单项 | 结论 | 依据 |
| --- | --- | --- |
| 1 边敲边变色 | 通过 | 用户回执「正常变色了」；`mov eax` 的 `mov` 当时看不出色，定位为 `mnemonic` 默认 `1`（只加粗），TC-144 改 `1;94` 后「工作正常」 |
| 2 行编辑 | 部分通过 | Tab 只前进一格是真问题，TC-144 改为制表位推进 + 主题 `"tab"` 键；其余按键未见逐条回执 |
| 3–8 | 未逐条回执 | 用户只给总体「工作正常」，没有按编号给现象 |
| 9 `--color=never` | 未回执 | — |
| 10 `--show-colors` / 主题覆盖 | 通过（间接） | TC-144 验证时用过 |
| 11–13 `tatum` 批处理 | 未回执 | — |
| 14 老 conhost 降级 | 未跑 | 无环境 |
| 15 POSIX xterm | 通过（2026-12-05） | 主路径 6 项 + 清单 4/9/10/11–13 均正常；终端名/版本未提供 |

**结论**：主路径（Windows pwsh 上的实时高亮 + 行编辑）已确认可用；
2026-11-28 回执定位出两个真问题（BUG-027 折行重绘残留、BUG-028 Windows
粘贴逐行提交）与一处清单命令错误（`--theme -` 不支持），另有一条待澄清
（第 9 项）。Linux 真终端清单 1–13 与老 conhost 第二终端同序列已于 2026-12-05
回执正常；`auto`/`DB010`/`CL024` 真终端分支因无环境仍未实测
（确定性探针结论保留）。均已记入
`docs/development-status.md` 未完成事项，不作为卡未完成项。

### 回填规则

按编号给「通过 / 不通过 + 现象 + 终端名与版本」。回填后把上面表格的状态
改成实测结论，并同步 `docs/development-status.md` 的「实时高亮的跨终端覆盖」未完成项；
不通过的按现象定位（`fgets` 降级误判、宽度表缺段、VT 未启用、
终端不发粘贴标记），另开 BUG 卡，不在本卡里改行为。
