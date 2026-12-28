---
id: TC-207
title: P20 第二十九批：掩码 VMOVW 加载形式
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0150
---

# TC-207 掩码 VMOVW 加载形式

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0150 已置 Accepted）

## 目标

补 1 个形式，接上 ADR-0145 预留的 F.1.103：

- 把既有 `vmovw xmm,r16/m16`（`EVEX.NM.66.M5:6E/r.T2`）改为 `EVEX.66.M5:6E/r.T2`，支持 `{k}{z}`。
- 挂既有 `avx10-2`；不改 xref（`vmovw w r` 已覆盖）。
- 存储方向与向量-向量（F3）方向保持 `NM`；不收广播。

不新增能力键、CPU 预设、类型词或诊断码；不改编码器与反汇编器核心。不做 KeyLocker、x87 零操作数形式、TBM/XOP、AMX、`hint_nop0` 与 44～63。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（EVEX MAP5、`NM` 语义、掩码与元组 `T2`）
- ADR：ADR-0150（本批）、ADR-0145（范围预留）、ADR-0133、ADR-0074、ADR-0065 D3
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：现有助记符新增一个语言可见的掩码形式，改变生成物与可接受语法；按 `change-control.md` §1 须有 Accepted ADR。既有 `vmovw` 三行的字节、`NM` 语义与全部既有形式不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：把既有 `vmovw xmm,r16/m16` 行去掉 `NM`（1 行改写）。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：把 TC-202 的负例 `vmovw xmm0{k1}, ax` 转为正例，新增 `{k}{z}`、`{k}`、`r8w`、内存正例；保留 `vmovw xmm0{k1}, xmm1` 负例，新增存储掩码、`eax` 源与广播负例。
   - `tests/unit/test_lang_disasm.c`：新增 DecCase（无 aaa 走 NM 行、有 aaa 走新行）与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc207-*` 条目，全部用 NASM 3.02 实测通过的写法。
   - 文档：ADR-0150 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（仅 `--check`）、本卡、交接记录。
2. **取向**：纯数据改动，复用既有 `EVEX.66.M5:6E/r.T2` 与 `r16/m16`；生成器禁止同签名重复行，因此直接去掉该行的 `NM`。不改编码器。
3. **兼容性与影响面**：只在 `vmovw` 同方向相邻处插入一行，既有行序与字节不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。无装饰符输入的汇编与反汇编结果不变；审计计数预计不变。
4. **被否决的方案与理由**：见 ADR-0150 §4——改既有 NM 行为单行、放行存储/向量掩码、允许 `r32` 源、新建能力键、加广播行。
5. **验证方式**：NASM 3.02 实测字节（ADR-0150 §2 表）；单测正反例；矩阵 `same`；反汇编 DecCase + 往返；`check_insn_tables.py`；审计重新生成 + `--check`；Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0150-masked-vmovw-load.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-207-masked-vmovw-load.md`
- `tools/insns.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅 `--check` 复核）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-12.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、类型词、`BC` 标记或诊断码。
- 不得改动既有 `vmovw` 三行的 `NM` 标记、编码或行序位置。
- 不得给存储方向或向量-向量方向放行掩码，或允许 `r32` 源带掩码。
- 不得新增广播行或把 `vmovw` 挂到非 `avx10-2` 的能力键。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：新增正例，预期因 `AS213` 失败；删除/翻转 TC-202 的 `vmovw xmm0{k1}, ax` 负例。
- `tests/unit/test_lang_disasm.c`：新 DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增条目预期 tatum 侧报错。

### 绿阶段

- 追加 1 行数据，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重新生成 + `--check` 逐字节复现；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0150 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存
- [x] 1 行数据改写 + 生成表
- [x] 单测/矩阵/反汇编/审计全绿
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 方案偏离：原计划「新增 1 行掩码行与既有 `NM` 行并存」被生成器拒绝（`insns.dat:720 ... duplicates line 719`，同助记符、同操作数签名判 ambiguous），改为把既有 `vmovw xmm,r16/m16` 行的 `NM` 去掉的单行改写；ADR-0150 §3/§4 已同步，编码字节与既有无装饰符路径不变。
- 验证实测：红阶段 `test_lang_asm` 7/11833、`test_lang_disasm` 5/6096 失败、矩阵 6 条不符；绿阶段 11840 / 6127、矩阵 1016 条（992 `same`、不符 0）；审计 1156 / 122 / 599 不变且 `--check` 一致；Debug/Release 284/284。
