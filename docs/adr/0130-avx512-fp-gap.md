---
title: AVX-512 浮点补口（vinsert/vextract 通道族、vfixupimmps/pd、标量 vrcp14/vrsqrt14）
adr_id: ADR-0130
version: 1.0
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0130 AVX-512 浮点补口

- **状态**：Accepted（2026-11-30，用户在方案确认卡片上选定
  「确认并开始实现」）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（24 行数据）、`tools/xref_access.dat`
  （20 条访存分类）、`src/lang_insn_tables.h`（生成物）、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、`docs/design-insn-tables.md`、
  审计报告
- **相关**：ADR-0129（上一批，整数补口）、ADR-0124（P20 补码分批）、
  ADR-0115（审计口径与「候选不等于缺陷」）、ADR-0074 D3（NASM 省略中位
  操作数）、ADR-0053（汇编与反汇编共用数据表）

## 1. 背景与问题

P20 第九批（TC-185 / ADR-0129）之后，审计报告
`comparison/nasm-insn-coverage-audit-2026-11.md` 的候选清单里仍有 AVX-512
浮点侧的整族缺口。按族归并后，本批补 **20 个助记符、24 行数据**：

| 族 | 助记符 | 行数 |
| --- | --- | ---: |
| 插入通道 | `vinsertf32x4`、`vinsertf32x8`、`vinsertf64x4`、`vinserti32x4`、`vinserti32x8`、`vinserti64x2`、`vinserti64x4` | 8 |
| 抽取通道 | `vextractf32x4`、`vextractf32x8`、`vextractf64x4`、`vextracti32x4`、`vextracti32x8`、`vextracti64x2`、`vextracti64x4` | 8 |
| 修约 | `vfixupimmps`、`vfixupimmpd` | 4 |
| 标量近似倒数 | `vrcp14ss`、`vrcp14sd`、`vrsqrt14ss`、`vrsqrt14sd` | 4 |

`vinsertf64x2`/`vextractf64x2` 的 L1/L2 四行已在表内，是本批的编码模板；
其余 **7 个插入 + 7 个抽取助记符在全表零命中**，属缺族而非形式写窄。
`vfixupimmss`/`vfixupimmsd` 与标量 `vrcp14ss/sd` 不同族（前者是带
imm8 的三源标量修约，后者是两源近似倒数），本批只做后者，见 D7。

NASM 3.02 与 iced-x86 的实测字节（`bits 64`）：

