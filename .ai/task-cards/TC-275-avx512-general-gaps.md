---
card_id: TC-275
title: 补齐 AVX-512 通用族（VPCMP/VPTEST/VPERM/BLEND/最值/广播）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-03
related_adr: ADR-0200（承接 ADR-0129 的 AVX-512 元组机制与 ADR-0167/0191 的别名层）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-02, INV-03, INV-04, INV-05
---

# TC-275 补齐 AVX-512 通用族

## 目标

把普查 2026-12 中 `vpcmp*`、`vptest*`、`vperm{b,i2b,i2w,t2b,t2w}`、
`vblendm*`/`vpblendm*`、`vpabsq`、`vpmin/max q`、`vshuff32x4/64x2`、
`vbroadcast*`/`vpbroadcastmb2q/mw2d`、`vpshufbitqmb`、`vcvtudq2ps`、
`vcvtusi2sd/ss`、`vpandnd` 的 **119** 条 `reject` 全部转为逐字节相同：

- **55 个新数据表助记符**，共 **89 行**（含广播与 128/256/512 分档）。
- **64 个 `vpcmp<谓词><整数类型>` 源码层别名**，映射到 8 个基础
  `vpcmp{b,w,d,q,ub,uw,ud,uq}` 加固定 `imm8`。
- **4 条 VEX 化 SSE4.2**：`vpcmpestri/m`、`vpcmpistri/m`。普查把
  `vpcmp*` 前缀统一计入 76 条，故一并收口；它们不是 AVX-512。

## 依据

- 普查报告 §4、§4.2；2026-12-03 用
  `temp/probes/insn_census.json` 按前缀过滤得 **119 条 `reject`**
  （64 条谓词别名 + 55 条数据行助记符），与 `same` 集合无交集。
- NASM 3.02 实测（`bits 64`，2026-12-03）：

  | 源码 | NASM 字节 |
  | --- | --- |
  | `vpcmpb k1, xmm0, xmm1, 1` | `62 F3 7D 08 3F C9 01` |
  | `vpcmpequb k1, xmm0, xmm1` | `62 F3 7D 08 3E C9 00` |
  | `vpcmpngtq k1, xmm0, xmm1` | `62 F3 FD 08 1F C9 02` |
  | `vptestmb k1, xmm0, xmm1` | `62 F2 7D 08 26 C9` |
  | `vptestnmd k1, xmm0, [rax]{1to4}` | `62 F2 7E 18 27 08` |
  | `vpermb xmm0, xmm1, xmm2` | `62 F2 75 08 8D C2` |
  | `vpermt2w xmm0, xmm1, xmm2` | `62 F2 F5 08 7D C2` |
  | `vblendmps xmm0{k1}, xmm1, xmm2` | `62 F2 75 09 65 C2` |
  | `vpblendmb xmm0{k1}, xmm1, xmm2` | `62 F2 75 09 66 C2` |
  | `vpabsq xmm0, xmm1` | `62 F2 FD 08 1F C1` |
  | `vpmaxuq zmm0, zmm1, [rax]{1to8}` | `62 F2 F5 58 3F 00` |
  | `vshuff32x4 ymm0, ymm1, ymm2, 1` | `62 F3 75 28 23 C2 01` |
  | `vbroadcastf32x2 ymm0, xmm1` | `62 F2 7D 28 19 C1` |
  | `vbroadcasti32x2 xmm0, xmm1` | `62 F2 7D 08 59 C1` |
  | `vbroadcastf128 ymm0, [rax]` | `C4 E2 7D 1A 00` |
  | `vpbroadcastmb2q xmm0, k1` | `62 F2 FE 08 2A C1` |
  | `vpshufbitqmb k1, xmm0, xmm1` | `62 F2 7D 08 8F C9` |
  | `vcvtudq2ps xmm0, [rax]{1to4}` | `62 F1 7F 18 7A 00` |
  | `vcvtusi2sd xmm0, xmm1, eax` | `62 F1 77 08 7B C0` |
  | `vpandnd xmm0, xmm1, [rax]{1to4}` | `62 F1 75 18 DF 00` |
  | `vpcmpestri xmm0, xmm1, 1` | `C4 E3 79 61 C1 01` |

