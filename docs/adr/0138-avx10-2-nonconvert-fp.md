---
title: P20 第十八批：AVX10.2 浮点非转换专用项
adr_id: ADR-0138
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0138 P20 第十八批：AVX10.2 浮点非转换专用项

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：42 助记符 /
  76 形式，全部 `avx10-2` 门控，不新增能力键）
- **日期**：2026-11-30
- **影响范围**：`tools/insns.dat`（76 个形式）、`tools/xref_access.dat`
  （42 条）、`src/lang_insn_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `.ai/bug-log.md`、审计报告、`.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133
  （EVEX map 5/6 与 `m16bcst`）、ADR-0134（FP16 FMA 的 `$group`
  写法与 `BC32`）、ADR-0136（`avx10-1`/`avx10-2` 键与 AVX10.2 判据）、
  ADR-0137（BF16 转换）

## 1. 背景与问题

P20 前十七批已补完 AVX512-FP16 的算术/转换/FMA、AVX512-BF16 转换与
AVX-NE-CONVERT、AVX10.1/10.2 的 FP8 与饱和整数转换。审计候选与
NASM 3.02 手册 Appendix F 同时显示，AVX10.2 还剩一整块**浮点非转换**
指令，tatum 全部拒绝：

1. **BF16 指令**（NASM 手册 F.1.108，30 个助记符）：二元算术
   `vaddbf16`/`vsubbf16`/`vmulbf16`/`vdivbf16`/`vmaxbf16`/
   `vminbf16`，`vminmaxbf16`，一元 `vsqrtbf16`/`vgetexpbf16`/
   `vrcpbf16`/`vrsqrtbf16`，带 imm8 的 `vgetmantbf16`/
   `vreducebf16`/`vrndscalebf16`，`vscalefbf16`，k 目的的
   `vfpclassbf16`/`vcmpbf16`，标量 `vcomisbf16`，以及 12 条
   `vfmadd{132,213,231}bf16`/`vfmsub*`/`vfnmadd*`/`vfnmsub*`。
2. **VCOMX/VUCOMX**（F.1.109，6 个助记符）：`vcomxss`/`vcomxsd`/
   `vcomxsh` 与 `vucomx*`，标量、无掩码、可带 `{sae}`。
3. **VMINMAX**（F.1.112，6 个助记符 / 9 个形式）：`vminmaxps`/`pd`/`ph`/
   `ss`/`sd`/`sh`，双源 + imm8，打包 512 位与标量可带 `{sae}`。

本批**不做**同属 AVX10.2 但属于其他族的：整数 VNNI 与媒体族
（`vdpdphps`、`vmpsadbw`、12 条 `vpdpb*`）、零扩展部分向量拷贝
（`vmovd`/`vmovw`）；也不做 AVX512-FP16 遗留的 `vcomish`/`vucomish`/
`vreduceph`/`vrndscaleph`/`vgetexpph` 等（不是 AVX10.2），以及
AVX512BMM 的 `vbitrev`。这些各自另开 ADR/TC。

NASM 3.02 实测基线（`bits 64`，寄存器形式）：

