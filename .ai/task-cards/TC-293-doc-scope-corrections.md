---
card_id: TC-293
title: 修正 Key Locker 宽形式范围陈述并登记方括号伪指令
level: L3
status: Done
owner: funnyddq
created: 2026-12-10
confirmed: 2026-12-10
related_adr: [ADR-0207]
related_task: 对比 NASM 缺口分析（2026-12-10）
related_inv: INV-01, INV-04
---

# TC-293 修正 Key Locker 宽形式范围陈述并登记方括号伪指令

## 目标

本轮只修正**文档与登记的准确性**，不改编码实现：

1. Key Locker 宽形式（`aesencwide128kl` / `aesdecwide128kl` /
   `aesencwide256kl` / `aesdecwide256kl`）早在 TC-216（ADR-0158，
   2026-12-01）已实现，但 `01-charter.md` §3、ADR-0202 D2 与复审触发、
   `design-insn-tables.md` 的 TC-277 记录仍写「不提供编码」。按
   ADR-0207 勘误这三处陈述。
2. NASM 的方括号伪指令（`[bits]`、`[org]`、`[section]`、`[global]`、
   `[extern]`、`[cpu]`、`[default]`、`[absolute]`、`[map]`、`[list]`、
   `[warning]`）在 tatum 下全部报 `AS165`，此前未在 ADR-0074 §4.2
   逐条登记。本轮补登，并在语法矩阵加 4 条 `bracket-*` 用
   `gap:AS165` 标签锁住。

明确不做：不实现方括号伪指令；不改 Key Locker 数据行、能力键或代码；
不新增诊断码。

## 依据

- 规范条款：`docs/01-charter.md` §3 第 7 条、`docs/design-insn-tables.md`
  §4 的 2026-12-03 记录
- ADR：ADR-0207（本轮新增，Accepted）、ADR-0074 §4.2、ADR-0202 D2、
  ADR-0158（Key Locker 实现）
- 实测：`aesencwide128kl [rax]`、`aesdecwide256kl [rbx]` 两侧 `rc=0`
  且字节相同；`[bits 64]` 等写法 NASM `rc=0`、tatum
  `error[AS165]: expected label, directive or instruction, got '['`

## 变更级别与理由

L3：`01-charter.md` §3 是项目非目标清单，属 `AGENTS.md` §5 的
「项目定位与非目标」红线；按 `process/change-control.md` 需 ADR，
且已由 funnyddq 于 2026-12-10 明确选择「修正文档不一致」。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `docs/adr/0207-key-locker-wide-scope.md`：新增，记录勘误决策。
   - `docs/01-charter.md` §3：非目标清单删除「Key Locker 宽形式」。
   - `docs/adr/0202-system-vendor-scope.md`：D2 表行与复审触发加
     「由 ADR-0207 勘误」注记。
   - `docs/design-insn-tables.md`：2026-12-03 记录的非目标清单删除
     「Key Locker 宽形式」。
   - `docs/adr/0074-nasm-syntax-mode.md` §4.2：新增方括号伪指令登记行。
   - `docs/adr/README.md`：新增 ADR-0207 索引行，ADR-0202 行加勘误注记。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 4 条
     `bracket-*` 用例与 `EXPECT` 的 `gap:AS165` 标签。
   - `tests/test-cases.cmake`：`nasm_syntax_matrix` 的条数与结果描述
     改为实测口径。
   - `docs/test-cases.md`：由 `tests/gen_test_docs.py` 重新生成。
   - `docs/development-status.md`、`docs/development-log.md`、
     `.ai/handoff-practices.md`、`.ai/sessions/`、本卡。

2. **取向**：文档型修正。Key Locker 侧只改「范围陈述」，实现与
   能力键（`kl`/`aeskle`/`widekl`）不动；方括号伪指令只登记为
   未实现项，测试标签按既有 `gap:` 机制防漂移。

3. **兼容性与影响面**：不改任何字节、公共 API/CLI、诊断码与生成物；
   `docs/test-cases.md` 必须重新生成，不得手改。既有 Golden 无变化。

4. **被否决的方案与理由**：
   - **删除 Key Locker 宽形式的实现**：实现已通过 TC-216 对拍，
     删除会让已验证能力倒退，且用户只要求修正文档。
   - **把方括号伪指令实现掉**：属新增语法能力，规模与语义面
     （`[map]`/`[list]` 等输出设施）都超出「修正不一致」的范围。
   - **让 ADR-0202 原地改写 D2 行**：Accepted ADR 的实质决策改变
     应新开 ADR 并留勘误注记，避免历史决策被静默重写。