| 源码 | NASM 3.02 字节 | iced-x86 回读 |
| --- | --- | --- |
| `vinsertf32x4 zmm0, zmm1, xmm2, 1` | `62 F3 75 48 18 C2 01` | 同名回读 |
| `vinsertf32x4 zmm0, zmm1, [rax+16], 1` | `62 F3 75 48 18 40 01 01` | 同左 |
| `vinsertf32x4 zmm0, zmm1, [rax+64], 1` | `62 F3 75 48 18 40 04 01` | 同左 |
| `vinsertf32x4 zmm0{k3}{z}, zmm1, xmm2, 1` | `62 F3 75 CB 18 C2 01` | 同左 |
| `vinsertf32x8 zmm0, zmm1, ymm2, 2` | `62 F3 75 48 1A C2 02` | 同左 |
| `vinsertf32x8 zmm0, zmm1, [rax+32], 2` | `62 F3 75 48 1A 40 01 02` | 同左 |
| `vinsertf32x8 zmm0, zmm1, [rax+64], 2` | `62 F3 75 48 1A 40 02 02` | 同左 |
| `vinsertf64x4 zmm0, zmm1, [rax+32], 2` | `62 F3 F5 48 1A 40 01 02` | 同左 |
| `vinserti32x4 zmm0, zmm1, [rax+16], 3` | `62 F3 75 48 38 40 01 03` | 同左 |
| `vinserti32x8 zmm0, zmm1, [rax+32], 3` | `62 F3 75 48 3A 40 01 03` | 同左 |
| `vinserti64x2 ymm0, ymm1, xmm2, 1` | `62 F3 F5 28 38 C2 01` | 同左 |
| `vinserti64x2 zmm0, zmm1, [rax+16], 1` | `62 F3 F5 48 38 40 01 01` | 同左 |
| `vinserti64x4 zmm0, zmm1, [rax+32], 1` | `62 F3 F5 48 3A 40 01 01` | 同左 |
| `vextractf32x4 xmm0, zmm1, 1` | `62 F3 7D 48 19 C8 01` | 同左 |
| `vextractf32x4 [rax+16], zmm1, 1` | `62 F3 7D 48 19 48 01 01` | 同左 |
| `vextractf32x4 [rax+64], zmm1, 1` | `62 F3 7D 48 19 48 04 01` | 同左 |
| `vextractf32x8 ymm0, zmm1, 1` | `62 F3 7D 48 1B C8 01` | 同左 |
| `vextractf32x8 [rax+32], zmm1, 1` | `62 F3 7D 48 1B 48 01 01` | 同左 |
| `vextractf64x4 [rax+32], zmm1, 1` | `62 F3 FD 48 1B 48 01 01` | 同左 |
| `vextracti32x4 [rax+16], zmm1, 1` | `62 F3 7D 48 39 48 01 01` | 同左 |
| `vextracti32x8 [rax+32], zmm1, 1` | `62 F3 7D 48 3B 48 01 01` | 同左 |
| `vextracti64x2 xmm0, ymm1, 1` | `62 F3 FD 28 39 C8 01` | 同左 |
| `vextracti64x2 [rax+16], zmm1, 1` | `62 F3 FD 48 39 48 01 01` | 同左 |
| `vextracti64x4 [rax+32], zmm1, 1` | `62 F3 FD 48 3B 48 01 01` | 同左 |
| `vfixupimmps zmm0, zmm1, zmm2, 3` | `62 F3 75 48 54 C2 03` | 同左 |
| `vfixupimmps zmm0, zmm1, [rax+64], 3` | `62 F3 75 48 54 40 01 03` | 同左 |
| `vfixupimmps zmm0, zmm1, [rax+64]{1to16}, 3` | `62 F3 75 58 54 40 10 03` | 同左 |
| `vfixupimmpd zmm0, zmm1, [rax+64]{1to8}, 3` | `62 F3 F5 58 54 40 08 03` | 同左 |
| `vrcp14ss xmm0, xmm1, [rax+4]` | `62 F2 75 08 4D 40 01` | 同左 |
| `vrcp14ss xmm0, xmm1, [rax+64]` | `62 F2 75 08 4D 40 10` | 同左 |
| `vrcp14sd xmm0, xmm1, [rax+8]` | `62 F2 F5 08 4D 40 01` | 同左 |
| `vrcp14sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 4D 40 08` | 同左 |
| `vrsqrt14ss xmm0, xmm1, [rax+64]` | `62 F2 75 08 4F 40 10` | 同左 |
| `vrsqrt14sd xmm0, xmm1, [rax+64]` | `62 F2 F5 08 4F 40 08` | 同左 |
| `vinsertf32x4 zmm16, zmm17, xmm18, 1` | `62 A3 75 40 18 C2 01` | 同左 |

四条必须钉死的口径：

1. **通道宽度决定元组**：128 位通道源（`xmm/m128`）是 **`T16`**
   （`[rax+16]`→`01`、`[rax+64]`→`04`）；256 位通道源（`ymm/m256`）
   是 **`T32`**（`[rax+32]`→`01`、`[rax+64]`→`02`）。用错元组会整体
   偏一档，字节数不变但 `disp8` 值不同。
2. **W 位按元素宽度分族**：`ps`/`f32x*`/`i32x*` 是 **W0**，`pd`/
   `f64x*`/`i64x*` 是 **W1**。漏写 `W` 会把 `vinsertf32x*` 静默编成
   W1 的另一种形式，长度相同、肉眼难辨。
3. **`i64x2` 有 L1 与 L2 两档，其余新增形式只有 L2**：`vinserti64x2`
   与 `vextracti64x2` 各有 ymm（`L1`）与 zmm（`L2`）载体；`f32x4/
   f32x8/f64x4/i32x4/i32x8/i64x4` 的插入/抽取是 EVEX.512 独有，没有
   128/256 位形式（NASM 也只接受 zmm）。与既有的 `f64x2`（L1/L2）不同。
4. **只有打包 `vfixupimm` 有广播**：`TFV` 全向量行的 `[rax+64]`→`01`；
   `m32bcst` 是 `T4`（`{1to16}` 的 `[rax+64]`→`10`），`m64bcst` 是
   `T8`（`{1to8}` 的 `[rax+64]`→`08`）。插入/抽取与标量 `vrcp14`/
   `vrsqrt14` 都没有广播；标量的 `disp8` 按元素字节压缩（ss→`T4`、
   sd→`T8`，与既有 `vaddss/sd` 一致），**不需要 `T1`**。

判定为**遗漏而非有意偏离**：20 个助记符都是 SDM 独立指令，NASM 与
iced-x86 逐字节一致。

## 2. 决策

### D1 数据行（24 行）

`tools/insns.dat` 按两岸族连续追加：

