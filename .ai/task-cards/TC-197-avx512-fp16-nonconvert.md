---
id: TC-197
title: P20 第二十批：AVX-512 FP16 遗留非转换指令
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0140
---

# TC-197 AVX-512 FP16 遗留非转换指令

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：10 助记符 / 14 形式，
复用 `avx512fp16`）

## 目标

补 10 个助记符 / 14 个形式，全部挂既有 `avx512fp16` 能力键：

- 比较：`vcomish`、`vucomish`（各 1 行，`EVEX.LIG.NM.SAE.NP.M5:2F/2E`，
  `xmm,xmm/m16`，`T2`，无掩码，`{sae}` 可选）。
- 归约/缩放：`vreduceph`、`vrndscaleph`（各 2 行：`TFV` +
  `m16bcst` `T2`）、`vreducesh`、`vrndscalesh`（各 1 行，
  `xmm,xmm/m16,imm8`，`T2`），`NP.0F3A` 的 `56/57/08/0A`。
- 复数乘法：`vfcmulcsh`、`vfmulcsh`（各 1 行 `xmm,xmm,xmm/m32`，
  `T4`）、`vfcmulcph`、`vfmulcph`（各 2 行 `TFV` + `m32bcst`
  `T4`），`MAP6` 的 `D7`/`D6`，共轭 `F2`、非共轭 `F3`。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器
与反汇编器核心。不做 `vgetexpph` 等其余 FP16 遗留、复数 FMA、
AMX/KeyLocker/`movrs`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX map 3/5/6、广播与元组）
- ADR：ADR-0140（本批）、ADR-0115 D5、ADR-0133、ADR-0134、
  ADR-0138（明确排除本族）、ADR-0139
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告候选
  `vcomish`/`vfmulc*`/`vrndscaleph`

## 变更级别与理由

L2：新增 10 个语言可见助记符与 14 个编码形式，改变生成物；按
`change-control.md` §1 须有 Accepted ADR。既有 3024 个形式、76 个
能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 14 行，同助记符的 2 行相邻。
   - `tools/xref_access.dat`：追加 10 条访存分类（比较 `- r`、
     归约 `- r -`、复数乘 `- - r`）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：14 个形式的期望字节、`{sae}`/
     `{k}{z}`/广播正反例、能力门控与两操作数简写。
   - `tests/unit/test_lang_disasm.c`：10 个 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 10 条 `same`，
     广播只用零位移。
   - 文档：ADR-0140 与索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX `LIG`/`NM`/`NDS`/`SAE`、
   `NP`/`F2`/`F3`、map 3/5/6、`TFV`/`T2`/`T4`、`m16bcst`/
   `m32bcst`、`imm8`。两操作数简写走既有 ADR-0074 D3 路径，
   不加数据行。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节
   不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。新助记符
   受 `avx512fp16` 门控。
4. **被否决的方案与理由**：见 ADR-0140 §4——挂 `avx10-2`/新建键、
   为两操作数简写单列数据行、补 NASM 不支持的 `{sae}`/`{er}`、
   混入其余 FP16 遗留、在编码器里查 #UD。
5. **验证方式**：NASM 3.02 实测字节（ADR-0140 §2 表）+ SDM
   opcode/元组规则；`iced-x86` 1.22 不可解，不作判据；矩阵 `same`、
   单测 14 形式 + 反例、反汇编 10 条 + 往返、审计 `--check`、
   Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0140-avx512-fp16-nonconvert-leftovers.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-197-avx512-fp16-nonconvert.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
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
- `.ai/sessions/SESSION-20261130-37.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、
  能力键、类型词、`BC` 标记或诊断码。
- 不得把本批挂 `avx10-2` 或新建 FP16 专用键。
- 不得登记 NASM 无法逐字节核验的 `{sae}`/`{er}` 形式。
- 不得在矩阵里登记未经 SDM 依据的非零 `T2` disp8 字节。
- 不得修改既有 3024 个形式或任何既有字节。
- 不得把其余 FP16 遗留族或复数 FMA 混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：14 形式 + 正反例，预期先因 `AS121`
  失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：10 条 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 10 条，预期 tatum 侧
  `AS121`。

### 绿阶段

- 追加 `insns.dat` 14 行与 `xref_access.dat` 10 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵全量新增条目 `same`；单测绿；反汇编往返绿。
- 审计重生成 + `--check` 逐字节复现，候选 174→169（实测为准）。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 各
  284/284；文档门禁全绿。

## DoD

- [ ] ADR-0140 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] 14 行数据 + 10 条 xref + 生成表
- [ ] 单测/矩阵/反汇编/审计全绿
- [ ] 文档与数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交
