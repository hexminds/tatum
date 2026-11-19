---
card_id: TC-047
title: x87 环境/状态块、FCMOVcc 与 FXSAVE/MXCSR
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-047 x87 环境/状态块、FCMOVcc 与 FXSAVE/MXCSR

> **L1**：`insns.dat` 第一层数据行 + `cpus.dat` 的 `[isa]` 追加，加两处
> 小改（生成器的 x87 内存类型词白名单、匹配阶段的 REX.W 模式门控）。
> 承接 TC-045/046 的探针清单（118 个缺口助记符中的 x87/SSE 一族）。

## 目标

| 族 | 条数 | 编码要点 |
| --- | --- | --- |
| x87 环境/状态块 | 6 | `X87` 的 `/m`：`fldenv`/`frstor` 是 `D9`/`DD` 的 `/4`；`fstenv`/`fnstenv` 是 `D9 /6`（前者带 `9B`）；`fsave`/`fnsave` 是 `DD /6`（同上） |
| FCMOVcc | 8 | `DA C0+st(i)` 正向组、`DB C0+st(i)` 取反组；条件码在 ModRM 低 3 位 |
| FXSAVE 族 | 4 | `0F AE /0`、`/1`；64 位变体只差 REX.W |
| MXCSR | 2 | `0F AE /2`、`/3`，门控 `sse` |

## 不变式

1. 只新增行，不改既有 x87/SSE 行的字节与语义。
2. `[isa]` 只追加 `fxsr` 一键（`parent=sse`），**加在末尾**保持位序；
   型号侧只给 `pentium2`/`athlon` 补该键（K6 一代没有 FXSR）。
3. 数值形式仍必须写宽度前缀：`X87_MEM_TYPES` 只放宽到允许不限宽的
   `m`，`m16!`/`m32!`/`m64!`/`m80!` 的校验不动。
4. REX.W 的模式门控**只加在 kind=1（传统 SSE）**：VEX/EVEX 的 W 位在
   32 位模式下合法，不能一并拒掉。

## 改动清单

- `tools/insns.dat`：20 行（x87 两条新小节 + `xsave` 族旁的 FXSAVE/MXCSR）。
- `tools/cpus.dat`：`[isa]` 末尾 `fxsr`；`pentium2`、`athlon` 补键。
- `tools/gen_insn_tables.py`：`X87_MEM_TYPES` 加 `"m"` + 报错文案。
- `src/lang_asm.c`：`enc_insn_db` 的模式门控加 `kind==1 && f->w` 一档。
- `tests/unit/test_lang_asm.c`：27 条正例 + 5 条负例。

## 验证

- `temp/tc047/probe.py`：47 例，`same` 43 / `both_err` 4，`diff` 与
  `tatum_err` 归零。
- 三模式整段 `cmp` 与 NASM 3.02 一致：64 位 52 字节 / 32 位 30 / 16 位 23。
- `temp/tc047/iced_check.py`：42 条全解回同名（`9B` + `fn*` 需合流）。
- Debug/Release 全量 ctest 各 239/239；五道门禁全绿。
