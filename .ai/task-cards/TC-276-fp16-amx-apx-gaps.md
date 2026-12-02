---
card_id: TC-276
title: 补齐 FP16/4FMAPS/4VNNIW、AMX 转置/复数与 APX JMPABS
level: L2
status: Draft
owner: funnyddq
created: 2026-12-02
confirmed: -
related_adr: 需先立 ADR（新编码图/新 ISA 键）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-03, INV-04
---

# TC-276 补齐 FP16/4FMAPS/4VNNIW、AMX 转置/复数与 APX JMPABS

## 目标

补齐普查中的新编码族：AVX512-FP16 复数与 `vendscaleph/sh`、
4FMAPS/4VNNIW、AMX 转置与复数、以及 APX `jmpabs`。

## 依据

- 普查报告 §4：FP16/4FMAPS/4VNNIW 10、AMX 转置/复数 10、
  杂项含 `jmpabs`。
- 现状：tatum 已有 AMX 基础与 APX 前几批，但这些指令不在表内。
- 依据手册：Intel SDM（FP16/AMX/APX）、AMD APM（AMX 复数相关）、
  NASM 3.02。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：
  - `vfcmaddcph/csh`、`vendscaleph/sh`。
  - `v4fmaddps/ss`、`v4fnmaddps/ss`、`vp4dpwssd/s`。
  - `t2rpntlvwz0rs/t2rpntlvwz1rs` 及其 `t1` 变体、`tconjtfp16`、
    `ttcmmimfp16ps`、`ttcmmrl fp16ps`、`ttdpfp16ps`、`ttmmultf32ps`。
  - `jmpabs`。
- `tools/cpus.dat`：补 `avx512-fp16`、`amx-transpose`、`amx-complex`、
  `amx-tf32`、`apx` 等键（若缺）；同步 `--show-config` Golden。
- `tools/gen_insn_tables.py`：若 AMX 转置需要新编码图/前缀组合，先补
  生成器与规格。
- `tests/compare_nasm/`、`tests/test-cases.cmake`、`docs/test-cases.md`。
- `docs/design-insn-tables.md`：新增编码图/元组说明。

### 2. 取向

- 先确认每条指令的编码图与元组；能在既有 EVEX/VEX 规格里表达的不新增
  编码种类。
- AMX 转置若使用新 map，按「新编码种类」处理，先立 ADR。
- `jmpabs` 复用 APX 的 `REX2`/`EVEX` 前缀与立即数规则，不单独造编码。
- 门控按 SDM/APM 的 CPUID 位分组。

### 3. 兼容性与影响面

- 只新增形式；不改既有 AMX/APX 行与字节。
- 新增 `cpus.dat` 键会改 `--show-config`，需同批更新 Golden/文档。
- iced-x86 可能不反汇编 AMX 转置/复数；这类条目以 NASM 与手册为准，
  并在对拍脚本里标为工具缺口，不得伪造「iced 一致」。

### 4. 被否决的方案

- **按 NASM 源码生成整表**：违反 INV-05，且会把 NASM 私有别名带进来。
- **只支持 64 位形式**：FP16/AMX 在 32 位也可用，会留下半族缺口。
- **用 `db` 手写字节**：违反 INV-03，门控与重定位都丢失。

### 5. 验证方式

- `check_insn_tables.py` + 重新生成。
- `nasm_diff.py`：每条至少一例；AMX 用 `tmm` 操作数，FP16 用
  `xmm/ymm/zmm` 与掩码各一例。
- `iced_check.py`：能解码的必须一致；不能解码的登记为工具缺口。
- 门控正反例 + `--show-config` Golden；完整 Debug/Release ctest。

## 允许改动的文件

- `tools/insns.dat`、`tools/cpus.dat`、`tools/gen_insn_tables.py`
- `tests/compare_nasm/` 语料、`tests/test-cases.cmake`、`docs/test-cases.md`
- `docs/keywords.md` §7、`--show-config` Golden、`docs/design-insn-tables.md`
- 先决 ADR 文档（新建）

## 明确禁止

- 未立 ADR 就新增编码图/前缀组合。
- 手改生成物；把 iced 未覆盖写成已覆盖。
- 借机补系统/厂商指令（归 TC-277）。

## 验收

- 普查中本卡族全部转为 `same`（或明确登记为工具缺口）。
- 门控与 `--show-config` 同步；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

（实施后填写）
