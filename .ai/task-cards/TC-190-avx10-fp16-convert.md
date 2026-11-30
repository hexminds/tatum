---
id: TC-190
title: P20 第十四批：AVX512-FP16 向量转换族
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0134
---

# TC-190 AVX512-FP16 向量转换族

## 状态

Confirmed（2026-11-30，用户确认「两张卡」方案）

## 目标

补齐 AVX512-FP16 的 22 个向量转换助记符 / 132 个形式：
`vcvtph2psx`、`vcvtph2pd`、`vcvtph2dq/udq/qq/uqq/w/uw`、
`vcvttph2dq/udq/qq/uqq/w/uw`、`vcvtps2phx`、`vcvtpd2ph`、
`vcvtdq2ph/udq2ph/qq2ph/uqq2ph`、`vcvtw2ph/uw2ph`。
不新增编码种类、类型词或 CPUID 键，只追加数据行、访存分类与测试。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-08 跨平台同字节）
- 设计章节：`docs/design-insn-tables.md`（EVEX 元组、广播、ER/SAE）
- ADR：ADR-0134（本批，Proposed）、ADR-0133（map 5/6 与 `m16bcst`
  地基）、ADR-0115 D5（候选补码须另开 ADR/TC）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 22 个语言可见助记符与 132 个编码形式，改变 `insns.dat` 与
生成物内容；按 `change-control.md` §1 与 ADR-0115 D5 须有 Accepted
ADR。不改既有字节、公共 API、CLI 契约与诊断文案。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾按 ADR-0134 D1 追加 132 行；22 个助记符
     每个 6 行（L0/L1/L2 非广播 + 三档广播）。
   - `tools/gen_insn_tables.py`：`BCST_FLAGS` 增加 `BC32`（值 32），
     供 `m16bcst` 的 `{1to32}` 五条 512 位打包行使用；其余逻辑不变。
   - `tools/xref_access.dat`：追加 22 条 `- r`。
   - `src/lang_insn_tables.h`：仅重新生成。
   - `tests/unit/test_lang_asm.c`：表驱动覆盖 132 个形式、广播 disp8、
     高位寄存器、ER/SAE 正反例与门控负例。
   - `tests/unit/test_lang_disasm.c`：每个助记符至少一条 DecCase
     （覆盖 L0/L1/L2 与广播代表）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 60 条，NASM 接受者
     逐字节 `same`；`vcvtudq2ph`/`vcvtuqq2ph` 的 512 位 ER 两条按
     BUG-041 做单侧断言。
   - 文档：ADR-0134 与索引、`design-insn-tables.md` 批次记录、
     `syntax-v0.1.md`（如需登记新助记符口径）、`roadmap.md`、
     `development-status.md`、`development-log.md`、
     `reference/sources.md`（BUG-041）、审计报告、本卡、交接记录。
2. **取向**：复用 ADR-0133 的 map 5/6、`m16bcst`、`avx512fp16` 与
   既有 `BC2/BC4/BC8/BC16/BC32`、`ER/SAE`、`T2/T4/T8/T16/T32/T64`；
   转换形状按 ADR-0134 D1 的五类展开，元组取内存一侧实际宽度；
   收窄转换的目的仍在 `ModRM.reg`，统一 `/r`。不新增诊断码，
   不特判助记符，不改编码器与反汇编器判定逻辑。
3. **兼容性与影响面**：既有 2623 个形式的字节与行序不变；`[isa]`
   仍为 71；反汇编对既有字节的分派不变。新增助记符只追加在表尾，
   不与既有前缀冲突（`vcvtph2ps` 等 F16C/AVX512F 行保持原样）。
4. **被否决的方案与理由**：见 ADR-0134 §3——`vzx` 单行、广播不写
   `BC`、复用 F16C 窄侧元组、用 `$group` 压缩转换、与 FMA 合卡、
   因 NASM 缺陷放弃两条 ER 形式。