| 源码 | 字节 | EVEX 字段 |
| --- | --- | --- |
| `vaddbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 58 C2` | `NDS.66.M5.W0 58 /r` |
| `vsubbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5C C2` | `NDS.66.M5.W0 5C /r` |
| `vmulbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 59 C2` | `NDS.66.M5.W0 59 /r` |
| `vdivbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5E C2` | `NDS.66.M5.W0 5E /r` |
| `vmaxbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5F C2` | `NDS.66.M5.W0 5F /r` |
| `vminbf16 zmm0, zmm1, zmm2` | `62 F5 75 48 5D C2` | `NDS.66.M5.W0 5D /r` |
| `vsqrtbf16 zmm0, zmm1` | `62 F5 7D 48 51 C1` | `66.M5.W0 51 /r` |
| `vminmaxbf16 zmm0, zmm1, zmm2, 1` | `62 F3 77 48 52 C2 01` | `NDS.F2.0F3A.W0 52 /r ib` |
| `vscalefbf16 zmm0, zmm1, zmm2` | `62 F6 74 48 2C C2` | `NDS.NP.M6.W0 2C /r` |
| `vgetexpbf16 zmm0, zmm1` | `62 F6 7C 48 42 C1` | `NP.M6.W0 42 /r` |
| `vgetmantbf16 zmm0, zmm1, 1` | `62 F3 7F 48 26 C1 01` | `F2.0F3A.W0 26 /r ib` |
| `vrcpbf16 zmm0, zmm1` | `62 F6 7C 48 4C C1` | `NP.M6.W0 4C /r` |
| `vrsqrtbf16 zmm0, zmm1` | `62 F6 7C 48 4E C1` | `NP.M6.W0 4E /r` |
| `vreducebf16 zmm0, zmm1, 1` | `62 F3 7F 48 56 C1 01` | `F2.0F3A.W0 56 /r ib` |
| `vrndscalebf16 zmm0, zmm1, 1` | `62 F3 7F 48 08 C1 01` | `F2.0F3A.W0 08 /r ib` |
| `vfpclassbf16 k1, zmm0, 1` | `62 F3 7F 48 66 C8 01` | `F2.0F3A.W0 66 /r ib` |
| `vcmpbf16 k1, zmm0, zmm1, 0` | `62 F3 7F 48 C2 C9 00` | `NDS.F2.0F3A.W0 C2 /r ib` |
| `vcomisbf16 xmm0, xmm1` | `62 F5 7D 08 2F C1` | `LIG.NM.66.M5.W0 2F /r` |
| `vfmadd132bf16 zmm0, zmm1, zmm2` | `62 F6 74 48 98 C2` | `NDS.NP.M6.W0 98 /r` |
| `vminmaxps zmm0, zmm1, zmm2, 1` | `62 F3 75 48 52 C2 01` | `NDS.66.0F3A.W0 52 /r ib` |
| `vminmaxpd zmm0, zmm1, zmm2, 1` | `62 F3 F5 48 52 C2 01` | `NDS.W.66.0F3A 52 /r ib` |
| `vminmaxph zmm0, zmm1, zmm2, 1` | `62 F3 74 48 52 C2 01` | `NDS.NP.0F3A.W0 52 /r ib` |
| `vminmaxss xmm0, xmm1, xmm2, 1` | `62 F3 75 08 53 C2 01` | `NDS.LIG.66.0F3A.W0 53 /r ib` |
| `vminmaxsd xmm0, xmm1, xmm2, 1` | `62 F3 F5 08 53 C2 01` | `NDS.W.LIG.66.0F3A 53 /r ib` |
| `vminmaxsh xmm0, xmm1, xmm2, 1` | `62 F3 74 08 53 C2 01` | `NDS.LIG.NP.0F3A.W0 53 /r ib` |
| `vcomxss xmm0, xmm1` | `62 F1 7E 08 2F C1` | `LIG.NM.F3.0F.W0 2F /r` |
| `vucomxss xmm0, xmm1` | `62 F1 7E 08 2E C1` | `LIG.NM.F3.0F.W0 2E /r` |
| `vcomxsd xmm0, xmm1` | `62 F1 FF 08 2F C1` | `W.LIG.NM.F2.0F 2F /r` |
| `vucomxsd xmm0, xmm1` | `62 F1 FF 08 2E C1` | `W.LIG.NM.F2.0F 2E /r` |
| `vcomxsh xmm0, xmm1` | `62 F5 7E 08 2F C1` | `LIG.NM.F3.M5.W0 2F /r` |
| `vucomxsh xmm0, xmm1` | `62 F5 7E 08 2E C1` | `LIG.NM.F3.M5.W0 2E /r` |

