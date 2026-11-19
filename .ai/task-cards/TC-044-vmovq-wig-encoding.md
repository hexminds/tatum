---
card_id: TC-044
title: vmovq 内存形式改用 WIG 编码（拆开 GPR 与内存源的数据行）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0042]
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-044 vmovq 内存形式改用 WIG 编码

> **定为 L2 的依据**（`change-control.md` §1）：改动本身是 `insns.dat` 第一层
> 数据行（形似 L1），但产物字节对用户可见，且会改写
> `docs/comparison/libjpeg-turbo-corpus-2026-11.md` 的结论数字——按「判断不清
> 按高一级」记为 L2，配 ADR-0042。

## 目标（ADR-0042 D1–D4）

| 项 | 改动前 | 改动后 | NASM |
| --- | --- | --- | --- |
| `vmovq xmm0, [rax]` | `C4 E1 F9 6E 00`（VEX3） | `C5 FA 7E 00`（VEX2） | 同 |
| `vmovq xmm0, qword [rax]` | `C4 E1 F9 6E 00` | `C5 FA 7E 00` | 同 |
| `vmovq [rax], xmm0` | `C4 E1 F9 7E 00` | `C5 F9 D6 00` | 同 |
| `vmovq qword [rax], xmm0` | `C4 E1 F9 7E 00` | `C5 F9 D6 00` | 同 |
| `vmovq xmm0, [rax+8]` | `C4 E1 F9 6E 40 08` | `C5 FA 7E 40 08` | 同 |
| `vmovq [rax+rbx*2+8], xmm9` | `C4 61 F9 7E 4C 58 08` | `C5 79 D6 4C 58 08` | 同 |
| `bits 32` / `bits 16` 的内存形式 | 同上的 VEX3 | 同上的 VEX2 | 同 |

## 不变式

1. **GPR 形式字节零变化**：`vmovq xmm0, rax` = `C4 E1 F9 6E C0`、
   `vmovq rax, xmm1` = `C4 E1 F9 7E C8`、`vmovq xmm8, r9`、`vmovq r9, xmm8`
   全部维持原样（W=1 是 SDM 硬性要求，没有更短的等价编码）。
2. **`vmovq xmm, xmm` 零变化**：`C5 FA 7E`（本来就走的 690 行）。
3. **语义零变化**：`WIG` 表示 W 位被忽略，两种字节在硬件上执行同一件事
   （`tools/corpus/vmovq_exec.py` 已在真实 CPU 上验证过 store 方向）。
4. **EVEX 侧不动**（ADR-0042 D4）：EVEX 前缀固定 4 字节，W 位不影响长度。
5. 匹配路径不变：仍是「按行序首个类型词相符的形式」，
   **不引入「多匹配取最短」的通用机制**。

## 改动清单

- `tools/insns.dat`（VEX 段，690–692 行）：
  - 新增 `vmovq xmm,m64 VEX.F3.0F:7E/r avx`（与既有 690 行 `xmm,xmm` 同编码，
    照 `movq` 的 1361/1362 两行形状）；
  - 691 行 `xmm,r64/m64` 收窄为 `xmm,r64`；
  - 692 行 `r64/m64,xmm` 收窄为 `r64,xmm`，并新增
    `vmovq m64,xmm VEX.66.0F:D6/s avx`。
- 重新生成 `src/insn_tables.{c,h}`（或等价生成物）并跑 `check_insn_tables.py`。
- 测试：`tests/unit/test_lang_asm.c` 改 2 条既有断言（4541/4545 那两例），
  新增 `bits 32`、`bits 16`、高位寄存器 store、`[rax+rbx*2+8]` SIB 四类；
  `tests/compare_nasm/` 与 iced 回读各加 `vmovq` 内存形式。
- 文档：ADR-0042、`adr/README.md`、`development-{status,log}`、
  `docs/comparison/libjpeg-turbo-corpus-2026-11.md` 的 §6.3 与遗留表
  `P3` 项（追加「已由 TC-044 修掉」）、`syntax-v0.1.md` 若涉 W 位表述、
  `test-cases.md`（生成）。

## 验收

- [ ] `temp/tc044/probe.py` 17 例全部 `same`（改前 9 例不一致）。
- [ ] GPR 形式与 `xmm,xmm` 形式的既有断言一条不改仍通过。
- [ ] iced 回读：`vmovq` 两种方向的内存形式都解成 `vmovq`，操作数一致。
- [ ] libjpeg-turbo 语料定点重跑：原 30 条 `vmovq` 字节差归零。
- [ ] Debug/Release 全量 ctest 全绿；五道文档门禁全绿。
