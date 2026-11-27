---
card_id: TC-147
title: Windows 控制台代码页对齐 UTF-8（修 BUG-026 中文乱码）
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-28
related_adr: []
related_task: []
related_inv: [INV-01, INV-08]
---

# TC-147 Windows 控制台代码页对齐 UTF-8

## 目标

在中文 Windows（控制台代码页 936）的真终端里：

1. `tatum-dbg` 的 raw 行编辑器里**手输**中文不再乱码（`; 中文注释 abc`
   逐字正确显示，宽度按 2 列算）；
2. `tatum-dbg` 里被回显的源码行、`tatum -l` 的清单注解（`; 占 N 字节`）
   以及任何含中文的诊断附注在控制台上显示正确；
3. **写出去的字节一个都不变**：重定向到文件/管道的输出与改动前逐字节相同。

## 依据

- 现象（2026-11-28 用户真终端回执）：「`; 中文注释 abc` 显示乱码」「手动输入
  中文也是乱码」。
- 根因：程序内部一切文本是 UTF-8 字节（`docs/05-high-level-design.md` §7.3
  「源文件按 UTF-8 读写」、清单「UTF-8」），而中文 Windows 控制台代码页
  默认 936（实测 `chcp` = 936、`ACP` = 936）。`中` 的 `E4 B8 AD` 被按 GBK
  解释即乱码。输入侧无问题：raw 模式走 `ReadConsoleInputW`，拿到的是
  UTF-16 码元，与代码页无关；乱码出在**回显的解码**这一侧。
- 既有同形先例：`theme.c` 的 `vt_status()` 同样在启动时改控制台模式
  （`ENABLE_VIRTUAL_TERMINAL_PROCESSING`）以让 ANSI 序列被解释——本次是同一
  类「让控制台按我们的字节约定解释」的环境适配。

## 级别判定

**L1（无 ADR）**。判据：

- **输出的字节不变**：仍是 UTF-8，`tests/` 的 417 条黑盒（stdout 全走管道）
  与全部 Golden 在改动后应逐字节相同——这是本卡的强验收项，不是口头保证。
  `05-high-level-design.md` §7.3 管的是「我们写出去的编码」，它没有变。
- 改的是**控制台的解释方式**，属于进程环境适配，与 `--color` 探测 `isatty`、
  开 VT 同层。
- 仍按黄区流程建卡（用户回执即确认），因为它是**控制台全局状态**，
  必须约定「退出恢复」，这条不写进卡就会被下一轮改坏。

## 设计方案

### 改动点与文件

| 文件 | 改什么 |
| --- | --- |
| `src/console.h`（新建） | 声明 `bool tatum_console_utf8(void)`，头注释写清纪律（只碰真控制台、退出恢复、POSIX 空实现）。 |
| `src/console.c`（新建） | Windows 分支：`stdout`/`stderr`/`stdin` 任一为控制台 → `GetConsoleOutputCP()` 非 65001 时 `SetConsoleOutputCP(CP_UTF8)` 并记下旧值；`stdin` 为控制台 → 同法处理 `GetConsoleCP()`/`SetConsoleCP()`（`fgets` 回退路径要按 UTF-8 收字节）。改动过则 `atexit` 恢复。POSIX 分支：空实现返回 `false`。 |
| `src/CMakeLists.txt` | `tatum_core` 源列表加 `console.c`。 |
| `src/cli.c` | `cli_main` 首行调 `tatum_console_utf8()`（先于任何输出，含 `--help`）。 |
| `src/dbg.c` | `main` 首行调 `tatum_console_utf8()`（先于 `parse_args`，因为它也可能报错）。 |
| `tests/unit/test_console.c`（新建） | 性质断言，见「验证方式」。 |
| `tests/unit/CMakeLists.txt` | foreach 列表加 `test_console`。 |
| `tests/test-cases.cmake` + `docs/test-cases.md` | 注册新用例并重生成（生成物，`--check`）。 |

### 取向

- **只做一次**：静态 `g_done`，重复调用直接返回 `false`（返回值语义是
  「**本次**是否改了代码页」，不是「现在是不是 UTF-8」）。
- **判据只认控制台**：`GetConsoleMode()` 成功即控制台（与 `theme.c`
  `vt_status()` 同一判据），重定向流一律不碰。
- **代码页是控制台的状态，不是流的属性**：三个标准流里任一挂在控制台上，
  切换就作用在同一个控制台上，所以 stdout 重定向、stderr 仍在控制台时
  也能被覆盖。
