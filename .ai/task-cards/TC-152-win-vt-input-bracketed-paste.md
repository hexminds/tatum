---
card_id: TC-152
title: Windows raw 输入改用 VT 字节流以支持括号粘贴（BUG-028）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-28
related_adr: [ADR-0108]
related_task: [BUG-028 / TC-143 / TC-150]
related_inv: [INV-01, INV-05]
---

# TC-152 Windows raw 输入改用 VT 字节流以支持括号粘贴（BUG-028）

## 目标

在 Windows 的 `tatum-dbg` raw 行编辑路径里，让真终端的 3 行粘贴作为
一段输入处理、不再逐行提交；同时保持现有按键、Ctrl 组合、中文宽字符
编辑、历史、退出回显与管道降级路径逐项不回归。不支持 VT 输入的终端
明确回退到现状，不声称修复。

## 依据

- `.ai/bug-log.md` BUG-028： Windows `ReadConsoleInputW` 收不到
  conhost/Windows Terminal 的括号粘贴标记，3 行粘贴逐行提交；原文已
  否定高速按键计时猜测。
- `docs/adr/0108-windows-vt-input-bracketed-paste.md`（Proposed）：
  证据、决策、备选与否决、负面后果、验证策略与复审触发条件。
- Microsoft Learn《High-Level console modes》/《SetConsoleMode》：
  `ENABLE_VIRTUAL_TERMINAL_INPUT`（`0x0200`）的 VT 序列通过
  `ReadFile`/`ReadConsole` 取得；microsoft/terminal PR #15155、
  zellij PR #5335 证明 native `INPUT_RECORD` 路径看不到括号标记。
- ADR-0104 D3 / TC-143 清单（Windows 侧 1–14 已有真终端回执）、
  TC-150（折行重绘残影修复）。
- INV-01（规范/实现/测试一致）、INV-05（零第三方依赖）。

## 变更级别与理由

**L2**。改变交互式输入的可见行为与平台层实现边界，按 `AGENTS.md` §5
必须有 ADR；不改 `AGENTS.md` 红线、架构不变量、公共 API/CLI 契约与
产物字节，故不升 L3。开工前条件：ADR-0108 升到 `Accepted` 且本卡
`status: Confirmed`。若实施中发现必须改公开契约，立即升 L3 并重新
请求批准。

## 设计方案（编码前必填；以 ADR-0108 为准）

1. **允许改动的文件（白名单）**：
   - `src/lineedit.c`、`src/lineedit.h`：抽出平台无关的字节流解析器；
     Windows 增 VT 输入模式探测、`ReadFile` 读取与原 native 回退；
     保留模式保存/`atexit` 恢复与 `?2004h`/`?2004l` 协议。
   - `tests/unit/test_lineedit.c`：给共享解析器注入固定字节流的新用例。
   - `docs/reference/tatum-dbg.md` §9、`docs/09-operations.md` §3：
     写清 VT 路径与 native 回退的能力分列，不改 CLI 契约。
   - `.ai/bug-log.md`（BUG-028 修复字段）、`docs/development-status.md`、
     `docs/development-log.md`、`.ai/sessions/` 新交接记录。
   - `docs/adr/0108-*.md`、`docs/adr/README.md`（Accept 时更新）。
2. **实施取向**：
   - 先把 POSIX 分支的字节处理抽成共享函数（输入源用回调注入），
     保持 POSIX 行为逐字节不变；Windows VT 路径喂 `ReadFile` 的字节，
     不再写第二份 ESC/UTF-8 判据。
   - Windows `le_term_init()` 在设置 `ENABLE_VIRTUAL_TERMINAL_INPUT`
     成功时置 `g_vt_input`；失败保持 `ReadConsoleInputW`。两条路径
     不得同时读同一个句柄。
   - `?2004h` 继续发；退出恢复到进入时保存的模式。Ctrl-C/Ctrl-Z、
     `VK_RETURN`/`\r\n`、UTF-8 汉字与折行宽度的口径沿用 ADR-0104。
   - 不做计时猜测、不采样剪贴板、不增加 CLI/配置开关。
3. **兼容性与影响面**：
   - 管道、`--color=never`、`NO_COLOR`、`TERM=dumb` 仍走 `fgets`，
     零 `ESC`；`tatum` 批处理产物、golden 与诊断码零变化。
   - native 回退路径在不支持 VT 输入的终端上维持 BUG-028 现象，
     如实登记为平台限制。

## 验收标准

- 机器侧：共享解析器注入用例覆盖 `ESC[200~`/`ESC[201~`、粘贴内换行
  变字符、退出粘贴后 `ENTER` 提交、方向键/Home/End/Delete、Ctrl 组合、
  多字节 UTF-8；Debug/Release 全套 CTest 各 283/283，构建零 warning。
- 真终端侧（用户回执）：Windows Terminal 与老 conhost 各跑一次 3 行
  粘贴；重跑 TC-143 清单 2/3/5/7/8 与 `--color=never` 降级，全部
  不回归；附终端名与版本。任一项失败即暂停合并并定性。
- 三道文档门禁（`check_docs`、`gen_test_docs --check`、
  `doc_version --check`）全绿；BUG-028 回填修复/限制字段。
