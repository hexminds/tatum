---
id: TC-204
title: P20 第二十六批：AVX-512 FP16 收尾补码（getmant / compare）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0147
---

# TC-204 AVX-512 FP16 收尾补码（getmant / compare）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0147 已置 Accepted）

## 目标

补 4 个助记符 / 6 个形式，全部挂既有 `avx512fp16` 能力键：

- `vgetmantph`：`TFV` + `m16bcst` `T2`，`NP.0F3A:26`。
- `vgetmantsh`：`NDS.LIG.SAE.NP.0F3A:27`，三操作数，`T2`。
- `vcmpph`：`NDS.SAE.NP.0F3A:C2` 两行（`TFV` + `m16bcst` `T2`）。
- `vcmpsh`：`NDS.LIG.SAE.F3.0F3A:C2`，`T2`。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器与反汇编器核心。不做 `vminmaxph/sh`、复数 FMA、掩码 VMOVW、TBM/XOP、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX 前缀、广播与元组）
- ADR：ADR-0147（本批）、ADR-0115 D5、ADR-0133、ADR-0140、ADR-0146
- 上游计划项：`docs/plan/roadmap.md` §12 P20「下一步候选」

## 变更级别与理由

L2：新增 4 个语言可见助记符与 6 个编码形式，改变生成物；按 `change-control.md` §1 须有 Accepted ADR。既有 3158 个形式、81 个能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 6 行（新 TC-204 注释块，同助记符多行相邻）。
   - `tools/xref_access.dat`：追加 4 条——`vgetmantph - r -`、`vgetmantsh - - r -`、`vcmpph - - r -`、`vcmpsh - - r -`。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：20 个正例（逐形式期望字节 + `{sae}`/`{k}{z}`/广播）与负例（能力门控、非 512 非标量的 `{sae}`、`vgetmantsh` 两操作数、缺 `imm8`、广播计数错误）。
   - `tests/unit/test_lang_disasm.c`：6 个 DecCase + 整段往返字符串。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：21 条 `same`（全部用 NASM 3.02 实测通过的写法，含 `{sae}`、广播、掩码）。
   - 文档：ADR-0147 与索引、`syntax-v0.1.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（重跑 `--check`）、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX `NP`/`F3`/`NDS`/`SAE`/`LIG`、map `0F3A`、`TFV`/`T2`、`m16`/`m16bcst`、`imm8`、`k`、`vzx`。`vgetmantsh` 按 SDM 三操作数 NDS；`vcmpsh` 单独用 `F3`，不照抄 `vcmpph` 的 `NP`。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。新助记符受 `avx512fp16` 门控。审计候选/未定预计不变（模板零操作数两侧都失败）。
4. **被否决的方案与理由**：见 ADR-0147 §4——沿用 `vgetexpph` 的 `66.M6`、`vcmpsh` 照抄 `NP`、给广播行登记 `SAE`、把 `vminmaxph/sh`/复数 FMA 混批。
5. **验证方式**：NASM 3.02 实测字节（ADR-0147 §2 表）+ SDM opcode/元组规则；`iced-x86` 1.22 不可解，不作判据；矩阵 21 条 `same`、单测正反例、反汇编 6 条 + 往返、`check_insn_tables.py`、审计 `--check`、Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0147-fp16-getmant-compare.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-204-fp16-getmant-compare.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-09.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、类型词、`BC` 标记或诊断码。
- 不得把本批挂 `avx10-2` 或新建 FP16 专用键。
- 不得给广播行登记 `{sae}`，或给非 512 打包形式放行 `{sae}`。
- 不得改动既有 `vgetmantps/pd/ss/sd`、`vcmpps/pd/ss/sd` 的编码或字节。
- 不得登记未经 NASM/SDM 核对的非零 `T2` disp8 字节。
- 不得把 `vminmaxph/sh`、复数 FMA 或掩码 VMOVW 混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：20 正例 + 10 负例，预期先因 `AS121`/`AS081` 失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：6 条 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：21 条，预期 tatum 侧 `AS121`。

### 绿阶段

- 追加 `insns.dat` 6 行与 `xref_access.dat` 4 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重生成 + `--check` 逐字节复现；预计 1142 / 136 / 599 不变。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 各 284/284；文档门禁全绿。

## DoD

- [x] ADR-0147 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存（`test_lang_asm` 21/11627、`test_lang_disasm` 7/5683）
- [x] 6 行数据 + 4 条 xref + 生成表（1528 助记符 / 3164 形式）
- [x] 单测/矩阵/反汇编/审计全绿（11648 / 5773 / 942 条 918 same / 1142-136-599 不变）
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动：`tools/insns.dat` 6 行、`tools/xref_access.dat` 4 条、重生成 `src/lang_insn_tables.h`；`test_lang_asm.c` 21 正例 + 11 负例、`test_lang_disasm.c` 6 DecCase + 整段往返、`nasm_syntax_matrix.py` 21 条 `tc204-*`；ADR-0147 置 Accepted（0.2）、README 索引 1.73、`syntax-v0.1.md`、`plan/roadmap.md`、`development-status.md`、`development-log.md`。
- 偏离项：128/256 位打包形式的单测改用 `cpu sapphirerapids` 取数（`avx512fp16` 预设不含 `avx512vl`，与 TC-203 同口径）；矩阵 `tc204-*` 只写 `bits 64`，由 NASM 默认能力集覆盖，未改数据行口径。
