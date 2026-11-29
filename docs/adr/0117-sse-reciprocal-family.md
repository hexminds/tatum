---
title: SSE/VEX 近似倒数与倒数平方根补码
adr_id: ADR-0117
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0117 SSE/VEX 近似倒数与倒数平方根补码

- **状态**：Accepted（2026-11-30T01:24:41+08:00，用户在选项卡片上选定
  「批准 ADR-0117 / TC-165」，即批准 D1–D5 与 TC-165 实施）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（8 个数据行）、`src/lang_insn_tables.h`
  （生成物）、`tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_disasm.c`（若往返用例
  需扩容）
- **相关**：ADR-0115（覆盖审计，报告 §候选缺口列出 `rcpps`/`rsqrtps`
  等条目）、ADR-0116（同批审计产出的别名先例）、ADR-0054（取证层级）、
  ADR-0074 §4.3（NASM 逐字节判据口径）

## 1. 背景与问题

TC-163 审计报告把 `rcpps`/`rcpss`/`rsqrtps`/`rsqrtss` 与 VEX 版
`vrcpps`/`vrcpss`/`vrsqrtps`/`vrsqrtss` 列为候选。用正确操作数形式复验
（`temp/` 只读探针）确认这是**真缺口**而非模板误报：

| 形式 | NASM 3.02 字节 | tatum |
| --- | --- | --- |
| `rcpps xmm0, xmm1` | `0f 53 c1` | `AS121 unsupported instruction` |
| `rcpss xmm0, xmm1` | `f3 0f 53 c1` | 同上 |
| `rsqrtps xmm0, xmm1` | `0f 52 c1` | 同上 |
| `rsqrtss xmm0, xmm1` | `f3 0f 52 c1` | 同上 |
| `vrcpps ymm0, ymm1` | `c5 fc 53 c1` | 同上 |
| `vrcpss xmm0, xmm1, xmm2` | `c5 f2 53 c2` | 同上 |
| `vrsqrtps ymm0, ymm1` | `c5 fc 52 c1` | 同上 |
| `vrsqrtss xmm0, xmm1, xmm2` | `c5 f2 52 c2` | 同上 |

关键证据指出这是**遗漏而非有意偏离**：tatum 已有同族的 AVX-512 ER
形式（`tools/insns.dat` 2305 行起 `vrcp14ps`/`vrcp14pd`/`vrcp28ps` 等），
SSE 段也有 `sqrtps`（`SSE.NP.0F:51`）等相邻指令，唯独 `0F 52/53`
这一对基础指令整族缺失。它们是 1999 年 SSE1 就有的常用指令，编译器
与手写 SIMD 代码都会生成。

## 2. 决策

- **D1 范围只含 8 个形式**：4 条传统 SSE（`rcpps`/`rcpss`/`rsqrtps`/
  `rsqrtss`）与 4 条 VEX（`vrcpps`/`vrcpss`/`vrsqrtps`/`vrsqrtss`）。
  不补同批发现的 x87（`fstcw`/`fbld`/`fbstp`）、PCLMUL 别名、TBM、
  KeyLocker、MOVDIRI/CLDEMOTE 等，它们分属不同编码族，须各自定判据。
- **D2 只加数据行，不改生成器与源码**。8 行写进 `tools/insns.dat` 既有
  区段（SSE 段紧随 `sqrtps`，VEX 段紧随 `vsqrtps`），沿用现有规格语法：

  ```
  rsqrtps   xmm,xmm/m128       SSE.NP.0F:52/r      sse
  rsqrtss   xmm,xmm/m32        SSE.F3.0F:52/r      sse
  rcpps     xmm,xmm/m128       SSE.NP.0F:53/r      sse
  rcpss     xmm,xmm/m32        SSE.F3.0F:53/r      sse
  vrsqrtps  vx,vx/mvx          VEX.NP.0F:52/r      avx
  vrsqrtss  xmm,xmm,xmm/m32    VEX.NDS.F3.0F:52/r  avx
  vrcpps    vx,vx/mvx          VEX.NP.0F:53/r      avx
  vrcpss    xmm,xmm,xmm/m32    VEX.NDS.F3.0F:53/r  avx
  ```

  `tools/gen_insn_tables.py` 与 `src/lang_asm.c` 零改动；反汇编因
  「`insns.dat` 是唯一源」自动获得解码能力。
- **D3 CPU 门控复用既有键**：4 条 SSE 用 `sse`（SSE1 即提供，
  不需要 `sse2`），4 条 VEX 用 `avx`。不新增特性键。
- **D4 判据沿用现行三套**：8 条加入 `nasm_syntax_matrix.py` 的既有
  `CASES`；单测加正例（三模式下字节与 NASM 逐字节相同）与负例
  （VEX 两操作数形式、SSE 三操作数形式应被拒绝）；反汇编往返用例
  覆盖至少 `rcpps`/`vrcpss` 两条，判据仍是「反汇编文本重编出相同字节」。
- **D5 不新增诊断码**。操作数不匹配走既有 `AS105`/`AS118` 族，
  CPU 能力不足走既有能力诊断。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `src/lang_asm.c` 手写编码（像 `STR_INSNS` 那样） | 这 8 条是完全规则的 ModRM 指令，表格规格可完整表达；手写会破坏「`insns.dat` 是唯一编码源」并让反汇编拿不到解码 |
| 只补 SSE 四条、跳过 VEX | VEX 形式是同一族的高频形态（编译器 `-mavx` 下直接生成），且规格语法已具备，边际成本仅 4 行 |
| 顺带把 x87/PCLMUL/TBM/KeyLocker 一起补 | 编码族不同（x87 的 `wait`/`x87mode`、`0F 3A` 三字节立即数、XOP 前綴），证据与判据各不相同，混批会同时改多处规格 |
| 只登记缺口、不补码 | 这 8 条是常用指令，登记后仍会让使用者在 SSE/AVX 代码上撞 `AS121`，与「16/32/64 覆盖完备」的目标不符 |

## 4. 后果

**正面**：以 8 行数据补上 1999 年即存在的基础指令族，汇编与反汇编
同时获得能力，判据可逐字节复现；不触碰编码器源码，回归面仅限指令表
与生成物。

**负面**：`insns.dat` 行数增加会让生成表与若干文档计数（指令形式数、
矩阵用例数）同步变化，须一次改齐；`vrcp14*`/`vrcp28*` 与新补的
`vrcpps` 语义相近（精度不同），文档需说明差异以免误用。

**复审触发**：若将来把 AVX-512 ER 形式纳入同一族文档，或改动
`0F 52/53` 的门控，本批 8 行须重验。

**验收**：8 条矩阵用例逐字节一致；单测正负例通过；反汇编往返一致；
现行三判据与 Debug/Release CTest 全绿、构建零 warning。
