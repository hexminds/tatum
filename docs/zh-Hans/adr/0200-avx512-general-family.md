---
title: AVX-512 通用族补口（VPCMP/VPTEST/VPERM/BLEND/最值/广播）
adr_id: ADR-0200
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0200 AVX-512 通用族补口

- **状态**：Accepted（2026-12-03 用户选择「确认，全部 119 条」）
- **日期**：2026-12-03
- **影响范围**：`tools/insns.dat`（89 行）、`tools/xref_access.dat`、
  `src/lang_asm_names.c`、`src/lang_asm_internal.h`、
  `src/lang_asm_encode.c`、生成物、`tests/`、`docs/`
- **相关**：ADR-0129（AVX-512 元组与 `T1` 哨兵）、
  ADR-0167（NASM 别名层）、ADR-0191（`vcmpeq_oq*` 的 k 目标别名）、
  ADR-0053（反汇编共用数据表）、ADR-0125（能力掩码 128 位）

## 1. 背景

2026-12 普查把 NASM 3.02 的 1996 个助记符与 tatum 逐字节比对后，
`vpcmp*`、`vptest*`、`vperm*`、`vblendm*`、`vpabsq`、
`vpmin/max q`、`vshuff*`、`vbroadcast*`、`vpshufbitqmb`、
`vcvtudq2ps`、`vcvtusi2sd/ss`、
`vpandnd` 前缀下仍有 **119 条 `reject`**。逐条回查 NASM 数据行与实测字节后分三层：

| 层 | 数量 | 性质 |
| --- | ---: | --- |
| 基础 `vpcmp{b,w,d,q,ub,uw,ud,uq}`（带 imm8） | 8 助记符 / 12 行 | 真编码行 |
| `vpcmp<谓词><类型>` | 64 助记符 | 基础行 + 固定 imm8 的源码层别名 |
| 其余 AVX-512 族 | 43 助记符 / 73 行 | 真编码行 |
| VEX 化 SSE4.2 `vpcmpestr/istr{i,m}` | 4 助记符 / 4 行 | 真编码行 |

`vpcmpeqb`/`vpcmpgt{b,w,d,q}` 等固定谓词名字**已经存在**，
缺的是 `0F3A 3E/3F/1E/1F` 的 imm8 形式以及别名。
普查按助记符级把 4 条 VEX SSE4.2 归入 `vpcmp*` 桶，故本批一并收口。

## 2. 决策

### D1 数据行：55 助记符 / 89 行

`tools/insns.dat` 追加，按族连续书写。要点：

- `vpcmp*`：`k,vzx,vzx/mvzx,imm8`（`.TFV`）；`d/ud` 加
  `k,vzx,m32bcst,imm8`（`.T4`），`q/uq` 加 `m64bcst`（`.T8`）。
- `vptestm{b,w}`、`vptestnm{b,w}` 无广播；`vptestnmd/mq` 各加广播行。
- `vpermb`、`vpermi2b/w`、`vpermt2b/w`、`vblendm*`、
  `vpblendm*`、`vpabsq`、`vpmin/max{s,u}q`、
  `vpshufbitqmb`、`vpandnd` 用 `vzx` 形式加 SDM 允许的广播行。
- `vshuff32x4/64x2` 只有 256/512 位：
  用显式 `ymm`/`zmm` 两档，不写 `vzx`，避免多收 128 位。
- `vbroadcastf32x2/f64x2/i32x2/i64x2/f32x4/i32x4`
  用显式 `ymm`/`zmm`（`i32x2` 三档）；`f32x8/i32x8/f64x4/i64x4` 只有 `zmm`；
  `vbroadcastf128/i128` 是 VEX 256 位旧形式。
- `vcvtudq2ps`：`vzx,vzx/mvzx`（512 位 `ER`）+ `m32bcst`。
- `vcvtusi2sd/ss`：仿 `vcvtsi2sd/ss` 的 4 行（`m32!`/`r32`/`m64!`/`r64`）。
- 门控只用既有键：`avx512f/bw/dq/vbmi/bitalg/cd`、`avx`、`avx2`。
  128/256 位的 `avx512vl` 由 `enc_insn_db` 的既有检查自动追加。

**元组映射**（易错点）：`disp8 × N` 按**内存字节数**，
不是元素个数。`vbroadcast*X4`（128 位内存）
与 `*X2`（128 位内存）用 `T16`；`*X8`（256 位内存）
与 `*X4`（256 位内存）用 `T32`；`f32x2/i32x2`（64 位内存）
用 `T8`。沿用 ADR-0129 的哨兵语义，不新增元组词。

### D2 64 个谓词别名：解析器排在数据表查找之后

