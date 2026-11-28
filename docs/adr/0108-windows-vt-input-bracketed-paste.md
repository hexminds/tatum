---
title: Windows raw 输入改用 VT 字节流以支持括号粘贴
adr_id: ADR-0108
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-28
source_of_truth: false
---

# ADR-0108 Windows raw 输入改用 VT 字节流以支持括号粘贴

- **状态**：Accepted（2026-11-28，用户在草稿审阅后选
  「Accept ADR + Confirm 卡并开工」；实施结论见 §9）
- **日期**：2026-11-28
- **影响范围**：`src/lineedit.c`（Windows 平台输入层、共享字节解析器、
  模式保存/恢复）、`tests/unit/test_lineedit.c`（字节流注入用例）、
  `docs/reference/tatum-dbg.md` §9、`.ai/bug-log.md`（BUG-028）、
  状态与编年
- **相关**：ADR-0104（raw 行编辑器，`ReadConsoleInputW` 是当时的选择）、
  TC-143 / BUG-028、INV-01（规范/实现/测试一致）、INV-05（零第三方依赖）

## 1. 问题

BUG-028：Windows 真终端（Windows Terminal / pwsh）里把 3 行汇编粘进
`tatum-dbg` 的 `A` 模式，三行被逐行提交、前两行已执行。POSIX 侧不受影响。

`le_term_init()` 其实已经向 stdout 写 `ESC[?2004h` 请求括号粘贴，但
Windows 侧用 `ReadConsoleInputW` 读 `KEY_EVENT`，且从未在输入句柄上设置
`ENABLE_VIRTUAL_TERMINAL_INPUT`。粘贴内容以逐字符 `KEY_EVENT` 到达，
换行是普通 `VK_RETURN`，`g_paste` 恒假，于是每行立刻触发 `LE_KEY_ENTER`。

这不是匹配器写错：`ESC_TABLE` 里已有 `[200~` / `[201~`，POSIX 分支按
字节流收到它们；Windows 平台层根本没有那条字节流。

## 2. 证据（调研，未改代码）

1. `src/lineedit.c`：`le_term_init()` 只改 `LINE_INPUT | ECHO_INPUT |
   PROCESSED_INPUT`，没有 `ENABLE_VIRTUAL_TERMINAL_INPUT`；
   `le_read_key()` 的 Windows 分支只读 `INPUT_RECORD`，对 `ch == 0x1B`
   才尝试 `esc_feed()`。
2. Microsoft Learn《High-Level console modes》与《SetConsoleMode》：
   `ENABLE_VIRTUAL_TERMINAL_INPUT`（`0x0200`）让虚拟终端引擎把用户输入
   转成控制台 VT 序列，支持应用通过 `ReadFile` / `ReadConsole` 取得。
3. microsoft/terminal PR #15155（2023-04-26）：ConHost 增加括号粘贴，
   但「只在 VT 输入模式启用时适用」，并明确会过滤 ESC 字符以防绕过
   括号——即 native 输入记录路径拿不到 `ESC[200~`。
4. zellij PR #5335 给出同类实测：native `INPUT_RECORD` / crossterm
   `ReadConsoleInput` 路径看不到括号粘贴序列，多行粘贴逐行执行；改用
   VT 字节路径后 WSL bash、vim 等应用均能正确接收多行粘贴。
5. 结论：**只补 `ENABLE_VIRTUAL_TERMINAL_INPUT` 而继续读 `KEY_EVENT`
   不会解决问题**；要拿到括号标记必须切换读取通道。

## 3. 决策

在 Windows 的 raw 行编辑路径里增加**VT 字节输入路径**，并把 POSIX 已有
的字节级解析器抽成两平台共用的一份：

1. `le_term_init()`（Windows）：保存原输入模式，在能成功设置
   `ENABLE_VIRTUAL_TERMINAL_INPUT` 时进入 VT 路径；失败则保持现有
   native `ReadConsoleInputW` 路径。仍发送 `ESC[?2004h`，退出时
   恢复原模式并发送 `ESC[?2004l`（沿用 ADR-0104 的清理协议）。
