---
card_id: TC-299
title: 在 --syntax=nasm 下支持 [warning] 警告开关
level: L2
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0211]
related_task: TC-294 登记的 [warning] 缺口
related_inv: [INV-01, INV-04, INV-06]
---

# TC-299 在 `--syntax=nasm` 下支持 `[warning]` 警告开关

## 目标

`--syntax=nasm` 下识别 `[warning ±class]` 与 `[warning error=class]`，
按 NASM 口径覆盖收窄点越界策略（`AS023`/`AS241`/静默截断）；未知类别、
缺参数静默忽略；默认方言不变。

## 依据

- 规范条款：ADR-0211（Accepted）、ADR-0074 §4.2、ADR-0068
- 上游计划项：TC-294 登记的 `bracket-gap-warning`

## 变更级别与理由

L2：新增 NASM 方言可见语法，并改变越界时的诊断与是否继续，需 Accepted
ADR（ADR-0211，2026-12-10 用户明确要求收口 `[warning]`）。

## 设计方案

1. **改动点与文件**：
   - `src/lang_asm_internal.h`：`Asm.warn_overflow`（-1 跟随、0 静默、
     1 警告、2 错误）；声明 `asm_warning()`。
   - `src/lang_asm.c`：白名单加入 `warning`；两趟开头重置 `-1`；分派。
   - `src/lang_asm_directive.c`：解析 `±class`、`error=class`，类别
     `all`/`number-overflow`（大小写不敏感），其余静默忽略。
   - `src/lang_asm_data.c` / `src/lang_asm_eval.c`：`emit_value`、
     `check_value` 先算有效档位再报 `AS023`/`AS241`/静默。
   - `tests/unit/test_lang_asm.c`：三档正例、类别切换、未知类别与默认
     方言负例。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`bracket-warning-*`，
     删除 `bracket-gap-warning`。
   - `tests/test-cases.cmake`、`docs/test-cases.md`（生成物）。
   - `docs/adr/0211-bracket-warning.md`、ADR-0074 §4.2、ADR README。
   - status/log/handoff/session/本卡。

2. **取向**：不新建警告子系统，复用 ADR-0068 的单条越界策略；用一个
   三态覆盖字段，解析只认两个类别。未知类别走 NASM 的静默忽略。

3. **兼容性与影响面**：只影响 `--syntax=nasm` 且只影响出现该伪指令之后
   的越界处理；默认方言、无该伪指令的源码、目标字节（除显式关闭错误后
   的截断）不变。CLI 选项与配置项不变；不新增诊断码。

4. **被否决的方案与理由**：见 ADR-0211 §3（无操作接受、未知类别报错、
   每类一码、影响预处理器）。

5. **验证方式**：
   - 单元：`db 300` 在默认（AS023 失败）、`-number-overflow`（rc0、
     字节 0x2C）、`+number-overflow`（AS241、字节 0x2C）、
     `error=number-overflow`（AS023 失败）、`-all`/`+all`/`error=all`
     同口径；`[warning foo]` 与 `[warning]` 不改行为；默认方言仍 AS165。
   - 矩阵：`bracket-warning-silent` / `-warn` / `-all` 为 `same`；
     `bracket-warning-error` 为 `nasm_err`；`bracket-warning-unknown` 用
     不越界的 `db 1` 验证接受。
   - 完整 Debug/Release CTest 与文档门禁。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/lang_asm_internal.h`、`src/lang_asm_directive.c`
- `src/lang_asm_data.c`、`src/lang_asm_eval.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`、`docs/test-cases.md`（仅重新生成）
- `docs/adr/0211-bracket-warning.md`（新增）
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/adr/README.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 手改 `docs/test-cases.md`；伪造测试记录；放宽 `AS023`/`AS241` 判据。
- 让 `[warning]` 影响预处理器、默认方言、无该伪指令的源码。
- 新增诊断码或改变 CLI 选项契约。
- 实现 `[map]`（由 TC-300 负责）。

## 测试计划（先于实现填写）

- 新增：`test_lang_asm.c` 的 `[warning]` 子块；矩阵 5 条。
- 红阶段：先加测试，`test_lang_asm` 预期 `AS165` 失败；矩阵正例预期
  `tatum_err`。
- 失败路径：`error=…` 档仍失败并带位置；未知类别不报错。

## 验收

- [x] 红阶段：先写测试并看到失败（`[warning]` 7 条失败）
- [x] 绿阶段：实现后相关测试全绿（`test_lang_asm` 14523 checks）
- [x] 按 AGENTS.md §2.2 执行模块测试 + 完整 Debug/Release CTest
      （各 287/287）
- [x] 矩阵 `bracket-warning-*` 符合 EXPECT，`bracket-gap-warning` 已删除
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2、`docs/adr/README.md`
- [x] `.ai/handoff-practices.md`、交接记录

## 实际改动 / 偏离项（完成后填写）

- `src/lang_asm_internal.h`：`Asm.warn_overflow`（-1/0/1/2）、`asm_warning`。
- `src/lang_asm.c`：白名单加 `warning`；两趟重置；分派且不置 `seen_stmt`。
- `src/lang_asm_directive.c`：拼接被词法拆开的类别名（`number` `-`
  `overflow`），识别 `±all`/`±number-overflow`/`error=…`；未知类别与
  缺参数静默忽略。
- `src/lang_asm_data.c` / `lang_asm_eval.c`：按有效档位报 `AS023`、
  `AS241` 或静默截断。
- 不做偏离。红阶段修正过 `error=` 分支漏判，并补了「warn 档 + error=」
  的升格用例。
- 测试：`test_lang_asm` **14523** checks；矩阵 **2200** 条（新增 5 条，
  删除 `bracket-gap-warning`）。
- 诊断码数量不变（521 码 / 924 调用点）。
- 升版：ADR-0074 0.25→0.26、ADR README 1.139→1.140、status
  2.202→2.203、development-log 0.388→0.389；ADR-0211 新增 0.1。
- 验证：Debug/Release 全量构建零告警；CTest 各 287/287；文档门禁全过。
- 未提交 git（未获授权）。
