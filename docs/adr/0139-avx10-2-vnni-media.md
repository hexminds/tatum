---
title: P20 第十九批：AVX10.2 整数 VNNI 与媒体指令
adr_id: ADR-0139
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0139 P20 第十九批：AVX10.2 整数 VNNI 与媒体指令

- **状态**：Accepted（2026-11-30，用户确认「按方案开工」：14 助记符 /
  29 形式，新增 `avx10vnniint8`/`avx10vnniint16` 两键，
  `vmpsadbw` VEX 与 EVEX 并存）
- **日期**：2026-11-30
- **影响范围**：`tools/cpus.dat`（`[isa]` 追加 2 个能力键）、
  `src/lang_cpu_tables.h`（重新生成）、`tools/insns.dat`（29 个形式）、
  `tools/xref_access.dat`（14 条）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、审计报告、
  `.ai/sessions/`
- **相关**：ADR-0115 D5（候选补码须另开 ADR/TC）、ADR-0133
  （EVEX map 5/6 与 `m32bcst`）、ADR-0137（AVX10 专用键的建法）、
  ADR-0138（AVX10.2 浮点非转换、`avx10-2` 判据）

## 1. 背景与问题

审计候选还剩 AVX-VNNI-INT8 的 6 条（`vpdpbssd/ssds/sud/suds/uud/uuds`）
与 `vmpsadbw`；NASM 3.02 手册 Appendix F.1.111 又列出 AVX10.2 的
EVEX 版本：

1. **AVX10.2 整数 VNNI**（12 个助记符 / 24 个形式）：
   INT8 的 `vpdpbssd`、`vpdpbssds`、`vpdpbsud`、`vpdpbsuds`、
   `vpdpbuud`、`vpdpbuuds`；INT16 的 `vpdpwsud`、`vpdpwsuds`、
   `vpdpwusd`、`vpdpwusds`、`vpdpwuud`、`vpdpwuuds`。EVEX、
   `{k}{z}`、`m32bcst` 广播，无 ER/SAE。
2. **VDPPHPS**（1 / 2）：AVX10.2 媒体指令，EVEX、掩码、
   `m32bcst` 广播，无 ER/SAE。
3. **VMPSADBW**（1 / 3）：AVX2 的 VEX 形式（xmm/ymm，无掩码）
   tatum 未登记；AVX10.2 新增 EVEX 形式（掩码、无广播）。
   NASM 对 xmm/ymm 默认选较短的 VEX，带掩码或 zmm 才用 EVEX。

本批**不做** AVX-VNNI-INT8/16 的 VEX 形式（12 个助记符 / 24 个形式，
属另一族，需另建 VEX 能力键）；也不做 AMX、KeyLocker 等。

CPUID 依据（clang `cpuid.h` 与 ADR-0137 同源）：AVX-VNNI-INT8 =
`CPUID.(EAX=7,ECX=1):EDX[4]`，AVX-VNNI-INT16 =
`CPUID.(EAX=7,ECX=1):EDX[10]`；EVEX 形式还要求 AVX10.2 版本位。
NASM 手册用 `AVX10_2,AVX10_VNNIINT` 两个令牌，说明版本与 VNNI 位
相互独立。

NASM 3.02 实测基线（`bits 64`，寄存器形式）：

| 源码 | 字节 | EVEX/VEX 字段 |
| --- | --- | --- |
| `vpdpbssd zmm0, zmm1, zmm2` | `62 F2 77 48 50 C2` | `NDS.F2.0F38.W0 50 /r` |
| `vpdpbssds zmm0, zmm1, zmm2` | `62 F2 77 48 51 C2` | `NDS.F2.0F38.W0 51 /r` |
| `vpdpbsud zmm0, zmm1, zmm2` | `62 F2 76 48 50 C2` | `NDS.F3.0F38.W0 50 /r` |
| `vpdpbsuds zmm0, zmm1, zmm2` | `62 F2 76 48 51 C2` | `NDS.F3.0F38.W0 51 /r` |
| `vpdpbuud zmm0, zmm1, zmm2` | `62 F2 74 48 50 C2` | `NDS.NP.0F38.W0 50 /r` |
| `vpdpbuuds zmm0, zmm1, zmm2` | `62 F2 74 48 51 C2` | `NDS.NP.0F38.W0 51 /r` |
| `vpdpwsud zmm0, zmm1, zmm2` | `62 F2 76 48 D2 C2` | `NDS.F3.0F38.W0 D2 /r` |
| `vpdpwsuds zmm0, zmm1, zmm2` | `62 F2 76 48 D3 C2` | `NDS.F3.0F38.W0 D3 /r` |
| `vpdpwusd zmm0, zmm1, zmm2` | `62 F2 75 48 D2 C2` | `NDS.66.0F38.W0 D2 /r` |
| `vpdpwusds zmm0, zmm1, zmm2` | `62 F2 75 48 D3 C2` | `NDS.66.0F38.W0 D3 /r` |
| `vpdpwuud zmm0, zmm1, zmm2` | `62 F2 74 48 D2 C2` | `NDS.NP.0F38.W0 D2 /r` |
| `vpdpwuuds zmm0, zmm1, zmm2` | `62 F2 74 48 D3 C2` | `NDS.NP.0F38.W0 D3 /r` |
| `vdpphps zmm0, zmm1, zmm2` | `62 F2 74 48 52 C2` | `NDS.NP.0F38.W0 52 /r` |
| `vdpphps zmm0, zmm1, [rax]{1to16}` | `62 F2 74 58 52 00` | `b=1`，`T4` |
| `vmpsadbw xmm0, xmm1, xmm2, 1` | `C4 E3 71 42 C2 01` | `VEX.NDS.66.0F3A 42 /r ib` |
| `vmpsadbw ymm0, ymm1, ymm2, 1` | `C4 E3 75 42 C2 01` | `VEX.NDS.L1.66.0F3A 42 /r ib` |
| `vmpsadbw zmm0, zmm1, zmm2, 1` | `62 F3 76 48 42 C2 01` | `NDS.F3.0F3A.W0 42 /r ib` |
| `vmpsadbw ymm0{k1}, ymm1, ymm2, 1` | `62 F3 76 29 42 C2 01` | EVEX（掩码强制） |