```
vinsertf32x4 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.66.0F3A:18/r+ib.T16    avx512f
vinsertf32x8 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.66.0F3A:1A/r+ib.T32    avx512f
vinsertf64x4 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.W.66.0F3A:1A/r+ib.T32  avx512f
vinserti32x4 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.66.0F3A:38/r+ib.T16    avx512f
vinserti32x8 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.66.0F3A:3A/r+ib.T32    avx512f
vinserti64x2 ymm,ymm,xmm/m128,imm8 EVEX.L1.NDS.W.66.0F3A:38/r+ib.T16  avx512dq
vinserti64x2 zmm,zmm,xmm/m128,imm8 EVEX.L2.NDS.W.66.0F3A:38/r+ib.T16  avx512dq
vinserti64x4 zmm,zmm,ymm/m256,imm8 EVEX.L2.NDS.W.66.0F3A:3A/r+ib.T32  avx512f
vextractf32x4 xmm/m128,zmm,imm8    EVEX.L2.66.0F3A:19/s+ib.T16        avx512f
vextractf32x8 ymm/m256,zmm,imm8    EVEX.L2.66.0F3A:1B/s+ib.T32        avx512f
vextractf64x4 ymm/m256,zmm,imm8    EVEX.L2.W.66.0F3A:1B/s+ib.T32      avx512f
vextracti32x4 xmm/m128,zmm,imm8    EVEX.L2.66.0F3A:39/s+ib.T16        avx512f
vextracti32x8 ymm/m256,zmm,imm8    EVEX.L2.66.0F3A:3B/s+ib.T32        avx512f
vextracti64x2 xmm/m128,ymm,imm8    EVEX.L1.W.66.0F3A:39/s+ib.T16      avx512dq
vextracti64x2 xmm/m128,zmm,imm8    EVEX.L2.W.66.0F3A:39/s+ib.T16      avx512dq
vextracti64x4 ymm/m256,zmm,imm8    EVEX.L2.W.66.0F3A:3B/s+ib.T32      avx512f
vfixupimmps   vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.66.0F3A:54/r+ib.TFV      avx512f
vfixupimmps   vzx,vzx,m32bcst,imm8  EVEX.NDS.66.0F3A:54/r+ib.T4       avx512f
vfixupimmpd   vzx,vzx,vzx/mvzx,imm8 EVEX.NDS.W.66.0F3A:54/r+ib.TFV    avx512f
vfixupimmpd   vzx,vzx,m64bcst,imm8  EVEX.NDS.W.66.0F3A:54/r+ib.T8     avx512f
vrcp14ss      xmm,xmm,xmm/m32       EVEX.NDS.LIG.66.0F38:4D/r.T4      avx512f
vrcp14sd      xmm,xmm,xmm/m64       EVEX.NDS.W.LIG.66.0F38:4D/r.T8    avx512f
vrsqrt14ss    xmm,xmm,xmm/m32       EVEX.NDS.LIG.66.0F38:4F/r.T4      avx512f
vrsqrt14sd    xmm,xmm,xmm/m64       EVEX.NDS.W.LIG.66.0F38:4F/r.T8    avx512f
```

- `L1`/`L2` 是显式宽度限定，复用既有 `EVEX.L1/L2` 词与
  `vinsertf64x2` 的写法；不用 `vzx`，避免把 SDM 不存在的 128 位载体
  也接进来（见 §3）。
- 广播只给 `vfixupimmps/pd`：`m32bcst`→`T4`、`m64bcst`→`T8`，与
  `vrcp14ps/pd` 的广播行同形。
- `vrcp14ss/sd`、`vrsqrt14ss/sd` 用 `LIG`（标量，LL 被忽略），元组取
  元素字节数（`T4`/`T8`），与既有 `vaddss/sd` 的标量行一致。
- `i64x2` 两行门控 `avx512dq`；其余 `avx512f`。L1 行在硬件上还要求
  `avx512vl`，由既有门禁（`lang_asm.c` 的 `f->lig` 判定之后那段：
  `kind == 6 && !lig && form_ll < 2` 时要求 `CPU_FEAT_AVX512VL`）自动
  接住，数据行不重复登记。

### D2 访存分类

`tools/xref_access.dat` 追加 20 条（目的在前）：

```
vinsertf32x4/f32x8/f64x4/i32x4/i32x8/i64x2/i64x4   - - r -
vextractf32x4/f32x8/f64x4/i32x4/i32x8/i64x2/i64x4  w - -
vfixupimmps/vfixupimmpd                            - - r -
vrcp14ss/sd、vrsqrt14ss/sd                         - - r
```

插入与 `vfixupimm` 是「目的、源 1、源 2/内存、imm8」四操作数；抽取是
「内存/xmm/ymm、源、imm8」三操作数（内存目的写 `w`）；标量近似倒数是
「目的、源 1、源 2/内存」三操作数。

### D3 生成器、编码器与反汇编器不改

- 元组 `T16`/`T32`/`T4`/`T8`/`TFV`、`EVEX.L1/L2`、`/s`、`+ib` 全部
  已存在，`tools/gen_insn_tables.py` 一行不改。
