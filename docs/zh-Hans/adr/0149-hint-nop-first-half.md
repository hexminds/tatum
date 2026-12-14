---
title: P20 第二十八批：HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20）
adr_id: ADR-0149
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0149 P20 第二十八批：HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（60 个形式）、`tools/xref_access.dat`（20 条）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0141（同族上一批，明确本批范围）、ADR-0054（取证层级）、ADR-0065 D3（访存分类）、ADR-0115 D5（候选补码须独立 ADR/TC）

## 1. 背景与问题

ADR-0141 补上了 `hint_nop21`～`hint_nop43` 共 23 个助记符 / 69 个形式，并在 §3 D5 明确把 `hint_nop1`～`hint_nop20`「留作后续单列」。本批就是那次预留的后续批次。

NASM 3.02 的 `x86/preinsns.pl` 以 `0f (0x18 + (i >> 3)) / (i & 7)` 生成 `HINT_NOP0`～`HINT_NOP63`（源码见 `preinsns.pl` 的 `hint_nops` 宏）；其手册清单只列到 1～43，ADR-0141 取了其后半。当前 `bits 64` 下 `hint_nop1`～`hint_nop20` 在 tatum 侧全部报 `AS121: unsupported instruction`。

本批补 **20 个助记符 / 60 个形式**：每个助记符 3 行，分别为 `r16/m16`（`SSE.66.0F`）、`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`）。不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码，不改编码器与反汇编器核心。

编号到 opcode/reg 的映射（与 ADR-0141 §2 的全族表同源）：

| 编号 | opcode | ModRM.reg |
| --- | --- | --- |
| 1～7 | `0F 18` | 1～7 |
| 8～15 | `0F 19` | 0～7 |
| 16～20 | `0F 1A` | 0～4 |

## 2. 上游依据与实测字节

SDM 把 `0F 18`～`0F 1D` 的保留 `/reg` 值归为架构性多字节 NOP，明确不读寄存器、不发起内存操作；`NOP` 页给出的 `0F 1F /0` 只是其中之一。按 ADR-0054 的取证层级，编码族与语义取 SDM，助记符名称与逐字节判据取 NASM 3.02 这个参考实现。

NASM 3.02 实测（`bits 64`，`-f bin`；本批所有对照的唯一字节源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `hint_nop1 ax` | `66 0f 18 c8` | `0F18 /1`，66 前缀 |
| `hint_nop2 ax` | `66 0f 18 d0` | `0F18 /2` |
| `hint_nop3 ax` | `66 0f 18 d8` | `0F18 /3` |
| `hint_nop4 ax` | `66 0f 18 e0` | `0F18 /4` |
| `hint_nop5 ax` | `66 0f 18 e8` | `0F18 /5` |
| `hint_nop6 ax` | `66 0f 18 f0` | `0F18 /6` |
| `hint_nop7 ax` | `66 0f 18 f8` | `0F18 /7` |
| `hint_nop8 ax` | `66 0f 19 c0` | `0F19 /0` |
| `hint_nop15 ax` | `66 0f 19 f8` | `0F19 /7` |
| `hint_nop16 ax` | `66 0f 1a c0` | `0F1A /0` |
| `hint_nop17 ax` | `66 0f 1a c8` | `0F1A /1` |
| `hint_nop18 ax` | `66 0f 1a d0` | `0F1A /2` |
| `hint_nop19 ax` | `66 0f 1a d8` | `0F1A /3` |
| `hint_nop20 ax` | `66 0f 1a e0` | `0F1A /4` |
| `hint_nop1 eax` | `0f 18 c8` | 无 66，32 位操作数 |
| `hint_nop1 rax` | `48 0f 18 c8` | REX.W |
| `hint_nop1 [rax]` | `66 0f 18 08` | 默认 16 位内存操作数 |
| `hint_nop1 dword [rax]` | `0f 18 08` | 显式 32 位 |
| `hint_nop20 rax` | `48 0f 1a e0` | `0F1A /4` 的 64 位形 |