关键实测结论：

- VPDPB* 的 pp 按元素组合区分：INT8 `ss=F2`、`su=F3`、`uu=NP`；
  INT16 `wsud=F3`、`wusd=66`、`wuud=NP`。饱和前缀 `s` 只改
  opcode（50→51、D2→D3），不改 pp。
- 三者都**不接受 ER/SAE**；VDPPHPS 的广播元素是 32 位（`T4`）。
- VMPSADBW 的 EVEX 形式**不允许广播**；VEX 形式无掩码，EVEX 形式
  有掩码。
- NASM 默认对 `vmpsadbw xmm/ymm` 选 VEX（更短），带 `{k}` 或 zmm
  才选 EVEX；tatum 必须按同样顺序登记 VEX 行在前，才能逐字节一致。
- `iced-x86` 1.22 可解码 VEX `vmpsadbw`，但对本批 AVX10.2 EVEX
  字节仍为 `(bad)`。

## 2. 决策

### D1 新增两个能力键

`tools/cpus.dat` 的 `[isa]` **末尾追加**：

```
avx10vnniint8   AVX10.2-VNNI-INT8   avx10-2   ortho  64
avx10vnniint16  AVX10.2-VNNI-INT16  avx10-2   ortho  64
```

- 父级取 `avx10-2`：EVEX 形式同时要求 AVX10.2 版本与对应的 VNNI 位。
- CPUID 位与 VEX 的 AVX-VNNI-INT8/16 共用（`EDX[4]`/`[10]`），但本批
  只登记 EVEX 形式，所以键名带 `avx10` 前缀；将来补 VEX 族时另建
  `avxvnniint8`/`avxvnniint16`（父 `avx`），不修改本键语义。
- `[isa]` 74 → **76**；不新增 CPU 型号预设（型号表里没有已核实的
  AVX10.2 VNNI 型号），用户显式写 `cpu avx10vnniint8` 等开启。
- `avx10-2` 不隐含 VNNI：这两条 CPUID 位可以独立为 0，与 ADR-0137
  对 `avxneconvert` 的处理一致。

### D2 数据行（14 个助记符 / 29 个形式）

