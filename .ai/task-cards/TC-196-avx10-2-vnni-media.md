---
id: TC-196
title: P20 第十九批：AVX10.2 整数 VNNI 与媒体指令
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0139
---

# TC-196 AVX10.2 整数 VNNI 与媒体指令

## 状态

Confirmed（2026-11-30，用户确认「按方案开工」：14 助记符 / 29 形式）

## 目标

补齐 AVX10.2 的整数 VNNI 与媒体族，共 14 个助记符 / 29 个形式：

- **VNNI-INT8（6 个助记符 / 12 个形式）**：
  `vpdpbssd`、`vpdpbssds`、`vpdpbsud`、`vpdpbsuds`、`vpdpbuud`、
  `vpdpbuuds`。EVEX、`{k}{z}`、`m32bcst`（`T4`），无 ER/SAE。
- **VNNI-INT16（6 个助记符 / 12 个形式）**：
  `vpdpwsud`、`vpdpwsuds`、`vpdpwusd`、`vpdpwusds`、`vpdpwuud`、
  `vpdpwuuds`。EVEX、`{k}{z}`、`m32bcst`（`T4`），无 ER/SAE。
- **VDPPHPS（1 个助记符 / 2 个形式）**：EVEX、`{k}{z}`、
  `m32bcst`（`T4`），无 ER/SAE。
- **VMPSADBW（1 个助记符 / 3 个形式）**：AVX2 的 VEX `xmm`/`ymm`
  两行（无掩码、无广播）+ AVX10.2 的 EVEX `vzx` 一行（掩码、无广播），
  `+imm8`。

新增 `avx10vnniint8`、`avx10vnniint16` 两个能力键（父 `avx10-2`），
`[isa]` 74 → 76。`vdpphps` 与 VMPSADBW 的 EVEX 行挂既有 `avx10-2`；
VMPSADBW 的 VEX 行分别挂 `avx`、`avx2`。不新增 CPU 型号预设、类型词、
`BC` 标记或诊断码，不改编码器/反汇编器核心逻辑。

**本批不做** AVX-VNNI-INT8/16 的 VEX 形式（12 个助记符 / 24 个形式，
属另一族，需另建 VEX 能力键）；也不做 AMX、KeyLocker 等。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-02、INV-03、INV-04、
  INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX map、广播与元组）、
  `docs/syntax-v0.1.md` §9.7
- ADR：ADR-0139（本批）、ADR-0133（EVEX map 与 `m32bcst`）、
  ADR-0136（`avx10-1`/`avx10-2`、AVX10.2 无 iced 基线）、
  ADR-0137（AVX10 专用键的建法）、ADR-0138（AVX10.2 浮点非转换、
  `avx10-2` 判据）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」；审计报告候选
  与 NASM 3.02 手册 Appendix F.1.111

## 变更级别与理由

L2：新增 14 个语言可见助记符与 29 个编码形式，改变 `insns.dat`、
`cpus.dat` 与两份生成物；按 `change-control.md` §1 须有 Accepted ADR。
既有 2995 个形式、74 个能力键与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/cpus.dat`：`[isa]` 末尾追加 `avx10vnniint8`、
     `avx10vnniint16` 两键（父 `avx10-2`，`ortho 64`）。
   - `tools/insns.dat`：末尾追加 29 行。VPDPB* 与 `vdpphps` 各两条
     （`vzx,vzx,vzx/mvzx` + `vzx,vzx,m32bcst`）；`vmpsadbw` 三行，
     **VEX xmm/ymm 在前、EVEX 在后**。
   - `tools/xref_access.dat`：追加 14 条（12 条 VPDPB* 与 `vdpphps`
     为 `- - r`，`vmpsadbw` 为 `- - r -`）。
   - 生成物：跑 `gen_cpu_tables.py` 与 `gen_insn_tables.py`，
     `src/lang_cpu_tables.h`、`src/lang_insn_tables.h` 重新生成。
   - `tests/unit/test_lang_asm.c`：29 个形式的期望字节；掩码、
     广播、`{z}`、`vmpsadbw` 广播负例、`{sae}` 负例、门控。
   - `tests/unit/test_lang_disasm.c`：14 个助记符 DecCase（含
     VEX/EVEX 两种 `vmpsadbw`、掩码、广播、`imm8`）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 29 条 `same`，
     广播只用零位移；`vmpsadbw` 覆盖 xmm/ymm（VEX）与 zmm（EVEX）。
   - 文档：ADR-0139 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `roadmap.md`、`development-status.md`、`development-log.md`、
     `.ai/bug-log.md`（如需）、审计报告、本卡、交接记录。
2. **取向**：纯数据补码。复用 EVEX 现有 0F38/0F3A map、`vzx`、
   `mvzx`、`m32bcst`、`TFV`/`T4`、`NDS`、掩码与 `+ib`；`vmpsadbw`
   复用 VEX `NDS.66.0F3A` 与 `xmm/m128`、`ymm/m256`。
3. **兼容性与影响面**：只在 `cpus.dat`、`insns.dat`、`xref_access.dat`
   末尾追加，既有行序与形式不受影响；既有字节、`--show-config`
   Golden、能力键位序不变。新增两键追加在 `[isa]` 末尾，位序后移
   只影响新增键自身。
4. **被否决的方案与理由**：见 ADR-0139 §3——VPDPB* 直接挂 `avx10-2`、
   复用 `avx512vnni`、命名 `avxvnniint8`（父 `avx10-2`）、只登记
   VMPSADBW EVEX、并入 VEX AVX-VNNI-INT8/16、给这批加 `{sae}` 或
   `vmpsadbw` 广播。
5. **验证方式**：VEX `vmpsadbw` 用 NASM 3.02 + iced-x86 1.22 双判据；
   AVX10.2 EVEX 字节 iced-x86 1.22 为 `(bad)`，按 ADR-0136/0138 先例
   用 NASM 3.02 + SDM 字段/元组规则；矩阵约 29 条；单测覆盖 29 个
   形式与负例；反汇编 14 条 + 往返；`check_insn_tables.py`；审计
   重生成与 `--check`；Debug/Release CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0139-avx10-2-vnni-media.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-196-avx10-2-vnni-media.md`
