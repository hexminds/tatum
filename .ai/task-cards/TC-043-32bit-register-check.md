---
card_id: TC-043
title: 16/32 位模式的寄存器可用性校验收到形式发射统一入口
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0041]
related_task: [P8]
related_inv: [INV-01, INV-03]
---

# TC-043 32 位寄存器可用性校验

> **定为 L2 的依据**（`change-control.md` §1）：语言可见行为——`bits 32` 下
> 一批此前**静默编出错码**的写法改为报错；改动落在编码器核心（匹配/发射）。
> `bits 64` 与所有合法输入的字节**零变化**。

## 目标（ADR-0041 D1–D4）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| 校验位置 | `build_rex()` 内部（只有 GPR 路径调用，`nops` 传 1 或 0） | `emit_insn_form()` 入口，覆盖全部编码器 |
| `pmovmskb r12d, xmm0`（bits 32） | 静默 `66 0F D7 E0` | `register 'r12d' is not available in 32-bit mode` |
| `pmovmskb r12d, mm0` | 静默 `0F D7 E0` | 同上 |
| `pextrw r12d, mm0, 1` | 静默 `0F C5 C0 01` | 同上 |
| `pextrw r12d, xmm0, 1` | 静默 `66 0F C5 C0 01` | 同上 |
| `movdqa xmm8, xmm0` | 静默 `66 0F 6F C0` | `register 'xmm8' is not available in 32-bit mode` |
| 报错位置 | 语句级 `line`/`col` | 操作数自身位置 |

## 不变式

1. **合法输入零变化**：`bits 64` 整条短路；`bits 16`/`bits 32` 的合法寄存器
   都满足 `code < 8` 且无 `force_rex`。既有 golden 与断言一条不改。
2. `bits 16` 的 `ah`–`bh`（`code 4..7` + `high8`）不受影响。
3. 判据与 `build_rex` 旧循环**同源**（`code >= 8 || force_rex`），不新增概念。
4. `build_rex` 删掉旧循环后只剩「算 REX 字节」一个职责；`emit_insn_form`
   是唯一调用者（`lang_asm.c` 内只有一处 `return emit_insn_form(...)`）。

## 改动清单

- `src/lang_asm.c`：`emit_insn_form` 入口加寄存器可用性循环（放在 `n64`
  与 `far` 校验之后、`f->kind` 分派之前）；`build_rex` 删除 `bits != 64`
  分支里的那个循环，保留「无 REX」的早退。
- 测试：`tests/unit/test_lang_asm.c` 增一节（`bits 32` 五条负例 + `bits 16`
  一条 `force_rex` 负例 + 合法寄存器正例 + `bits 64` 同写法仍可编）；
  `tests/golden/` 视需要加一条集成用例。
- 文档：ADR-0041、`adr/README.md`、`syntax-v0.1.md` §9.3/§9.6 的模式门控
  表述、`development-{status,log}`、`test-cases.md`（生成）。

## 验收

- [ ] `bits 32`：`pmovmskb r12d, xmm0` / `pmovmskb r12d, mm0` /
      `pextrw r12d, mm0, 1` / `pextrw r12d, xmm0, 1` / `movdqa xmm8, xmm0`
      全部报 `not available in 32-bit mode`。
- [ ] `bits 16`：`movdqa xmm8, xmm0`、`movdqa xmm0, xmm8` 同样报错。
- [ ] 正例不变：`bits 32` 的 `pmovmskb eax, xmm0`、`pextrw eax, xmm0, 1`、
      `movdqa xmm0, xmm1` 字节与改动前一致；`bits 64` 的 `r12d`/`xmm8` 照旧可编。
- [ ] Debug/Release 全量 ctest 全绿；五道文档门禁全绿。