- 浏览器/终端自动化不作为硬依赖（INV-05）。

## 红/绿阶段

- 红阶段：先写共享解析器注入用例，确认粘贴标记/粘贴内换行的断言
  在旧实现上失败或无法表达（记录命令与失败数）。
- 绿阶段：实现后相关用例全绿，再跑双配置全量 CTest。
- 真终端项单列，机器侧绿灯不等于验收通过。

## 执行清单

- [x] ADR-0108 由用户确认升为 `Accepted`
- [x] 本卡由用户确认升为 `Confirmed`
- [x] 红阶段：写测试并看到失败 —— 空桩下 `45 of 160 checks failed`
      （`bash tools/build.sh -c debug -t test_lineedit` +
      `build/tests/unit/Debug/test_lineedit.exe`，日志 `temp/build152-red.log`）
- [x] 绿阶段：`170 checks passed`（含新增的括号粘贴与三档 UTF-8 用例）
- [x] 按 `AGENTS.md` §2.2「核心代码」行执行完整验证 —— Debug / Release
      全量 CTest 各 **283/283**（`temp/ctest152-dbg2.log`、
      `temp/ctest152-rel.log`），三道门禁全绿（`check_docs` 163 docs /
      3330 ID 引用、`gen_test_docs --check` 284 用例、`doc_version --check`）
- [x] 真终端 3 行粘贴 · Windows Terminal + pwsh（2026-11-28T23:17 用户回执
      「工作正常」）：粘贴不再逐行提交，VT 路径确认生效。终端版本未提供，
      沿用此前环境。
- [x] 真终端 3 行粘贴 · 老 conhost（2026-11-28T23:22 用户回执：同样按行
      排队）——说明 conhost 也接受 `ENABLE_VIRTUAL_TERMINAL_INPUT`，原先
      「conhost 无标记、只能逐行提交」的判断作废；native 回退路径保留但
      本轮无实测终端触发。
- [ ] 真终端矩阵其余项：TC-143 清单 2/3/5/7/8 重跑、`--color=never` 降级
      （3 行粘贴在 Windows Terminal 与 conhost 上均已回执）。
- [x] 生成物：本卡不涉生成物
- [x] 受控文档按本卡仅一轮 `+0.1` 升版（REF-DBG 0.12→0.13、OPS 0.33→0.34）
- [ ] 提交信息含 type 前缀与 TC/ADR/BUG 锚点

## 需要同步的文档

- [x] `docs/adr/0108-*.md`（Accepted + 实施结论 §9）
- [x] `docs/adr/README.md`（索引状态）
- [x] `docs/reference/tatum-dbg.md`、`docs/09-operations.md`
- [x] `.ai/bug-log.md`（BUG-028 修复/验证、新登记 BUG-029）、
      `docs/development-status.md`、`docs/development-log.md`、
      `.ai/sessions/SESSION-20261128-13.md`

## 实际改动 / 偏离项（完成后填写）

**改动**：

- `src/lineedit.c`：新增共享字节解析器 `le_read_key_stream()` 与
  `le_input_reset()`（ESC 表 / 括号粘贴 / UTF-8 / ASCII 控制键的唯一实现）；
  POSIX `le_read_key()` 改为「`stdin` 字节源 + 共享解析器」；Windows
  原实现在改名 `read_key_native()` 后按 `g_vt_input` 分派，新增
  `vt_byte_reader()`（`ReadFile` 读 CONIN$）。`le_term_init()` 先试带
  `ENABLE_VIRTUAL_TERMINAL_INPUT` 的模式，失败回退不带该标志的模式；
  旧 SDK 用 `0x0200` 兜底宏。
- `src/lineedit.h`：`LeByteReader` / `le_input_reset()` /
  `le_read_key_stream()` 三个平台层声明；`LeKey`/`LeEvent`/`le_read_line()`
  签名未动。
- `tests/unit/test_lineedit.c`：`stream_bracketed_paste_keeps_lines`、
  `stream_esc_utf8_and_ctrl_shared`（既有）、
  `stream_utf8_two_three_four_bytes`，共 3 条字节流用例（160 → 170 checks）。

**偏离项**（同 ADR-0108 §9.2）：

1. POSIX 不再「逐字节不变」：修掉 UTF-8 组装多移一位的缺陷（BUG-029，
   `中` 0x4E2D 原解成 0x4000E2D）。ASCII 与 ESC 序列映射未变。
2. Windows 的 `Ctrl-Z` 在共享解析器里按 `#if defined(_WIN32)` 保留为
   `LE_KEY_EOF`（native 路径 ADR-0104 D8 的习惯）；POSIX 上该字节仍不绑动作。
3. `ReadFile` 失败一律返回 −1 走 EOF 出口，`ERROR_OPERATION_ABORTED`
   不循环重试——避免把读失败当空行提交。

**未完成**：Debug/Release 全量 CTest 与三道文档门禁的当轮记录（构建时
`build/bin/Debug/tatum-dbg.exe` 被两个运行中的 `tatum-dbg` 会话占用，
`LNK1168` 待重跑）；真终端矩阵回执。