- 编码依据：Intel SDM Vol.2（VPCMP/VPTEST/VPERM/BLEND/BROADCAST/
  VSHUFF/VCVTUSI2*）、NASM 3.02 `x86/insns.dat`、iced-x86。
- 现状（已存在，本卡不重做）：`vpcmpeq{b,w,d,q}`、`vpcmpgt{b,w,d,q}`、
  `vptestmd/mq`、`vpermw`、`vpermi2/t2{d,q,pd,ps}`、`vpbroadcastb/w/d/q`、
  `vpminsd` 等；缺的是本卡列出的 119 条。

## 设计方案

### 0. 缺口分层（实测）

| 组 | 助记符数 | 数据行 | 处理 |
| --- | ---: | ---: | --- |
| `vpcmp{b,w,d,q,ub,uw,ud,uq}` | 8 | 12 | 真编码行（d/q/ud/uq 带 `b32`/`b64` 广播） |
| `vpcmp<谓词><类型>` | 64 | 0 | 源码层别名，映射到上表 + 固定 imm8 |
| `vptestm{b,w}`、`vptestnm{b,w,d,q}` | 6 | 8 | d/q 的 `n` 形式带广播 |
| `vpermb`、`vpermi2b/w`、`vpermt2b/w` | 5 | 5 | 无广播 |
| `vblendmpd/ps`、`vpblendmb/md/mq/mw` | 6 | 10 | pd/ps/md/mq 带广播 |
| `vpabsq`、`vpmin/max{s,u}q` | 5 | 10 | 全部带 `m64bcst` |
| `vshuff32x4`、`vshuff64x2` | 2 | 8 | 仅 256/512，带广播 |
| `vbroadcast*`、`vpbroadcastmb2q/mw2d` | 14 | 19 | 含 2 条 VEX 旧形式 |
| `vpshufbitqmb`、`vcvtudq2ps`、`vcvtusi2sd/ss`、`vpandnd` | 5 | 13 | 无广播，`vcvtudq2ps` 带广播 |
| `vpcmpestr/istr{i,m}`（VEX SSE4.2） | 4 | 4 | 128 位，`avx` 门控 |

合计 **55 个助记符 / 89 行** + **64 个别名** = 119 条普查项。

### 1. 改动点与文件

- `tools/insns.dat`：按上表追加 89 行，形状遵循既有同族行。
  - `vpcmp*`：`k,vzx,vzx/mvzx,imm8` + `.TFV`；16/32/64 位位宽由
    `vzx` 与自动 `avx512vl` 覆盖。广播行 `k,vzx,m32bcst,imm8`（`.T4`）
    与 `k,vzx,m64bcst,imm8`（`.T8`）。
  - `vptestm/n*`：`k,vzx,vzx/mvzx`；`vptestnmd/mq` 各加一条广播行。
  - `vperm*`、`vblendm*`、`vpblendm*`、`vpabsq`、`vpmin/max q`、
    `vpshufbitqmb`、`vpandnd`：`vzx` 形式 + 对应广播行。
  - `vshuff32x4/64x2`：只写 `ymm`/`zmm` 两档（SDM 无 128 位形式），
    每档一条寄存器/内存行 + 一条广播行。
  - `vbroadcastf32x2/f64x2/i32x2/i64x2/f32x4/i32x4`：`ymm`/`zmm`
    （`i32x2` 三档）；`f32x8/i32x8/f64x4/i64x4` 只有 `zmm`；
    `vbroadcastf128/i128` 是 VEX 256 位旧形式。
  - `vcvtudq2ps`：`vzx,vzx/mvzx` + `m32bcst`，512 位允许 `ER`。
  - `vcvtusi2sd/ss`：仿 `vcvtsi2sd/ss` 的 4 行（`m32!`/`r32`/
    `m64!`/`r64`）。
  - `vpcmpestr*`：`xmm,xmm/m128,imm8` + `VEX.66.0F3A`。
