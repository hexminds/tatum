---
id: TC-199
title: P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0142
---

# TC-199 XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：8 助记符 / 11 形式，
新增 `prefetchi`/`movrs` 两键）

## 目标

补 8 个助记符 / 11 个形式：XSAVE64 四条（`xsaveopt64`/`xsavec64`/
`xsaves64`/`xrstors64`，`SSE.W.NP.0F`，挂 `xsave`）、
PREFETCHI 两条（`prefetchit0`/`prefetchit1`，`SSE.NP.0F:18/7`、`/6`）、
`prefetchrst2`（`18/4`）与 `movrs` 四行（r8 用 `0F38:8A/r`，
r16/r32/r64 用 `0F38:8B/r` 配 `66`/无/`REX.W`）。
新增 `prefetchi`、`movrs` 两个能力键；编码器、反汇编器、
类型词与诊断码零改动。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（固定 `/reg`、REX.W、
  访存分类）
- ADR：ADR-0142（本批）、ADR-0054、ADR-0065 D3、ADR-0115 D5、
  ADR-0141（上一批）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告候选
  `xsaveopt64`/`xsavec64`/`xsaves64`/`xrstors64`/`movrs`/
  `prefetchit0`/`prefetchit1`/`prefetchrst2`

## 变更级别与理由

L2：新增 8 个语言可见助记符、11 个编码形式与 2 个能力键；按
`change-control.md` §1 须有 Accepted ADR。既有 3107 个形式、
其余 76 个键、类型词与既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 11 行，同助记符的 4 行相邻。
   - `tools/xref_access.dat`：追加 8 条（`w`×4、`a`×3、
     MOVRS 两操作数 `- r`）。
   - `tools/cpus.dat`：追加 `prefetchi`/`movrs` 两键，重生成
     `src/lang_cpu_tables.h`。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：11 形式期望字节 + 宽度/
     门控反例。
   - `tests/unit/test_lang_disasm.c`：代表 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 12 条 `same`
     （含 movrs 四宽度）。
   - 文档：ADR-0142 与索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接记录。
2. **取向**：复用既有 `SSE.W.NP.0F` / `SSE.NP.0F:18` /
   `SSE.NP.0F38:8A` / `SSE.66.NP.0F38:8B` 描述符；门控按
   NASM 手册特性标记分派。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加；既有行序与字节
   不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。
4. **被否决的方案与理由**：见 ADR-0142 §4——全挂空键、
   MOVRS 只补两宽度、8 位误写 8B、预取记 `r`、插入既有行组。
5. **验证方式**：NASM 3.02 实测字节（ADR-0142 §2 表）+ NASM 手册
   特性标记；`iced-x86` 不作判据；矩阵 `same`、单测正反例、
   反汇编往返、审计 `--check`、Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0142-xsave64-movrs-prefetch-small.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-199-xsave64-movrs-prefetch-small.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `tools/cpus.dat`
- `src/lang_cpu_tables.h`（仅重新生成）
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与
  `--check`）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-39.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` / `src/lang_cpu_tables.h`；
  只能跑生成器。
- 不得改动既有 3107 个形式、其余 76 个键或任何既有字节。
- 不得把 KeyLocker、AMX/TILE、TBM/XOP 或零扩展拷贝混入本批。
- 不得给 `movrs` 的 8 位形式复用 opcode `8B`，也不得把三条预取
  分类为 `r`。
- 不得新增类型词、BC 标记或诊断码。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：11 形式 + 正反例，预期先因 `AS121`
  失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：代表 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 12 条，预期 tatum 侧
  `AS121`。

### 绿阶段

- 追加 11 行数据、8 条 xref、2 个能力键，重生成两张表。
- `python tests/check_insn_tables.py` 与 `check_doc_cpu_names.py`
  通过。

### 验证

- 矩阵全量新增条目 `same`；单测绿；反汇编往返绿。
- 审计重生成 + `--check` 逐字节复现，候选 146→138（实测为准）。
- Debug/Release 构建各 0 warning/0 error，CTest 各 284/284；
  文档门禁全绿。

## DoD

- [ ] ADR-0142 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] 11 行数据 + 8 条 xref + 2 键 + 生成表
- [ ] 单测/矩阵/反汇编/审计全绿
- [ ] 文档与数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交
