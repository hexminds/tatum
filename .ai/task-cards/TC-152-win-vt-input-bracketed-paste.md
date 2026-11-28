---
card_id: TC-152
title: Windows raw 输入改用 VT 字节流以支持括号粘贴（BUG-028）
level: L2
status: Draft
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

- [ ] ADR-0108 由用户确认升为 `Accepted`
- [ ] 本卡由用户确认升为 `Confirmed`
- [ ] 红阶段：写测试并看到失败（记录命令 + 失败数）
- [ ] 绿阶段：实现后相关测试全绿（记录命令 + 通过数）
- [ ] 按 `AGENTS.md` §2.2「核心代码」行执行完整验证
- [ ] 真终端矩阵逐项回执；无回执不宣称 BUG-028 已修
- [ ] 生成物：本卡不涉生成物
- [ ] 受控文档按本卡仅一轮 `+0.1` 升版
- [ ] 提交信息含 type 前缀与 TC/ADR/BUG 锚点

## 需要同步的文档

- [ ] `docs/adr/0108-*.md`（Accepted + 实施结论）
- [ ] `docs/adr/README.md`（索引状态）
- [ ] `docs/reference/tatum-dbg.md`、`docs/09-operations.md`
- [ ] `.ai/bug-log.md`、`docs/development-status.md`、
      `docs/development-log.md`、`.ai/sessions/`

## 实际改动 / 偏离项（完成后填写）

待实施。
