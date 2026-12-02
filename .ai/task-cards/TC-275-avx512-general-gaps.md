---
card_id: TC-275
title: 补齐 AVX-512 通用族（VPCMP/VPTEST/VPERM/BLEND/最值/广播）
level: L2
status: Draft
owner: funnyddq
created: 2026-12-02
confirmed: -
related_adr: 需先立 ADR（承接 ADR-0129 的 AVX-512 元组机制）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-03, INV-04, INV-05
---

# TC-275 补齐 AVX-512 通用族

## 目标

补齐普查中 117 个 AVX-512 通用助记符：`vpcmp* imm` 族、`vptestm/n*`、
`vpermb/w/i2/t2`、`vblendm*`/`vpblendm*`、`vpabsq`/`vpmin/max q`、
`vshuff32x4/64x2`、`vpbroadcast*`、`vpshufbitqmb`、`vcvtudq2ps`、
`vcvtusi2sd/ss`、`vpandnd`。

## 依据

- 普查报告 §4：`vpcmp*` 76、测试/置换/混合/最值 23、广播 14、
  `vpblendm*` 4 等。
- 现状：`vpcmpeqb` 等固定谓词形式有，`vpcmpb k, ..., imm` 没有；
  `vpermb`、`vptestmb`、`vpabsq` 等整族缺失。
- 编码依据：Intel SDM Vol.2 AVX-512 章节；NASM 3.02；iced-x86。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：按族新增数据行。
  - `vpcmp{b,d,q,w,ub,ud,uq,uw}` + 别名 `vpcmpeq/ge/gt/le/lt/neq/nge/ngt/nle/nlt*`。
  - `vptestm{b,w,d,q}`、`vptestnm{b,w,d,q}`。
  - `vpermb/w/i2b/i2w/t2b/t2w`。
  - `vblendmpd/ps`、`vpblendmb/md/mq/mw`。
  - `vpabsq`、`vpminsq/uq`、`vpmaxsq/uq`。
  - `vshuff32x4/64x2`、`vpbroadcastmb2q/mw2d`、
    `vbroadcastf/i 32x2/32x4/32x8/64x2/64x4`。
  - `vpshufbitqmb`、`vcvtudq2ps`、`vcvtusi2sd/ss`、`vpandnd`。
- `tools/cpus.dat`：核对 `avx512f/bw/vbmi/vbmi2/bitalg` 等键；缺则补键
  并同步 `--show-config` Golden 与 `docs/keywords.md` §7。
- `tools/gen_insn_tables.py`：若需新操作数类型词/元组（如 `k` 目的 +
  `imm8` 谓词、广播元组），先补生成器。
- `src/lang_asm_internal.h` 的别名表（TC-227/ADR-0167）：接 `vpcmp*`
  谓词别名，避免 64 条重复行。
- `tests/compare_nasm/`、`tests/test-cases.cmake`、`docs/test-cases.md`。

### 2. 取向

- 基础 `vpcmp*` 用真编码行；`vpcmpeq*` 等用别名表映射到同一条编码。
- 复用既有 EVEX 规格与元组；能复用就不新增元组。
- 门控按 SDM 的 CPUID 位分组，挂到 `cpus.dat` 既有 `avx512*` 键。
- 行序：带掩码/广播的更具体形式在前，基础形式在后。

### 3. 兼容性与影响面

- 只新增形式；不改既有 AVX-512 行与字节，既有 Golden 不应变化。
- 若新增 `cpus.dat` 键，会改变 `--show-config` 输出，属公共契约，
  必须同批更新 Golden 与文档。
- 新增元组/类型词会改生成器契约，因此本卡定为 L2，需先有 Accepted ADR。

### 4. 被否决的方案

- **只加别名不加基础 `vpcmp* imm` 行**：别名无编码可映射。
- **在 C 里按谓词拼 `imm8`**：违反 INV-03，且丢掉掩码/广播组合。
- **从 NASM `insns.dat` 运行期/构建期生成**：违反 INV-05 与自包含构建。

### 5. 验证方式

- `check_insn_tables.py` + 重新生成；`nasm_diff.py` 每族至少 2 例
  （寄存器/内存、掩码、广播、VL 128/256/512）。
- `iced_check.py` 解码自己的产物；iced 不认识的条目按已知工具缺口
  登记，不得写成「已对拍」。
- `cpus.dat` 门控用例：开启/关闭对应键各一例，`--show-config` Golden。
- 完整 Debug/Release ctest。

## 允许改动的文件

- `tools/insns.dat`、`tools/cpus.dat`、`tools/gen_insn_tables.py`
- `src/lang_asm_internal.h`（别名表）
- `tests/compare_nasm/` 语料、`tests/test-cases.cmake`、`docs/test-cases.md`
- `docs/keywords.md` §7、`--show-config` Golden、`docs/design-insn-tables.md`
- 先决 ADR 文档（新建）

## 明确禁止

- 手改生成物；跳过 `check_insn_tables.py`。
- 把 64 条 `vpcmp*` 别名逐条复制成编码行而不走别名表。
- 未立 ADR 就改生成器契约或 `cpus.dat` 键。

## 验收

- 普查中本卡族全部转为 `same`；掩码/广播/128/256/512 至少各一例。
- `--show-config` 与 `docs/keywords.md` 同步；门控正反例通过。
- 完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

（实施后填写）
