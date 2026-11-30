---
id: TC-202
title: P20 第二十四批：零扩展部分向量拷贝
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0145
---

# TC-202 零扩展部分向量拷贝

## 状态

Confirmed（2026-12-01T01:44:48+08:00，用户确认「按方案开工」：
四行数据 + 一条 xref，全部挂现有 `avx10-2`；掩码 VMOVW 另批）

## 目标

按 NASM 3.02 手册 F.1.114 补齐零扩展部分向量拷贝的四个形态：
`vmovd xmm,xmm`、`vmovw xmm,xmm`、`vmovw xmm,r16/m16`、
`vmovw r16/m16,xmm`。新增 **4 个数据行**、**1 条 xref 分类**，
不新增能力键，不改编码器/反汇编器源码、既有字节与诊断码。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02、INV-04、INV-06）
- 设计章节：`docs/design-insn-tables.md`（EVEX MAP5 / pp / `/s` /
  `NM` / 生成物 `.kind`）
- ADR：ADR-0145（本批，Proposed）、ADR-0002、ADR-0054、
  ADR-0115 D5、ADR-0133、ADR-0136
- 上游事实：NASM 3.02 手册 F.1.84 / F.1.103 / F.1.114 与
  `temp/probe-zeroext.py` 逐字节实测（ADR-0145 §1）

## 变更级别与理由

L2：新增一个助记符与四条 EVEX 数据行，语言可见能力增强；但只加
数据、复用已有 `avx10-2` 键，不改编码模型、公共 API/CLI 契约或
诊断码。需 ADR Accepted 后才能落地。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：在既有 `vmovd` EVEX(66) 行后追加一行
     `vmovd xmm,xmm`（`EVEX.NM.F3.0F:7E/r.T4`）；随后紧跟
     `vmovw` 三行（`F3.M5:6E/r`、`66.M5:6E/r`、`66.M5:7E/s`，
     均 `EVEX.NM.*.T2`），四行键均为 `avx10-2`。
   - `tools/xref_access.dat`：新增 `vmovw   w r`；`vmovd`
     已有 `w r` 不改。
   - `src/lang_insn_tables.h`：只跑 `tools/gen_insn_tables.py`
     重新生成，不手改。
   - `tests/unit/test_lang_asm.c`：四条形式 × 寄存器/内存/高
     寄存器期望字节；`vmovd` 的 VEX 与 EVEX(66) 守卫；能力门控
     与掩码负例。
   - `tests/unit/test_lang_disasm.c`：四条新编码各一个 DecCase
     + 整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：`tc202-*` 用例，
     期望与 NASM 3.02 全 `same`，另含两条 `vmovd` 守卫。
   - 文档：ADR-0145 转正与索引、`syntax-v0.1.md`、
     `design-insn-tables.md`、`plan/roadmap.md`、
     `development-status.md`、`development-log.md`、审计报告、
     `.ai/sessions/SESSION-20261201-03.md`。
2. **取向**：纯数据补行；向量源形式靠 pp=F3 与既有 66 行区分，
   `xmm` 固定 128 位决定 LL=0，`NM` 拒绝装饰符；反汇编由唯一
   数据源自动获得解码。`vmovd` 的 r/m32 源沿用既有 EVEX(66) 行，
   不新增类型词。
3. **兼容性与影响面**：`cpu all`、默认方言、既有 VEX/EVEX
   `vmovd` 字节与所有矩阵条目零变化；不新增诊断码、不改 CLI。
   预期助记符 1512 → 1513、形式 3134 → 3138、能力键仍 81、
   `xref_access.dat` 多一行。
4. **被否决的方案与理由**：见 ADR-0145 §3——VMOVW 改挂
   `avx512fp16`、补掩码形态、扩 `avx10-2` 父级、新开能力键、
   新增 `xmm/r32/m32` 类型词、改编码器按 pp 选择。
5. **验证方式**：红→绿 TDD；NASM 3.02 `-f bin` 逐字节判据；
   `tc202-*` 全 `same`；`check_insn_tables.py` /
   `check_doc_cpu_names.py` / 审计 `--check` / 文档门禁；
   Debug/Release 全量构建与 CTest，0 warning。

## 允许改动的文件（白名单）

- `docs/adr/0145-zero-extending-partial-vector-copy.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-202-zero-extending-partial-vector-copy.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`
- `.ai/sessions/SESSION-20261201-03.md`

## 明确禁止

- 不得改 `src/lang_asm.c`、`src/lang_disasm.c` 或任何编码器/
  反汇编器源码；不得新增诊断码。
- 不得新增能力键、改 `tools/cpus.dat` 或任何型号预设；不得手改
  `src/lang_insn_tables.h`。
- 不得改既有 `vmovd` 的 VEX/EVEX(66) 行与行序；不得把 F3 行
  写成接受 r/m32 源。
- 不得为 VMOVW 写第二条同签名行以承载掩码或第二个能力键；
  F.1.103 掩码形态另开 ADR/TC。
- 不得手改审计报告正文中的统计数字（重生成后按脚本权威值回填）。

## 测试计划（先于实现填写）

### 红阶段（先失败）

- `test_lang_asm`：新增四条形式的正例，当前分别报 `AS105`
  （`vmovd xmm,xmm`）或 `AS121`（`vmovw`）；记录失败数。
- `test_lang_disasm`：新增四个 DecCase，当前解码失败。
- `nasm_syntax_matrix --filter tc202`：新用例全不符；记录红灯。

### 绿阶段

- 补四行数据 + 一条 xref 并重生成指令表；单测、矩阵与反汇编
  全绿，既有单测计数只增不减。
- 审计重生成并 `--check`：预期候选 138 → 136；若脚本给出的
  两侧成功/未定数字与本批预期不同，按脚本权威值回填。

### 验证

- `diag_codes_check` / `gen_diag_codes.py --check`（码数不变）、
  `check_insn_tables.py`、`check_doc_cpu_names.py`、
  `check_docs.py`、`doc_version.py --check`、
  `gen_test_docs.py --check` 全绿。
- Debug/Release 构建 0 warning；CTest 各全绿；既有默认字节
  守卫用例无 `diff`。

## DoD

- [ ] ADR-0145 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] 4 数据行 + 1 xref 行 + 重新生成的指令表落地
- [ ] 单测、矩阵、反汇编、审计与门禁全绿
- [ ] 数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交（用户授权后）

## 实际改动 / 偏离项（完成后填写）

无（尚未开工）。