2. 新增平台无关的字节流读取函数：输入来自「一次读若干字节」的回调，
   复用现有 `EscMatcher`、`ESC_TABLE`、UTF-8 解码、Ctrl 键与 `ENTER`
   判据。POSIX 的 `read(STDIN_FILENO, …)` 与 Windows VT 的
   `ReadFile(CONIN$)` 都喂给同一函数；**不再维护第二份「哪些字节是
   粘贴标记」的判据**。（原文要求「保持 POSIX 行为逐字节不变」；实施时
   发现并修掉了非 ASCII 解码的老缺陷，例外与理由见 §9.2 第 1 条。）
3. Windows native 回退路径保持现状：不支持 VT 输入的终端仍可正常
   单行编辑，但多行粘贴仍会逐行提交，按 BUG-028 如实登记，不用
   计时/剪贴板猜测补救。
4. 公开接口不变：`LeKey` / `LeEvent` / `le_read_line()` 的签名、
   诊断码、CLI 选项、配置键与产物字节均不变；不新增运行时依赖
   （只用 Win32 与 C11 标准库）。
5. 变更分级：**L2**（改变交互式输入行为，需 ADR 与任务卡），
   但不触碰 `AGENTS.md` 红线与架构不变量，故不升 L3；若探针发现
   必须改公开契约，立即升 L3 并重新请求批准。

## 4. 备选方案与否决

- **只加 VT 输入标志、继续读 `KEY_EVENT`**：证据 §2.3/§2.4 表明标记
  在 native 路径被过滤或根本不投递；实现复杂度最低但大概率无效，
  且会把「看起来设了标志」误当成已修。
- **监视高速连续按键并采样剪贴板，合成粘贴事件**：不引入。正常快速
  手工输入会被误判，且剪贴板内容可能与粘贴时刻不一致；BUG-028 原文
  已明确否定这类计时猜测。
- **继续只文档规避（逐行粘贴 / 写成文件用 `tatum` 汇编）**：作为当前
  规避手段保留，但不作为修复方案；多行粘贴是 A 模式的基本可用性。
- **全平台统一重写输入层**：POSIX 本来就是字节流，只需要抽出共享
  解析器；为「形式统一」重写 POSIX 行为会增加无收益的回归面。

## 5. 负面后果与风险

- Windows 输入语义会随路径切换而变化：方向键/Home/End/Delete 在 VT
  路径是 ESC 序列，Ctrl 键在字节流中的表示需实测；任何与现有按键
  行为不一致都算回归，必须由 TC-143 的真终端清单挡住。
- 不支持 `ENABLE_VIRTUAL_TERMINAL_INPUT` 的终端仍无括号粘贴；需在参考
  手册写清能力分列，不能承诺「Windows 全面支持」。**实测修正
  （2026-11-28T23:22）**：老 conhost 接受该标志、3 行粘贴也按行排队，
  回退路径在本机没有可触发的终端，代码与登记说明仍保留。
- `ReadFile` 与 `ReadConsoleInputW` 的阻塞/错误语义不同；VT 路径必须
  正确保留 EOF/错误返回，不能把读失败当成空行提交。
- 管道、`--color=never`、`NO_COLOR`、`TERM=dumb` 仍走 `fgets`，本决策
  不改变那条路径的零 `ESC` 契约。
- 机器侧 CTest 无法覆盖真终端的粘贴标记生成；验收必须包含用户回执。

## 6. 验证策略

- 机器侧：给共享字节解析器注入固定字节流，断言 `LE_KEY_*` 序列与
  `g_paste` 状态（`ESC[200~` 内的 `VK_RETURN` 变 `\n`、`ESC[201~`
  后恢复提交），以及 UTF-8 汉字与方向键序列；Debug/Release 全套
  CTest 与 golden 逐字节不变。
- 真终端侧（用户回执）：Windows Terminal 与老 conhost 各跑一次
  3 行粘贴；再重跑 TC-143 清单 2/3/5/7/8 与 `--color=never` 回退，
  记录终端名与版本。任一项回归即停止合并。
- 不引入浏览器或第三方终端自动化依赖（INV-05）。

## 7. 复审触发条件

- TC-152 真终端矩阵出现任一按键回归，或粘贴仍逐行提交；
- 有终端声称支持 VT 输入却让 `ReadFile` 收不到括号标记；
- ADR-0104 的 `LeKey`/重绘契约被后续改动替换；
- 需要把 VT 路径暴露为 CLI/配置选项（届时按 L2/L3 重新评估）。

