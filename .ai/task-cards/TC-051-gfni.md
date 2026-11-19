---
card_id: TC-051
title: GFNI（Galois 域仿射变换）三条补登
level: L1
status: Done
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-051 GFNI 三条补登

> **L1**：`insns.dat` 第一层纯数据行 + `cpus.dat` 的 `[isa]` 追加与型号
> 补键，编码器一行未改。承接 TC-045 起的覆盖探针清单（`tatum_err` 剩 2 条
> 皆为刻意项），补的是遗留表里的「GFNI 未登记」。

## 目标

| 助记符 | 编码 | 角色 |
| --- | --- | --- |
| `gf2p8mulb` | `66 0F38 CF /r` | 传统 SSE，两操作数 |
| `gf2p8affineqb` | `66 0F3A CE /r ib` | 传统 SSE，+imm8 |
| `gf2p8affineinvqb` | `66 0F3A CF /r ib` | 传统 SSE，+imm8 |
| `vgf2p8mulb` | `VEX.NDS.66.0F38.W0 CF /r` | VEX 128/256 |
| `vgf2p8affineqb` | `VEX.NDS.66.0F3A.W1 CE /r ib` | VEX 128/256 |
| `vgf2p8affineinvqb` | `VEX.NDS.66.0F3A.W1 CF /r ib` | VEX 128/256 |
| 上三条的 `v` 形式 | `EVEX.NDS.<pp>.<map>.<W>:<opc>/r[+ib]` | EVEX 128/256/512 |

共 9 条数据行（3 传统 + 3 VEX + 3 EVEX）。

## 不变式

1. `AFFINEQB`/`AFFINEINVQB` 的 **VEX.W 是 1**（`W1`），`MULB` 是 `W0`；
   传统 SSE 形式没有 W 位（不是 `N64`，是不存在该字段）。
2. EVEX 形式**接受 `{k}{z}`**（不像 VAES 那样标 `NM`），没有广播，
   内存源按 **TFV** 压缩 disp8。
3. 新键 `gfni` 只能追加到 `[isa]` 段末；父级写 `avx`（硬件上 GFNI 只在
   有 AVX 的核上出现），`ortho`、`min_bits 32`。
4. 同一助记符的多行必须连续，EVEX 行排在 VEX 行之后。
5. 512 位形式挂 `avx512f`；128/256 位的 EVEX 由编码器按 B3 规则**自动**
   要求 `avx512vl`，数据行不重复登记。

## 改动清单

- `tools/cpus.dat`：`[isa]` 追加 `gfni`；型号补键 6 行（`icelake`、
  `tigerlake`、`sapphirerapids`、`alderlake`、`raptorlake`、`zen4`）。
- `tools/insns.dat`：文件末尾新增 D8 段 9 行。
- `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：重新生成。
- `tests/unit/test_lang_asm.c`：正例含 VEX/EVEX/掩码/disp8 压缩/传统形式，
  负例含「缺 `gfni`」「EVEX 窄宽度缺 `avx512vl`」。
- 文档：`syntax-v0.1.md` §9.3 键表与 §9.6 段落、`development-status.md`、
  `development-log.md`。

## 验收

- NASM 3.02 逐字节对拍（含 `xmm16`、`{k1}{z}`、`[rax+64]`/`[rax+65]`）。
- iced-x86 回读全部 9 条形式。
- `test_lang_asm` 项数增加；Debug/Release 全量 ctest 各 239/239。
- 五道门禁全绿。