- **退出恢复**：`atexit(console_restore)`，在 `le_restore`（raw 模式还原）
  之后执行（LIFO），顺序无关但更符合直觉。进程被强杀时不恢复，记入文档。

### 兼容性与影响面

- stdout/stderr 的**字节**零变化 → 既有 Golden、417 条黑盒、往返与对拍全部
  应保持原样；`unit_tests_dbg.py` 的「管道下无 `ESC`」不受影响。
- 控制台侧唯一变化：中文从乱码变正常；纯 ASCII 输出在 65001 下与 936 下
  渲染一致，无回归面。
- 不新增诊断码、不加 CLI 选项、不动产物格式。
- 顺带覆盖 `tatum -l` 的 `; 占 N 字节`（TC-146 新增的中文注解）在 936 控制台
  上的同类乱码。

### 被否决的方案与理由

1. **`WriteConsoleW` 直写宽字符**：只治 raw 模式的重绘，治不了 `printf`
   走的诊断/清单/帮助，且要把 `le_render` 的 `FILE*` 契约改成回调——
   为半个问题改公共接口，否决。
2. **`_setmode(_fileno(stdout), _O_BINARY)`**：那是换行翻译与「字节流」，
   不能解决 GBK 解码；反而会让 Windows 上的 `\n` 不再补 `\r`，
   改变既有输出字节，直接违反本卡的强验收项。
3. **让用户自己 `chcp 65001`**：把程序缺陷变成用户配置负担，且
   `tatum-dbg` 的行编辑器在乱码态下宽度也算错，属于必须修的行为。
4. **按控制台代码页把 UTF-8 转成 GBK 再写**：方向反了——仓库约定是 UTF-8，
   转 GBK 会丢字符（emoji、生僻字），并让同一份输入在两种终端上宽度不同。

### 验证方式

- **红阶段**：`tests/unit/test_console.c` 引用不存在的 `console.h`
  → `cmake --build --target test_console` 编译失败（新符号缺失即红）。
- **绿阶段**：性质断言——`GetConsoleOutputCP()` 调用前后要么不变、要么被切成
  `CP_UTF8`（进程是否挂控制台由运行环境决定，不能写死期望值）；第二次调用
  必须返回 `false`（幂等）；POSIX 上恒为 `false`。
- **真终端人工**：`temp/build137-rel/bin/Release/tatum-dbg.exe` 里手输
  `; 中文注释 abc`、粘贴同样一行，逐字正确；退出后 shell 的 `chcp` 仍是 936。
- **零字节变化**：`ctest` 全量（Debug/Release）+ `unit_tests.py` 417 条。

## 允许改动的文件

- `src/console.h`、`src/console.c`（新建）
- `src/CMakeLists.txt`、`src/cli.c`、`src/dbg.c`
- `tests/unit/test_console.c`（新建）、`tests/unit/CMakeLists.txt`
- `tests/test-cases.cmake`、`docs/test-cases.md`（重生成）
- `docs/09-operations.md`、`docs/05-high-level-design.md` §7
- `docs/development-status.md`、`docs/development-log.md`、`docs/07-traceability.md`
- `.ai/bug-log.md`、`.ai/sessions/SESSION-20261128-01.md`

## 验收

- [x] 红阶段：`test_console` 因缺 `console.h` 编译失败（`error C1083`）
- [x] 绿阶段：`test_console` 全绿（3 项性质断言、幂等成立）
- [ ] 真终端：手输与粘贴中文逐字正确，无乱码、宽度 2 列（**待用户回执**）
- [ ] 退出后 `chcp` 仍为 936（代码页已恢复，**待用户回执**）
- [x] 管道/文件重定向输出逐字节不变（`unit_tests.py` 417、全部 Golden）
- [x] Debug CTest **283/283** 全绿；Release 待重建（用户真终端里开着
      `tatum-dbg` 占着 `temp/build137-rel/bin/Release/tatum-dbg.exe`，
      `LNK1104`）→ 退出后补跑
- [x] 七道门禁全绿；文档与状态同步
- [x] `.ai/bug-log.md` 登记 BUG-026（现象/根因/修复/验证/教训）

## 实际改动 / 偏离项

- 实现与方案一致，唯一补充：`console.c` 额外判 `stderr` 是否为控制台
  （方案里只写了本表「任一为控制台」，实现按「三流任一」落地）。
- 真终端验证待用户回执；`chcp` 恢复项由 `atexit` 路径人工核对，无自动化
  覆盖（控制台状态无法在 CTest 里构造）。
