---
card_id: TC-071
title: 通用寄存器类型词的宽度冲突诊断订正
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-20
related_adr: [ADR-0054]
related_task: [P12]
related_inv: [INV-01]
---

# TC-071 通用寄存器类型词的宽度冲突诊断订正

> **L2**：只改生成器 `TYPE_WORDS` 的两个诊断列（`err_kind` / `err_width`），
> 外加一条生成期自检；`lang_asm.c` 的文案分支零改动。**不动任何匹配/发射逻辑**，
> 编码字节不变。

## 背景

TC-069 新增 `r8/m8` 时发现：`err_width` 填 `E_VEC` 会把「通用寄存器的宽度不对」
报成「must be a xmm register」。当时只修了新词，把同族的 12 个既有类型词记为遗留
（`design-insn-tables.md` §5 第 1 条、`development-log.md` TC-069 遗留项）。

根因在 `report_match_error()` 的 `MATCH_WIDTH` 分支：文案完全由
`INSN_OP_DESCS[best_type].err_width` 决定，而 `E_VEC` 是 `switch` 的 **default**：

```c
default: { /* OPE_VEC：期望宽度来自描述符或共享向量宽度 */
    int want = bd->reg_w ? bd->reg_w : best_vw;
    diag_error_at(..., "operand %d of '%s' must be a %s register",
                  best_pos + 1, d->mn,
                  want == 64 ? "zmm" : (want == 32 ? "ymm" : "xmm"));
```

`reg_w` 是 1/2/4/8 时既不是 64 也不是 32，于是**一律印 xmm**。

### 实测（`build/bin/Release/tatum.exe --frontend lang -f bin`，2026-11-20T23:50:00+08:00）

| 源码 | 现在的文案 | 落到的词 |
| --- | --- | --- |
| `imul eax, al` | `operand 2 of 'imul' must be a xmm register` | `gprmW` |
| `movsx eax, eax` | `operand 2 of 'movsx' must be a xmm register` | `rm16` |
| `movzx eax, eax` | `operand 2 of 'movzx' must be a xmm register` | `rm16` |
| `movsxd rax, cl` | `operand 2 of 'movsxd' must be a xmm register` | `rm32` |
| `popcnt ax, eax` | `operand 2 of 'popcnt' must be a xmm register` | `r16/m16` |
| `lzcnt ax, eax` | `operand 2 of 'lzcnt' must be a xmm register` | `r16/m16` |

四条指令的第二个操作数根本不允许向量寄存器，让用户去查 xmm 是纯误导。

## 影响面（12 个词）

枚举方式：`TYPE_WORDS` 里 `kind ∈ {K_VPATH, K_GPATH, K_FIXREG}` 且
`err_kind`/`err_width` 落在 `E_VEC*` 的词。

| 词 | `err_kind` 现 → 新 | `err_width` 现 → 新 | 新文案 |
| --- | --- | --- | --- |
| `r8` | `E_VEC_ANY` → `E_GPR` | `E_VEC` → `E_GPR` | 8-bit general register |
| `r16` | `E_VEC_ANY` → `E_GPR` | `E_VEC` → `E_GPR` | 16-bit general register |
| `r16/m16` | `E_VEC_MEM` → `E_GPR_REGMEM` | `E_VEC` → `E_GPR_REGMEM` | 16-bit general register or a memory operand |
| `r32/m8` | `E_VEC_MEM` → `E_GPR_REGMEM` | `E_VEC` → `E_GPR_REGMEM` | 32-bit general register or a memory operand |
| `r32/m16` | `E_VEC_MEM` → `E_GPR_REGMEM` | `E_VEC` → `E_GPR_REGMEM` | 同上 |
| `r64/m8` | `E_VEC_MEM` → `E_GPR_REGMEM` | `E_VEC` → `E_GPR_REGMEM` | 64-bit general register or a memory operand |
| `r64/m16` | `E_VEC_MEM` → `E_GPR_REGMEM` | `E_VEC` → `E_GPR_REGMEM` | 同上 |
| `gprm8` | 不变 | `E_VEC` → `E_GPR_REGMEM` | 8-bit general register or a memory operand |
| `gprmW` | 不变 | `E_VEC` → `E_GPR_REGMEM_RANGE` | 16/32/64-bit general register or a memory operand |
| `rm8` | 不变 | `E_VEC` → `E_GPR_REGMEM_EXPL` | 8-bit general register or a memory operand with an explicit size |
| `rm16` | 不变 | `E_VEC` → `E_GPR_REGMEM_EXPL` | 16-bit … |
| `rm32` | 不变 | `E_VEC` → `E_GPR_REGMEM_EXPL` | 32-bit … |

文案后缀差异是有意的：`rm*` 是 `F_FIXED_SRC`，内存必须写宽度词，所以保留
`with an explicit size`；`gprmW` 是共享宽度词，宽度由另一操作数定，文案给区间。

### 两个「不动」的词（各有理由，不属遗漏）

- **`cl`**（`K_FIXREG`，`err_width = E_VEC_ANY`）：`shl al, ch` 走的是
  `err_kind = E_CL`，报 `must be 'cl'`——比「8-bit general register」更准。
  `cl` 恒为 8 位，`MATCH_WIDTH` 对它不可达（实测 `shl al, ch` / `shl eax, ch` /
  `rol al, dx` 三条都是 `must be 'cl'`）。
- **`memg`**（`K_GPATH`，`err_width = E_VEC_ANY`）：仅内存，`MATCH_WIDTH` 在
  `op->kind == OP_MEM` 分支就返回 `operand size mismatch in '%s'`，
  进不到 `err_width`。