新增 `int_cmp_alias_parse()`（`src/lang_asm_names.c`，声明在
`src/lang_asm_internal.h`），识别 `vpcmp<谓词><类型>`：

- 谓词与 imm8：`eq→0`、`lt→1`、`le→2`、`neq→4`、`nlt→5`、
  `nle→6`、`ngt→2`、`ge→5`、`gt→6`（NASM 实测；`ngt` 不是 5）。
- 类型：`b/w/d/q`、`ub/uw/ud/uq`，
  映射到同名基础助记符 `vpcmp<类型>`。
- 只接受 3 个操作数（`k, src1, src2`），imm8 由解析器注入。

**顺序是硬约束**：`src/lang_asm_encode.c` 中必须在
`insn_db_lookup(mn)` 失败之后才调用别名解析。
`vpcmpeqb` 与 `vpcmpgt{b,w,d,q}` 既是基础行、又能被该解析器匹配；
若先解析别名，会把它们错编成 `0F3A` 形式。表查优先保证既有基础行仍走原编码。

别名只在源码层接受；反汇编输出基础助记符（与 ADR-0167/0191 一致）。
`lang_is_mnemonic()` 同步纳入新解析器，供显示层配色复用。

### D3 4 条 VEX 化 SSE4.2

`vpcmpestrm/i`、`vpcmpistrm/i` 用 `xmm,xmm/m128,imm8` +
`VEX.66.0F3A:60..63/r+ib`，门控 `avx`（NASM 口径）。
它们与既有 legacy `pcmpestri` 是独立编码，不覆盖也不改名。

### D4 不改生成器契约与 CPU 表

本批不需要新的操作数类型词、元组词或编码种类，
也不需要新的 `cpus.dat` 键。生成物只重新生成，不手改。
`xref_access.dat` 按「目的在前」
补 55 条（四操作数 `- - r -`、三操作数 `- - r`、两操作数 `- r`）。

### D5 反汇编与清单

汇编器与反汇编器共用数据表（ADR-0053）：新增行会自动获得反汇编能力，
此前落到 `db` 的字节将正常输出。别名不进反汇编。
清单的访存分类取基础行的 `InsnDef`，别名行不另登记。

### D6 验证

- 重新生成 + `check_insn_tables.py` + `gen_nasm_unimplemented.py --check`。
- `tests/unit_tests.py` 字节金标准覆盖每族关键组合（掩码、
  广播、128/256/512、r32/r64、VEX）。
- `nasm_syntax_matrix.py` 约 40 条 `same`，与 NASM 3.02 逐字节相同。
- 反汇编往返至少每族 1 条。
- 普查复跑：119 条全部进 `same`。
- 完整 Debug/Release CTest；文档门禁全过。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 64 个别名各写数据行 | 与基础行编码重复，广播组合要复制两遍，违 INV-01/INV-03 |
| 别名解析放在表查之前 | 遮蔽 `vpcmpeqb`/`vpcmpgtb`，字节变成另一条指令 |
| C 里按名字拼 imm8 直接发射 | 违 INV-03，且绕过掩码/广播/宽度校验 |
| `vshuff32x4/64x2`、`vbroadcast*X2` 用 `vzx` | 多接受 SDM 不存在的 128 位形式 |
| 128 位内存广播复用 `T4`/`T8` | `disp8` 缩放按元素数算错，长度与 NASM 不同 |
| 从 NASM 表构建期生成 | 违 INV-05 与自包含构建 |
| 只做 AVX-512、不接 4 条 VEX SSE4.2 | 普查 `vpcmp*` 桶仍留 reject，验收不闭合 |

## 4. 后果

**正面**：普查 119 条收口；`vpcmp` 谓词别名让 64 个名字无需重复编码定义；
`vpcmp`/`vptest`/`vperm`/`vblendm` 等常用 AVX-512 族可用。

**负面**：`lang_asm_names.c` 多一个前缀解析器，
且其调用顺序成为隐含契约（必须在表查之后），由注释与单测锁定；
4 条 VEX SSE4.2 让本卡跨出纯 AVX-512 范围。

**已知未做**：`vpcmpeqq`、`vpcmpgtd/q`、
`vptestmd/mq` 的广播形式 NASM 接受而本仓未登记；
普查按寄存器形式已判 `same`，本卡不改既有助记符的接受面。

**复审触发**：① 需要给既有 `vpcmpeq*`/`vptestm*` 补广播形式；
② NASM 改变整数比较谓词编号；③ 出现 128 位内存广播的新元组需求。

## 5. 验收

119 条普查项全部逐字节相同；掩码/广播/128/256/512 各至少一例；
既有 Golden 与 `--show-config` 不变；Debug/Release CTest 全绿；
反汇编往返一致；`nasm_unimplemented.dat` 减少 55 条。
