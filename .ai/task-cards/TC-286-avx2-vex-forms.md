---
card_id: TC-286
title: 补 AVX2 VEX 变量移位与修正 VEX 源内存宽度
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用既有 `vx,vx,vx/mvx` 与 `xmm/m*` 类型词）
related_task: 形式级缺口审计（TC-283）承接
related_inv: INV-01, INV-03, INV-04
---

# TC-286 补 AVX2 VEX 变量移位与修正 VEX 源内存宽度

## 目标

形式级审计的两类 VEX/AVX2 缺口：

1. `vpsllvq`/`vpsrlvq` 只有 EVEX 行，缺 AVX2 的 VEX 形式；
   NASM 在无掩码的 xmm/ymm 写法下编出 `C4 E2 F9/FD 47/45`。
2. `vpmovsxbd/bq/wq`、`vpmovzxbd/bq/wq` 的 `ymm` VEX 行把源内存
   写成 `xmm/m128`，导致显式 `m64`/`m32` 时落不到 VEX 行、改走
   EVEX（`gap_diff` / `AS235`）。NASM 的 VEX 源宽度分别是
   bd→m64、bq→m32、wq→m64（ZX 同）。

## 依据

- 审计报告 §4.1 / §6。
- NASM 3.02 `x86/insns.dat`：
  - `VPSLLVQ xmmreg,xmmreg*,xmmrm128 [rvm: vex.nds.128.66.0f38.w1 47 /r]`
    与 `ymmreg` 256 位行（`C4 E2 F9 47` / `C4 E2 FD 47`）。
  - `VPSRLVQ` 同形，操作码 `45`。
  - `VPMOVSXBD ymmreg,xmmrm64`、`VPMOVSXBQ ymmreg,xmmrm32`、
    `VPMOVSXWQ ymmreg,xmmrm64`（ZX 为 `0x31/0x32/0x34`）。
- 本仓既有 `vpsllvd`/`vpsrlvd` 的 `VEX.NDS.66.0F38:47/45` 行是模板；
  `vpsllvq` 只需加 `W`。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：
  - 在 `vpsllvq` 的 EVEX 行之前加
    `vpsllvq vx,vx,vx/mvx VEX.NDS.W.66.0F38:47/r avx2`；
    `vpsrlvq` 同形加 `:45`。
  - 6 个 YMM VEX 行的源内存宽度改为：
    `vpmovsxbd`/`vpmovzxbd` → `xmm/m64`；
    `vpmovsxbq`/`vpmovzxbq` → `xmm/m32`；
    `vpmovsxwq`/`vpmovzxwq` → `xmm/m64`。
- `tests/unit_tests.py`：新增 `test_tc286_avx2_vex`（VEX 字节 +
  显式内存宽度）。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc286-*`。
- `docs/comparison/insn-form-gap-audit-2026-12.md`：§9 复核补记。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 纯数据行（INV-03）。VEX 行放在 EVEX 行之前：无装饰符的
  xmm/ymm 输入按首匹配命中更短的 VEX，与 NASM 默认选形一致；
  zmm 或带 `{k}` 才落到 EVEX。
- `vx,vx,vx/mvx` 复用既有等宽 VEX 语义；`W` 位区分 q 版。
- 宽度修正只改内存侧：寄存器源仍是 `xmm`（`xmm/m*` 的
  `reg_w=16`），不影响 `vpmovsxbd ymm0, xmm0`。
- 两个操作数的中央省略规则（`xmmreg*`）已由 `enc_insn_db` 处理，
  新增 VEX 行后 `vpsllvq ymm0, [rax]` 自动可用。

### 3. 兼容性与影响面

- 只新增 2 行 + 6 行宽度修正，既有编码字节不变；无装饰符输入
  的选形从 EVEX 改为 VEX，与 NASM 一致。
- 生成表：助记符数不变，形式 +2（预估 4181→4183）。
- 反汇编随生成表自动获得 VEX 形式；既有 EVEX 解码不变。

### 4. 被否决的方案

- **把 EVEX 行改成 `vx`**：会丢失 zmm 与掩码能力，且 EVEX 编码
  需要 `vzx` 的宽度共享。
- **给 YMM 行保留 `xmm/m128` 并用 `m32!/m64!` 拆行**：会让裸内存
  也必须写宽度，与 NASM 的 `mem64/mem32` 语义不符。

### 5. 验证方式

- NASM 逐字节（已实测）：`vpsllvq ymm0,ymm1,ymm2`=`C4 E2 F5 47 C2`；
  `vpmovsxbd ymm0, qword [rax]`=`C4 E2 7D 21 00`。
- `unit_tests.py`：VEX 字节、显式 `m64`/`m32`、zmm 仍走 EVEX。
- `nasm_syntax_matrix.py` 的 `tc286-*` 全 `same`。
- 生成器与 `check_insn_tables.py`；完整 Debug/Release CTest。

## 允许改动的文件

- `tools/insns.dat`
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-286-avx2-vex-forms.md`

## 明确禁止

- 手改生成物。
- 改 `vpsllvd`/`vpsrlvd` 或既有 EVEX 行的编码与行序。
- 借机调整反汇编器或诊断文案。

## 验收

- 2 个新 VEX 形式与 6 个宽度修正逐字节等于 NASM。
- 生成表助记符数不变；无既有 Golden 变化。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

- `tools/insns.dat`：`vpsllvq`/`vpsrlvq` 各加 `VEX.NDS.W.66.0F38:
  47/45/r`（放在 EVEX 行前）；6 个 `vpmovsx*/zx*` 的 YMM 行源内存
  改为 `xmm/m64`（BD/WQ）、`xmm/m32`（BQ）。
- 生成表 4190 形式、1870 助记符不变；`tests/unit_tests.py` 增
  `test_tc286_avx2_vex_forms`（11 条字节 + 1 条拒绝），矩阵增
  `tc286-*` 9 条，全 `same`。
- 偏离：无。省略中位源 `vpsllvq ymm0, [rax]` 由既有中央规则展开，
  字节 `C4 E2 FD 47 00` 与 NASM 相同。
- 验证：Release/Debug 全量 CTest 各 287/287。
