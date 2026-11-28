---
title: tatum-dbg 的 raw-mode 行编辑器与实时语法高亮
adr_id: ADR-0104
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-28
source_of_truth: false
---

# ADR-0104 tatum-dbg 的 raw-mode 行编辑器与实时语法高亮

- **状态**：Accepted（2026-11-27，用户确认四项范围：Windows + POSIX、
  完整行编辑、命令态与 A 模式都高亮、先落 ADR-0103 再做本卡）
- **日期**：2026-11-27
- **影响范围**：`src/lineedit.{c,h}`（新增）；`src/dbg.c`、
  `src/CMakeLists.txt`；新增 C 单测 `tests/unit/test_lineedit.c`；
  `tests/unit_tests_dbg.py`、`tests/test-cases.cmake`；
  `docs/reference/tatum-dbg.md`、`docs/guide-user-manual.md` 第 2 章、
  `docs/09-operations.md` §3、`README.md`；状态与编年
- **相关**：ADR-0103（配色与角色表，本卡复用其 `theme_text` 分类器；
  本卡**取代 ADR-0103 D7「不做实时输入高亮」**）、ADR-0052 D1/D6
  （独立二进制、提示符只在 TTY 出现）、INV-05（零第三方运行时依赖）、
  `docs/08-security-privacy.md` §5（T-07 终端注入）、
  任务卡 `.ai/task-cards/TC-143-dbg-live-highlight.md`

## 1. 背景与问题

ADR-0103 只给「程序自己打印的东西」上色：提示符、命令表、`A` 模式回显、
转储、反汇编与诊断。用户在 `A` 模式下逐行敲汇编语句时，**正在输入的那半行**
没有颜色——终端的行规程（line discipline）负责 echo，程序在回车之前拿不到
任何字节，所以程序没有机会在未提交的文本上插入 SGR。

用户明确要求「边敲边变色」。唯一可行路径是关掉行规程的 `ICANON`/`ECHO`
（Windows 上是关 `ENABLE_LINE_INPUT`/`ENABLE_ECHO_INPUT`），由程序逐字符读取、
自己维护光标与显示，重新打印整行。这等价于在项目内实现一个行编辑器。

## 2. 决策

### D1 范围：只 `tatum-dbg`，两个平台，两条输入路径

- 只改交互式前端。`tatum` 批处理没有交互输入，不涉及本卡。
- Windows 与 POSIX 都做：Windows 走 `ReadConsoleInputW` 的 `KEY_EVENT`，
  POSIX 走 `termios` raw + `read(2)` 解析转义序列。
- 需要实时高亮的行：命令态输入行、`A` 模式的汇编源码行、`O`/`B`/`W`
  的参数行（与命令态同一条读取路径）。
- **降级必须无损**：`stdin` 不是终端、`stdout` 不是终端、`--color=never`、
  颜色判定关闭、raw mode 启用失败——任一条件成立就整条退回现有
  `fgets()` 行模式，输出与今天逐字节相同。实时高亮是**显示的增强**，
  不是输入契约的改变：管道路径永远不出现 `ESC`，也不出现任何重绘序列。

### D2 键模型：平台层只产出「键事件」，编辑器核心不碰终端

平台层把输入归一成 `LeKey`：

```c
typedef enum {
    LE_KEY_NONE = 0, LE_KEY_CHAR,      /* codepoint 为 UTF-32 码点 */
    LE_KEY_ENTER, LE_KEY_TAB, LE_KEY_BACKSPACE, LE_KEY_DELETE,
    LE_KEY_LEFT, LE_KEY_RIGHT, LE_KEY_HOME, LE_KEY_END,
    LE_KEY_UP, LE_KEY_DOWN,            /* 历史 */
    LE_KEY_CTRL_A, LE_KEY_CTRL_B, LE_KEY_CTRL_D, LE_KEY_CTRL_E,
    LE_KEY_CTRL_K, LE_KEY_CTRL_L, LE_KEY_CTRL_U, LE_KEY_CTRL_W,
    LE_KEY_CTRL_C, LE_KEY_EOF, LE_KEY_UNKNOWN
} LeKeyKind;
```

- Windows：`ReadConsoleInputW` 读 `KEY_EVENT`，用 `UnicodeChar` 取码点；
  `wVirtualKeyCode` 判方向键/Home/End/Delete；`dwControlKeyState` 判 Ctrl
  组合。**不用 `_getch()`**：它拿不到 IME 组字结果，也不区分 Ctrl 组合。
