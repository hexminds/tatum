---
card_id: TC-271
title: 把 lineedit.c 的按键解析与平台层拆成独立编译单元
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: [ADR-0104, ADR-0108]
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-271 把 `lineedit.c` 的按键解析与平台层拆成独立编译单元

## 目标

`src/lineedit.c`（1573 行）同时承载编辑器核心（历史、UTF-8 宽度、
`le_apply`、`le_render`）与输入层（ESC 序列、括号粘贴、字节流解析、
Windows/POSIX raw 模式）。把输入层 L842–1502（约 660 行）原样搬进
`src/lineedit_input.c`；编辑器核心与 `le_read_line` 留在原文件。按键
语义、重绘字节流与平台行为全部不变。

## 依据

- 规范：`docs/05-high-level-design.md` §7（平台特定行为收在各模块 `.c`
  的 `#if` 分支）、`src/lineedit.h` 的分层说明；ADR-0104、ADR-0108。
- 不变量：INV-01、INV-05、INV-08。
- 级别：L1（内部搬移，不改行为与接口契约）。

## 设计方案

### 1. 改动点与文件

- `src/lineedit_input.c`（新增）：承接原 L842–1502，含 `EscMatcher`/
  `ESC_TABLE`/`esc_start`/`esc_feed`、`Pending`/`pending_push`/`pending_pop`、
  `char_key`、`g_*` 字节流状态、`le_input_reset`、
  `le_read_key_stream`、Windows/POSIX 两个 `#if` 平台分支
  （`term_cols_now`/`le_term_init`/`le_restore`/`le_read_key`）。
- `src/lineedit.c`：删除该区间；保留历史、UTF-8 宽度、`le_apply`、
  `le_render`、`le_read_line` 与待提交队列辅助；文件头注释改为只描述
  编辑器核心。
- `src/lineedit.h`：`term_cols_now` 移入「平台层」段并去 `static`
  （`le_read_line` 在核心侧调用它取当前列宽）；文件头注释同步为
  「平台头只出现在 `lineedit_input.c`」。
- `src/CMakeLists.txt`：`tatum_core` 增 `lineedit_input.c`。
- `docs/05-high-level-design.md` §1/§7、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 以「编辑器核心 vs 输入/平台」为唯一切口：输入层只依赖 `lineedit.h`
  的公开类型（`LeKey`/`LeState`/`LeHistory`），搬走后不需要新的内部头。
- `le_read_line` 留在核心：它组合 `le_render`/`le_apply`/`le_read_key`，
  并调用核心静态 `pend_flush`；搬走只会把内部辅助提升为跨文件符号。
- 唯一新增的跨文件符号是 `term_cols_now`，它本来就是平台层职责。

### 3. 兼容性与影响面

- 不改公共接口的行为：`le_read_line`、`le_read_key`、`le_term_init`、
  `le_restore` 的签名与语义不变。
- 不改按键映射、ESC 表、括号粘贴、UTF-8 字节流与重绘字节流。
- 平台头（`windows.h`/`termios.h`）仍只出现在一个 `.c` 里。

### 4. 被否决的方案

- **把 `le_read_line` 一起搬走**：它依赖核心静态 `pend_flush`，搬走需
  新建内部头并导出核心辅助，扩大耦合面，否决。
- **按 Windows/POSIX 拆成两个平台文件**：两份 `#if` 已互斥且共用
  `le_read_key_stream`，拆开只会复制公共声明，否决。
- **把渲染也拆出去**：渲染约 220 行且与核心状态紧耦合，收益不足，否决。

### 5. 验证方式

- 基线：改动前 Debug/Release 全量 CTest 各 286/286。
- 改动后：`test_lineedit`（256 检查）、`unit_python` 与全部 CLI golden
  全绿；Debug/Release 全量 CTest 各 286/286。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/lineedit_input.c`
- `src/lineedit.c`
- `src/lineedit.h`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-271-lineedit-input-split.md`

## 明确禁止

- 不得改 `include/tatum/*`、诊断码/文案、CLI 契约与 Golden。
- 不得改任何按键映射、ESC 序列、粘贴规则或渲染协议。
- 不得改动本段之外的编辑器行为。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] `test_lineedit` 全绿，交互回显字节不变
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-271`

## 实际改动 / 偏离项（完成后填写）

- 实际新增 `src/lineedit_input.c`（661 行，原 L842–L1502）：ESC 序列、
  括号粘贴、`le_input_reset`、`le_read_key_stream`、Windows/POSIX 的
  `term_cols_now`/`le_term_init`/`le_restore`/`le_read_key`。
- `src/lineedit.c` 删除该段，保留编辑器核心与 `le_read_line`；
  文件头注释改为核心职责。
- `src/lineedit.h` 在平台层新增 `int term_cols_now(void);`（`le_read_line`
  在核心侧调用），分层注释中的文件名同步为 `lineedit_input.c`。
- 无偏离：搬移块只依赖 `lineedit.h` 的公开类型，未新建内部头。
- 验证：Debug/Release 全量 CTest 各 **286/286**；`test_lineedit` 全绿；
  五个检查脚本通过，无新增警告。