## 实施

1. `tools/gen_insn_tables.py` 的 `TYPE_WORDS`：按上表改 12 个词的两列
   （`r8`/`r16` 只改 `err_kind`+`err_width`，其余多为只改 `err_width`）。
   词条顺序、`reg_w`/`mem_w`/`flags` 一律不动——枚举数值必须稳定。
2. `src/lang_asm.c`：把 `MATCH_WIDTH` 分支里那份窄 switch 抽成
   `report_operand_class()`，两列诊断类别共用一份文案（`OPE_*` 枚举与文案
   都已存在）。
3. 测试 `tests/unit/test_lang_asm.c`：补断言覆盖上表 6 条实测 + `r8/m8`
   的对照，并**双向**钉住——原报 `xmm` 的位置现在报通用寄存器，原本正确的
   `setz ax` / `mov al, eax` 文案不许变。
4. 文档：`design-insn-tables.md` §5 第 1 条把「不在本卡范围」改为已订正；
   `development-log.md` 记本轮；`docs/development-status.md` 计数不变
   （类型词 84 / 形式 2462 / 助记符 1204）。

> **不设生成期自检**（用户 2026-11-20 选定）：原本计划的「GP 词的 `err_width`
> 落在 `E_VEC*` 即生成失败」会引入一张白名单（`cl`、`memg` 两个合理例外），
> 判定规则与收益不成比例。复发由测试断言兜住——新增词若填错诊断列，
> 对应指令的错误文案断言会打红。

## 验收

- [x] `imul eax, al` → `operand 2 of 'imul' must be a 16/32/64-bit general register`
- [x] `movsx eax, eax` / `movzx eax, eax` → `… must be a 8-bit general register`
- [x] `movsxd rax, cl` → `… must be a 32-bit general register`
- [x] `popcnt ax, eax` / `lzcnt ax, eax` / `tzcnt ax, eax` → `… must be a 16-bit general register`
- [x] `setz ax` 仍报 `must be a 8-bit general register`（TC-069 行为不回退）
- [x] `setz xmm0`（类别不符）仍报 `… or a memory operand`
- [x] `shl al, ch` 仍报 `must be 'cl'`（`cl` 未误伤）
- [x] `paddb ymm0, xmm1` / `paddb xmm0, ymm1` 向量文案零变化（都是 `must be a xmm register`）
- [x] 编码字节零变化：全量往返 `ok` 2719 / `bad` 5 不变
- [x] Debug + Release `ctest` 245/245；`test_lang_asm` 8564 → **8588**
- [x] 五道门禁全绿

**实测（`build/bin/Debug/tatum.exe --frontend lang -f bin`，2026-11-21T00:40:00+08:00）**

| 源码 | 输出 |
| --- | --- |
| `imul eax, al` | `operand 2 of 'imul' must be a 16/32/64-bit general register` |
| `movsx eax, eax` | `operand 2 of 'movsx' must be a 8-bit general register` |
| `movsxd rax, cl` | `operand 2 of 'movsxd' must be a 32-bit general register` |
| `popcnt ax, eax` | `operand 2 of 'popcnt' must be a 16-bit general register` |
| `setz ax` | `operand 1 of 'setz' must be a 8-bit general register` |
| `setz xmm0` | `operand 1 of 'setz' must be a 8-bit general register or a memory operand` |
| `shl al, ch` | `operand 2 of 'shl' must be 'cl'` |
| `paddb ymm0, xmm1` | `operand 1 of 'paddb' must be a xmm register` |

## 偏离项

1. **`lang_asm.c` 不是零改动**。卡里写「零改动」的假设是错的：只改数据表
   重编译后文案**一字未变**。原因见「背景」——`MATCH_WIDTH` 的 switch 只覆盖
   `OPE_GPR`/`OPE_GPR_RANGE`/`OPE_KREG` 三档，其余类别（`E_GPR_REGMEM*`）
   照样落到 default。落法：把那段 switch 抽成 `report_operand_class()`，
   两列诊断类别（`err_kind` / `err_width`）共用一份文案——`err_width` 这一列
   **必须继续有消费者**，否则改它等于改死数据（第一版就是把宽度分支整段删掉，
   `err_width` 随即变成无人读的字段）。
2. **宽度路径不提「或是一个内存操作数」**。验收原写的是「16-bit general
   register **or a memory operand**」，落地时加了 `reg_only`（= `best_tag
   == MATCH_WIDTH`）：操作数已经确定是寄存器，那半句只是噪音，且会让
   `setz ax` 的文案偏离 TC-069。`setz xmm0` 这类类别不符照旧提内存。
3. **`movsx eax, eax` 报 8-bit 而非 16-bit**。`movsx` 的源有两行（`rm8`/
   `rm16`），两条都失配、同分，先命中的是 `rm8`。两种源本来就都合法，
   文案取其中一支即可。
4. **`r32/m8`、`r64/m8` 在 `insns.dat` 里零引用**（`crc32` 用的是 `r8`/
   `r16`/`r32` 单列行）。枚举数值必须稳定，不能删，只订正诊断列。

## 边界与不做

- 不引入错误码/分级（`MERR_*` 那套是独立的持续项，不在本卡）。
- 不改 MATCH_WIDTH 的**判定**，只改文案来源；`operand size mismatch in '%s'`
  （内存侧）与 `operand size required`（缺前缀）文案不变。
- `tests/report/cases/*.html` 是未跟踪的生成物（`git ls-files tests/report`
  只有两个模板），里面残留的旧文案不用手工改，跑测试会自动重写。

