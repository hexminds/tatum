---
id: TC-198
title: P20 第二十一批：HINT_NOP 保留多字节 NOP 族
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0141
---

# TC-198 HINT_NOP 保留多字节 NOP 族

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：23 助记符 / 69 形式，
全部挂空能力键 `-`）

## 目标

补 `hint_nop21`～`hint_nop43` 共 23 个助记符 / 69 个形式，
全部挂空能力键 `-`：每个助记符 3 行，`r16/m16`（`SSE.66.0F`）、
`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），固定
`/reg` 由编号映射得到（`0F1A /5`～`/7`、`0F1B /0`～`/7`、
`0F1C /0`～`/7`、`0F1D /0`～`/3`）。不新增能力键、CPU 预设、
类型词、`BC` 标记或诊断码；编码器与反汇编器零改动。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（固定 `/reg` 描述符、
  操作数宽度前缀）
- ADR：ADR-0141（本批）、ADR-0054、ADR-0065 D3、ADR-0115 D5、
  ADR-0140（上一批）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告候选
  `hint_nop21`～`hint_nop43`

## 变更级别与理由

L2：新增 23 个语言可见助记符与 69 个编码形式，改变生成物；按
`change-control.md` §1 须有 Accepted ADR。既有 3038 个形式、
全部能力键、类型词与既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 69 行，同助记符的 3 行相邻。
   - `tools/xref_access.dat`：追加 23 条 `a`（NOP 不读写内存）。
   - `tools/gen_insn_tables.py`：ADR-0141 D4，放行助记符中的 `_`。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：覆盖 23 个助记符的代表宽度与
     全 4 组 opcode 边界（21/23/24/31/32/39/40/43）、REX 与
     显式内存宽度、反向例。
   - `tests/unit/test_lang_disasm.c`：代表 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 12 条 `same`
     （每 opcode 组至少一条，含 `ax`/`eax`/`rax` 与显式宽度）。
   - 文档：ADR-0141 与索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接记录。
2. **取向**：纯数据补码，复用既有 `SSE.66.0F` / `SSE.NP.0F` /
   `SSE.W.NP.0F` 固定 `/reg` 描述符，写法对齐 `rdrand`。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节
   不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。
4. **被否决的方案与理由**：见 ADR-0141 §4——全族 43 个、
   只补两种宽度、新能力键、源码层别名、错误访存分类。
5. **验证方式**：NASM 3.02 实测字节（ADR-0141 §2 表）+ SDM NOP
   opcode/语义；`iced-x86` 不作判据；矩阵 `same`、单测正反例、
   反汇编往返、审计 `--check`、Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0141-hint-nop-family.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-198-hint-nop-family.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `tools/gen_insn_tables.py`（仅 D4 命名校验）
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
- `.ai/sessions/SESSION-20261130-38.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、
  能力键、类型词、`BC` 标记或诊断码。
- 不得把 `hint_nop1`～`hint_nop20` 或多字节 `nop r/m16` 混入本批。
- 不得给这些形式加 `{k}`、`{z}`、`{sae}` 或立即数。
- 不得修改既有 3038 个形式或任何既有字节。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：代表形式 + 正反例，预期先因 `AS121`
  失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：代表 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 12 条，预期 tatum 侧
  `AS121`。

### 绿阶段

- 追加 `insns.dat` 69 行与 `xref_access.dat` 23 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵全量新增条目 `same`；单测绿；反汇编往返绿。
- 审计重生成 + `--check` 逐字节复现，候选 169→146（实测为准）。
- Debug/Release 构建各 0 warning/0 error，CTest 各 284/284；
  文档门禁全绿。

## DoD

- [ ] ADR-0141 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] 69 行数据 + 23 条 xref + 生成表
- [ ] 单测/矩阵/反汇编/审计全绿
- [ ] 文档与数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交