- `tools/xref_access.dat`：55 条访存分类。四操作数写 `- - r -`
  （`vpcmp*`、`vshuff*`、`vpcmpestr*`），三操作数写 `- - r`，
  两操作数写 `- r`。
- `src/lang_asm_names.c`：新增 `int_cmp_alias_parse()` 与 9 个谓词
  标记的静态表；`eq→0、lt→1、le→2、neq→4、nlt→5、nle→6、ngt→2、
  ge→5、gt→6`（以 NASM 实测字节为准，`ngt` 是 2 不是 5）。
- `src/lang_asm_internal.h`：声明 `int_cmp_alias_parse()`。
- `src/lang_asm_encode.c`：在 `insn_db_lookup(mn)` 失败之后、手写分派
  之前调用别名解析。
- `src/lang_asm_names.c` 的 `lang_is_mnemonic()`：把新解析器纳入只读
  名字判定（显示层配色复用）。
- 生成物（只重新生成）：`src/lang_insn_tables.h`、
  `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h`。

### 2. 取向

- **别名必须排在数据表查找之后**。`vpcmpeqb`/`vpcmpgt{b,w,d,q}` 与
  别名同形，若先解析别名会被错编成 `0F3A 3E/3F` 形式；表查优先保证
  这些既有基础行仍走 `0F 74/64` 等原编码。别名解析只处理表查落空的名字。
- **64 个别名不写数据行**。它们是 NASM 对基础指令加固定 imm8 的
  源码层名字；用解析表映射，避免复制编码定义（INV-01/INV-03）。
- **不新增类型词、元组或生成器分支**。89 行全部使用既有
  `vzx`/`mvzx`/`m32bcst`/`m64bcst`/`xmm/m64`/`m128`/`m256`/`T4`/
  `T8`/`T16`/`T32`/`TFV`。128 位内存广播用 `T16`、256 位用 `T32`，
  64 位源用 `T8`，不按元素个数误用 `T4`。
- **只写 SDM 存在的位宽档**。`vshuff32x4/64x2` 与 `vbroadcast*X2/X4/X8`
  用显式 `ymm`/`zmm`，不用 `vzx`，以免多收 128 位形式；其余用 `vzx`
  并由 `enc_insn_db` 的既有 128/256 位 `avx512vl` 检查自动门控。
- **不改 `cpus.dat`**：`avx512f/bw/dq/vl/vbmi/bitalg/cd` 与 `avx`/`avx2`
  均已存在，无新键，故 `--show-config` 与 `keywords.md` §7 不变。
- **行序**：新行紧跟同族既有行；同一助记符先写寄存器/内存行，再写
  广播行，保持首匹配语义（INV-04）。既有行一字不改。

### 3. 兼容性与影响面

- 只新增形式与名字；不改既有助记符的接受面、字节、首匹配顺序、
  CLI 契约或诊断码。既有 Golden 与对象输出不应变化。
- 新增编码会让此前落到 `db` 的 EVEX/VEX 字节被正常反汇编；这是
  预期变化，反汇编器与汇编器共用同一数据表（ADR-0053）。
- 64 个别名只在源码层接受；反汇编仍输出基础助记符
  （`vpcmpb ... , 0` 等），与 `vcmpeq_oq*`/FMA 别名先例一致。
- 别名受 `vpcmp*` 基础行的 CPU 门控约束（`avx512f`/`avx512bw`），
  不另立键。
