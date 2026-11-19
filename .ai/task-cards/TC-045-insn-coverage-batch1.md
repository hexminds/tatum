---
card_id: TC-045
title: 指令覆盖补口第一批：PCLMULQDQ / SHA / ADX / BMI1
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-045 指令覆盖补口第一批

> **定为 L1 的依据**（`change-control.md` §1）：全部是 `insns.dat` 第一层
> 数据行 + `cpus.dat` 的 `[isa]` 追加，不改代码、不改编码规格。
> NASM 缺口分析 T7「指令覆盖补口」的第一批。

## 起点

`docs/comparison/nasm-gap-analysis-2026-11.md` §2.3 列了指令覆盖缺口（T7），
当时判为「纯数据改动，可一张卡」。本批用探针把缺口量化：对 196 条候选写法
在 `bits 16/32/64` 下逐条对拍 NASM 3.02，得 **118 个助记符缺失**，分八族。
本批收其中最规整的四族（16 个助记符）。

## 目标

| 族 | 助记符 | 编码 |
| --- | --- | --- |
| PCLMULQDQ | `pclmulqdq`、`vpclmulqdq` | legacy `66 0F3A 44`+ib；VEX NDS 128/256 `C4 E3 71 44` |
| SHA | `sha1msg1`、`sha1msg2`、`sha1nexte`、`sha1rnds4`、`sha256msg1`、`sha256msg2`、`sha256rnds2` | 全 NP：`0F38 C8..CD`、`0F3A CC`+ib |
| ADX | `adcx`、`adox` | `66`/`F3` + `0F38 F6`，仅 32/64 位 |
| BMI1 | `andn`、`bextr`、`blsi`、`blsmsk`、`blsr` | VEX LZ NP `0F38 F2`/`F7`/`F3`，NDS / NDS3 / NDD 三种角色各一 |

## 不变式

1. **既有字节零变化**：只新增行，不改任何既有行的顺序或内容。
2. 新增 `[isa]` 键 `pclmul`、`sha`、`adx` **追加在 `[isa]` 末尾**，
   既有键的位序不变（`cpus.dat` 的硬约束）。
3. `adx` 的 parent 是 `bmi1`、`pclmul`/`sha` 的 parent 是 `aes`——都靠
   父级链累积，不新增机制。
4. 不新增编码规格：`NDS`/`NDS3`/`NDD`、`L0`、`NP`、`+ib`、`/N` 全部已存在。

## 改动清单

- `tools/insns.dat`：16 行（`andn`/`bextr`/`blsi`/`blsmsk`/`blsr` 各 2 行，
  其余各 1 行），分别在 AES/VAES 段后（PCLMUL/SHA/ADX）与 BMI2 段前（BMI1）。
- `tools/cpus.dat`：[isa] 末尾加三行；`haswell`/`broadwell`/`skylake`/
  `skylake-avx512`/`zen4` 的 isa 列补键（`pclmul` 四个、`adx` 三个、`sha` 一个）。
- 重新生成 `src/lang_insn_tables.h`（1075 助记符 / 2300 形式）与
  `src/lang_cpu_tables.h`（46 features）。
- `tests/unit/test_lang_asm.c`：19 条正例（字节全部取自 NASM 3.02 实测）
  + 3 条负例（`adcx ax, bx` 无 16 位形式、`cpu nehalem` 下 `andn` 报
  BMI1 缺失、`blsi [rax], ebx` 的内存目的）。
- 文档：`syntax-v0.1.md` §9.3 的 isa 键列表与 §9.7 的指令清单、
  `development-{status,log}`、`nasm-gap-analysis` §2.3 的 T7 状态。

## 验收

- [x] 覆盖探针：这 16 个助记符全部由 `tatum_err` 转为 `same`。
- [x] 整段对拍：`pclmulqdq`/`sha*`/`adcx`/`adox` 26 条 = 134 字节与 NASM
      逐字节一致；BMI1 13 条 = 65 字节一致（含内存源与 `r8d`–`r10d`）。
- [x] iced 回读：39 条全部解回同名助记符（`pclmulqdq` 按 imm8 bit0 展开成
      `pclmullqlqdq`/`pclmulhqlqdq`，属解码器命名约定，加别名归一后一致）。
- [x] 五道文档门禁全绿（`check_doc_cpu_names` 46 isa keys / 152 names）。
- [ ] Debug/Release 全量 ctest 全绿。

## 剩余缺口（下一批）

系统/特权 35 条、CET 15 条、AVX-512 补口 20 条、3DNow! 24 条、
x87 环境与 SSE 补充 12 条——共 102 条，另开卡。
