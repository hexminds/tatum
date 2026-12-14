---
title: P20 第三十一批：HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63）
adr_id: ADR-0152
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0152 P20 第三十一批：HINT_NOP 保留 NOP 族收尾（hint_nop0 与 hint_nop44～hint_nop63）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」：21 助记符 / 63 形式，全部挂空能力键 `-`）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（63 个形式）、`tools/xref_access.dat`（21 条）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0141（族定义与 21～43）、ADR-0149（1～20 与本批范围预留）、ADR-0054（取证层级）、ADR-0065 D3（访存分类）、ADR-0115 D5（候选补码须独立 ADR/TC）

## 1. 背景与问题

ADR-0141 建立了 HINT_NOP 保留多字节 NOP 族并补上 21～43；ADR-0149 补上 1～20，并在 §3 D5 明确把 `hint_nop0` 与 `hint_nop44`～`hint_nop63`「留作后续单列」。本批就是那次预留的收尾。

NASM 3.02 的 `x86/preinsns.pl` 以 `0f (0x18 + (i >> 3)) / (i & 7)` 生成 `HINT_NOP0`～`HINT_NOP63`，其手册清单只列到 1～43。实测 NASM 3.02：`hint_nop0` 与 `hint_nop44`～`hint_nop63` 全部接受，`hint_nop64` 报 `instruction expected`。当前 `bits 64` 下这 21 个助记符在 tatum 侧全部报 `AS121: unsupported instruction`。

