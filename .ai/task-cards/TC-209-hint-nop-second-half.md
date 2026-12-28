---
id: TC-209
title: P20 第三十一批：HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0152
---

# TC-209 HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0152 已置 Accepted）

## 目标

补 21 个助记符 / 63 个形式，完成 ADR-0141/0149 预留的 HINT_NOP 全族（0～63）：

- `hint_nop0`：`0F 18 /0`。
- `hint_nop44`～`hint_nop47`：`0F 1D /4`～`/7`。
- `hint_nop48`～`hint_nop55`：`0F 1E /0`～`/7`。
- `hint_nop56`～`hint_nop63`：`0F 1F /0`～`/7`。
- 每名三个形式：`r16/m16`（`SSE.66.0F`）、`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），能力键 `-`，xref 记 `a`。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器与反汇编器核心。不做 `hint_nop64` 及以上、KeyLocker、TBM/XOP、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（传统 SSE 编码规格、访存分类）
- ADR：ADR-0152（本批）、ADR-0141（族定义与 21～43）、ADR-0149（1～20 与范围预留）、ADR-0054、ADR-0065 D3、ADR-0115 D5
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：新增 21 个语言可见助记符与 63 个编码形式，改变生成物；按 `change-control.md` §1 须有 Accepted ADR。既有 `hint_nop1`～`hint_nop43`、`nop`、prefetch 六行与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 63 行（新 TC-209 注释块，同助记符三行相邻）。
   - `tools/xref_access.dat`：追加 21 条 `a`。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：正例覆盖 21 个助记符的 `ax` 代表形，加 `eax`/`rax`/`[rax]`/`dword [rax]`/`r8w` 边界；删除 TC-206 的 `hint_nop0`/`hint_nop44` 负例，新增 `hint_nop64` 负例。
   - `tests/unit/test_lang_disasm.c`：DecCase 覆盖寄存器形、带 66 内存形、无 66 内存形（命中 `prefetchnta`）与 `0F 1F` 路径，含整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：21 条 `ax` 代表形 + 边界条目，全部用 NASM 3.02 实测通过的写法。
   - 文档：ADR-0152 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（重新生成与 `--check`）、本卡、交接记录。
2. **取向**：纯数据补行，复用 TC-206 的 `SSE.66/NP/W.NP` 三行写法与 `-` 能力键；固定 `/reg` 由编号映射；xref 记 `a`（NOP 不读写内存）。不改行序、不改 prefetch/rdssp/nop 行。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。反汇编按行序裁决：`0F 18 /0` 的无 66 内存形仍由更早的 `prefetchnta` 承载，带 66 内存形与寄存器形由本批承载；`0F 1E` 与 `F3 0F 1E` 的 `rdssp` 前缀不同、互不冲突；`0F 1F` 新增解码路径，`nop` 仍只认 `90`。审计候选与未定计数预计不变。
4. **被否决的方案与理由**：见 ADR-0152 §4——只补 44～63、补到 127、生成器模板、让 `nop` 接 `0F 1F`、`hint_nop0` 改指 prefetch、新建能力键、内存形记 `r`/`w`、调整既有行序。
5. **验证方式**：NASM 3.02 实测字节（ADR-0152 §2 表）+ NASM `preinsns.pl` 生成规则；单测正反例；矩阵 `same`；反汇编 DecCase + 往返；`check_insn_tables.py`；审计重新生成 + `--check`；Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0152-hint-nop-second-half.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-209-hint-nop-second-half.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-14.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、类型词、`BC` 标记或诊断码。
- 不得改动 `hint_nop1`～`hint_nop43`、`nop`、`prefetchnta` 六行或 `rdssp` 两行的编码与行序。
- 不得补 `hint_nop64` 及以上（NASM 3.02 拒绝）。
- 不得把 `hint_nop` 系列挂非空能力键，或给内存形记 `r`/`w`。
- 不得把 KeyLocker、TBM/XOP、AMX 或其它族混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：21 个 `ax` 代表形 + 边界正例，预期因 `AS121` 失败；同时删除 TC-206 的 `hint_nop0 ax`/`hint_nop44 ax` 负例，新增 `hint_nop64 ax` 负例。
- `tests/unit/test_lang_disasm.c`：DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增条目预期 tatum 侧 `AS121`。

### 绿阶段

- 追加 `insns.dat` 63 行与 `xref_access.dat` 21 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重新生成 + `--check` 逐字节复现；记录候选/未定实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0152 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存
- [x] 63 行数据 + 21 条 xref + 生成表（助记符 1562 → 1583、形式 3290 → 3353）
- [x] 单测/矩阵/反汇编/审计全绿
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际追加 63 行：`hint_nop0` 为 `0F18 /0`，`hint_nop44`～`47` 为 `0F1D /4`～`/7`，`hint_nop48`～`55` 为 `0F1E /0`～`/7`，`hint_nop56`～`63` 为 `0F1F /0`～`/7`；每个三行 `r16/m16`/`r32/m32`/`r64/m64`，能力键 `-`，xref 记 `a`。与方案一致，无编码偏离。
- 测试层面调整：TC-198 块的原边界负例 `hint_nop44 ax` 改为 `hint_nop64 ax`（44 已成为合法助记符）；TC-206 块的 `hint_nop0`/`hint_nop44` 负例删除，改为 `hint_nop0` 的宽度/类型/个数负例。
- 验证实测：红阶段 `test_lang_asm` 42/11934、`test_lang_disasm` 17/6368 失败、矩阵 `tc209-*` 32 条不符；绿阶段 **11974** / **6483**、矩阵 1070 条（1046 `same`、不符 0）；审计 102 / 599 不变且 `--check` 一致；Debug/Release 284/284；文档门禁全绿。