- `tools/cpus.dat`
- `src/lang_cpu_tables.h`（仅重新生成）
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
- `.ai/bug-log.md`
- `.ai/sessions/SESSION-20261130-36.md`

## 明确禁止

- 不得手改 `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`；
  只能跑生成器。
- 不得新增或修改其它能力键、CPU 型号预设、类型词、`BC` 标记或
  诊断码。
- 不得登记 AVX-VNNI-INT8/16 的 VEX 形式。
- 不得把 VPDPB* 挂到 `avx10-2`/`avx512vnni`；`vdpphps` 与 EVEX
  `vmpsadbw` 不新开键。
- 不得给本批 EVEX 行为加 `ER`/`SAE`；不得给 `vmpsadbw` 加广播。
- 不得调整 `vmpsadbw` 的 VEX/EVEX 行序（VEX 必须在前）。
- 不得跟随 NASM 的 4 字节 disp8 刻度（BUG-040/BUG-042）；16 位广播
  统一 `.T2`。
- 不得修改既有 2995 个形式或任何既有字节。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：29 个形式的表驱动用例与负例，预期
  先因 `AS121` 失败；记录失败数。
- `tests/unit/test_lang_disasm.c`：14 条 DecCase 与整段往返，预期
  解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 29 条，预期 tatum
  侧 `AS121`。

### 绿阶段

- `tools/cpus.dat` 追加 2 键、`tools/insns.dat` 追加 29 行、
  `tools/xref_access.dat` 追加 14 条，重生成两份表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- `nasm_syntax_matrix.py` 全量，新增条目逐字节 `same`。
- 审计报告重新生成并 `--check`。
- Debug/Release `--clean-first` 重建零 warning，CTest 全绿。
- `check_docs.py`、`doc_version.py --check`、`gen_test_docs.py --check`。

## DoD

- [x] 红阶段：先写测试并看到失败（记录失败数）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_cpu_tables.py` + `gen_insn_tables.py` + `check_insn_tables.py`
      + NASM 逐字节核对 + 完整 Debug/Release CTest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-196 / ADR-0139），待授权

## 实际改动 / 偏离项

### 实际改动

- `tools/cpus.dat`：`[isa]` 末尾追加 `avx10vnniint8`、
  `avx10vnniint16` 两键（父 `avx10-2`）。
- `tools/insns.dat`：末尾追加 29 个数据行与 1 行注释；
  `vmpsadbw` 的 VEX 两行在 EVEX 行之前。
- `tools/xref_access.dat`：追加 14 条访存分类。
- 生成物：`gen_cpu_tables.py`（76 键）、`gen_insn_tables.py`
  （3024 形式 / 1471 助记符）重新生成。
- 测试：`test_lang_asm` 11006→**11106**（29 个形式 + 掩码/广播/
  disp8/门控/负例）；`test_lang_disasm` 4854→**5026**（14 条
  DecCase + 装饰符代表 + 整段往返）；`nasm_syntax_matrix.py`
  774→**803**（新增 29 条，0 条不符）。
- 文档：ADR-0139（Accepted 0.2）与索引、`syntax-v0.1.md`、
  `design-insn-tables.md`、`roadmap.md`、`development-status.md`、
  `development-log.md`、审计报告（0.6→0.7，计数不变）、交接记录
  `SESSION-20261130-36.md`。

### 偏离项

1. **助记符数 15 → 14**：起草时把 12 条 VPDPB* + `vdpphps` +
   `vmpsadbw` 误记为 15；用户批准的是同一批指令与 29 个形式，
   实际集合未变。ADR、本卡、索引与状态已按 14 修正。
2. **审计候选不减**：`vpdpbssd` 六条、`vmpsadbw` 与 `vdpphps`
   原本在「未定」；固定模板覆盖不到三操作数广播与四操作数
   `+imm8` 形态。两侧成功 1104、候选 174、未定 599 均不变。
   ADR-0139 §4 已按实测改写。
3. **红阶段失败数**：`test_lang_asm` 38、`test_lang_disasm` 26
   （含新增用例与既有往返用例）。