- POSIX：`cfmakeraw` 等价设置（关 `ICANON`/`ECHO`/`ISIG`/`IXON`，
  `VMIN=1`、`VTIME=0`），自己解析 `ESC [ C` 一类序列；`ISIG` 关闭后
  Ctrl-C 必须自己映射成 `LE_KEY_CTRL_C`，由上层决定「丢弃当前行」。
- 编辑器核心（`le_apply`）只接受 `LeKey`，不 `#include` 任何平台头；
  `windows.h` 与 `termios.h` 只出现在 `lineedit.c` 的实现分支里，
  不进任何 `.h`（沿用 ADR-0103 的同一约束）。

### D3 重绘：整行擦除 + 重打，不追踪增量

每次键事件后整行重绘，不做「只改一个字符」的增量优化：

1. 光标回到本次渲染的起点：单行用 `\r`；多行用 `ESC[<n>A` 回到首行。
2. 逐行 `ESC[K` 擦到行尾（`ESC[2K` 在部分 conhost 版本上会连光标一起
   闪，用 `ESC[K`）。
3. 重新打印提示符（`prompt` 角色，含 SGR）与高亮后的缓冲区。
4. 用 `ESC[<n>D` 把光标移回逻辑插入点所在列。

列宽计算必须与终端一致：

- SGR 序列零宽（渲染器自己生成，不解析用户输入里的 `ESC`）。
- 缓冲区是 UTF-8；逐码点解码后按显示宽度累加，东亚宽字符（`W`/`F`）
  记 2 列，组合字符记 0 列。
- 终端宽度通过 `GetConsoleScreenBufferInfo`（Windows）或
  `ioctl(TIOCGWINSZ)`（POSIX）取得；取不到时按 80 列保守处理。
- 换行折行由我们按宽度自己算，不依赖终端软换行——否则多行重绘的
  行数无法确定。

### D4 UTF-8、宽字符、IME 与括号粘贴

用户选了「完整」档，四项都要：

- **UTF-8**：缓冲区始终是合法 UTF-8；`LE_KEY_CHAR` 是码点，写回时按
  UTF-8 编码。删除与左移按**码点边界**移动，不按字节，避免把多字节
  字符劈成两半。
- **宽字符**：内置一张 East Asian Wide/Fullwidth 码点区间表（约 40 段，
  覆盖 CJK、假名、谚文、全角标点、emoji 主要区段），用于列宽与折行。
  不引 ICU、不调 `wcwidth`（Windows 上没有，且各平台表不一致）。
- **IME**：Windows 上用 `ReadConsoleInputW` 天然拿到组字完成的字符；
  组字过程中的候选窗由 conhost 负责，我们不干预。POSIX 无 IME 协议，
  按 UTF-8 字节流处理。
- **括号粘贴**：开启 `ESC[?2004h`，收到 `ESC[200~` 后进入粘贴态，
  粘贴内容中的 `\n`/`\r` 一律当普通字符插入而不是「提交」；收到
  `ESC[201~` 退出粘贴态。退出时若启用开关失败（老终端），只是没有
  括号标记，按普通字符逐字插入——最坏情况是多行粘贴会逐行提交，
  与今天 `fgets` 的行为一致，不倒退。

### D5 历史：本次会话内的命令环形缓冲

- `↑`/`↓` 在**命令态**与 **`A` 模式**各自独立的历史里上下翻，
  上限 100 条，空行不入史，重复行合并（与 DOS DEBUG 的体感一致）。
- 历史只在内存里，不落盘：写文件会把用户敲过的源码路径泄漏到磁盘，
  且与 INV-06 的可定位坐标无关。
- 翻到的是历史项时，编辑位置从行尾开始；再按 `↓` 越过末项回到
  「本次新输入」的草稿（草稿在翻历史前保存）。

### D6 可测性：把编辑器核心与终端分开

`tests/unit_tests_dbg.py` 全部以管道驱动，没有 TTY，也造不出按键事件，
所以**不能**只靠黑盒测试。因此：

- `lineedit.h` 暴露纯核心：`le_init` / `le_apply` / `le_render`。
  `le_render` 把「重绘所需的完整字节流」写进 `SBuf`，含 SGR 与光标序列。
