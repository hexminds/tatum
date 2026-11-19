---
card_id: TC-049
title: 3DNow! 后缀编码种类与 26 个助记符（T7 收口）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0043]
related_task: [P8, P11]
related_inv: [INV-01, INV-02]
---

# TC-049 3DNow! 后缀编码种类与 26 个助记符

> **L2**：新增编码种类（`3DNOW.<ss>/r` → `kind=10`），要改生成器与
> `lang_asm.c` 的模式引擎。ADR-0043 已 Accepted。这是 TC-044 建立的覆盖
> 探针清单（118 个缺口助记符）的**最后一块**。

## 目标

| 族 | 条数 | 编码 |
| --- | --- | --- |
| 3DNow! 算术 | 24 | `0F 0F /r` + ModRM + [SIB/disp] + 后缀 imm8 |
| `femms` | 1 | `FIXED.0F0E`（无 ModRM，走既有种类） |
| `prefetch` | 1 | `SSE.NP.0F:0D/0`（走既有种类） |

后缀表（NASM 3.02 实测；`pmulhrw` 取自 iced-x86，见 ADR-0043 D6）：

```text
pfadd 9E   pfsub 9A   pfsubr AA  pfmul B4   pfrcp 96    pfrcpit1 A6
pfrcpit2 B6 pfrsqrt 97 pfrsqit1 A7 pfacc AE pfcmpge 90 pfcmpeq B0
pfcmpgt A0 pfmax A4   pfmin 94   pfnacc 8A  pfpnacc 8E  pavgusb BF
pi2fd 0D   pi2fw 0C   pf2id 1D   pf2iw 1C   pswapd BB   pmulhrw B7
```

## 不变式

1. 后缀是**编码的一部分**，不是操作数：数据行写 `3DNOW.9E/r`，源码里
   永远只有 `pfadd mm1, mm2`。
2. `3DNOW` 规格**只允许 `/r`**——3DNow! 没有 `/s`、`/N` 与可组合前缀。
3. 发射复用 `emit_legacy_modrm(map=1, opc=0x0F)` 后 `put8(suffix)`，
   **不新写 ModRM 发射函数**。
4. `InsnForm.suffix` 用 C99 designated initializer 加入，既有行只多
   `.suffix = 0`，不得发生位置错位。
5. `femms` 与 `prefetch` 不进新种类（分别是 `FIXED` 与 `SSE`）。

## 改动清单

- `tools/gen_insn_tables.py`：`ENC_3DNOW_RE`、`kind=10` 解析、`Form.suffix`、
  `InsnForm` 的 `suffix` 字段与初始化器输出。
- `src/lang_asm.c`：`emit_insn_form` 加 `kind == 10` 分支（6 行）。
- `tools/insns.dat`：头部「编码规格」补 `3DNOW` 一节；26 行数据。
- `tests/unit/test_lang_asm.c`：正例 + 负例。

## 验证

- 整段 `cmp` 与 NASM 3.02 逐字节一致（24 条中除 `pmulhrw` 的 23 条 +
  `femms` + `prefetch`），含内存形式的 disp8 与 SIB。
- iced-x86 回读全部 24 条算术 + `femms` + `prefetch`，解回同名
  （`pmulhrw` 只走这一道）。
- 覆盖探针 `tatum_err` 51 → **2**（`sysretq` 刻意不登记、`vgetexpss`
  三操作数刻意拒收）。
- Debug/Release 全量 ctest 各 239/239；五道门禁全绿。