关键实测结论：

- **BF16 全族不接受 ER/SAE**（NASM 对任何 `{sae}`/`{rn-sae}` 都报
  `unsupported mode decorator`），但接受 `{k}{z}` 与
  `{1to8}`/`{1to16}`/`{1to32}` 广播；广播元素是 **16 位**。
- **VMINMAX 只收裸 `{sae}`**（不是 `{rn-sae}`）：打包形式仅 512 位
  可带，标量 `.LIG.` 不受宽度限制；广播形式不能与 `{sae}` 同用。
  BF16 的 `vminmaxbf16` 不收 `{sae}`。
- **VCOMX/VUCOMX 是两操作数、无掩码**，`{sae}` 只允许寄存器源；
  `ss` 用 `F3`、`sd` 用 `F2+W1`、`sh` 用 `F3+M5`——与 AVX512-FP16 的
  `vcomish`（`NP`）不是同一编码。
- `vaddbf16 xmm0, xmm1` 这类两操作数简写在 NASM 下不接受；tatum 的
  `--syntax nasm` 对 NDS 形式有「省略中位取目的」的既有行为，本批
  不额外登记数据行，也不改匹配逻辑。
- **iced-x86 1.22 对上述全部字节解码为 `(bad)`**（与 ADR-0136 相同），
  本批没有第二基线；逐字节以 NASM 3.02 + SDM 字段/元组规则为准。
- NASM 3.02 对 **16 位标量与 16 位广播** 的 disp8 仍按 4 字节刻度压缩
  （`vaddbf16 zmm0, zmm1, [rax+0x08]{1to32}` 编成 disp8=02，SDM/元组
  规则应为 04）。这是 BUG-040 在 AVX10.2 上的同源缺陷，本批按 SDM
  用 `.T2`，并新记 BUG-042。

## 2. 决策

### D1 范围与门控：42 助记符 / 76 形式，全部 `avx10-2`

- 复用既有权能键 `avx10-2`（父 `avx10-1` → `avx512f,avx512vl`）：
  这批都是 AVX10.2 新增指令，不挂 `avx512bf16`/`avx512fp16`，也不
  新增能力键。`[isa]` 仍为 **74**，`tools/cpus.dat` 不改。
- 不新增 CPU 型号预设：型号表没有已核实的 AVX10.2 型号，用户显式写
  `cpu avx10-2` 开启；`cpu sapphirerapids` 不应编出本批任何指令。
- 不新增类型词、`BC` 标记、诊断码或编码器/反汇编器核心逻辑。

### D2 数据行总表

除注明外均 W0、允许 `{k}{z}`、无 ER/SAE；`TFV` 表示全向量元组
（16/32/64 字节随 L），`T2/T4/T8` 是元素宽度。