- 不新增扩展键、不新增类型词、不改 CPU 表。
- 反汇编器共用同一份数据表（ADR-0053），本批不改
  `src/lang_disasm.c`；`T16/T32` 的 `disp8` 反缩放由既有乘法处理。
- 只重新生成 `src/lang_insn_tables.h`（形式 2558 → **2582**、助记符
  1270 → **1290**）；`src/lang_cpu_tables.h` 不变。

### D4 NASM 省略中位操作数

审计模板里插入/修约/标量的首个可接受形态是 `zmm0, [eax], 1` /
`xmm0, [eax]` 这类省略中位的写法。既有规则（ADR-0074 D3）在
`--syntax nasm` 下把目的复制到 vvvv 位，本批**不需要改匹配器**：
新行加进表后，13 个候选助记符会自动转成「两侧都成功」。

### D5 判据

- `nasm_syntax_matrix` 新增约 30 条（寄存器、`disp8×16/32`、广播、
  掩码/零合并、高位寄存器、三操作数简写、L1/L2 两档），全部 `same`。
- 单测逐字节覆盖 D1 的 24 行与 §1 的四条口径；负例包括：给 512 位独有
  形式写 ymm 目的、给 `vinsertf32x8` 写 xmm 源、`vfixupimmps` 漏 imm8、
  标量形式用错误宽度内存。
- 反汇编单测：新增编码的渲染断言与整段往返（重新汇编后逐字节相同）。
- 审计重跑：候选 272 → **259**（13 个助记符转成功），两侧都成功
  1006 → **1019**；未定 599 不变（7 个抽取助记符不在模板覆盖内，见
  §3 的取舍）；报告与 `--check` 逐字节复现。
- `check_insn_tables.py` 通过；Debug/Release CTest 全绿、构建零 warning。

### D6 本批不做

- `vfixupimmss`/`vfixupimmsd`：三源标量形态，与打包 `vfixupimm` 的
  类型词和门控不同，留给标量浮点补口单独定判据。
- AVX10.2 的 BF16/FP16 族、AMX、Key Locker、AMD XOP/TBM、APX。
- 审计模板扩展（见 §3）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 插入/抽取统一写成 `vzx` + `LIG` 单行 | LL 决定通道数与合法宽度，且 512 位独有形式与 `i64x2` 的 L1/L2 不能共用一行；`vzx` 会把 SDM 不存在的 128/256 位载体接进来，与 NASM 不一致 |
| 给 512 位独有形式补 128/256 位行 | SDM 与 NASM 都没有这些形式，补了就是发明编码 |
| 标量 `vrcp14ss/sd` 用 `T1` 元组（复用 TC-185 的新词） | NASM 实测 `[rax+4]`→`01`、`[rax+64]`→`10`（N=4），既有 `vaddss/sd` 也用 `T4/T8`；用 `T1` 会编出不同的 `disp8` |
| 同批补 `vfixupimmss/sd` | 标量操作数形状（`xmm/m32`、`LIG`、`T4/T8`）与打包 `vfixupimm` 不同，属另一族的判据；混在一批会让「20 助记符同族纯数据」的边界模糊，审计信号也难判 |
| 改审计模板覆盖 `vextract*` 的内存目的形态 | 模板改动要升 `TEMPLATE_VERSION` 并重跑全量，属 ADR-0115 口径调整，应单独决策；本批先用矩阵与单测给抽取族证据 |
| 在匹配器里为 `vinsert` 特判 imm8 省略 | 违反 INV-03；NASM 也不省略 imm8，写错应报 `AS081` |

## 4. 负面后果

- 7 个抽取助记符在审计报告里仍留在「未定」，审计只能证明插入族转成功；
  抽取族的证据依赖 `nasm_syntax_matrix` 与单测，审计报告的说服力在这
  一维度上不完整。
- 显式 `L2` 行会让 `vinsertf32x4 ymm, ...` 这类 SDM 不存在的写法直接
  报操作数宽度错误；对习惯「宽窄自动适配」的写法是可见行为差异，但
  与 NASM 一致。
- `i64x2` 两档 + `f64x2` 两档的显式行让插入/抽取族在数据表里成对
  重复（8 行 → 16 行），后续若引入随 L 变化的命名元组词可压缩，但本批
  不做。

## 5. 复审触发条件

- NASM 或 iced-x86 升级后，任何一条 D1 行的字节、元组或 W 位出现差异。
- 审计 `TEMPLATE_VERSION` 升版或新增能覆盖 `vextract*` 内存目的的模板。
- AVX10/APX 批次引入 256 位 EVEX 的同类插入/抽取形式。
- SDM 修订改变 `vfixupimm` 的广播或 `vrcp14` 标量的元组定义。