5. **验证方式**：NASM 3.02 + iced-x86 1.22 实测字节（ADR-0134 §1 与
   D1 表）；矩阵约 60 条；单测覆盖 132 个形式与负例；反汇编约 70 条
   DecCase + 往返；`check_insn_tables.py`；审计 `--check`；
   Debug/Release CTest 全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0134-avx10-fp16-convert-fma.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-190-avx10-fp16-convert.md`
- `.ai/task-cards/TC-191-avx10-fp16-fma.md`
- `tools/insns.dat`
- `tools/gen_insn_tables.py`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/design-insn-tables.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/reference/sources.md`
- `.ai/bug-log.md`
- `.ai/sessions/SESSION-20261130-31.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改既有形式的字节、行序、既有键位序与反汇编文本。
- 不得把转换形状特判进 C 代码而不进数据表（INV-03）。
- 不得省略广播行的 `BC<N>`，不得用 `m32bcst`/`m64bcst` 冒充
  `m16bcst`。
- 不得把 `vcvtudq2ph`/`vcvtuqq2ph` 的 ER 形式按 NASM 的拒绝删掉。
- 不得本批登记标量转换、BF16 转换或 AVX10.2 专用项。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：D1 的 132 个形式各至少一条期望字节；
    形状 A/B/C/D/E 各覆盖 L0/L1/L2 与三档广播；广播 disp8
    （`T2`：`[rax+2]`→`01`、`[rax+4]`→`02`；`T4`/`T8`/`T64` 各一例）；
    高位寄存器（`xmm16`/`ymm31`/`zmm31`）；L2 的 ER/SAE 正例。
    目的恒为 `xmm` 的 L1/L2 非广播内存形式无法用源码宽度词唯一
    选中，只测能由目的宽度或 `BC` 唯一确定的形式（见 ADR-0134 D1）。
  - `tests/unit/test_lang_disasm.c`：22 个助记符的 DecCase，覆盖
    L0/L1/L2 与广播代表；收窄/加宽的内存尺寸词与寄存器宽度往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 60 条 `same`；
    `vcvtudq2ph ymm0, zmm1, {rn-sae}` 与
    `vcvtuqq2ph xmm0, zmm1, {rn-sae}` 按 BUG-041 单侧断言。
- 红阶段命令与预期失败：先加矩阵与单测，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`，
  预期新增助记符报 `AS121`、反汇编把 map 5/6 字节渲染成 `db`。
- 失败路径：
  - `vcvtph2dq zmm0, zmm1`（源应为半宽 `ymm`）；
  - `vcvtph2psx zmm0, dword [rax]{1to16}`（2 字节元素不符）；
  - `vcvtdq2ph xmm0, zmm1`（512 位目的应为 `ymm`）；
  - `vcvtph2dq zmm0, ymm1, {sae}`（舍入转换只收 `{rn-sae}` 一族）；
  - `vcvttph2dq zmm0, ymm1, {rn-sae}`（截断转换只收裸 `{sae}`）；
  - `vcvtps2phx ymm0, zmm1, {rn-sae}` 配内存源（舍入要求寄存器源）；
  - `cpu icelake` 下 `vcvtph2dq`、`cpu zen4` 下 `vcvtph2dq` 的能力缺口；
  - 128/256 位形式在无 `avx512vl` 的 `cpu avx512fp16` 下报 VL 缺口。

## 验收

- [x] 红阶段：先写测试并看到失败（记录失败数：asm 147、disasm 133）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-190 / ADR-0134），待授权

## 需要同步的文档

- [ ] `docs/development-status.md`（快照与关键数字）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/design-insn-tables.md`（转换形状、`BC` 用法、批次记录）
- [ ] `docs/adr/README.md`（索引加 0134）
- [ ] `docs/plan/roadmap.md`（P20 第十四批）
- [ ] `docs/syntax-v0.1.md`（登记新助记符口径）
- [ ] `docs/reference/sources.md`（BUG-041）
- [ ] `.ai/bug-log.md`（BUG-041）
- [ ] 审计报告（重新生成）
- [ ] `.ai/sessions/SESSION-20261130-31.md`

## 实际改动 / 偏离项（完成后填写）

- 实际追加 132 行（22 助记符 × 6），形式 2623→2803；`tools/xref_access.dat`
  追加 22 条 `- r`；`BCST_FLAGS` 增加 `BC32`（值 32），其余生成逻辑未改；
  编码器/反汇编器零改动。
- 单测：`test_lang_asm` 9746→10284（新增 132 条表驱动、14 条 disp8/高位
  寄存器、4 条门控、10 条负例）；`test_lang_disasm` 2769→4013（新增
  132 条 DecCase + 22 条往返）。
- 矩阵：新增 85 条转换 `same`，全部逐字节相同；10 条 NASM 3.02 缺口
  （BUG-041）不入矩阵，由单测按 iced 字节覆盖。矩阵总数 471→652。
- 审计：两侧成功 1028→1065、候选 250→213、未定 599，`--check` 复现。
- 偏离项 1：实施前发现 `m16bcst` 的 `{1to32}` 需要 `BC32`，已先改
  ADR-0134 D3 与本卡白名单（增加 `tools/gen_insn_tables.py`），再写数据。
- 偏离项 2：D/E 形状中目的恒为 `xmm` 的 L1/L2 非广播内存形式无法用
  源码宽度词唯一选中；测试只覆盖目的宽度或 `BC` 唯一确定的形式，
  已在 ADR-0134 D1 记录并与 `vcvtpd2ps xmm, ymm/m256` 先例对齐。
- 偏离项 3：NASM 3.02 拒绝 10 条形式（BUG-041），按 BUG-038 先例
  排除出 `same` 并保留单测字节断言，不删合法形式。
