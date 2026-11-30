---
id: TC-192
title: P20 第十五批：AVX512-FP16 标量转换
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0135
---

# TC-192 AVX512-FP16 标量转换

## 状态

Confirmed（2026-11-30，用户确认「全部 10 个」范围）

## 目标

补齐 AVX512-FP16 的 10 个标量转换助记符 / 20 个形式：
`vcvtsh2ss`、`vcvtss2sh`、`vcvtsh2sd`、`vcvtsd2sh`、
`vcvtsh2si`、`vcvtsh2usi`、`vcvttsh2si`、`vcvttsh2usi`、
`vcvtsi2sh`、`vcvtusi2sh`。全部 `EVEX.LIG`，W 位选择 32/64 位整数。
不新增编码种类、类型词、CPUID 键或诊断码。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02 生成物、INV-03 数据驱动、
  INV-04 行序、INV-08 跨平台同字节）
- 设计章节：`docs/design-insn-tables.md`（EVEX 元组、`NM`、ER/SAE）
- ADR：ADR-0135（本批，Proposed）、ADR-0134（FP16 向量转换与 FMA，
  前序）、ADR-0115 D5
- 上游计划项：`docs/plan/roadmap.md` §12「P20 补码」

## 变更级别与理由

L2：新增 10 个语言可见助记符与 20 个编码形式，改变 `insns.dat` 与
生成物内容；按 `change-control.md` §1 与 ADR-0115 D5 须有 Accepted
ADR。不改既有字节、公共 API、CLI 契约与诊断文案。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 20 行。
   - `tools/xref_access.dat`：追加 10 条。
   - `src/lang_insn_tables.h`：仅重新生成。
   - `tests/unit/test_lang_asm.c`：20 个形式的期望字节、W0/W1、
     `m32!`/`m64!` 与 `r32`/`r64`、ER/SAE 正反例、门控与负例。
   - `tests/unit/test_lang_disasm.c`：10 个助记符的 DecCase
     （覆盖 W0/W1、寄存器/内存、装饰符代表）+ 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：约 20 条 `same`。
   - 文档：ADR-0135 与索引、`design-insn-tables.md`、`roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、本卡、
     交接记录。
2. **取向**：复用既有 `vcvtsi2ss`/`vcvtss2si` 的写法——整数结果
   转换一行 `r32,xmm/m16` 或 `r64,xmm/m16`，带 `.NM`；整数源转换
   按 `m32!`/`m64!` 与 `r32`/`r64` 拆行，内存行带 `.T4`/`.T8`，
   寄存器行不带元组。四个浮点互转用 `xmm,xmm,xmm/m16`（或 `/m32`、
   `/m64`）。ER/SAE 按 ADR-0135 D1 表。不改 C 代码。
3. **兼容性与影响面**：既有 2803 个形式与字节零变化；`[isa]` 仍为
   71；反汇编按唯一数据源获得解码；新助记符与既有 `vcvtss*` 等
   名字不冲突。
4. **被否决的方案与理由**：见 ADR-0135 §3——`r32/m32` 合并、
   整数结果不加 `NM`、统一 `SAE`、并入前序卡、新增标量内存类型词。
5. **验证方式**：NASM 3.02 + iced-x86 1.22 实测字节（ADR-0135 §1）；
   矩阵约 20 条；单测覆盖 20 个形式与负例；反汇编 10 条 DecCase +
   往返；`check_insn_tables.py`；审计 `--check`；Debug/Release CTest
   全绿、构建零 warning。

## 允许改动的文件（白名单）

- `docs/adr/0135-avx10-fp16-scalar-convert.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-192-avx10-fp16-scalar-convert.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261130-32.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改既有形式的字节、行序与反汇编文本。
- 不得给整数目的/源转换加掩码或漏掉 `.NM`。
- 不得把 `vcvtsi2sh`/`vcvtusi2sh` 的内存与寄存器形式合并成
  `r32/m32`（会破坏 ER 的内存源拒绝）。