5. **验证方式**：
   - 矩阵 `bracket-bits`/`bracket-org`/`bracket-section`/
     `bracket-default`：NASM 3.02 通过、tatum `AS165`，标签
     `gap:AS165`。
   - Key Locker 既有 `tc216-*` 矩阵继续全绿（逐字节等于 NASM）。
   - 文档门禁：`check_docs.py`、`gen_test_docs.py --check`、
     `doc_version.py --check`、`check_context_budget.py`。

## 允许改动的文件（白名单）

- `docs/adr/0207-key-locker-wide-scope.md`（新增）
- `docs/adr/0202-system-vendor-scope.md`
- `docs/adr/0074-nasm-syntax-mode.md`
- `docs/adr/README.md`
- `docs/01-charter.md`
- `docs/design-insn-tables.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/test-cases.md`（仅重新生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/test-cases.cmake`
- `.ai/handoff-practices.md`、`.ai/sessions/`、本卡

## 明确禁止

- 改 `tools/insns.dat`、`tools/cpus.dat`、任何 `src/` 代码或生成物。
- 手改 `docs/test-cases.md`。
- 实现方括号伪指令或新增诊断码。
- 改写 ADR-0202 的 D2 决策原文；只允许加勘误注记。

## 测试计划（先于实现填写）

- 新增/修改的测试：`tests/compare_nasm/nasm_syntax_matrix.py` 的
  `bracket-bits`、`bracket-org`、`bracket-section`、`bracket-default`。
- 红阶段命令与预期失败：文档修正类无红阶段；矩阵先加用例跑一次，
  确认 4 条实际类别为 `AS165`，与新增 `EXPECT` 一致。
- 失败路径：若 tatum 将来接受方括号伪指令，矩阵会报
  「gap 已补上，请更新 EXPECT」，防止登记漂移。

## 验收

- [ ] ADR-0207 为 Accepted，charter/ADR-0202/design-insn-tables
      三处陈述一致。
- [ ] ADR-0074 §4.2 含方括号伪指令行，矩阵 4 条 `gap:AS165` 全绿。
- [ ] `nasm_syntax_matrix.py` 实跑 0 条与 EXPECT 不符。
- [ ] `check_docs.py`、`gen_test_docs.py --check`、
      `doc_version.py --check`、`check_context_budget.py` 通过。
- [ ] status 保持 ≤ 20 KB。
- [ ] 未提交 git（未获授权）。

## 需要同步的文档

- [ ] `docs/development-status.md`（快照）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/adr/README.md`（索引）
- [ ] `.ai/handoff-practices.md`（本轮实操要点）
- [ ] `.ai/sessions/SESSION-20261210-01.md`

## 实际改动 / 偏离项（完成后填写）

- 新增 `docs/adr/0207-key-locker-wide-scope.md`（Accepted，2026-12-10）；
  charter §3、ADR-0202 D2/复审触发、design-insn-tables 的非目标清单
  同步移除或勘误 Key Locker 宽形式。代码、数据与能力键未动。
- ADR-0074 §4.2 新增方括号伪指令登记行，并在表后说明 `[error]` 是
  NASM 的用户错误触发伪指令（实测 `rc=1`），不列入缺口。
- 矩阵新增 4 条 `bracket-*`（2162→**2166**）：NASM 通过 2067、
  逐字节相同 2015、**与 EXPECT 不符 0**；4 条实际均为 `AS165`。
- `test-cases.cmake` 的 `nasm_syntax_matrix` 描述由 67 条改为实测
  2166 条；`docs/test-cases.md` 由生成器重写（288 例）。
- 升版：charter 0.8→0.9、design-insn-tables 0.126→0.127、
  ADR-0074 0.21→0.22、ADR-0202 0.1→0.2、ADR README 1.135→1.136、
  status 2.198→2.199、development-log 0.382→0.383。
- 验证：`check_docs`（279 份 / 207 ADR）、`gen_test_docs --check`、
  `doc_version --check`、`check_context_budget`、`check_doc_cpu_names`、
  `git diff --check` 全过；Key Locker 实测字节两侧相同。
- 偏离：无。未提交 git（未获授权）。