`hint_nop2`～`hint_nop20` 的 `eax` / `rax` / `[rax]` 三形与 `hint_nop1` 同构，只是 `/reg` 与 opcode 不同（实测全 80 条逐字节一致）。

**与既有行的编码重叠**：`0F 18 /1`～`/4`、`/6`、`/7` 已被 `prefetcht0`/`prefetcht1`/`prefetcht2`/`prefetchrst2`/`prefetchit1`/`prefetchit0` 占用，但那 6 行都是 `m`（仅内存），本批三行都含寄存器形式。助记符不同，匹配互不冲突；反汇编按行序裁决：内存形（无 66）命中更早的 prefetch 行，寄存器形与 `hint_nop5`（`/5`，无占用）命中本批行，两条路径都能字节往返。

## 3. 决策

1. **数据补码**：只在 `insns.dat` 末尾追加 60 行、`xref_access.dat` 追加 20 条，重生成 `lang_insn_tables.h`；不改编码器源码。
2. **门控 `-`**：与 `nop`、`hint_nop21`～`hint_nop43` 一致，不新建能力键；NASM 3.02 对这些助记符无 `cpu` 要求。
3. **完整宽度**：同助记符 3 行相邻，`r16/m16`、`r32/m32`、`r64/m64`；避免 `rax`、`r8w`、显式 `dword [rax]` 等已实测形态留下新的逐字节差异。
4. **访存分类 `a`**：SDM 明确 NOP 不发起内存操作，按 ADR-0065 D3 记地址型。
5. **范围边界**：只取 1～20。`hint_nop0` 与 `PREFETCHNTA` 共用 `0F 18 /0`，且不在 NASM 文档 1～43 清单内；44～63 同样不在清单内（63 与 `0F 1F /7` 多字节 NOP 重叠）。三者均留作后续单列，本批不动。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 一次补全 `hint_nop0`～`hint_nop63` | 0 与 44～63 不在 NASM 文档清单内，缺独立判据；0 与 63 还与 `prefetchnta`、`0F 1F /7` 共用编码，混批会扩大无据与解码歧义 |
| 只补 `ax`/`eax` 两宽度，不补 r64 | NASM 实测接受 `rax` 与 `r8w`，留缺口会制造新的逐字节差异 |
| 把 `hint_nop1`～`hint_nop7` 直接映射到既有 prefetch 助记符 | 丢掉 NASM 名称，矩阵与审计判据都不成立；寄存器形也没有 prefetch 行可承载 |
| 新建 `hintnop` 能力键 | 无对应 CPUID 位；NASM 无门控，新建键会让默认汇编失败 |
| 在编码器里把 `0F 18`～`0F 1A` 当 `nop` 别名解析 | 助记符名含固定编号，静态数据行更直接；源码改动会波及所有 NOP 路径 |
| 调整既有 prefetch 行到本批之后以统一反汇编名称 | 会改变既有助记符的默认解码结果与字节来源，违反「既有行序属于语义」；本批不改既有行 |

## 5. 验证与风险

- 红阶段：20 个助记符在汇编单测与矩阵中报 `AS121`，反汇编用例失败。
- 绿阶段：60 行数据 + 20 条 xref，`gen_insn_tables.py` 与 `check_insn_tables.py` 通过；矩阵新增条目全部 `same`，单测与反汇编往返全绿，负例（`hint_nop0`、`hint_nop44`、错误宽度/类型）保持拒绝。
- 审计：预计候选与未定计数不变（模板只登记未编号的 `hint_nop`），以重新生成后的实测为准，并跑 `--check` 逐字节复现。
- 风险：与 `0F 18` 系 prefetch 行的解码优先级按行序裁决，须在反汇编用例中分别覆盖「寄存器形命中本批行」与「内存形命中 prefetch 行」两条路径。
