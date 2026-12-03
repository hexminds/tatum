---
card_id: TC-284
title: 补齐 SSSE3/SSE2 指令的 MMX 形式
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用既有 `mm,mm/m64` 类型词与 SSE NP 编码规格）
related_task: 形式级缺口审计（TC-283）承接
related_inv: INV-01, INV-03, INV-04
---

# TC-284 补齐 SSSE3/SSE2 指令的 MMX 形式

## 目标

形式级审计中 `AS108` 且源码含 `mm*` 的 18 个助记符，目前只有
`xmm,xmm/m128` 行，缺少 NASM 的 `mmxreg,mmxrm` 形式：

```
pabsb pabsd pabsw paddq palignr phaddd phaddsw phaddw
phsubd phsubsw phsubw pmaddubsw pmulhrsw pshufb
psignb psignd psignw psubq
```

`movd` 不计入：tatum 已有 `movd mm,r32/m32`；审计中的拒收来自 NASM
的 `o64`（`MOVD mmxreg,rm64`）扩展，属 NASM 侧，见审计报告 §4.2。

## 依据

- 审计报告 §4.1：[`insn-form-gap-audit-2026-12.md`](../../docs/comparison/insn-form-gap-audit-2026-12.md)。
- NASM 3.02 `x86/insns.dat`：`np 0f[38|3a] xx /r`，能力标 `SSSE3,MMX`
  （`paddq`/`psubq` 为 `WILLAMETTE,MMX`）。
- 本仓既有约定：`mm` 类型词、`SSE.NP.*` 编码、MMX 行紧跟同助记符的
  XMM 行；能力键取「引入该 MMX 形式的扩展」——`pmuludq mm` 用
  `sse2`、`pavgb mm` 用 `sse`、`paddd mm` 用 `mmx`。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：18 行，每行紧跟同助记符的 XMM 行：
  - `paddq`/`psubq`：`SSE.NP.0F:D4/FB /r`，能力 `sse2`。
  - 15 个 SSSE3：`SSE.NP.0F38:00..1E /r`，能力 `ssse3`。
  - `palignr`：`SSE.NP.0F3A:0F /r+ib`，能力 `ssse3`。
- `tests/unit_tests.py`：新增 MMX 字节金标准与门控用例。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc284-*` 用例。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 全部走数据表（INV-03），不新增类型词/编码种类/能力键。
- 操作数统一 `mm,mm/m64`；`palignr` 为 `mm,mm/m64,imm8`。
- 能力键按「引入该 MMX 形式的最小扩展」：`sse2` / `ssse3`，避免把
  SSSE3 形式挂到只有 MMX 的 CPU 上。
- 行序放在同助记符 XMM 行之后，保持连续（INV-04）；`mm` 与 `xmm`
  类型不相交，不产生首匹配歧义。

### 3. 兼容性与影响面

- 只新增形式，不改既有行、字节、CLI、诊断或 Golden。
- 生成表：助记符数不变（1870），形式 4145→4163。
- `xref_access.dat` 已有这些助记符的访存分类（`pshufb - r` 等），
  操作数个数不变，无需改。
- 反汇编随生成表自动获得 MMX 形式；既有 `66 0F38` 解码不变。

### 4. 被否决的方案

- **能力键统一写 `mmx`**：会让 Pentium MMX 接受 `pshufb mm` /
  `paddq mm`，门控错误。
- **用新类型词把 MMX/XMM 合并成一行**：需要改生成器与匹配语义，
  代价远大于 18 行数据。
- **补 `MOVD mm,rm64`**：这是 NASM 的 `o64` 扩展，等价 `movq`，
  不计入本卡。

### 5. 验证方式

- NASM 逐字节（已实测）：`pshufb mm0,mm1`=`0F 38 00 C1`、
  `paddq mm0,mm1`=`0F D4 C1`、`palignr mm0,mm1,4`=`0F 3A 0F C1 04`、
  `pabsb mm0,qword [rax]`=`0F 38 1C 00`。
- `unit_tests.py`：寄存器/内存、`sse2` 与 `ssse3` 门控负例。
- `nasm_syntax_matrix.py` 的 `tc284-*` 全 `same`。
- 生成器与 `check_insn_tables.py`；完整 Debug/Release CTest。

## 允许改动的文件

- `tools/insns.dat`
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tools/xref_access.dat`（仅在检查要求时）
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-284-mmx-forms.md`

## 明确禁止

- 手改生成物。
- 改既有 XMM/AVX 行、首匹配顺序或门控。
- 借机补 `movd`/`movmskpd` 的 r64 形式或其它 NASM 扩展。

## 验收

- 18 个助记符的 MMX 形式逐字节等于 NASM。
- 生成表形式数 4145→4163；无既有 Golden 变化。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 18 行 MMX 形式，紧跟同助记符 XMM 行；`sse2`×2、`ssse3`×16 |
| `src/lang_insn_tables.h` | 重新生成：1870 助记符 / 4163 形式 |
| `tests/unit_tests.py` | 新增 `test_tc284_mmx_forms`（8 条字节金标准 + 3 条门控） |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 新增 9 条 `tc284-*` |
| `docs/comparison/insn-form-gap-audit-2026-12.md` | §9 后续复核，0.1→0.2 |
| `docs/development-status.md` / `docs/development-log.md` | 2.180→2.181 / 0.362→0.363 |

### 偏离项

1. 无实现偏离。`MOVD` 按卡内设计排除（NASM `o64` 扩展）；审计复跑后
   仅剩它 1 行 `AS108`，与判定一致。
2. `cpu mmx` 预设下 0F 指令会先报 `AS082`（80286 门槛），门控负例改用
   `bits 32` + `pentium4`/`pentium3` 验证 `ssse3`/`sse2` 的 `AS083`。
3. 未提交：本轮无 Git 授权。

### 验证

- NASM 逐字节：`pshufb mm0,mm1`=`0F 38 00 C1`、`paddq mm0,mm1`=
  `0F D4 C1`、`palignr mm0,mm1,4`=`0F 3A 0F C1 04`、
  `pabsb mm0,qword [rax]`=`0F 38 1C 00`。
- `unit_tests.py` 全量 447 条通过；矩阵全量 2095 条，与 EXPECT 不符 0，
  `tc284-*` 9 条全 `same`。
- Release / Debug 全量 CTest：各 **287/287**。
- `check_insn_tables.py`、`gen_nasm_unimplemented.py --check`、
  文档与版本门禁全部通过。
