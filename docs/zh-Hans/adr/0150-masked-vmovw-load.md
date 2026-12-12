---
title: P20 第二十九批：掩码 VMOVW 加载形式
adr_id: ADR-0150
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0150 P20 第二十九批：掩码 VMOVW 加载形式

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（1 个形式）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅 `--check` 复核）、`.ai/sessions/`
- **相关**：ADR-0145（零扩展部分向量拷贝，明确本批范围）、ADR-0074（NASM 方言）、ADR-0133（EVEX MAP5 地基）、ADR-0065 D3（访存分类）

## 1. 背景与问题

ADR-0145 补了四个零扩展部分向量拷贝形式（`vmovd xmm,xmm`、`vmovw xmm,xmm`、`vmovw xmm,r16/m16`、`vmovw r16/m16,xmm`），并在 §3 明确把 NASM 手册 F.1.103 的 `vmovw xmm{k}{z},r/m16` 留作后续单列。当前这四行都标 `NM`（不收掩码与广播），因此 `vmovw xmm0{k1}, ax` 报 `AS213: instruction 'vmovw' does not accept mask or broadcast decorators`。

NASM 3.02 实测表明掩码只在**加载方向**可用：

| 源码（`bits 64`） | NASM 结果 | 字节 |
| --- | --- | --- |
| `vmovw xmm1{k1}{z}, word [rax]` | 接受 | `62 F5 7D 89 6E 08` |
| `vmovw xmm1{k1}, word [rax]` | 接受 | `62 F5 7D 09 6E 08` |
| `vmovw xmm1{k1}{z}, [rax]` | 接受（默认 16 位） | `62 F5 7D 89 6E 08` |
| `vmovw xmm1{k1}{z}, ax` | 接受 | `62 F5 7D 89 6E C8` |
| `vmovw xmm1{k1}{z}, r8w` | 接受 | `62 D5 7D 89 6E C8` |
| `vmovw xmm1{k1}{z}, eax` | 拒收（`mask not permitted`） | — |
| `vmovw xmm1{k1}{z}, xmm2` | 拒收（`mask not permitted`） | — |
| `vmovw word [rax]{k1}, xmm1` | 拒收（`mask not permitted`） | — |
| `vmovw ax{k1}, xmm1` | 拒收（`mask not permitted`） | — |

即：掩码只挂在 `xmm` 目的上，源只能是 `r16/m16`；存储方向与向量-向量（F3）方向都不收掩码。

本批补 **1 个形式**：`vmovw xmm{k}{z}, r16/m16`，挂既有 `avx10-2`。不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码，不改编码器与反汇编器核心。

## 2. 上游依据与实测字节

SDM 的 `VMOVW` 页（NASM 手册 F.1.103）列出加载方向可带写掩码，目的为 `xmm`、源为 `r32/m16`；NASM 3.02 在 GPR 源上只接受 16 位形式（`ax`/`r8w`），与既有 `r16/m16` 类型词一致。按 ADR-0054 的取证层级，编码与掩码权限取 SDM，逐字节判据取 NASM 3.02。

字节字段：`62 F5 7D 89 6E 08` 中 `P1=7D`（W=0、vvvv=1111、pp=66）、`P2=89`（z=1、b=0、aaa=001），即 `{k1}{z}` 且无广播；`{k1}` 无 `{z}` 时为 `P2=09`。`r8w` 的 `P0=D5` 只是 REX.B 等价位。

## 3. 决策

1. **改写既有加载行**：把 `vmovw xmm,r16/m16` 的 `EVEX.NM.66.M5:6E/r.T2` 改为 `EVEX.66.M5:6E/r.T2`（去掉 `NM`）。生成器禁止同助记符、同操作数签名的重复形式（`insns.dat:720` 与 `:719` 同签名会被判为 ambiguous），单行改写是唯一可行的纯数据方案。
2. **其余三行不变**：`vmovw xmm,xmm`（F3）与 `vmovw r16/m16,xmm`（存储）保留 `NM`；无装饰符输入的编码与渲染不变，带掩码输入只由改写后的加载行承载。
3. **只放加载方向**：存储与向量-向量方向保持 `NM`，NASM 与 SDM 都不收掩码。
4. **不改 xref**：`xref_access.dat` 已有 `vmovw w r`，新行同属该助记符，无需追加。
5. **门控不变**：挂既有 `avx10-2`（经 `avx10-1` 继承 `avx512f`/`avx512vl`），不新建能力键。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 新增一行掩码行与既有 `NM` 行并存 | 生成器拒绝同助记符、同操作数签名的重复形式（`insns.dat:720 ... duplicates line 719`）；拆签名要改类型词或操作数形状，代价更大 |
| 给存储方向也放行掩码 | NASM 3.02 报 `mask not permitted`，SDM 只给 xmm 目的写掩码；放行会产出非法编码 |
| 给向量-向量（F3）方向放行掩码 | NASM 3.02 拒收，且该方向没有写掩码语义 |
| 允许 `r32` 源带掩码 | NASM 3.02 拒收 `eax`；与既有 `r16/m16` 类型词不一致 |
| 新建 `vmovw` 能力键 | 无对应 CPUID 位；`avx10-2` 已覆盖 |
| 新增 `m16bcst` 或广播行 | VMOVW 无广播形式，NASM 实测 `{1toN}` 不可用 |

## 5. 验证与风险

- 红阶段：正例 `vmovw xmm0{k1}, ax` 等报 `AS213`，反汇编用例失败。
- 绿阶段：1 行数据，`gen_insn_tables.py` 与 `check_insn_tables.py` 通过；矩阵新增条目全 `same`；单测与反汇编往返全绿；负例（存储掩码、向量掩码、`eax` 源、广播）保持拒绝。
- 审计：预计计数不变（模板未覆盖该形态），重新生成与 `--check` 复核。
- 风险：去掉 `NM` 后，加载行同时承载无装饰符与带掩码输入；`{z}` 缺少 `{k}` 由既有 EVEX 校验拒绝，`{1toN}` 由 `m16` 类型词拒绝，`{sae}` 因行上无 `SAE` 标记而拒绝。反汇编用例须覆盖「无 aaa」与「有 aaa/不同 k」两条路径。iced-x86 1.22 不可解 MAP5，逐字节核对只用 NASM 3.02。
