---
id: TC-191
title: P20 第十四批：AVX512-FP16 FMA 族
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0134
---

# TC-191 AVX512-FP16 FMA 族

## 状态

Confirmed（2026-11-30，用户确认「两张卡」方案）

## 目标

补齐 AVX512-FP16 的 30 个 FMA 助记符 / 48 个形式：
`vfmadd/vfmsub/vfnmadd/vfnmsub` 的 `132/213/231` × `ph/sh`，
以及 `vfmaddsub/vfmsubadd` 的 `132/213/231` × `ph`。
全部为 EVEX map 6、66、W0；打包 `ph` 带 `m16bcst` 广播与 `ER`，
标量 `sh` 为 `LIG` + `m16` + `ER`。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-08 跨平台同字节）
- 设计章节：`docs/design-insn-tables.md`（EVEX 元组、广播、ER/SAE、
  FMA3 批次记录）
- ADR：ADR-0134（本批，Proposed）、ADR-0133（map 5/6 与 `m16bcst`
  地基）、ADR-0115 D5（候选补码须另开 ADR/TC）
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 30 个语言可见助记符与 48 个编码形式，改变 `insns.dat` 与
生成物内容；按 `change-control.md` §1 与 ADR-0115 D5 须有 Accepted
ADR。不改既有字节、公共 API、CLI 契约与诊断文案。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾按 ADR-0134 D2 追加 6 个 `$group` 与
     9 条模板行（展开 48 个形式）。
   - `tools/xref_access.dat`：追加 30 条 `- - r`。
   - `src/lang_insn_tables.h`：仅重新生成。
   - `tests/unit/test_lang_asm.c`：表驱动覆盖 48 个形式、广播 disp8
     （`T2`）、高位寄存器、`{rn-sae}` 正反例与门控负例。
   - `tests/unit/test_lang_disasm.c`：30 个助记符各至少一条 DecCase
     （含广播与 `{rn-sae}` 代表）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 45 条 `same`。
   - 文档：同 TC-190（ADR-0134、`design-insn-tables.md`、`roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、
     本卡、交接记录）。
2. **取向**：沿用既有 FMA3 的 `$group` + `{p}` 操作码替换；只把
   编码空间换成 `EVEX.*.66.M6`，广播换成 `m16bcst`/`T2`，标量
   换成 `LIG`/`m16`。`ph` 的打包行用 `vzx` 覆盖三宽度，`sh` 用
   `xmm`；ER 与 `{sae}` 的权限完全复用既有 `f->er` 规则。不新增
   诊断码、类型词、CPUID 键，不改 C 代码。
3. **兼容性与影响面**：既有 FMA3 的 156 个形式与字节零变化；
   `[isa]` 仍为 71；反汇编按唯一数据源自动获得解码；新增助记符
   `*ph/*sh` 与既有 `*ps/*pd/*ss/*sd` 名字不冲突。
4. **被否决的方案与理由**：见 ADR-0134 §3——不逐条写 48 行而用
   `$group`、不用 VEX 行（FP16 无 VEX 形态）、不与转换族合卡。
5. **验证方式**：NASM 3.02 + iced-x86 1.22 实测字节（ADR-0134 §1）；
   矩阵约 45 条；单测覆盖 48 个形式与负例；反汇编 30 条 DecCase +
   往返；`check_insn_tables.py`；审计 `--check`；Debug/Release CTest
   全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0134-avx10-fp16-convert-fma.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-190-avx10-fp16-convert.md`
- `.ai/task-cards/TC-191-avx10-fp16-fma.md`
- `tools/insns.dat`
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
- `.ai/sessions/SESSION-20261130-31.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改既有 FMA3 形式的字节、行序与反汇编文本。
- 不得给 `ph` 标量形式的 `addsub/subadd` 补行（SDM 无此形式）。
- 不得把广播写成 `m32bcst`/`m64bcst`，不得省略 `T2`。
- 不得接受裸 `{sae}` 或允许广播与 ER 并存。
- 不得本批登记转换族、BF16 或 AVX10.2 专用项。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：30 个助记符各至少一条期望字节；
    打包 `ph` 的三宽度与 `{1to8/16/32}` 广播；标量 `sh` 的 `m16`
    与高位寄存器；`{rn-sae}` 只在 512 位打包与标量上成立；
    广播 disp8（`[rax+2]`→`01`、`[rax+64]`→`20`）。
  - `tests/unit/test_lang_disasm.c`：30 条 DecCase（含广播与
    `{rn-sae}` 代表）+ 整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 45 条 `same`。
- 红阶段命令与预期失败：先加矩阵与单测，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`，
  预期新增助记符报 `AS121`、反汇编把 map 6 字节渲染成 `db`。
- 失败路径：
  - `vfmadd132ph zmm0, zmm1, zmm2, {sae}`（FMA 属 ER，只收舍入族）；
  - `vfmadd132sh xmm0, xmm1, dword [rax]`（源须 `m16`）；
  - `vfmadd132ph zmm0, zmm1, zmm2, {rn-sae}` 配内存源（舍入要求
    寄存器源）；
  - `vfmadd132ph zmm0, zmm1, word [rax]{1to16}`（广播数量不符）；
  - `vfmaddsub132sh`（SDM 无此形式）；
  - `cpu icelake` 下 `vfmadd132ph`、`cpu zen4` 下 `vfmadd132ph` 的
    能力缺口；
  - 128/256 位形式在无 `avx512vl` 的 `cpu avx512fp16` 下报 VL 缺口。

## 验收

- [x] 红阶段：先写测试并看到失败（记录失败数：asm 102、disasm 49）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-191 / ADR-0134），待授权

## 需要同步的文档

- [ ] `docs/development-status.md`（快照与关键数字）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/design-insn-tables.md`（FMA FP16 批次记录）
- [ ] `docs/adr/README.md`（索引加 0134）
- [ ] `docs/plan/roadmap.md`（P20 第十四批）
- [ ] `docs/syntax-v0.1.md`（登记新助记符口径）
- [ ] 审计报告（重新生成）
- [ ] `.ai/sessions/SESSION-20261130-31.md`

## 实际改动 / 偏离项（完成后填写）

- 实际追加 6 个 `$group` + 9 条模板（展开 48 行 / 30 助记符）；
  `tools/xref_access.dat` 追加 30 条 `- - r`；编码器/反汇编器零改动。
- 单测：`test_lang_asm` 新增 96 条表驱动 + 6 条 disp8/高位寄存器 +
  8 条门控/负例；`test_lang_disasm` 新增 48 条 DecCase + 30 条往返。
- 矩阵：新增 96 条 FMA `same`，全部逐字节相同；无 NASM 缺口。矩阵
  总数 471→652（含 TC-190 的 85 条）。
- 审计：FMA 形态未被模板覆盖，候选数变化全部来自 TC-190（250→213）。
- 偏离项：`test_lang_asm` 的广播 disp8 期望按 tatum 的 `T2` 写
  （`+2`→`01`、`+4`→`02`），不按 NASM 的 4 字节刻度；与 BUG-040
  的判责一致。