- `nasm_unimplemented.dat` 会减少 55 条（4 条 `vpcmpestr*` 与 51 条
  新增数据行名）；64 个别名按 `vcmpeq_oqps` 先例仍留在保留表。
- 已知但不在本卡：`vpcmpeqq`、`vpcmpgtd/q`、`vptestmd/mq` 的
  广播行 NASM 允许而本仓未登记（普查按寄存器形式已判 `same`）。
  本卡不加，避免改动既有助记符的接受面；需要时另开卡。

### 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 64 个别名各写一组数据行 | 编码与基础 `vpcmp*` 完全重复，违反 INV-01/INV-03，且广播组合要复制两遍 |
| 把别名解析放在表查之前 | 会遮蔽 `vpcmpeqb`/`vpcmpgtb` 等既有基础行，编成另一条指令的字节 |
| 在 C 里按谓词名拼 imm8 后直接发射 | 违反 INV-03；且绕过掩码/广播/宽度校验 |
| `vshuff32x4/64x2` 与 `vbroadcast*X2` 用 `vzx` | 会多接受 SDM 不存在的 128 位形式 |
| 128 位内存广播复用 `.T4`/`.T8` | `disp8×N` 按元素字节数算会与 NASM 差长度；须用 `T16`/`T32` |
| 从 NASM `insns.dat` 构建期生成 | 违反 INV-05 与自包含构建 |
| 本卡不接 4 条 VEX SSE4.2 | 普查的 `vpcmp*` 桶仍留 4 条 `reject`，验收无法闭合 |

### 5. 验证方式

- `python tools/gen_insn_tables.py`；`python tests/check_insn_tables.py`；
  `python tools/gen_nasm_unimplemented.py --check`。
- `tests/unit_tests.py` 新增字节金标准：每族至少 1 条，重点覆盖
  - `vpcmpb` 寄存器与 `vpcmpd` 广播、`vpcmpngtq` 别名；
  - `vptestnmd` 广播、`vpermb`、`vpblendmb`、`vpabsq`；
  - `vshuff32x4` 256 位、`vbroadcasti32x2` 128 位、
    `vbroadcastf128` VEX、`vpbroadcastmb2q`；
  - `vcvtusi2sd` 的 r32/r64、`vcvtudq2ps` 广播；
  - `vpcmpestri` VEX。
- `tests/compare_nasm/nasm_syntax_matrix.py` 新增约 40 条 `same`：
  128/256/512、寄存器/内存、`{k}{z}`、`{1toN}`、别名与 32/16 位各取代表。
- 反汇编往返：新增编码至少各 1 条，确保文本可被 Tatum 重编回相同字节。
- 普查复跑（`--only-missing`）：本卡的 119 条全部进入 `same`。
- 完整 Debug/Release CTest；`check_docs.py`、`gen_test_docs.py --check`、
  `doc_version.py --check`、`git diff --check`。

## 允许改动的文件

