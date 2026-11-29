---
title: pcmpgtq 全族（SSE4.2 与 VEX）补码
adr_id: ADR-0119
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0119 pcmpgtq 全族（SSE4.2 与 VEX）补码

- **状态**：Accepted（2026-11-30T07:39:00+08:00，用户在选项卡片上选定
  「批准并实现本批」，即批准 D1–D5 与 TC-167 实施）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（2 个数据行）、`tools/xref_access.dat`
  （1 条访存分类）、`src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`docs/syntax-v0.1.md`
- **相关**：ADR-0115（覆盖审计，报告 §候选缺口列出 `pcmpgtq`/`vpcmpgtq`
  两条）、ADR-0117（同一 P20 补码批次的先例）、ADR-0054（取证层级）、
  ADR-0074 §4.3（NASM 逐字节判据口径）

## 1. 背景与问题

TC-163 审计报告把 `pcmpgtq xmm0, xmm1` 与 `vpcmpgtq xmm0, xmm1` 列为候选。
用正确操作数形式复验（`temp/probe` 只读探针）确认这是**真缺口**：

| 形式 | NASM 3.02 字节 | tatum |
| --- | --- | --- |
| `pcmpgtq xmm0, xmm1` | `66 0f 38 37 c1` | `AS121 unsupported instruction 'pcmpgtq'` |
| `pcmpgtq xmm0, [ebx]` | `67 66 0f 38 37 03` | 同上 |
| `vpcmpgtq xmm0, xmm1, xmm2` | `c4 e2 71 37 c2` | `AS110 operand 1 of 'vpcmpgtq' must be a mask register` |
| `vpcmpgtq ymm0, ymm1, [ebx]` | `67 c4 e2 75 37 03` | 同上 |
| `pcmpgtq mm0, mm1` | NASM 拒绝（`invalid combination`） | `AS121`（与 ISA 一致，无 MMX 形式） |

判定为**遗漏而非有意偏离**的三条证据：

1. 同族兄弟齐全。`pcmpgtb`/`pcmpgtw`/`pcmpgtd` 在 `tools/insns.dat`
   各有 SSE 与 MMX 两种形式（1180–1185 行），唯独 64 位元素宽的
   `pcmpgtq` 一条不剩。
2. AVX-512 形态已在表内。`vpcmpgtq k,vzx,vzx/mvzx`（`W1`，2297 行）
   早已落地并有单测（`test_lang_asm.c` 5898 行），只是 `W0` 的
   VEX 三操作数形态与 SSE4.2 两操作数形态缺失。
3. 编码本身完全规则。SDM 里 `PCMPGTQ` 是 `66 0F 38 37 /r`（SSE4.2），
   `VPCMPGTQ` 是 `VEX.128/256.66.0F38.W0 37 /r`，与已在表内的
   `vpshufb`（`VEX.NDS.66.0F38:00/r`）、`pcmpistri`（`0F38` 段 SSE4.2）
   同构，不需要新的规格语法、`kind` 或前缀处理。

`pcmpgtq` 是 GCC/Clang 在 `-msse4.2` 下生成带符号 64 位打包比较的标准
出口（`_mm_cmpgt_epi64`），缺失时使用者在 SSE4.2 代码上必撞 `AS121`。

## 2. 决策

- **D1 范围只含 2 个形式**：SSE4.2 两操作数 `pcmpgtq xmm,xmm/m128` 与
  VEX 三操作数 `vpcmpgtq vx,vx,vx/mvx`（`xmm`/`ymm` 等宽）。
  审计同批列出的 x87（`fstcw`/`fbld`/`fbstp`）、PCLMUL 别名、TBM、
  KeyLocker、MOVDIRI/CLDEMOTE、AVX-512 FP16/BF16 整族各自另开卡。
- **D2 只加数据行，不改生成器与源码**：

  ```
  pcmpgtq     xmm,xmm/m128    SSE.66.0F38:37/r      sse42
  vpcmpgtq    vx,vx,vx/mvx    VEX.NDS.66.0F38:37/r  avx2
  ```

  落点：`pcmpgtq` 放 SSE4.2 段末（紧随 `pcmpistri`，1321 行之后）；
  `vpcmpgtq` **只能**紧邻既有的 `W1` k 形式（AVX-512 段的
  `vpcmpgtq k,vzx,vzx/mvzx` 之后），因为 `tools/gen_insn_tables.py`
  硬性要求同一助记符的形式相邻（起草时计划放在 VEX 段的
  `vpcmpgtd` 旁，被生成器拒绝后按实现需要改落点，属本条偏离）。
  `src/lang_asm.c` 与 `tools/gen_insn_tables.py` 零改动；反汇编因
  「`insns.dat` 是唯一源」自动获得解码。
- **D3 行序不与既有形式冲突**：VEX 行 `W0` 与既有 `vpcmpgtq k,...`
  的 `W1` 在位字段上互斥，目的操作数类型（`vx` vs `k`）也互斥，
  两条都不会抢匹配；`pcmpgtq` 是全新助记符，不参与首匹配竞争。
- **D4 访存分类**：`pcmpgtq` 新增键 `pcmpgtq - r`（目的为寄存器，
  第二操作数可读内存）；`vpcmpgtq` 既有键 `vpcmpgtq - - r` 已覆盖
  三操作数形态，不重复登记（生成器会拒绝同键写两遍）。
- **D5 判据沿用现行三套**：4 条加入 `nasm_syntax_matrix.py` 的既有
  `CASES`；单测加正例（三模式下字节与 NASM 逐字节相同）与负例
  （MMX 形态、VEX 两操作数形态应被拒绝）；反汇编往返覆盖
  `pcmpgtq`、`vpcmpgtq` 两种形态。不新增诊断码。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `src/lang_asm.c` 手写编码 | 两条都是规则 ModRM 指令，表格规格可完整表达；手写会破坏「`insns.dat` 是唯一编码源」并让反汇编拿不到解码 |
| 顺带补 `pcmpgtq` 的 MMX 形式 | ISA 里不存在（NASM 也拒绝），补了就是编造编码 |
| 顺带补 AVX-512 `vpcmpgtq k,vzx,m64bcst` 广播形态 | 既有 k 形式已可用，广播是另一族评审口径（EVEX 元组），混批会同时改两处判据 |
| 只登记缺口、不补码 | 该指令是 SSE4.2 的标准出口，登记后仍让使用者在常用内建函数上撞 `AS121`，与「16/32/64 覆盖完备」目标不符 |

## 4. 后果

**正面**：以 2 行数据补上 SSE4.2/VEX 的 64 位打包比较，汇编与反汇编
同时获得能力；回归面仅限指令表与生成物。

**负面**：指令表助记符与形式计数、矩阵用例数、审计报告统计（候选
336→334、两侧成功 942→944）同步变化，须一次改齐；`vpcmpgtq` 在
`insns.dat` 两处出现（VEX 段与 AVX-512 段），文档需说明二者门控不同。

**复审触发**：若将来把 AVX-512 比较族（含广播/掩码语义）统一重排，
本批 2 行须重验。

**验收**：4 条矩阵用例逐字节一致；单测正负例通过；反汇编往返一致；
现行三判据与 Debug/Release CTest 全绿、构建零 warning。
