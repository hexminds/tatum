---
id: TC-203
title: P20 第二十五批：AVX-512 FP16 遗留非转换（第二批）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0146
---

# TC-203 AVX-512 FP16 遗留非转换（第二批）

## 状态

Confirmed（2026-12-01，用户确认「按方案开工」：11 助记符 / 20 形式，
复用 `avx512fp16`）

## 目标

补 11 个助记符 / 20 个形式，全部挂既有 `avx512fp16` 能力键：

- 指数/缩放：`vgetexpph`（`TFV` + `m16bcst` `T2`）、`vgetexpsh`
  （`NDS.LIG.SAE.66.M6:43/r.T2`，三操作数）、`vscalefph`
  （`NDS.ER.66.M6:2C` 两行）、`vscalefsh`（`NDS.LIG.ER.66.M6:2D`）。
- 近似倒数：`vrcpph`/`vrsqrtph`（`66.M6:4C/4E`，各两行）、
  `vrcpsh`/`vrsqrtsh`（`LIG.66.M6:4D/4F`）。
- 分类：`vfpclassph`（`NP.0F3A:66` 四行：`TFV` + `L0/L1/L2`
  `BC8/16/32` 广播 `T2`）、`vfpclasssh`（`LIG.NP.0F3A:67/r+ib.T2`）。
- 标量搬移：`vmovsh` 三行（`NDS.LIG.F3.M5:10`、load、`11/s`）。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器与
反汇编器核心。不做 `vgetmantph/sh`、`vcmpph/sh`、`vminmaxph/sh`、
复数 FMA、AMX、KeyLocker。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01–INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX map 3/5/6、广播与元组）
- ADR：ADR-0146（本批）、ADR-0115 D5、ADR-0133、ADR-0134、ADR-0140
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告
  候选表剩余项

## 变更级别与理由

L2：新增 11 个语言可见助记符与 20 个编码形式，改变生成物；按
`change-control.md` §1 须有 Accepted ADR。既有 3138 个形式、81 个
能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 20 行，同助记符的多行相邻。
   - `tools/xref_access.dat`：追加 10 条访存分类（`vgetexpph`/
     `vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` 为 `- r`；`vgetexpsh`/
     `vscalefph`/`vscalefsh` 为 `- - r`；`vfpclassph`/`vfpclasssh` 为
     `- r -`；`vmovsh:2` 为 `w r`）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：20 个形式的期望字节、`{sae}`/
     `{er}`/`{k}{z}`/广播正反例、能力门控、`vgetexpsh` 两操作数拒收。
   - `tests/unit/test_lang_disasm.c`：11 个 DecCase + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：21 条 `same`，
     广播只用零位移（`vmovsh` 两操作数内存 load 与 `vmovss` 同口径，
     在 NASM 语法前置端受限，不入矩阵）。
   - 文档：ADR-0146 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `roadmap.md`、`development-status.md`、`development-log.md`、
     审计报告、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX `LIG`/`NDS`/`SAE`/`ER`/`NP`/`F3`、
   map 3/5/6、`TFV`/`T2`、`m16bcst`/`BC`、`imm8`、`k`、`vzx`、
   `xmm/m16`、`m16`。`vgetexpsh` 按 SDM 三操作数 NDS（vvvv=src1），
   与 NASM 可对拍。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节
   不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。新助记符
   受 `avx512fp16` 门控。`syntax-v0.1.md` 的「`vgetexp*` 标量两操作数」
   一句补限定：只适用已登记的 `vgetexpss/sd`，并登记为既有偏离。
4. **被否决的方案与理由**：见 ADR-0146 §4——挂 `avx10-2`、给
   `vrcp*`/`vrsqrt*` 加 NASM 独有的 `{sae}`、`vgetexpsh` 沿用两操作数、
   混入 `vgetmantph/sh` 等其余族、新增类型词。
5. **验证方式**：NASM 3.02 实测字节（ADR-0146 §2 表）+ SDM
   opcode/元组规则；`iced-x86` 1.22 不可解，不作判据；矩阵 `same`、
   单测 20 形式 + 反例、反汇编 11 条 + 往返、审计 `--check`、
   Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0146-avx512-fp16-nonconvert-second.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-203-avx512-fp16-nonconvert-second.md`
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
- `.ai/sessions/SESSION-20261201-04.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、
  能力键、类型词、`BC` 标记或诊断码。
- 不得把本批挂 `avx10-2` 或新建 FP16 专用键。
- 不得给 `vrcpph`/`vrcpsh`/`vrsqrtph`/`vrsqrtsh` 登记 `{sae}`。
- 不得改动既有 `vgetexpss/sd` 的两操作数编码或字节。
- 不得登记未经 SDM 依据的非零 `T2` disp8 字节。
- 不得修改既有 3138 个形式或任何既有字节。
- 不得把 `vgetmantph/sh`、`vcmpph/sh`、`vminmaxph/sh` 或复数 FMA
  混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：20 形式 + 正反例，预期先因 `AS121`
  失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：11 条 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：21 条，预期 tatum 侧
  `AS121`。

### 绿阶段

- 追加 `insns.dat` 20 行与 `xref_access.dat` 10 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵全量新增条目 `same`；单测绿；反汇编往返绿。
- 审计重生成 + `--check` 逐字节复现；候选 136 预计不变（本批助记符
  不在候选表），两侧成功/未定以实测为准并记入报告。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 各
  284/284；文档门禁全绿。

## DoD

- [x] ADR-0146 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存（asm 31/11553、disasm 21/5530、矩阵 22 条）
- [x] 20 行数据 + 10 条 xref + 生成表（1524 助记符 / 3158 形式）
- [x] 单测/矩阵/反汇编/审计全绿（11584 / 5670 / 921 条 / `--check`）
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动与方案一致：20 行数据、10 条 xref、11 个 DecCase 与
  20 个 asm 正例、10 个负例、21 条矩阵 `same`。
- 偏离项：`vmovsh xmm, m16` 的两操作数内存 load 在
  `--syntax nasm` 前置端被既有两操作数简写规则拒收（与 `vmovss`
  同口径），故矩阵不登记该条；默认语法与单测覆盖，非本批缺陷。
- 偏离项：`vgetexpsh` 按 SDM 三操作数登记，与既有
  `vgetexpss/sd` 的两操作数口径不同；旧两条未改，登记为既有
  已注册偏离、另案评估（ADR-0146 D4）。
