---
card_id: TC-048
title: AVX-512 补口：广播、压缩/扩展、IFMA/VBMI 与标量舍入族
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-048 AVX-512 补口 24 条

> **L1**：`insns.dat` 第一层数据行 + `cpus.dat` 的 `[isa]` 追加，另加一处
> 匹配阶段的 EVEX 模式门控（修既有静默错码）。承接 TC-045/046/047 的探针
> 清单（118 个缺口助记符中的 AVX-512 一族）。

## 目标

| 族 | 条数 | 编码要点 |
| --- | --- | --- |
| 广播 b/w | 2（+ d/q 各 1 行 VEX） | xmm/ymm 目的先走 AVX2 的 VEX（5 字节），zmm 与 GPR 源才走 EVEX |
| 压缩/扩展 | 4 | `vpcompress*` 目的在 **rm**（`/s`）、`vpexpand*` 在 reg（`/r`）；元组 T4/T8 |
| VP2INTERSECT | 2 | NDS（vvvv=op1）；两个 k 目的中的第二个隐含 |
| IFMA / VBMI | 3 | `vpmadd52luq/huq`、`vpmultishiftqb`，元组 TFV |
| 字节偏差和 | 1 | `vdbpsadbw`，0F3A + imm8 |
| 标量算术 | 6 | `vscalefss/sd`（NDS 三操作数）、`vgetexpss/sd`（两操作数、vvvv 保留） |
| 规约/舍入 | 6 | `vreduce*`/`vrndscale*` 在 **0F3A**（带 imm8），标量形式两操作数 |

## 不变式

1. 表序即优先级：广播族的 VEX 行必须在 EVEX 行之前。
2. `[isa]` 只追加 `avx512ifma`/`avx512vbmi`/`avx512vp2intersect` 三键
   （`ortho`，parent `avx512f`/`avx512bw`），**加在末尾**保持位序。
3. `vgetexpss`/`vgetexpsd` 按 SDM 两操作数（vvvv 保留为 1111），
   **不与 NASM 对拍**——NASM 3.02 只认三操作数写法且把 vvvv 编成 op1。
   判据记入 `docs/comparison/nasm-gap-analysis` §7。
4. EVEX 的模式门控只加 `kind==6`；VEX 在 32 位模式合法，不得一并拒掉。

## 改动清单

- `tools/insns.dat`：37 行，分三段（B1.8 标量/规约、B1.9 IFMA/VBMI、
  B1.10 压缩扩展与双路交集；广播族插在原 `vpbroadcastd` 处）。
- `tools/cpus.dat`：`[isa]` 末尾三键；`icelake`/`tigerlake`/
  `sapphirerapids`/`zen4` 补键。
- `src/lang_asm.c`：`enc_insn_db` 的模式门控加 `f->kind == 6` 一档。
- `tests/unit/test_lang_asm.c`：25 条正例 + 5 条负例。

## 验证

- 整段 `cmp` 与 NASM 3.02 逐字节一致：主段 221 字节、广播族 83 字节、
  `bits 32` 的 VEX 子集 21 字节。
- iced 回读：`vgetexpss`/`vgetexpsd` 的 SDM 形式 5 条解回同名。
- `coverage_probe.py` 的 `tatum_err` 65 → 51（仅剩 3DNow! 25 + `prefetch`
  + 刻意不登记的 `sysretq`）。
- Debug/Release 全量 ctest 各 239/239；五道门禁全绿。
