---
id: TC-163
title: 指令覆盖审计的判据、脚本与报告
status: Confirmed
level: L2
phase: P19
owner: funnyddq
created: 2026-11-29
adr: ADR-0115
---

# TC-163 指令覆盖审计的判据、脚本与报告

**状态**：Confirmed（2026-11-30T00:18:58+08:00，用户在选项卡片上选定
「批准完整方案」）

## 目标

按 ADR-0115 建立黑盒、可复现的指令覆盖审计：以 NASM 3.02 手册
Appendix F 为候选全集，以双汇编试探法给出「NASM 接受而 tatum 拒绝」
的候选清单并分类，交付脚本与报告。**不补任何指令、不改指令表**。

## 范围

- 新增 `tools/audit_insn_coverage.py`：从 `nasmdoc.pdf` 提取附录 F
  （排除 F.1.1 pseudo-ops），用固定操作数模板做黑盒双汇编，输出候选
  分类与统计；支持 `--check` 比对既有报告。
- 新增 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`：记录判据、
  语料来源、脚本版本、候选三类清单与未定项。
- 同步 `docs/00-index.md`、`docs/development-status.md`、
  `docs/plan/roadmap.md`（新增 P19 条目）与 ADR 索引。

## 不在范围

- 不修改 `tools/insns.dat`、`src/lang_insn_tables.h`、任何编码器或语法。
- 不把候选当缺陷、不自动补登记；补码须另开 ADR/TC。
- 不修改现行三判据（语法矩阵 / 宏矩阵 / 语料），不进 CTest。

## 测试计划（红阶段先写）

1. `test_extract_appendix_f`：从固定文本片段提取助记符，pseudo-ops
   段被排除，CPU 标记列保留。
2. `test_dual_assembly_classes`：三类判定各有样本——两侧都成功
   （`sgdt [eax]`）、NASM 成功 tatum 失败（`movdiri [eax], eax`）、
   两侧都失败归未定。
3. `test_template_version_recorded`：报告含脚本版本与模板集摘要，
   `--check` 能发现模板变更导致的结果漂移。
4. `test_report_reproducible`：同版本脚本两次运行输出逐字节相同
   （临时目录、无时间戳），且报告带合规归档 frontmatter。
5. `test_report_dedup`：附录 F 同一助记符有多条 addressing mode，
   报告按源码去重；重跑后的候选表不得出现重复行。

## 验证清单

- [ ] 红阶段 4 条单测先红，绿阶段全绿。
- [ ] 报告列出候选三类计数与未定项，逐条给诊断原文与分类依据。
- [ ] 现行三判据仍全绿（语法 117 / 宏 186 / 语料 71/71），
      Debug/Release CTest 各 284/284，构建零 warning。
- [ ] 四道文档门禁全绿（`check_docs` / `doc_version` /
      `gen_test_docs --check` / `gen_diag_codes --check`）。
- [ ] `git status` 只含本卡授权文件，按 type 前缀提交。
