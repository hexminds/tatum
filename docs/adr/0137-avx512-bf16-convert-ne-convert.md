---
title: P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT
adr_id: ADR-0137
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0137 P20 第十七批：AVX512-BF16 转换与 AVX-NE-CONVERT

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：8 助记符 /
  18 形式，含新键 `avxneconvert`）
- **日期**：2026-11-30
- **影响范围**：`tools/cpus.dat`（`[isa]` 追加 1 个能力键）、
  `src/lang_cpu_tables.h`（重新生成）、`tools/insns.dat`（18 个形式）、
  `tools/xref_access.dat`（8 条）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/keywords.md`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`、审计报告、`.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133
  （`avx512bf16` 键与 map 5/6）、ADR-0134/0135/0136（前序转换批次）

## 1. 背景与问题

审计候选（`comparison/nasm-insn-coverage-audit-2026-11.md`，196 条）
中有 9 条属于 BF16 转换族，tatum 全部拒绝。SDM 对照后确认这批是
**两个独立扩展**：

1. **AVX512-BF16 的转换指令**（EVEX，已有 `avx512bf16` 键）：
   `vcvtne2ps2bf16`（双源、三操作数）与 `vcvtneps2bf16`（单源、
   收窄一半）。
2. **AVX-NE-CONVERT**（VEX，128/256 位，无掩码）：
   `vcvtne{e,o}bf162ps`、`vcvtne{e,o}ph2ps`、`vbcstnebf162ps`、
   `vbcstnesh2ps`。这是审计候选里唯一没有任何 tatum 能力键可复用
   的族——它既不是 `avx512bf16`（VEX 编码、无掩码、无 512 位），
   也不是 `avx512fp16`（不限于 FP16 算术）。

NASM 3.02 实测（`bits 64`）基线：

| 源码 | 字节 | 字段 |
| --- | --- | --- |
| `vcvtne2ps2bf16 zmm0, zmm1, zmm2` | `62 F2 77 48 72 C2` | `NDS.F2.0F38.W0 72 /r` |
| `vcvtne2ps2bf16 zmm0, zmm1, [eax+0x40]` | `67 62 F2 77 48 72 40 01` | disp8×64（Full 元组） |
| `vcvtne2ps2bf16 zmm0, zmm1, [eax+0x40]{1to16}` | `67 62 F2 77 58 72 40 10` | `b=1`，disp8×4 |
| `vcvtneps2bf16 xmm0, xmm1` | `62 F2 7E 08 72 C1` | `F3.0F38.W0 72 /r` |
| `vcvtneps2bf16 xmm0, [eax+0x40]` | `67 62 F2 7E 08 72 40 04` | disp8×16 |
| `vcvtneps2bf16 ymm0, [eax+0x40]` | `67 62 F2 7E 48 72 40 01` | disp8×64 |
| `vcvtneebf162ps xmm0, [eax]` | `67 C4 E2 7A B0 00` | `VEX.F3.0F38.W0 B0 /r` |
| `vcvtneobf162ps ymm0, [eax]` | `67 C4 E2 7F B0 00` | `VEX.F2.0F38.W0 B0 /r` |
| `vcvtneeph2ps xmm0, [eax]` | `67 C4 E2 79 B0 00` | `VEX.66.0F38.W0 B0 /r` |
| `vcvtneoph2ps ymm0, [eax]` | `67 C4 E2 7C B0 00` | `VEX.NP.0F38.W0 B0 /r` |
| `vbcstnebf162ps xmm0, [eax]` | `67 C4 E2 7A B1 00` | `VEX.F3.0F38.W0 B1 /r` |
| `vbcstnesh2ps ymm0, [eax]` | `67 C4 E2 7D B1 00` | `VEX.66.0F38.W0 B1 /r` |

（`F2`/`F3` 是 tatum 数据行的令牌名，分别对应 pp=11/10；NASM 字节
`7A`/`7B` 即 pp=10/11，故 even BF16 写 `F3`、odd BF16 写 `F2`。）

关键实测结论：

- `vcvtne2ps2bf16`/`vcvtneps2bf16` 支持 `{k}{z}` 掩码与 `{1toN}`
  广播，**不支持** `{sae}`/`{rn-sae}`（NASM 拒绝）；
- `vcvtneps2bf16` 的目的宽度随 LL 变（xmm/xmm/ymm），源是完整
  向量（m128/m256/m512），不是寄存器源的一半；
- AVX-NE-CONVERT **源只能是内存**（寄存器源 NASM 一律
  `invalid combination of opcode and operands`），无掩码、无广播、
  无 `{sae}`，且 VEX 没有 disp8 压缩（`[eax+0x80]` 直接 4 字节
  disp32）；
- `vbcstnebf16ps` 是 **NASM 3.02 的专有拼写**：SDM Vol.2C 与
  iced-x86 1.22 只有 `VBCSTNEBF162PS`，NASM 把两个拼写编成同一
  字节序列。本批**不登记** `vbcstnebf16ps`，理由见 D2。

## 2. 决策

### D1 新增能力键 `avxneconvert`

`tools/cpus.dat` 的 `[isa]` **末尾追加**（位序即声明顺序）：

```
avxneconvert  AVX-NE-CONVERT  avx  ortho  32
```

- 父级取 `avx`：这批指令是 VEX 编码、依赖 AVX 寄存器与 VEX 前缀，
  和 `gfni`（父 `avx`、`ortho`）同构；不取 `avx512f`——指令本身
  没有 EVEX 形式，挂在 `avx512f` 上会把 32 位 VEX 场景挡住，也会
  让「有 AVX512F 即有 NE-CONVERT」成为错误推断。
- CPUID 出处：`CPUID.(EAX=7,ECX=1):EDX[5]`（AVX_NE_CONVERT）。
  `avx512bf16` 沿用既有键（`CPUID.(EAX=7,ECX=1):EAX[5]`），不新增。
- `[cpu]` 只给 `sapphirerapids` 追加 `avxneconvert`：它是本仓库
  表内唯一已确认具备该扩展的型号。Emerald Rapids / Granite Rapids
  与 Zen 5 尚未进入型号表，**不做推测性补录**；用户仍可用
  `cpu avxneconvert` 直接开启。
- `[isa]` 73 → **74**；既有键位序与掩码不变。

### D2 数据行（8 个助记符 / 18 个形式）

除注明外均 W0。EVEX 形式允许掩码、允许广播、不接受 ER/SAE；
VEX 形式无掩码。

| 助记符 | 操作数 | 编码 | 元组 | 键 |
| --- | --- | --- | --- | --- |
| `vcvtne2ps2bf16` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `EVEX.NDS.L{0,1,2}.F2.0F38:72/r` | TFV | avx512bf16 |
| `vcvtne2ps2bf16` | `xmm,xmm,m32bcst`（BC4）/ `ymm,ymm,m32bcst`（BC8）/ `zmm,zmm,m32bcst`（BC16） | `EVEX.NDS.L{0,1,2}.BC{4,8,16}.F2.0F38:72/r` | T4 | avx512bf16 |
| `vcvtneps2bf16` | `xmm,xmm/m128` / `xmm,ymm/m256` / `ymm,zmm/m512` | `EVEX.L{0,1,2}.F3.0F38:72/r` | TFV | avx512bf16 |
| `vcvtneps2bf16` | `xmm,m32bcst`（BC4/BC8）/ `ymm,m32bcst`（BC16） | `EVEX.L{0,1,2}.BC{4,8,16}.F3.0F38:72/r` | T4 | avx512bf16 |
| `vcvtneebf162ps` | `vx,mvx` | `VEX.F3.0F38:B0/r` | — | avxneconvert |
| `vcvtneobf162ps` | `vx,mvx` | `VEX.F2.0F38:B0/r` | — | avxneconvert |
| `vcvtneeph2ps` | `vx,mvx` | `VEX.66.0F38:B0/r` | — | avxneconvert |
| `vcvtneoph2ps` | `vx,mvx` | `VEX.NP.0F38:B0/r` | — | avxneconvert |
| `vbcstnebf162ps` | `vx,m16` | `VEX.F3.0F38:B1/r` | — | avxneconvert |
| `vbcstnesh2ps` | `vx,m16` | `VEX.66.0F38:B1/r` | — | avxneconvert |

- `vcvtneps2bf16` 的 L1 行目的仍是 `xmm`（源 m256），L2 行目的
  `ymm`（源 m512）；与 FP8 收窄转换（ADR-0136）同形，靠 `L0/L1/L2`
  显式声明 LL，不靠操作数宽度反推。
- 广播行用 `BC4/BC8/BC16` 把 `{1toN}` 纳入匹配，元组固定 `T4`
  （4 字节元素）；非广播行用 `TFV`（16/32/64）。
- AVX-NE-CONVERT 用 `vx,mvx` / `vx,m16` 两种行形状各一行覆盖 128/256 位，
  `VEX.L` 由 `vx` 宽度决定；源是内存，故不用 `vx/mvx`（那会允许
  寄存器源，与 SDM 不符）。
- **`vbcstnebf16ps` 不登记**：SDM 无此助记符，iced 也把它解码成
  `vbcstnebf162ps`；登记它等于把 NASM 的拼写错误固化为语言行为。
  审计候选会保留这一条，报告与批次日志写明缘由。
- **两操作数简写无需新增行**：`vcvtne2ps2bf16 xmm0, xmm1` 由既有
  NDS 匹配路径自然支持（`dest=src1`，实测字节 `62 F2 7F 08 72 C1`
  与 NASM 相同），本批不重复登记，也不改匹配逻辑。
- 不新增类型词（`vx`/`mvx`/`m16`/`m32bcst` 均已有），不新增 `BC`
  标记或诊断码，不改编码器/反汇编器核心代码。

### D3 访存分类与生成物

`tools/xref_access.dat` 追加 8 条：`vcvtne2ps2bf16` 为 `- - r`，
其余 7 个为 `- r`。重新生成 `src/lang_cpu_tables.h` 与
`src/lang_insn_tables.h`，不手改生成物。

### D4 验证判据

- **iced-x86 1.22 能解码本批全部代表性字节**（与 TC-193 不同），
  因此本批恢复「NASM 3.02 字节 + iced 解码名/操作数」双判据；
  `vcvtneps2bf16`/`vcvtne2ps2bf16` 的 `{k}{z}` 与广播代表也要过
  iced。
- `nasm_syntax_matrix`：8 个助记符各至少 1 条寄存器/内存代表，
  约 18 条；NASM 接受者全部 `same`。
- `test_lang_asm`：18 个形式各至少一条期望字节；掩码、广播 N
  不符、VEX 源写寄存器、`{sae}` 负例；`cpu avx512bf16` 能编两个
  EVEX 转换、不能编 NE-CONVERT；`cpu avxneconvert` 相反；
  `sapphirerapids` 两者皆可。
- `test_lang_disasm`：8 个助记符 DecCase（含广播与掩码代表）+
  整段往返。
- `check_insn_tables.py`、审计 `--check`、Debug/Release CTest
  全绿、构建零 warning。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| NE-CONVERT 复用 `avx512bf16` / `avx512fp16` | 硬件上 SPR 之外没有必然关系，且会让只报 BF16 的 `zen4` 编出它没有的 VEX 指令 |
| NE-CONVERT 复用 `avx2` | 指令只依赖 VEX；挂 `avx2` 会拒绝合法的 AVX 级 32 位场景，也把能力因果关系写错 |
| 把 `avxneconvert` 加到 `zen4`/`icelake` | 表内没有证据；型号能力写错比不写更糟（沿用 ADR-0136 同一原则） |
| 登记 NASM 的 `vbcstnebf16ps` 拼写 | SDM 与 iced 都没有这个助记符；会把第三方拼写固化为语言契约 |
| 为两操作数简写新增专门数据行 | 既有 NDS 匹配路径已支持 `dest=src1`；重复登记会破坏行序首匹配语义 |
| 用 `vx/mvx` 覆盖 NE-CONVERT 源 | 会接受 SDM 不允许的寄存器源；NASM 对寄存器源直接报错 |

## 4. 负面后果

- `[isa]` 增至 74 键，继续逼近 128 位掩码上限；后续批次仍需按
  ADR-0125 的容量规划推进。
- 审计候选减少 8 条（196 → 188），两侧成功 1082 → 1090：只有
  `vbcstnebf16ps` 一条按设计保留。
- AVX-NE-CONVERT 的 32 位可用性只由 `min_bits 32` 表达，型号表
  没有 32 位 NE-CONVERT 型号，`cpu avxneconvert` 在 `bits 32`
  下可用——这是语言侧显式开关，不是型号推断。
- 新增 18 行会改变指令表行数与反汇编候选桶，既有字节不受影响。

## 5. 复审触发条件

- SDM 增补 `VBCSTNEBF16PS` 或修订 AVX-NE-CONVERT 助记符表。
- 型号表新增 Emerald Rapids / Granite Rapids / Zen 5 等型号，需要
  据实补 `avxneconvert` 键。
- NASM 3.02 之后对这批指令的字节或语法（尤其广播与掩码）发生变化。
- 审计模板覆盖 AVX-NE-CONVERT 的 256 位形态，候选计数变化。