| 组 | 助记符 | 操作数 | 编码 | 键 |
| --- | --- | --- | --- | --- |
| VNNI-INT8 | `vpdpbssd` / `vpdpbssds` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m32bcst`（T4） | `NDS.F2.0F38:50/51` | avx10vnniint8 |
| | `vpdpbsud` / `vpdpbsuds` | 同上 | `NDS.F3.0F38:50/51` | avx10vnniint8 |
| | `vpdpbuud` / `vpdpbuuds` | 同上 | `NDS.NP.0F38:50/51` | avx10vnniint8 |
| VNNI-INT16 | `vpdpwsud` / `vpdpwsuds` | 同上 | `NDS.F3.0F38:D2/D3` | avx10vnniint16 |
| | `vpdpwusd` / `vpdpwusds` | 同上 | `NDS.66.0F38:D2/D3` | avx10vnniint16 |
| | `vpdpwuud` / `vpdpwuuds` | 同上 | `NDS.NP.0F38:D2/D3` | avx10vnniint16 |
| 媒体 | `vdpphps` | `vzx,vzx,vzx/mvzx` + `vzx,vzx,m32bcst`（T4） | `NDS.NP.0F38:52` | avx10-2 |
| | `vmpsadbw` | `xmm,xmm,xmm/m128,imm8`；`ymm,ymm,ymm/m256,imm8` | `VEX.NDS.66.0F3A:42/r+ib` | avx / avx2 |
| | `vmpsadbw` | `vzx,vzx,vzx/mvzx,imm8` | `EVEX.NDS.F3.0F3A:42/r+ib` | avx10-2 |

- 所有 EVEX 行允许 `{k}{z}`；VPDPB* 与 VDPPHPS 允许 `m32bcst`
  （`T4`）；VMPSADBW EVEX **不允许广播**。
- `vmpsadbw` 的 VEX 行必须排在 EVEX 行之前：xmm/ymm 无掩码时命中
  VEX，与 NASM 的默认选择一致；带 `{k}` 或 zmm 时落到 EVEX。
- 不新增类型词、`BC` 标记或诊断码，不改编码器/反汇编器核心逻辑。

### D3 访存分类与生成物

`tools/xref_access.dat` 追加 14 条：12 条 VPDPB* 与 `vdpphps` 为
`- - r`，`vmpsadbw` 为 `- - r -`。重新生成
`src/lang_cpu_tables.h` 与 `src/lang_insn_tables.h`，不手改生成物。

### D4 验证判据

- VEX `vmpsadbw` 用 NASM + iced-x86 双判据；AVX10.2 EVEX 字节
  iced-x86 1.22 为 `(bad)`，按 ADR-0136/0138 先例用 NASM 3.02 +
  SDM 字段/元组规则。
- `nasm_syntax_matrix`：14 个助记符各至少 1 条代表，约 29 条；
  VPDPB* 广播用零位移；`vmpsadbw` 覆盖 xmm/ymm（VEX）与 zmm
  （EVEX）三种字节。
- `test_lang_asm`：29 个形式各至少一条期望字节；掩码与三档广播、
  SAE 负例、`vmpsadbw` 广播负例、`vmpsadbw` 在 `cpu avx2` 下掩码
  负例；门控（`cpu avx10vnniint8` 只编 INT8、`cpu avx10vnniint16`
  只编 INT16、`cpu avx10-2` 编不了 VPDPB*、`sapphirerapids` 全拒）。
- `test_lang_disasm`：14 个助记符 DecCase（含 VEX/EVEX 两种
  `vmpsadbw`、掩码、广播、`imm8`）+ 整段往返。
- `check_insn_tables.py`、审计重新生成并 `--check`、Debug/Release
  完整 CTest、构建零 warning。

### D5 反汇编

反汇编器共享 `insns.dat`（ADR-0053）。VEX/EVEX 两种 `vmpsadbw`
按编码自动选行；数据行顺序不影响解码。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| VPDPB* 直接挂 `avx10-2` | CPUID 的 VNNI 位可以独立为 0；挂版本键会让缺 VNNI 的 CPU 编出非法指令 |
| 复用 `avx512vnni` | AVX512-VNNI 与 VNNI-INT8/16 是不同的 CPUID 位与操作数语义 |
| 命名 `avxvnniint8`（父 `avx10-2`） | 将来补 VEX 族时无法表达「VEX 不需要 AVX10.2」；键名会误导 |
| 只登记 VMPSADBW EVEX | xmm/ymm 会编出 EVEX，与 NASM 默认的 VEX 字节不一致，矩阵只能避开 |
| 把 VEX AVX-VNNI-INT8/16 也并入 | 需另建两个 VEX 键，并把 VEX 行排在 EVEX 前；用户已确认本批只做 AVX10.2 + VMPSADBW VEX |
| 给这批加 `{sae}` 或广播 | NASM/SDM 都不支持；会让非法字节通过 |

## 4. 负面后果

- `[isa]` 增至 76 键，继续逼近 128 位掩码上限。
- 新增 29 行会改变指令表行数与反汇编候选桶；既有 2995 个形式与字节
  不受影响。
- 审计计数不变：`vpdpbssd` 六条、`vmpsadbw` 与 `vdpphps` 原本就在
  「未定」，固定模板只有两/三操作数形态，覆盖不到三操作数广播与
  `vmpsadbw` 的四操作数 `+imm8`；两侧成功 1104、候选 174、未定 599
  均不变（`--check` 复现）。
- `vmpsadbw` 的 xmm/ymm 字节依赖 VEX 行优先的顺序；后续若有人调整
  行序，会静默改变产物，需由矩阵兜住。

## 5. 复审触发条件

- iced-x86 升级并覆盖 AVX10.2：把 EVEX 代表字节补进 iced 交叉核对。
- 型号表新增已核实 AVX10.2 + VNNI-INT 的型号，按实补键。
- NASM 对 `vmpsadbw` 的默认宽度选择发生变化。
- Intel 修订 VNNI-INT 的 CPUID 位或助记符表。
