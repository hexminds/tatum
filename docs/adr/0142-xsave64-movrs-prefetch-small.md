---
title: P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族
adr_id: ADR-0142
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0142 P20 第二十二批：XSAVE64 遗留与 MOVRS/PREFETCHI 访存小族

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：8 助记符 /
  11 形式，新增 `prefetchi`/`movrs` 两键）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（11 个形式）、
  `tools/xref_access.dat`（8 条）、`tools/cpus.dat`（2 个能力键）、
  `src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、审计报告、
  `.ai/sessions/`
- **相关**：ADR-0054（取证层级）、ADR-0065 D3（访存分类）、ADR-0115 D5
  （候选补码须独立 ADR/TC）、ADR-0141（上一批）

## 1. 背景与问题

审计报告剩余 146 条候选中有 8 条同属小族：`xsaveopt64`、
`xsavec64`、`xsaves64`、`xrstors64`、`movrs`、`prefetchit0`、
`prefetchit1`、`prefetchrst2`。现有 `insns.dat` 已有
`xsave64`/`xrstor64`/`xsaveopt`/`xsavec`/`xsaves`/`xrstors` 与
`prefetcht0`～`prefetcht2`，缺的只是 64 位宽形式与三个新助记符。

本批补 8 个助记符 / 11 个形式：

1. **XSAVE64 遗留（4 / 4）**：`xsaveopt64`（`SSE.W.NP.0F:AE/6`）、
   `xsavec64`（`SSE.W.NP.0F:C7/4`）、`xsaves64`（`C7/5`）、
   `xrstors64`（`C7/3`），操作数 `m`，挂既有 `xsave`，xref `w`。
2. **PREFETCHI（2 / 2）**：`prefetchit0`（`SSE.NP.0F:18/7`）、
   `prefetchit1`（`18/6`），操作数 `m`，新能力键 `prefetchi`，
   xref `a`（只作用缓存行，与 `prefetcht*` 同口径）。
3. **MOVRS/PREFETCHRST2（2 / 5）**：`prefetchrst2`（`18/4`，`m`，
   xref `a`）与 `movrs` 四行：`r8/m8`（`SSE.NP.0F38:8A/r`）、
   `r16/m16`（`SSE.66.0F38:8B/r`）、`r32/m32`（`SSE.NP.0F38:8B/r`）、
   `r64/m64`（`SSE.W.NP.0F38:8B/r`），挂新键 `movrs`，xref `r`。

编码器与反汇编器源码零改动；生成器、类型词、诊断码不变。
唯一「非纯数据」部分是 `cpus.dat` 新增两个能力键与该表重生成。

## 2. 上游依据与实测字节

NASM 3.02 手册 `nasmdoc.pdf` 附录 F（本地
`C:/Users/marcv/AppData/Local/Programs/NASM/nasmdoc.pdf`，
`pdftotext -layout` 提取）给出助记符、操作数与特性标记：
`MOVRS reg8/16/32/64,mem*`（`SM0-1`，64 位形式另带 `LONG,PROT,X86_64`）、
`PREFETCHIT0/1 mem8`（`AR0,PREFETCHI`）、
`PREFETCHRST2 mem8`（`MOVRS`）、
`XSAVEOPT64/XSAVEC64/XSAVES64/XRSTORS64 mem`（`NOAPX,LONG,PROT,X86_64`）。
特性标记即本批两个新能力键的出处；XSAVE64 沿用既有 `xsave` 键。

NASM 3.02 实测（`bits 64`，`-f bin`；逐字节判据的唯一来源）：

| 源码 | 字节 | 关键字段 |
| --- | --- | --- |
| `xsaveopt64 [rax]` | `48 0f ae 30` | `0FAE /6`，REX.W |
| `xsavec64 [rax]` | `48 0f c7 20` | `0FC7 /4` |
| `xsaves64 [rax]` | `48 0f c7 28` | `0FC7 /5` |
| `xrstors64 [rax]` | `48 0f c7 18` | `0FC7 /3` |
| `prefetchit0 [rax]` | `0f 18 38` | `0F18 /7` |
| `prefetchit1 [rax]` | `0f 18 30` | `0F18 /6` |
| `prefetchrst2 [rax]` | `0f 18 20` | `0F18 /4` |
| `movrs al, [ebx]` | `67 0f 38 8a 03` | `0F38 8A /r`，8 位独立 opcode |
| `movrs ax, [ebx]` | `67 66 0f 38 8b 03` | `0F38 8B /r` + 66 |
| `movrs eax, [ebx]` | `67 0f 38 8b 03` | 同上，无 66 |
| `movrs rax, [rbx]` | `48 0f 38 8b 03` | REX.W |
| `movrs r8b, [rbx]` | `44 0f 38 8a 03` | REX.B，8 位 |

XSAVE64 四条的 SDM opcode 与既有非 64 位形式同构，仅多 REX.W；
MOVRS 与三条预取的 SDM 页面在 Felix Cloutier 1:1 镜像中未收录，
按 ADR-0054 的取证层级以 NASM 手册（手册层）+ NASM 3.02 实测
（参考实现）为判据，不以解码器字段反推硬件行为。

## 3. 决策

1. **数据补码 + 两个能力键**：`insns.dat` 追加 11 行、
   `xref_access.dat` 追加 8 条；`cpus.dat` 的 `[isa]` 追加
   `prefetchi`（PREFETCHI，父 `-`，ortho，32）与 `movrs`
   （MOVRS，父 `-`，ortho，32），重生成两张表。
2. **门控归属**：XSAVE64 挂 `xsave`；`prefetchit0/1` 挂
   `prefetchi`；`prefetchrst2` 与 `movrs` 四行挂 `movrs`，
   与 NASM 手册特性标记一致。NASM 3.02 无对应 `cpu` 关键字，
   矩阵用例不写 `cpu`，默认 assembler 具备全部键。
3. **访存分类**：XSAVE64 写内存记 `w`；三条预取记 `a`；
   MOVRS 两操作数 `- r`（目的纯寄存器、源读内存，均为 ADR-0065
   D3 口径）。生成器要求固定 `/r` 描述符的第一个操作数是纯
   寄存器类型，故 MOVRS 写作 `r8,m8`/`r16,m16`/`r32,m32`/
   `r64,m64`，不写 `r8/m8` 这类复合词；字节与 NASM 实测一致。
4. **不做**：KeyLocker、AMX/TILE 系列、TBM/XOP、`vmovd`/`vmovw`
   与 `hint_nop1`～`hint_nop20`，避免混批。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 全部挂空键/既有 `sse`，不新建能力键 | NASM 手册明确 `PREFETCHI`/`MOVRS` 是独立特性，混挂会让门控语义失真 |
| `movrs` 只补 r32/r64 两行 | NASM 手册列出 r8/r16 两形且实测字节不同，留缺口会制造新的逐字节差异 |
| 把 8 位 MOVRS 写成 `0F38:8B/r` 靠操作数宽度选择器 | 实测 8 位用独立 opcode `8A`，写错形会产出错误字节 |
| 把三条预取记 `r` | 手册标 `AR0`（只作用缓存行），与 `prefetcht*` 一致应记 `a` |
| 把 XSAVE64 落在非 64 位的 `xsave` 行组中间 | 生成器要求同助记符连续，但本批助记符全新，末尾追加即可；改动既有行无收益 |

## 5. 验证与风险

- 红阶段：8 个助记符在汇编单测/矩阵报 `AS121`，反汇编用例失败。
- 绿阶段：11 行数据 + 8 条 xref + 2 键，两个生成器与
  `check_insn_tables.py` 通过；矩阵新增条目全部 `same`。
- 审计重生成后候选 146→138（以实测为准），`--check` 逐字节复现。
- 风险：新键只影响显式 `cpu` 用例，默认全开；须在语法文档
  列出键名并跑 `check_doc_cpu_names.py`。`movrs` 的 8 位独立
  opcode 与三条预取的 `/reg` 落点必须逐字节对 NASM 实测。
  `m8`/`m16`/`m32`/`m64` 类型词会让反汇编显式渲染
  `byte`/`word`/`dword`/`qword`，这是既有渲染口径，往返文本
  须按此写期望；NASM 也接受这些显式宽度，字节不变。