本批补 **21 个助记符 / 63 个形式**：每个助记符 3 行，分别为 `r16/m16`（`SSE.66.0F`）、`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），与 TC-206 同构。不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码，不改编码器与反汇编器核心。

编号到 opcode/reg 的映射（与 ADR-0141 §2 的全族表同源）：

| 编号 | opcode | ModRM.reg |
| --- | --- | --- |
| 0 | `0F 18` | 0 |
| 44～47 | `0F 1D` | 4～7 |
| 48～55 | `0F 1E` | 0～7 |
| 56～63 | `0F 1F` | 0～7 |

## 2. 上游依据与实测字节

SDM 把 `0F 18`～`0F 1F` 的保留 `/reg` 值归为架构性多字节 NOP，明确不读寄存器、不发起内存操作；`NOP` 页的 `NP 0F 1F /0 NOP r/m16/r/m32` 只是其中之一。按 ADR-0054 的取证层级，编码族与语义取 SDM，助记符名称与逐字节判据取 NASM 3.02。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `hint_nop0 ax` | `66 0f 18 c0` | `0F18 /0`，66 前缀 |
| `hint_nop0 eax` | `0f 18 c0` | 无 66 |
| `hint_nop0 rax` | `48 0f 18 c0` | REX.W |
| `hint_nop0 [rax]` | `66 0f 18 00` | 默认 16 位内存操作数 |
| `hint_nop0 dword [rax]` | `0f 18 00` | 显式 32 位 |
| `hint_nop0 r8w` | `66 41 0f 18 c0` | REX.B 扩展 rm |
| `hint_nop44 ax` | `66 0f 1d e0` | `0F1D /4` |
| `hint_nop44 eax` | `0f 1d e0` | 无 66 |
| `hint_nop44 rax` | `48 0f 1d e0` | REX.W |
| `hint_nop44 [rax]` | `66 0f 1d 20` | 默认 16 位内存 |
| `hint_nop44 dword [rax]` | `0f 1d 20` | 显式 32 位 |
| `hint_nop47 ax` | `66 0f 1d f8` | `0F1D /7`（44～47 上界） |
| `hint_nop48 ax` | `66 0f 1e c0` | `0F1E /0` |
| `hint_nop48 eax` | `0f 1e c0` | 无 66 |
| `hint_nop48 rax` | `48 0f 1e c0` | REX.W |
| `hint_nop48 [rax]` | `66 0f 1e 00` | 默认 16 位内存 |
| `hint_nop55 ax` | `66 0f 1e f8` | `0F1E /7`（48～55 上界） |
| `hint_nop56 ax` | `66 0f 1f c0` | `0F1F /0`（SDM 的 `NOP r/m16`） |
| `hint_nop56 eax` | `0f 1f c0` | 无 66 |
| `hint_nop56 rax` | `48 0f 1f c0` | REX.W |
| `hint_nop56 [rax]` | `66 0f 1f 00` | 默认 16 位内存 |
| `hint_nop56 dword [rax]` | `0f 1f 00` | 显式 32 位 |
| `hint_nop63 ax` | `66 0f 1f f8` | `0F1F /7` |
| `hint_nop63 eax` | `0f 1f f8` | 无 66 |
| `hint_nop63 rax` | `48 0f 1f f8` | REX.W |
| `hint_nop63 [rax]` | `66 0f 1f 38` | 默认 16 位内存 |
| `hint_nop63 r8w` | `66 41 0f 1f f8` | REX.B |
| `hint_nop64 ax` | 拒绝 | `instruction expected`（上界证据） |

`hint_nop44`～`63` 的 `eax` / `rax` / `[rax]` / `dword [rax]` 三形与上表同构，只是 `/reg` 与 opcode 不同（实测全 40 条逐字节一致）。

**与既有编码的重叠**：

- `0F 18 /0`：`prefetchnta`（`m`、`SSE.NP`，行序在前）占用。本批 `hint_nop0` 的三行都含寄存器形式；无 66 的内存形按行序命中 `prefetchnta`（重编字节不变），带 66 的内存形与全部寄存器形命中本批行。
- `0F 1E /0`～`/7`：既有 `rdsspd`/`rdsspq` 是 `F3 0F 1E /1`，前缀不同；本批为 `NP`，匹配互不冲突。
- `0F 1F /0`：即 SDM 的多字节 `NOP r/m16`/`r/m32`，tatum 的 `nop` 目前只有 `90` 一行，故本批三行是新解码路径，不改 `nop` 行为。

## 3. 决策

1. **数据补码**：只在 `insns.dat` 末尾追加 63 行、`xref_access.dat` 追加 21 条，重生成 `lang_insn_tables.h`；不改编码器源码。
2. **门控 `-`**：与 `nop`、`hint_nop1`～`hint_nop43` 一致，不新建能力键；NASM 3.02 对这些助记符无 `cpu` 要求。
3. **完整宽度**：同助记符 3 行相邻，`r16/m16`、`r32/m32`、`r64/m64`；避免 `rax`、`r8w`、显式 `dword [rax]` 等已实测形态留下新的逐字节差异。
4. **访存分类 `a`**：SDM 明确 NOP 不发起内存操作，按 ADR-0065 D3 记地址型。
5. **接受范围判据重定**：此前 ADR-0141/0149 以「NASM 文档 1～43 清单」为范围依据；本批把依据升格为「NASM 3.02 的实际接受集」——`preinsns.pl` 生成 0～63、实测接受 `0`/`44`～`63`、拒绝 `64`，全族 64 个助记符至此补齐。手册清单只是子集，不再作为排除无编号项的理由。
6. **行序与解码**：不改既有行序；`hint_nop0` 的无 66 内存形继续由更早的 `prefetchnta` 承载，`0F 1F` 由本批承载，`nop` 保持只认 `90`。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 只补 44～63，不补 `hint_nop0` | `hint_nop0` 的寄存器形（`0F18 /0`）是真实缺口，NASM 实测接受；漏掉会让 0～63 族不完整 |
| 一并补 `hint_nop64`～`hint_nop127` | NASM 3.02 实测拒绝 `hint_nop64`，没有逐字节判据，违反 ADR-0054 |
| 用生成器模板批量产出 64×3 行 | 既有族是静态数据行；再加一套模板会把「单一数据源」变成两套机制，逐行追溯也变弱 |
| 让 `nop` 直接接受 `0F 1F /0` | 改动既有助记符的行为与字节判据，超出本批；NASM 对该编码的名称是 `hint_nop56` |
| 把 `hint_nop0` 的内存形改指向 `prefetchnta` | 丢掉 NASM 名称，矩阵与审计判据都不成立；行序裁决已能保证往返字节不变 |
| 新建 `hintnop` 能力键 | 无对应 CPUID 位；NASM 无门控，新建键会让默认汇编失败 |
| 为 `/reg` 内存形式记 `r`/`w` | SDM 明确 NOP 不发起内存操作，按 ADR-0065 D3 应记 `a` |
| 调整既有 `prefetchnta`/`rdssp` 行序以统一反汇编名称 | 会改变既有助记符的默认解码结果与字节来源，违反「既有行序属于语义」；本批不改既有行 |

## 5. 验证与风险

- 红阶段：21 个助记符在汇编单测与矩阵中报 `AS121`，反汇编用例失败。
- 绿阶段：63 行数据 + 21 条 xref，`gen_insn_tables.py` 与 `check_insn_tables.py` 通过；矩阵新增条目全部 `same`，单测与反汇编往返全绿，负例（`hint_nop64`、错误宽度/类型/操作数个数）保持拒绝。
- 审计：模板只登记未编号的 `hint_nop`，预计候选与未定计数不变；重新生成并 `--check`，以实测为准。
- 风险：`0F 18 /0` 与 `prefetchnta`、`0F 1F /0` 与 SDM `NOP` 同字节，反汇编须分别覆盖「寄存器形命中本批行」「无 66 内存形命中 `prefetchnta`」「`0F 1F` 由本批行承载」三条路径。
