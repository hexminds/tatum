---
title: P20 第十六批：AVX10.1/10.2 FP16/FP8 转换扩展
adr_id: ADR-0136
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0136 P20 第十六批：AVX10.1/10.2 FP16/FP8 转换扩展

- **状态**：Accepted（2026-11-30，用户确认「按全量开工」：26 助记符 /
  78 形式，含 `vcvt2ps2phx`）
- **日期**：2026-11-30
- **影响范围**：`tools/cpus.dat`（`[isa]` 追加 2 个能力键）、
  `src/lang_cpu_tables.h`（重新生成）、`tools/insns.dat`（78 个形式）、
  `tools/xref_access.dat`（26 条）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/keywords.md`、
  `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`、审计报告、`.ai/sessions/`
- **相关**：ADR-0133（map 5/6 与能力键）、ADR-0134/0135（FP16 向量
  与标量转换，本批的直接前序）、ADR-0115 D5（候选补码须另开 ADR/TC）

## 1. 背景与问题

AVX512-FP16 的 22 个向量转换（TC-190）、30 个 FMA（TC-191）与
10 个标量转换（TC-192）已落地。审计与 SDM 对照后，FP16 转换族还缺
**AVX10.1/10.2 引入的 26 个助记符 / 78 个形式**：

1. **AVX10.1 双源 PS→PH**：`vcvt2ps2phx`（3 个形式）。
2. **AVX10.2 FP8 转换**（13 个助记符 / 39 个形式）：
   - PH→FP8：`vcvtph2hf8`、`vcvtph2hf8s`、`vcvtph2bf8`、
     `vcvtph2bf8s`；
   - 双源 PH→FP8：`vcvt2ph2hf8`、`vcvt2ph2hf8s`、`vcvt2ph2bf8`、
     `vcvt2ph2bf8s`；
   - 带偏置：`vcvtbiasph2hf8`、`vcvtbiasph2hf8s`、
     `vcvtbiasph2bf8`、`vcvtbiasph2bf8s`；
   - FP8→PH：`vcvthf82ph`。
3. **AVX10.2 饱和整数转换**（12 个助记符 / 36 个形式）：
   - PH→int8：`vcvtph2ibs`、`vcvtph2iubs`、`vcvttph2ibs`、
     `vcvttph2iubs`；
   - PS→int8：`vcvtps2ibs`、`vcvtps2iubs`、`vcvttps2ibs`、
     `vcvttps2iubs`；
   - BF16→int8：`vcvtbf162ibs`、`vcvtbf162iubs`、`vcvttbf162ibs`、
     `vcvttbf162iubs`。

这批与既有 FP16 转换的关键差别：

- **新增 CPUID 门控**：AVX10.2 指令不能挂在 `avx512fp16` 上
  （Sapphire Rapids 没有这些指令），必须新增版本化能力键；
- **目的/源宽度不再对称**：FP8 转换收窄一半（xmm→xmm 低半、
  xmm→xmm 等），`vcvthf82ph` 加宽一半；
- **`iced-x86` 1.22 无法解码任何 AVX10.2 字节**（实测全部 `(bad)`），
  本批的逐字节核对只能以 NASM 3.02 + SDM 为准，这是本批的已知
  验证限制。

实测基线：NASM 3.02、`bits 64`。典型字节：

| 源码 | 字节 | EVEX 字段 |
| --- | --- | --- |
| `vcvt2ps2phx xmm0, xmm1, xmm2` | `62 F2 75 08 67 C2` | `NDS.66.0F38.W0 67 /r` |
| `vcvthf82ph xmm0, xmm1` | `62 F5 7F 08 1E C1` | `F2.M5.W0 1E /r` |
| `vcvtph2hf8 xmm0, xmm1` | `62 F5 7E 08 18 C1` | `F3.M5.W0 18 /r` |
| `vcvtph2bf8 xmm0, xmm1` | `62 F2 7E 08 74 C1` | `F3.0F38.W0 74 /r` |
| `vcvt2ph2hf8 xmm0, xmm1, xmm2` | `62 F5 77 08 18 C2` | `NDS.F2.M5.W0 18 /r` |
| `vcvtbiasph2hf8 xmm0, xmm1, xmm2` | `62 F5 74 08 18 C2` | `NDS.NP.M5.W0 18 /r` |
| `vcvtph2ibs xmm0, xmm1` | `62 F5 7C 08 69 C1` | `NP.M5.W0 69 /r` |
| `vcvtps2ibs zmm0, zmm1, {rn-sae}` | `62 F5 7D 18 69 C1` | `66.M5.W0 69 /r`（ER） |
| `vcvttph2ibs zmm0, zmm1, {sae}` | `62 F5 7C 18 68 C1` | `NP.M5.W0 68 /r`（SAE） |
| `vcvtbf162ibs zmm0, zmm1` | `62 F5 7F 48 69 C1` | `F2.M5.W0 69 /r`（无装饰符） |

## 2. 决策

### D1 能力键：版本化 `avx10-1` / `avx10-2`

`tools/cpus.dat` 的 `[isa]` **末尾追加**（位序即声明顺序，不能插入）：

```
avx10-1  AVX10.1  avx512f,avx512vl  ortho  64
avx10-2  AVX10.2  avx10-1           ortho  64
```

- `avx10-1` 的父级取 `avx512f,avx512vl`：AVX10.1 在 128/256 位提供
  AVX-512 指令集，本批的 L0/L1 形式不应再额外要求 `avx512vl`；
  512 位形式由 `avx512f` 放行。
- `avx10-2` 以 `avx10-1` 为父：CPUID 报的是版本号，版本 2 必须
  包含版本 1 的能力。
- **模型简化**：SDM 的 AVX10 512 位支持是可选项（由 CPUID 另报），
  本项目用布尔键无法表达「AVX10.1 但无 512 位」；本批按「有键即可
  用 512 位」处理，并在 `keywords.md` 写明。若未来需要精确建模，
  另开 ADR 增加 `avx10-1-512` 之类的键。
- 键 id 用 `avx10-1`/`avx10-2`（定义只允许小写字母、数字与 `-`）；
  用户在 `cpu` 行可写 `avx10.1`/`avx10.2`，比较时忽略 `.`/`-`/`_`，
  两者等价。
- `[isa]` 71 → **73**；不新增 CPU 型号预设（Granite Rapids /
  Diamond Rapids 的 AVX10 版本与 512 位支持未在本仓库核实，避免
  写入错误型号能力）。`--show-config` 的 Golden 不受影响（它只
  输出预处理配置）。

### D2 数据行（26 个助记符 / 78 个形式）

每条助记符按 L0/L1/L2 三行，寄存器与内存共用一行（内存宽度写在
类型词里）。除注明外都是 W0、允许掩码（不加 `NM`）、无广播。

| 助记符 | 操作数（L0 / L1 / L2） | 编码 | 元组 | 装饰符 | 键 |
| --- | --- | --- | --- | --- | --- |
| `vcvt2ps2phx` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `NDS.66.0F38:67` | T16/T32/T64 | 无 | avx10-1 |
| `vcvthf82ph` | `xmm,xmm/m64` / `ymm,xmm/m128` / `zmm,ymm/m256` | `F2.M5:1E` | T8/T16/T32 | 无 | avx10-2 |
| `vcvtph2hf8` | `xmm,xmm/m128` / `xmm,ymm/m256` / `ymm,zmm/m512` | `F3.M5:18` | T16/T32/T64 | 无 | avx10-2 |
| `vcvtph2hf8s` | 同上 | `F3.M5:1B` | 同上 | 无 | avx10-2 |
| `vcvtph2bf8` | 同上 | `F3.0F38:74` | 同上 | 无 | avx10-2 |
| `vcvtph2bf8s` | 同上 | `F3.M5:74` | 同上 | 无 | avx10-2 |
| `vcvt2ph2hf8` | `xmm,xmm,xmm/m128` / `ymm,ymm,ymm/m256` / `zmm,zmm,zmm/m512` | `NDS.F2.M5:18` | T16/T32/T64 | 无 | avx10-2 |
| `vcvt2ph2hf8s` | 同上 | `NDS.F2.M5:1B` | 同上 | 无 | avx10-2 |
| `vcvt2ph2bf8` | 同上 | `NDS.F2.0F38:74` | 同上 | 无 | avx10-2 |
| `vcvt2ph2bf8s` | 同上 | `NDS.F2.M5:74` | 同上 | 无 | avx10-2 |
| `vcvtbiasph2hf8` | 同上 | `NDS.NP.M5:18` | 同上 | 无 | avx10-2 |
| `vcvtbiasph2hf8s` | 同上 | `NDS.NP.M5:1B` | 同上 | 无 | avx10-2 |
| `vcvtbiasph2bf8` | 同上 | `NDS.NP.0F38:74` | 同上 | 无 | avx10-2 |
| `vcvtbiasph2bf8s` | 同上 | `NDS.NP.M5:74` | 同上 | 无 | avx10-2 |
| `vcvtph2ibs` | `xmm,xmm/m128` / `ymm,ymm/m256` / `zmm,zmm/m512` | `NP.M5:69` | T16/T32/T64 | L2 加 `ER` | avx10-2 |
| `vcvtph2iubs` | 同上 | `NP.M5:6B` | 同上 | L2 加 `ER` | avx10-2 |
| `vcvttph2ibs` | 同上 | `NP.M5:68` | 同上 | L2 加 `SAE` | avx10-2 |
| `vcvttph2iubs` | 同上 | `NP.M5:6A` | 同上 | L2 加 `SAE` | avx10-2 |
| `vcvtps2ibs` | 同上 | `66.M5:69` | 同上 | L2 加 `ER` | avx10-2 |
| `vcvtps2iubs` | 同上 | `66.M5:6B` | 同上 | L2 加 `ER` | avx10-2 |
| `vcvttps2ibs` | 同上 | `66.M5:68` | 同上 | L2 加 `SAE` | avx10-2 |
| `vcvttps2iubs` | 同上 | `66.M5:6A` | 同上 | L2 加 `SAE` | avx10-2 |
| `vcvtbf162ibs` | 同上 | `F2.M5:69` | 同上 | 无 | avx10-2 |
| `vcvtbf162iubs` | 同上 | `F2.M5:6B` | 同上 | 无 | avx10-2 |
| `vcvttbf162ibs` | 同上 | `F2.M5:68` | 同上 | 无 | avx10-2 |
| `vcvttbf162iubs` | 同上 | `F2.M5:6A` | 同上 | 无 | avx10-2 |

- **NDS 只用于双源形式**：`vcvt2ps2phx`、`vcvt2ph2*`、`vcvtbiasph2*`
  的第二个源经 `vvvv`；单源转换与饱和转换没有 `vvvv` 源。
- **FP8 转换无 ER/SAE**：NASM 3.02 对 512 位寄存器形式加 `{sae}` 或
  `{rn-sae}` 全部拒绝；只有掩码。
- **饱和转换的装饰符只落在 L2 寄存器行**：`vcvt*`（非截断）用 `ER`，
  `vcvtt*`（截断）用 `SAE`；BF16 饱和转换两者都拒绝，数据行不加
  任何装饰符。内存源与 L0/L1 形式不接受装饰符（沿用既有规则）。
- **元组按内存一侧的实际宽度**：`vcvthf82ph` 源为 8/16/32 字节，
  用 T8/T16/T32；其余转换源为完整向量，用 T16/T32/T64。
- 全部 `min_bits 64`；不新增类型词（`xmm/m64`、`xmm/m128`、
  `ymm/m128`、`ymm/m256`、`zmm/m512` 均已存在）、不新增 `BC` 标记。

### D3 访存分类与生成物

`tools/xref_access.dat` 追加 26 条：`vcvthf82ph` 为 `- r`，其余为
`- - r`。重新生成 `src/lang_cpu_tables.h` 与
`src/lang_insn_tables.h`，不手改生成物。

### D4 验证限制与判据

- **`iced-x86` 1.22 无法解码 AVX10.2**：26 个助记符的典型字节全部
  落入 `(bad)`。本批不把 iced 作为判据；逐字节核对以 **NASM 3.02
  实测字节 + SDM 的 EVEX 字段表** 为准，并在任务卡与日志中明确
  记录这一限制。既有 `iced_check_8086` 只覆盖 8086，不受影响。
- `nasm_syntax_matrix`：每个助记符至少 1 条寄存器/内存代表，
  约 30 条；NASM 接受者全部 `same`。
- `test_lang_asm`：78 个形式各至少一条期望字节；掩码、L0/L1/L2、
  ER/SAE 正反例、内存源拒绝装饰符、`cpu avx10-1` 不可编 AVX10.2、
  `cpu avx10-2` 可编 `vcvt2ps2phx`、`avx512fp16`/`sapphirerapids`
  拒绝全部新指令。
- `test_lang_disasm`：26 个助记符各至少一条 DecCase（覆盖宽度与
  装饰符代表）+ 整段往返。
- `check_insn_tables.py`、审计 `--check`、Debug/Release CTest 全绿、
  构建零 warning。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 复用 `avx512fp16`/`avx512bf16` 门控 | Sapphire Rapids 没有 AVX10.2 指令；复用会让错误 CPU 编出非法字节 |
| 只加一个 `avx10-2` 键，`vcvt2ps2phx` 也挂它 | `vcvt2ps2phx` 属 AVX10.1；统一会拒绝合法的 AVX10.1 CPU |
| `avx10-1` 父级留空，靠核心代码豁免宽度检查 | 需要改编码器的 `avx512vl` 判定，属核心行为改动；数据侧父级并集已能表达 |
| 给 `avx10-1` 增加「512 位可选」第三态 | 现有能力掩码是布尔；三态需要改生成物契约与 `cpu` 语义，收益不足 |
| 新增 `graniterapids`/`diamondrapids` 型号 | 本仓库尚未核实两代产品的 AVX10 版本与 512 位支持，写错型号能力比不写更糟 |
| 用 iced 1.22 作为第二判据 | 实测全部 `(bad)`；强行使用会得到假阴性 |

## 4. 负面后果

- 新增 2 个能力键后，`[isa]` 掩码位序变化；任何外部依赖 `CPU_FEAT_*`
  数值的代码都需要重新生成，而不是假设旧值不变。
- AVX10 的 512 位可选性在本项目被简化为「有键即可」，可能与个别
  只支持 256 位的 AVX10.1 实现不一致；文档需写明这是已知近似。
- 本批缺少 iced 交叉验证，字节正确性主要依赖 NASM 3.02；若 NASM
  自身有 AVX10.2 编码缺陷，单测会把它固化为期望（需在复审触发
  条件里跟踪）。
- 26 个新助记符主要是专用场景，普通用户几乎不会用到，但指令表与
  审计报告会继续变长。

## 5. 复审触发条件

- `iced-x86` 升级并覆盖 AVX10.2：把 26 个助记符的典型字节补进 iced
  交叉核对，若与 NASM 不一致按 BUG 流程处理。
- NASM 3.02 之后对 AVX10.2 FP8/饱和转换的字节或语法发生变化。
- SDM 修订 AVX10.1/10.2 的 CPUID 版本语义或 512 位可选性。
- 审计模板新增本批覆盖形态，候选计数变化。