- 平台层只负责「读一个键」与「写一段字节」。C 单测 `test_lineedit`
  用合成键事件驱动 `le_apply` + `le_render`，断言缓冲区、光标位置与
  渲染字节流（含宽字符折行、历史翻页、Ctrl-K/U/W 的边界）。
- 黑盒侧（`unit_tests_dbg.py`）只断言两件事：管道模式下**没有**任何
  `ESC`（降级正确）、`--color=always` 时 `A` 模式提交后的回显有确切
  SGR（复用 TC-142 的开关）。

### D7 与 ADR-0103 的关系：复用分类器，不复制角色表

- 实时高亮调用的就是 ADR-0103 的 `theme_text(out, theme, enabled,
  TATUM_TEXT_SOURCE, line)`，角色表、默认值、主题文件、`--color`/
  `--theme`/`--no-theme`/`--show-colors` 全部沿用，本卡**不新增**任何
  配置键或 CLI 选项。
- 因此 ADR-0103 必须先落地：`theme.c` 里的分类器是本卡的唯一着色入口。
- 本卡取代 ADR-0103 D7 的结论（原为「不做实时输入高亮」），
  D7 保留原文并加指向本 ADR 的指针。

### D8 失败与退出语义

- raw mode 启用失败、读键失败、终端宽度取不到：**不报错**，静默退回
  行模式或按 80 列处理。用户不需要知道终端的实现细节。
- 不新增诊断码：`DB001`（行超长）在 raw 路径下改为「输入缓冲满时拒绝
  再插入并响一声」之外，仍在提交时按同一码上报；`DB007`/`DB008` 不变。
- `Ctrl-C`：丢弃当前行、打印 `^C` 并给新提示符，**不退出进程**（与
  交互式外壳的习惯一致）；`Ctrl-D` 在空行时结束会话（等同 EOF）。
- 退出时必须恢复终端原状态（`atexit` 或显式 `le_restore`）：raw mode
  没恢复会让用户的下一个 shell 没有回显，这是本卡最严重的失败模式，
  因此恢复路径要覆盖正常退出、`Ctrl-D`、读错误三条。

## 3. 备选方案与否决理由

- **只做命令态、不做 A 模式**（用户否决）：`A` 模式是主要输入面，
  不做等于没做。
- **用 `_getch()`/`conio.h` 简化 Windows 输入**：拿不到 IME 结果与
  Ctrl 组合状态，且 `conio` 与 VT 输出混用时方向键会退化成两个字符。
- **只做 Windows、POSIX 保持行模式**（用户否决，选了双平台）。
- **每次按键重打整屏**：滚动历史会丢，且长会话下闪烁明显。
- **自己维护「屏幕上已有内容」的增量模型**：要跟踪每个字符的列宽与
  换行，状态机复杂度远高于整行重绘，收益只是少写几十字节。
- **引 readline / linenoise / ncurses**：违反 INV-05；linenoise 只有
  单行 ASCII 能力，也解决不了宽字符与 IME。
- **把实时高亮做进 `tatum` 批处理**：批处理没有交互输入，无对象。
- **落盘历史 / 支持多行编辑**：超出交互式汇编前端的定位（ADR-0052）。

## 4. 后果

- `tatum-dbg` 在 TTY 下的输入体验接近现代 shell：方向键、Home/End、
  Ctrl-A/E/K/U/W、`↑` 历史、边敲边变色。
- 管道与重定向路径零变化：既有 489 行黑盒用例全部仍以管道运行，
  默认不进入 raw 路径。
- 引入约 700 行新的平台相关代码，其中 Windows 与 POSIX 各一套输入层；
  CI 只覆盖纯核心与管道降级，真实终端行为靠人工验证（与 ADR-0103
  的证据级验证同口径）。
- 终端状态恢复成为新的失败模式，必须显式覆盖三条退出路径。

## 5. 复审触发条件

- 需要多行编辑 / 语法补全 / vi 键位：本卡的「单行 + 整行重绘」模型
  不再够用，另立卡。
- 需要 Windows 之外的 IME 语义（POSIX 侧组字协议）：需要新的终端能力
  探测，另立卡。
- `src/lineedit.c` 超过 1200 行，或平台分支出现第三套：考虑把平台层
  拆成 `lineedit_win.c` / `lineedit_posix.c`。