- `tools/insns.dat`、`tools/xref_access.dat`
- `src/lang_asm_names.c`、`src/lang_asm_internal.h`、`src/lang_asm_encode.c`
- 生成物（只重新生成）：`src/lang_insn_tables.h`、
  `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h`
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0200-*.md`（新建）、`docs/adr/README.md`
- `docs/comparison/insn-coverage-census-2026-12.md`（仅 §4.2 复核数字）
- `docs/development-status.md`（批次收口数量）
- `.ai/sessions/` 交接记录

## 明确禁止

- 手改任何生成物；跳过 `check_insn_tables.py`。
- 把 64 个别名逐条复制成编码行，或把别名解析放在数据表查找之前。
- 改动既有 `vpcmpeq*`/`vpcmpgt*`/`vptestmd/mq` 等行的字节、门控或顺序；
  借机补它们的广播形式（见 §3 已知项）。
- 新增 `cpus.dat` 键、类型词或元组词；本卡不需要生成器契约变更。
- 顺手补 TC-276/TC-277 的 FP16/AMX/系统指令。

## 验收

- 普查中本卡 119 条（55 数据行 + 64 别名）全部转为逐字节相同；
  掩码、广播、128/256/512 至少各一例。
- 既有 Golden、`--show-config` 与 `keywords.md` 无变化；
  Debug/Release CTest 全绿。
- 反汇编往返一致；`nasm_unimplemented.dat` 按预期减少 55 条。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 追加 89 行（55 助记符），含 `vpcmp*` 12、`vptest*` 8、`vperm*` 5、`vblendm/vpblendm` 10、`vpabsq/vpmin/max q` 10、`vshuff*` 8、`vbroadcast*` 19、杂项 13、VEX SSE4.2 4 |
| `tools/xref_access.dat` | 55 条访存分类 |
| `src/lang_asm_names.c` | 新增 `int_cmp_alias_parse()` 与 9 谓词 × 8 类型映射；`lang_is_mnemonic()` 纳入 |
| `src/lang_asm_internal.h` | 声明 `int_cmp_alias_parse()` |
| `src/lang_asm_encode.c` | 数据表查找失败后解析别名并注入 imm8 |
| 生成物 | `src/lang_insn_tables.h` 1815 助记符 / 4081 形式；`tools/nasm_unimplemented.dat` 512 条；`src/lang_asm_reserved.h` 同步 |
| `tests/unit_tests.py` | 5 个 TC-275 测试方法、25 条字节金标准 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 66 条 `tc275-*`（默认 `same`） |
| `docs/adr/0200-avx512-general-family.md`、`docs/adr/README.md` | 新 ADR 与索引（1.129→1.130） |
| `docs/comparison/insn-coverage-census-2026-12.md` §4.2、`docs/development-status.md` | 复跑数字与批次收口 |

### 偏离项

1. 白名单已包含 `tools/xref_access.dat`、`tests/unit_tests.py`、
   `src/lang_asm_names.c`、`src/lang_asm_encode.c`，无需按 TC-274 的
   事后偏离处理。
2. `vptestm/n{b,w,d,q}` 与 `vpshufbitqmb` 的寄存器/内存行必须写
   `.TFV`：NASM 的 `fvm` 在这些指令上按完整向量做 `disp8×N`；
   初版漏写导致 `[rax+0x10]` 与 `[rax+0x20]` 的长度差，已按逐行
   对拍修正（70/70 行一致）。
3. EVEX 在本仓依旧只允许 64 位（`AS234`，既有策略）；32/16 位只
   覆盖 4 条 VEX SSE4.2 `vpcmpestr/istr*`，与 NASM 允许 32 位 EVEX
   的差异属既有偏离，不在本卡改。
4. 64 个别名仍留在 `nasm_unimplemented.dat`：该表按数据表助记符
   生成，不识别源码层别名（与 `vcmpeq_oqps` 先例一致）。

### 验证记录

- `python tools/gen_insn_tables.py`：1815 助记符 / 4081 形式。
- `python tests/check_insn_tables.py`：通过。
- `python tools/gen_nasm_unimplemented.py --check`：512 条一致。
- `nasm_syntax_matrix.py --filter tc275`：66 条 NASM 通过、66 条
  逐字节相同、0 条与 `EXPECT` 不符。
- 逐行对拍 `temp/tc275_broad.asm`：70/70 行与 NASM 相同
  （覆盖全部 55 个助记符的 128/256/512、掩码、广播与 VEX）。
- `unit_tests.py` 全量 439 条通过；Release / Debug 全量 CTest
  各 287/287。
- 普查复跑（`--only-missing`）：待普查 515 条中 383 `same` /
  125 `reject` / 1 `diff` / 6 `no_accept`；本卡前缀 0 条
  `reject`/`diff`/`no_accept`，64 个别名判 `same`，55 个数据行
  助记符已进入指令表。
- 文档门禁与 `git diff --check` 见收口记录。