## 8. 当前状态

`Accepted`（2026-11-28），实施结论见 §9。任务卡 TC-152 已 `Confirmed` 并落地。
真终端矩阵中 **Windows Terminal 与老 conhost 的 3 行粘贴均已回执通过**
（2026-11-28T23:17 与 23:22：粘贴不再逐行提交，且两边都按行排队——conhost
同样接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`）；TC-143 清单 2/3/5/7/8 复跑
仍是**未完成项**。

## 9. 实施结论

### 9.1 落地内容

- `src/lineedit.c`：抽出 `le_read_key_stream(LeKey *, LeByteReader, void *)`
  作为**唯一**的字节级解析实现（ESC 表、括号粘贴、UTF-8 解码、ASCII 控制键），
  `le_input_reset()` 清空粘贴标记 / ESC 半成品 / UTF-8 半成品 / 回填队列。
  POSIX 的 `le_read_key()` 变成「`stdin` 字节源 + 共享解析器」两行；
  Windows 的 native 实现改名 `read_key_native()`，`le_read_key()` 按
  `g_vt_input` 分派。
- `le_term_init()`（Windows）：先试
  `SetConsoleMode(mode | ENABLE_VIRTUAL_TERMINAL_INPUT)`，成功置
  `g_vt_input = true`；失败再试不带该标志的 `mode`，两者都失败才返回 false。
  `ENABLE_VIRTUAL_TERMINAL_INPUT` 在旧 SDK 里没有定义，文件内给了 `0x0200`
  的兜底宏。`le_restore()` 仍按进入时保存的 `g_saved_mode` 整体还原，
  VT 标志随之撤销。
- 头文件新增两个平台层声明（`LeByteReader` / `le_input_reset()` /
  `le_read_key_stream()`）。**`LeKey` / `LeEvent` / `le_read_line()` 签名、
  CLI、诊断码、配置键与产物字节均未变**；新增的是三平台共用的内部入口，
  不构成对外契约扩张（INV-01 口径：规范与实现一致，无新承诺）。

### 9.2 与设计的偏离（三处，均已在卡里记录）

1. **POSIX 不是「逐字节不变」**：抽实现时暴露出 UTF-8 组装多移一个位宽
   （`中` 0x4E2D 解成 0x4000E2D），非 ASCII 码点在 POSIX 上一直落成 4 字节
   非法 UTF-8。§3.2 原写「保持 POSIX 行为逐字节不变」，实际按 bug 修掉，
   登记为 BUG-029。**这是朝正确方向的唯一一处行为变化**，ASCII 与 ESC
   序列的字节到键映射未变。
2. **Windows Ctrl-Z 保留为 EOF**：共享解析器按 `#if defined(_WIN32)` 把
   `0x1A` 映射成 `LE_KEY_EOF`（native 路径 ADR-0104 D8 的习惯），POSIX 上
   该字节仍不绑动作。取舍是「同一份实现 + 一个编译期分支」，而不是给
   `LeByteReader` 加能力位——后者会让平台差异渗进回调契约。
3. **`ReadFile` 的失败不重试**：`vt_byte_reader()` 对任何读失败直接返回
   −1，由 `le_read_line()` 走 EOF 出口，避免把失败当成空行提交（§5 的
   硬要求）。`ERROR_OPERATION_ABORTED` 也按 −1 处理，不循环重试。

### 9.3 验证

- 红阶段：`tests/unit/test_lineedit.c` 先写用例、实现对空桩，报
  `45 of 160 checks failed`（`temp/build152-red.log` 与运行输出）。
- 绿阶段：`test_lineedit` **170 checks passed**（新增两条：括号粘贴内的
  `\r`/`\n` 落字符且 `ESC[201~` 之后同一个 CR 恢复 ENTER；é / 中 / 😀
  三档 UTF-8 宽度）。Debug / Release 全量 CTest 各 **283/283**，golden
  与产物字节无变化；三道文档门禁（`check_docs` / `gen_test_docs --check` /
  `doc_version --check`）全绿。真终端回执：Windows Terminal 3 行粘贴已通过
  （2026-11-28T23:17）；老 conhost 同样走 VT 路径、3 行粘贴按行排队
  （2026-11-28T23:22）；TC-143 清单复跑仍空（§8）。