- 不得本批登记 BF16、NE-CONVERT 或 AVX10.2 专用项。
- 不得为通过测试更新 Golden、放宽判据、删用例或跳过测试。
- 未获提交授权不得提交；其余通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：
  - `tests/unit/test_lang_asm.c`：20 个形式各至少一条期望字节；
    W0/W1 的 `r32`/`r64`；`m16`/`m32`/`m64` 内存；`m32!`/`m64!`
    与 `r32`/`r64` 分行；`NM` 拒绝掩码；ER/SAE 正例与内存源拒绝；
    `vcvttsh2*` 只收裸 `{sae}`；`vcvtsh2ss`/`vcvtsh2sd` 只收裸
    `{sae}`；门控（`avx512fp16` 有、`icelake`/`zen4` 无）。
  - `tests/unit/test_lang_disasm.c`：10 个助记符的 DecCase，
    覆盖 W0/W1、寄存器/内存与装饰符代表；整段往返。
  - `tests/compare_nasm/nasm_syntax_matrix.py`：约 20 条 `same`。
- 红阶段命令与预期失败：先加矩阵与单测，跑
  `ctest -C Release -R "nasm_syntax_matrix|test_lang_asm|test_lang_disasm"`，
  预期新增助记符报 `AS121`、反汇编把 map 5/6 字节渲染成 `db`。
- 失败路径：
  - `vcvtsh2ss xmm0, xmm1, xmm2, {rn-sae}`（只收裸 `{sae}`）；
  - `vcvtss2sh xmm0, xmm1, xmm2, {sae}`（只收 ER）；
  - `vcvtsh2si eax, xmm1, {sae}`（只收 ER）；
  - `vcvttsh2si eax, xmm1, {rn-sae}`（只收 `{sae}`）；
  - `vcvtsh2si eax, xmm1{k1}`（无掩码位）；
  - `vcvtsi2sh xmm0, xmm1, dword [rax], {rn-sae}`（内存源不配 ER）；
  - `vcvtsh2si rax, xmm1, {sae}` 与 W 位不符的组合；
  - `cpu icelake`/`cpu zen4` 下 `vcvtsh2si` 的能力缺口。

## 验收

- [x] 红阶段：先写测试并看到失败（记录失败数）
- [x] 绿阶段：实现后相关测试全绿
- [x] 按 `AGENTS.md` §2.2「指令数据行/编码表」行执行：
      `gen_insn_tables.py` 重生成 + `check_insn_tables.py` +
      `nasm_diff_8086`/`iced_check_8086` + NASM/iced 逐字节核对 +
      完整 Debug/Release CTest
- [x] 生成物已重新生成并通过检查脚本
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 审计报告已刷新且 `--check` 逐字节一致
- [x] 无新增编译警告（Debug/Release `--clean-first` 各 0 条）
- [ ] 提交信息含 type 前缀与编号锚点（TC-192 / ADR-0135），待授权

## 需要同步的文档

- [ ] `docs/development-status.md`（快照与关键数字）
- [ ] `docs/development-log.md`（编年条目）
- [ ] `docs/design-insn-tables.md`（标量转换批次记录）
- [ ] `docs/adr/README.md`（索引加 0135）
- [ ] `docs/plan/roadmap.md`（P20 第十五批）
- [ ] 审计报告（重新生成）
- [ ] `.ai/sessions/SESSION-20261130-32.md`

## 实际改动 / 偏离项（完成后填写）

- 红阶段：`test_lang_asm` 30/10340 失败、`test_lang_disasm` 25/4062
  失败（新增助记符报 `AS121`，反汇编无法解码 map 5/6 字节）。
- 绿阶段：`tools/insns.dat` 追加 20 行、`tools/xref_access.dat` 追加
  10 条，`gen_insn_tables.py` 重生成 2823 形式 / 1381 助记符；
  `check_insn_tables.py` OK。
- 偏离项：ADR-0135 D1 表初稿未显式写 `NDS`，但四个浮点互转的第二个
  `xmm` 源经 `vvvv` 传递（NASM/iced 字节 P1 的 bit3 可证）。已把
  ADR-0135 升到 0.3，在 D1 表与口径里补 `NDS`；数据行写
  `EVEX.NDS.LIG...`。整数目的/源与 ADR 一致。
- 验证：矩阵 672 条（652 NASM 通过、648 `same`、0 不符）；
  `test_lang_asm` 10370、`test_lang_disasm` 4191；
  审计 1065/213/599 且 `--check` 一致；Debug/Release CTest 各
  284/284、构建零 warning。