## 6. 依据

- 终端行规程与 echo 的语义：POSIX `termios(3)`；Windows
  `SetConsoleMode` / `ReadConsoleInputW` 文档。
- 括号粘贴：`ESC[?2004h` / `ESC[200~` / `ESC[201~`（xterm 控制序列，
  Windows Terminal 与 conhost 均支持）。
- 宽字符列宽：Unicode EastAsianWidth 属性（`W`/`F` 记 2 列）。
- 项目内约束：INV-05、ADR-0052 D1/D6、ADR-0103 D3/D6、T-07。

## 7. 实施结论（2026-11-27）

按本 ADR 落地 `src/lineedit.{c,h}`（核心 + 两个平台分支 + 宽度表 + ESC
匹配器，约 1000 行）、`tests/unit/test_lineedit.c`（96 项）与 `dbg.c`
的接线。四处偏离，都不是语义收缩：

1. **`le_render` 写 `FILE*` 而不是 `SBuf`**（D6 原文要求写 `SBuf`）。
   理由：唯一的着色入口 `theme_text()` 是 `FILE*` 接口（ADR-0103 D5 的
   决定）；改成 `SBuf` 要么在 `lineedit.c` 里复制一遍 SGR 发射逻辑，
   要么改 `theme.c`——后者不在本卡白名单里。`FILE*` 还有个实际好处：
   重绘本来就要立即 `fflush` 才能看到效果。单测改用 `tmpfile()` 读回，
   断言的字节流与真实终端一致。
2. **光标回位用「`\r` + `ESC[<n>C`」**，不是 D3 第 4 条的
   「`ESC[<n>D` 从行尾左移」。从第 0 列右移是幂等的：无论上一次渲染
   结束时光标停在哪，结果都是同一个位置；左移则要求「行尾列」算得准，
   而满行时终端处于待折行状态，那个值并不可靠。
3. **折行后的续段按纯文本渲染**（不重新分类）。`theme_text()` 是无状态
   单行分类器，对续段重新调用会把长注释的尾巴染成代码色、把字符串的
   尾巴染成标签；保持纯文本比染错更可接受。代价是超过一屏宽的源码行
   从第二段起没有颜色。
4. **Windows 上 `Ctrl-Z` 也当 EOF**（D8 只写了 `Ctrl-D`）：Windows 没有
   `Ctrl-D` 习惯，`cmd.exe` 用 `Ctrl-Z` 表示输入结束。不新增选项，
   POSIX 侧仍是 `Ctrl-D`。

另外两处实现选择（未偏离，但 D4 没写细）：

- 粘贴进来的换行/制表/控制符一律**按空格插入**：单行编辑器里没有别的
  落点，逐行提交又会把一次粘贴拆成多条语句。
  **（2026-11-28 修订）**：其中「换行」一条已被 ADR-0109 取代——粘贴内的
  换行改为行边界，按行排队、逐行提交；制表与控制符仍落空格。原文保留
  以存历史，实施以 ADR-0109 为准。
- Windows 的括号粘贴标记靠「键流里出现字面 `ESC[200~`」检测，与 POSIX
  共用同一个匹配器。终端不发标记时（老 conhost）退化成逐行提交，
  正是 D4 写明的最坏情况。

**§5 的复审触发条件已被踩到一条**：`src/lineedit.c` 落地 1228 行，
超过 1200 行的阈值。决定**暂不拆**——平台层已经集中在文件末尾两个互斥的
`#if` 分支里（Windows 约 250 行、POSIX 约 220 行），拆成两个文件会给
`tatum_core` 增加两个翻译单元、且两套实现不再能上下对照；拆分的收益是
可读性，代价是跨平台改动要在两个文件里找对应位置。触发条件保留，等下次
改平台层时再评估（届时若还要加第三套终端，则必须拆）。

**验证**：`test_lineedit` 96 项固定重绘协议与编辑语义；`unit_tests_dbg.py`
45 条（新增两条：管道下无任何重绘序列、`0x03` 在管道里只是普通字节）；
Debug/Release CTest 各 282/282；`unit_tests.py` 414 不变（本卡不碰
`tatum`）。**真终端（Windows Terminal / conhost / xterm）的人工验证未做**
——本会话只有管道环境，这一项留在任务卡的验收清单里未勾。
