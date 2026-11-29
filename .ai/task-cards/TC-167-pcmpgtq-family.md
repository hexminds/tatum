---
id: TC-167
title: pcmpgtq 全族（SSE4.2 与 VEX）补码
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0119
---

# TC-167 pcmpgtq 全族（SSE4.2 与 VEX）补码

## 状态

Confirmed（2026-11-30T07:39:00+08:00，用户在方案卡片上选定
「批准并实现本批」）

## 目标

按 ADR-0119 在 `tools/insns.dat` 补 2 个形式（`pcmpgtq xmm,xmm/m128` 与
`vpcmpgtq vx,vx,vx/mvx`），使汇编与反汇编都支持 `0F 38 37` 的 `W0` 形态，
产物字节与 NASM 3.02 逐字节相同。

## 范围

- `tools/insns.dat`：SSE4.2 段 1 行、AVX-512 段 k 形式之后 1 行
  （生成器要求同助记符形式相邻，见 ADR-0119 §2 D2 偏离说明）。
- `tools/xref_access.dat`：新增 `pcmpgtq - r`。
- `src/lang_insn_tables.h`：由 `tools/gen_insn_tables.py` 重新生成。
- `tests/compare_nasm/nasm_syntax_matrix.py`：既有 `CASES` 加 4 条。
- `tests/unit/test_lang_asm.c`：正例（三模式 + 内存操作数 + VEX xmm/ymm）
  与负例（MMX 形态、VEX 两操作数、CPU 门控）。
- `tests/unit/test_lang_disasm.c`：`pcmpgtq` 与 `vpcmpgtq` 往返用例。
- `docs/syntax-v0.1.md`：SSE2 整数比较清单补 `pcmpgtq` 说明、SSE4.2
  清单补条目、VEX 清单注明 `W0` 与 k 目的的差别。
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`：重新生成快照。

## 不在范围

- `src/lang_asm.c` 手写分派分支、新诊断码、新 CPU 特性键。
- MMX 形态（ISA 无）、AVX-512 广播形态、x87、PCLMUL 别名、TBM、
  KeyLocker、MOVDIRI/CLDEMOTE、AVX-512 FP16/BF16 整族。
- `cvtsi2sd xmm, [eax]` 无尺寸时的诊断选择（探针另见交接记录）。

## 测试计划（红阶段先写）

1. 4 条矩阵用例先红：`nasm 3.02 -f bin` 与 `tatum --syntax nasm -f bin`
   逐字节比较；预探针已给出双方字节（ADR-0119 §1 表）。
2. 单测 `pcmpgtq_family`：
   - 正例：`bits 16/32/64` 下 `pcmpgtq xmm0, xmm1` 均为 `66 0f 38 37 c1`；
     `pcmpgtq xmm0, [rax]` 为 `66 0f 38 37 00`；`vpcmpgtq xmm0, xmm1,
     xmm2` 为 `c4 e2 71 37 c2`；`vpcmpgtq ymm0, ymm1, ymm2` 为
     `c4 e2 75 37 c2`；
   - 负例：`pcmpgtq mm0, mm1`、`vpcmpgtq xmm0, xmm1`（VEX 少操作数）、
     `pcmpgtq xmm0, xmm1, xmm2` 报错；`cpu 8086` 下两条报能力错误。
3. 反汇编往返：`pcmpgtq xmm0, xmm1`、`vpcmpgtq ymm0, ymm1, ymm2`、
   `vpcmpgtq k1, zmm2, zmm3`（既有 W1 形态不回归）汇编→反汇编→重编，
   字节相同。
4. 回归：语法矩阵 249→253 条、宏矩阵 186、语料 71/71、双配置 CTest
   全绿、构建零 warning。

## 验收

- 4 条新增判据与现行三判据全绿；`check_docs`/`doc_version`/
  `gen_test_docs --check`/`gen_diag_codes --check` 四道门禁通过。
- 文档计数（指令形式数、矩阵用例数、`test_lang_asm` 检查项、审计
  快照）与本批实测一致；ADR-0119 状态转 Accepted。
