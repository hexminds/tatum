---
card_id: TC-289
title: 外部工具缺陷台账移入 docs/external-tools
level: L3
status: Done
owner: funnyddq
created: 2026-12-03
completed: 2026-12-03
confirmed: 2026-12-03
related_adr: ADR-0203
related_inv: INV-01
---

# TC-289 外部工具缺陷台账移入 `docs/external-tools`

## 目标

把 NASM 等外部工具缺陷台账从 `.ai/nasm-bugs.md` 移到
`docs/external-tools/nasm-bugs.md`，作为受控文档；旧路径直接删除，
全量更新引用。编号、格式与 append-only 规则不变。

## 设计方案

1. **改动点与文件**：
   - `docs/external-tools/nasm-bugs.md`：内容原样迁移，加 frontmatter
     （`doc_id: NASM-BUGS`、`version: 1.0`、`status: Accepted`、
     `source_of_truth: true`）。
   - `AGENTS.md`：§2.9、§2.2 判责说明、§6 的路径。
   - `docs/index.md`：§1.2 登记新文档，§1.8 删除旧行。
   - `docs/process/ai-workflow.md`、`session-handoff.md`、
     `tdd-policy.md`：链接。
   - `docs/reference/sources.md`、`docs/testing.md`、
     `docs/design-insn-tables.md`：路径。
   - `docs/comparison/insn-form-gap-audit-2026-12.md`：路径。
   - `.ai/bug-log.md`、`.ai/README.md`：迁移指针。
   - `tests/check_docs.py`：`BUG-NNN` 定义源改读新路径。
   - `.ai/adr/README.md`（实际为 `docs/adr/README.md`）：登记
     ADR-0203。
2. **取向**：单文件迁移，不改条目内容与编号；历史记录不回写。
3. **兼容性**：只影响文档位置与 `check_docs` 的读取路径；
   不改代码、生成物、CLI 与测试行为。
4. **被否决方案**：见 ADR-0203。
5. **验证方式**：`check_docs.py`、`doc_version.py --check`、
   `gen_test_docs.py --check`、`check_context_budget.py`、
   `git diff --check`；确认旧路径无残留 Markdown 链接。

## 允许改动的文件

- `docs/external-tools/nasm-bugs.md`（新建，内容来自旧文件）
- `.ai/nasm-bugs.md`（删除）
- `AGENTS.md`
- `docs/index.md`、`docs/adr/README.md`、`docs/adr/0203-*.md`
- `docs/process/ai-workflow.md`、`docs/process/session-handoff.md`、
  `docs/process/tdd-policy.md`
- `docs/reference/sources.md`、`docs/testing.md`、
  `docs/design-insn-tables.md`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `.ai/bug-log.md`、`.ai/README.md`
- `tests/check_docs.py`
- `docs/development-log.md`、`.ai/sessions/`、`.ai/task-cards/TC-289-*.md`

## 验收

- 新路径文件带完整 frontmatter，`check_docs` 通过。
- 当前文档中不再有指向 `.ai/nasm-bugs.md` 的 Markdown 链接。
- 生成器、测试与 `lit` 路径不依赖该位置。

## 实际改动 / 偏离项

- `git mv .ai/nasm-bugs.md docs/external-tools/nasm-bugs.md`，加
  frontmatter（`doc_id: NASM-BUGS`、`version: 1.0`、`status: Accepted`、
  `source_of_truth: true`），条目内容原样保留。
- 更新 `AGENTS.md`（3 处）、`docs/index.md`（§1.2 增行、§1.8 删行、
  §1.9 归属速查）、`docs/process/ai-workflow.md`、
  `session-handoff.md`、`tdd-policy.md`、`docs/reference/sources.md`
  （5 处）、`docs/testing.md`、`docs/design-insn-tables.md`、
  `docs/comparison/insn-form-gap-audit-2026-12.md`、`.ai/bug-log.md`
  （2 处）、`.ai/README.md` 与当前交接/任务卡。
- `tests/check_docs.py`：`BUG-NNN` 定义源改读
  `docs/external-tools/nasm-bugs.md`。
- 新增 `docs/adr/0203-external-tool-bug-log-location.md` 并登记 ADR 索引。
- 历史记录（`development-log`、既有 ADR、既有交接）按 ADR-0203 不回写；
  本次迁移在编年新增条目。
- 版本：AGENTS 0.11、index 0.46、ADR 索引 1.133、审计 0.5、
  design-insn-tables 0.126、ai-workflow 0.11、session-handoff 0.7、
  tdd-policy 0.9、sources 0.14、testing 0.36、development-log 0.366。
- 验证：`check_docs`、`doc_version --check`、`gen_test_docs --check`、
  `check_context_budget`、`git diff --check` 全过。