| 组 | 助记符 | 操作数 | 编码 | 广播元组 |
| --- | --- | --- | --- | --- |
| BF16 二元 | `vaddbf16` `vsubbf16` `vmulbf16` `vdivbf16` `vmaxbf16` `vminbf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.66.M5:58/5C/59/5E/5F/5D` | T2 |
| BF16 MINMAX | `vminmaxbf16` | `vzx,vzx,vzx/mvzx,imm8` + `vzx,vzx,m16bcst,imm8` | `NDS.F2.0F3A:52` | T2 |
| BF16 一元 | `vsqrtbf16` | `vzx,vzx/mvzx` + `vzx,m16bcst` | `66.M5:51` | T2 |
| | `vgetexpbf16` | 同上 | `NP.M6:42` | T2 |
| | `vrcpbf16` | 同上 | `NP.M6:4C` | T2 |
| | `vrsqrtbf16` | 同上 | `NP.M6:4E` | T2 |
| BF16 imm8 | `vgetmantbf16` | `vzx,vzx/mvzx,imm8` + `vzx,m16bcst,imm8` | `F2.0F3A:26` | T2 |
| | `vreducebf16` | 同上 | `F2.0F3A:56` | T2 |
| | `vrndscalebf16` | 同上 | `F2.0F3A:08` | T2 |
| BF16 三源 | `vscalefbf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.NP.M6:2C` | T2 |
| BF16 k 目的 | `vcmpbf16` | `k,vzx,vzx/mvzx,imm8` + `k,vzx,m16bcst,imm8` | `NDS.F2.0F3A:C2` | T2 |
| | `vfpclassbf16` | `k,vzx/mvzx,imm8`；广播按宽度拆 `L2/BC32`、`L1/BC16`、`L0/BC8` | `F2.0F3A:66` | T2 |
| BF16 标量比较 | `vcomisbf16` | `xmm,xmm/m16` | `LIG.NM.66.M5:2F` | T2 |
| BF16 FMA | 12 条 `v{f,fn}m{add,sub}{132,213,231}bf16` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m16bcst` | `NDS.NP.M6:98/A8/B8`（add）、`9A/AA/BA`（sub）、`9C/AC/BC`（nmadd）、`9E/AE/BE`（nmsub） | T2 |
| MINMAX 打包 | `vminmaxps` | `vzx,vzx,vzx/mvzx,imm8` + `vzx,vzx,m32bcst,imm8` | `NDS.SAE.66.0F3A:52` | T4 |
| | `vminmaxpd` | 同上（W1） | `NDS.W.SAE.66.0F3A:52` | T8 |
| | `vminmaxph` | 同上 | `NDS.SAE.NP.0F3A:52` | T2 |
| MINMAX 标量 | `vminmaxss` | `xmm,xmm,xmm/m32,imm8` | `NDS.LIG.SAE.66.0F3A:53` | — |
| | `vminmaxsd` | `xmm,xmm,xmm/m64,imm8` | `NDS.W.LIG.SAE.66.0F3A:53` | — |
| | `vminmaxsh` | `xmm,xmm,xmm/m16,imm8` | `NDS.LIG.SAE.NP.0F3A:53` | — |
| 增强比较 | `vcomxss`/`vucomxss` | `xmm,xmm/m32` | `LIG.NM.SAE.F3.0F:2F/2E` | — |
| | `vcomxsd`/`vucomxsd` | `xmm,xmm/m64` | `W.LIG.NM.SAE.F2.0F:2F/2E` | — |
| | `vcomxsh`/`vucomxsh` | `xmm,xmm/m16` | `LIG.NM.SAE.F3.M5:2F/2E` | — |

- `SAE` 只在寄存器行的形式标记里声明；内存源写 `{sae}` 由既有
  `AS225` 拒绝，打包 128/256 位写 `{sae}` 由 `AS224` 拒绝。
- `vfpclassbf16` 的广播没有向量源可推宽度，故按 `vfpclassps` 先例
  拆成 `L2/BC32`、`L1/BC16`、`L0/BC8` 三行。
- BF16 广播行统一用 `m16bcst` + `.T2`，不跟随 NASM 的 4 字节刻度
  （BUG-040/BUG-042）；非广播内存用 `.TFV`。

### D3 访存分类与生成物

`tools/xref_access.dat` 追加 42 条（每个助记符一条，同一助记符的
形式操作数个数一致）：

- 二元/一元/三源/FMA/MINMAX/`vminmaxbf16`：`- - r`（`vminmax*` 与
  带 imm8 的族为 `- - r -`）；
- `vcmpbf16`：`- - r -`；`vfpclassbf16`：`- r -`；
- `vcomisbf16`、`vcomx*`/`vucomx*`：`- r`。

重新生成 `src/lang_insn_tables.h`，不手改生成物。

### D4 验证判据

- **NASM 3.02 实测**是唯一字节基线；`iced-x86` 1.22 对本批全部字节
  为 `(bad)`，ADR-0136 已确立「无第二基线时逐字节以 NASM + SDM
  字段/元组规则为准」的先例。
- 单元测试覆盖 76 个形式的代表字节、掩码、三档广播、`{sae}` 正反例、
  `NM`（VCOMX 掩码/广播拒绝）、门控（`cpu avx10-2` 可用；
  `cpu avx10-1`、`cpu avx512bf16`、`cpu sapphirerapids` 不可用）。
- `nasm_syntax_matrix` 为 42 个助记符各至少 1 条寄存器/内存代表，
  广播一律用零位移；**不登记非零 16 位位移**，避免与 NASM 的已知
  disp8 缺陷混在一起（新增 BUG-042 记录）。
- 反汇编 42 个助记符的 DecCase（含掩码、广播、`{sae}` 代表）与整段
  往返。
- `check_insn_tables.py`、审计重新生成并 `--check`、Debug/Release
  完整 CTest、构建零 warning。

### D5 反汇编

反汇编器与汇编器共享 `insns.dat`（ADR-0053），本批只加数据行即可
获得解码与文本渲染；`NM` 行的 `{sae}` 渲染沿用 `vcomiss` 既有路径。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| BF16 算术挂 `avx512bf16` | Sapphire Rapids 没有 AVX10.2 BF16 算术；复用键会让错误 CPU 编出非法字节（ADR-0136 同一原则） |
| VMINMAX/VCOMX 挂 `avx512fp16` | 指令是 AVX10.2 新增，CPUID 与 FP16 无关；挂错键破坏能力因果 |
| 为 BF16 新增 `avx10-bf16` 之类键 | SDM 把 BF16 算术并入 AVX10.2，没有独立 CPUID 位；新增键会让用户在 `cpu avx10-2` 下仍编不出合法指令 |
| 把整数 VNNI/媒体与 `vmovd`/`vmovw` 零扩展一起做 | 需要新增 VNNI-INT 等能力键，且 `vmovd` 与既有行序交叉；按族另开批次更可控（用户已确认本批只做浮点非转换） |
| BF16 广播跟随 NASM 用 4 字节刻度 | 与 SDM Tuple1 Scalar、BUG-040 的判责结论相反，会把第三方缺陷固化为 tatum 字节 |
| 给 BF16 形式加 `SAE` 以「对齐其他浮点」 | NASM/SDM 都不支持；会让非法字节通过 |
| 顺带补 `vcomish`/`vrndscaleph` 等 FP16 遗留 | 不属于 AVX10.2，混批会模糊门控与验证基线 |

## 4. 负面后果

- 新增 76 行会改变指令表行数与反汇编候选桶；既有 2919 个形式与字节
  不受影响。
- 审计候选减少 14 条（188 → 174）；`vaddbf16` 等原本在「未定」的
  助记符会随模板命中转为「两侧成功」，具体计数以重新生成为准。
- 本批字节无法用 iced-x86 交叉核对；16 位广播/标量的非零 disp8 与
  NASM 存在已知字节差，矩阵只能覆盖零位移，验证强度低于 FP16 批次。
- 没有 AVX10.2 型号预设，用户必须显式 `cpu avx10-2`；`sapphirerapids`
  用户默认编不出这批指令——这是型号表未核实的保守选择，不是遗漏。

## 5. 复审触发条件

- `iced-x86` 升级并覆盖 AVX10.2：把 42 个助记符的典型字节补进 iced
  交叉核对，并补 16 位广播/标量的非零 disp8 断言。
- NASM 修复 16 位广播的 disp8 刻度（BUG-042）：矩阵可加回非零位移
  用例，并删掉避让注释。
- Intel SDM 修订 AVX10.2 BF16 的装饰符（例如新增 SAE/ER）或
  VMINMAX/VCOMX 的宽度限制。
- 型号表新增 Granite Rapids / Diamond Rapids 等已核实支持 AVX10.2
  的型号，需要按实补 `avx10-2` 键。
