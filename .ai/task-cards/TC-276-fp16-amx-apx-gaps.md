---
card_id: TC-276
title: 补齐 FP16/4FMAPS/4VNNIW、AMX 转置/复数与 APX JMPABS
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-03
related_adr: ADR-0201（kind 13 / 新 ISA 键）
related_task: 指令覆盖普查 2026-12（TC-273…TC-279）
related_inv: INV-01, INV-03, INV-04
---

# TC-276 补齐 FP16/4FMAPS/4VNNIW、AMX 转置/复数与 APX JMPABS

## 目标

补齐普查中的新编码族：AVX512-FP16 复数加法与 `vendscaleph/sh`、
4FMAPS/4VNNIW、AMX 转置与复数、以及 APX `jmpabs`。共 **23 个助记符 /
26 行**，全部在 `bits 64` 下与 NASM 3.02 逐字节相同（下条「范围」即为
2026-12-03 用 `temp/probes/insn_census_after_tc275.json` 逐条复核后的
实际缺口，不是普查报告的分类名）。

## 依据

- 普查报告 §4、§11 与 §4.1 的取证规则：别名/映射必须回查 NASM 数据行。
- 现状：`avx512fp16`（map 5/6）、`amx-transpose`/`amx-complex`/`amx-tf32`
  键与 VEX map5 均已存在；`vfcmulcph`、`tcmmimfp16ps`、`ttdpbf16ps`
  等同族先例可复用。缺的是同族的另一半名字。
- 依据手册：Intel SDM（FP16/4FMAPS/4VNNIW/AMX）、NASM 3.02 实测。
- 实测字节（NASM 3.02，bits 64）：
  - `vfcmaddcph xmm0,xmm1,xmm2` = `62 F6 77 08 56 C2`；
  - `vfmaddcph zmm0{k1},zmm1,zmm2` = `62 F6 76 49 56 C2`；
  - `vfcmaddcsh xmm0,xmm1,xmm2` = `62 F6 77 08 57 C2`；
  - `vendscaleph xmm0,xmm1,1` = `62 F3 7C 08 08 C1 01`；
  - `vendscalesh xmm0,xmm1,xmm2,1` = `62 F3 74 08 0A C2 01`；
  - `v4fmaddps zmm0{k1},zmm1,[rax]` = `62 F2 77 49 9A 00`；
  - `vp4dpwssd zmm0{k1},zmm1,[rax]` = `62 F2 77 49 52 00`；
  - `t2rpntlvwz0rs tmm0,[rax]` = `C4 E5 78 F8 04 20`；
  - `ttcmmimfp16ps tmm0,tmm1,tmm2` = `C4 E2 6B 6B C1`；
  - `jmpabs 0x123456789` = `D5 00 A1 89 67 45 23 01 00 00 00`。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：追加 26 行 / 23 助记符。
  - FP16（9 行 / 6 名）：`vfmaddcph`（2 行）、`vfmaddcsh`（1）、
    `vfcmaddcph`（2）、`vfcmaddcsh`（1）、`vendscaleph`（2）、
    `vendscalesh`（1）。
  - 4FMAPS（4 行 / 4 名）：`v4fmaddps`、`v4fmaddss`、`v4fnmaddps`、
    `v4fnmaddss`，各 1 行，内存恒 `m128`、元组 `.T16`。
  - 4VNNIW（2 行 / 2 名）：`vp4dpwssd`、`vp4dpwssds`，各 1 行，
    `m128` + `.T16`。
  - AMX（10 行 / 10 名）：`t2rpntlvwz0rs`、`t2rpntlvwz0rst1`、
    `t2rpntlvwz1rs`、`t2rpntlvwz1rst1`、`tconjtfp16`、
    `tconjtcmmimfp16ps`、`ttcmmimfp16ps`、`ttcmmrlfp16ps`、
    `ttdpfp16ps`、`ttmmultf32ps`。
  - APX（1 行）：`jmpabs imm REX2.A1+io apx`。
- `tools/cpus.dat`：在 `[isa]` 末尾追加 `avx5124fmaps`、`avx5124vnniw`
  （父级 `avx512f`），104 → 106 键；不挂任何现有型号。
- `tools/gen_insn_tables.py`：新增 `ENC_REX2_IMM_RE = ^REX2\.(<opc>)\+io$`，
  产出 `kind=13`（map 0、无 ModRM、单个 `imm` 操作数、`imm=8`），并加
  形状校验；既有 kind 12 不动。
- `src/lang_asm_encode.c`：新增 `emit_rex2_imm_form()`，发射
  `D5 00 <opc> <imm64>`；在 `emit_insn_form()` 分派 kind 13，并在匹配
  阶段把 kind 13 与非 64 位模式互斥（与 kind 12 同口径）。
- `src/lang_disasm_internal.h`、`src/lang_disasm_decode.c`：
  `Ctx` 加 `rex2_kind13`；`parse_rex2()` 识别 `payload==0x00 && opc==0xA1`；
  `BUCKET_CLASSES` 5 → 6，`kind_class(13)=5`。
- `src/lang_disasm.c`：REX2 候选选择 class 5；R2OK 过滤放行 kind 13。
- `src/lang_disasm_render.c`：新增 `render_kind13()`，读 8 字节小端立即数，
  输出 `jmpabs 0x…`。
- 生成物（只重新生成）：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h`、
  `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h`。
- 测试：`tests/unit/test_lang_asm.c`（字节金标准 + 模式/能力负例）、
  `tests/unit/test_lang_disasm.c`（`jmpabs` 往返）、
  `tests/compare_nasm/nasm_syntax_matrix.py`（`tc276-*`）。
- 文档：新建 `docs/adr/0201-*.md` 并同步 `docs/adr/README.md`；
  `docs/design-insn-tables.md` 补 kind 13 与两键；
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- FP16 与 4FMAPS/4VNNIW 全部走既有 EVEX 规格：`vzx` 覆盖三档宽度、
  `m32bcst`+`T4`（复数）、`m128`+`T16`（4FMAPS/4VNNIW 固定 128 位内存）。
  `vfmaddcph`/`vfcmaddcph` 的打包行带 `ER`（仅 512 位成立，编码器既有
  规则 `!lig && l != 2` 会拒绝 128/256 的舍入）；标量 `sh` 用 `.LIG.ER`。
  `vendscaleph/sh` 复用 `vrndscaleph/vrndscalesh` 的编码与元组，不加
  `SAE`（NASM 3.02 实测也不接受裸 `{sae}`）。
- AMX 的 4 条 `t2rpnt…rs` 用 `VEX.B64.L0.NP|66.M5:F8/F9`；其余 6 条用
  `VEX.B64.NDS3.L0.<pp>.0F38:6B/6C/48`。全部沿用既有 `m512sib`、`tmm`、
  `NDS3` 与 `B64` 规格，不新增 AMX 编码种类。
- `jmpabs` 是唯一的新编码形状：`D5 00 A1 imm64`，payload 为 0（无寄存器、
  W=0），只存在于 64 位模式。按「新编码种类」处理（kind 13），立 ADR。
- 2 操作数/省略中位源的写法（`vfcmaddcph xmm0, xmm1`）由既有
  ADR-0074 D3 的 NASM 可省略操作数展开规则自动覆盖，不写额外行。
- 门控按 NASM 数据行的 ISA 标签：FP16 → `avx512fp16`；4FMAPS →
  新键 `avx5124fmaps`；4VNNIW → 新键 `avx5124vnniw`；AMX → 既有
  `amx-transpose`；`jmpabs` → 既有 `apx`。

### 3. 兼容性与影响面

- 只新增助记符/形式，不改既有行、字节、首匹配顺序或诊断文案。
- 新增 2 个能力键会改变 `CpuFeat` 掩码的末尾两位；只追加在 `[isa]`
  末尾，既有键位序与型号预设不变。`--show-config` 输出的是预处理配置，
  不含 ISA 键，Golden 预计不变，但仍按门禁跑一次确认。
- `jmpabs` 需要生成器、编码器、反汇编器同时认 kind 13；反汇编新增
  桶分类 5，必须保证既有 class 0–4 的匹配顺序与字节不变。
- 4FMAPS/4VNNIW 的 EVEX 仍受既有「EVEX 只允许 64 位」约束（`AS234`），
  32/16 位不可用，与既有 AVX-512 形式一致；NASM 允许 32 位属既有偏离。
- AMX 形式沿用 `B64`，32/16 位报 `AS234`；普查按助记符级以 64 位
  `same` 判定。

### 4. 被否决的方案

- **把 `jmpabs` 写成 `GPR.A1/n+io`**：GPR 路径会按传统 REX 规则发射，
  拿不到强制 `D5 00` 前缀，且无法表达「必须 REX2」。否决。
- **让 `jmpabs` 在反汇编里走手写 `try_*` 特判**：与 APX 既有的 kind 12
  形状分裂成两套，且绕过桶索引的首匹配语义。改用 kind 13 + class 5。
- **按 NASM 源码整表生成**：违反 INV-05，且会带入 NASM 私有别名。
- **只支持 64 位 AMX/FP16**：FP16 的 128/256 位（VL）必须支持；AMX 本身
  按 SDM 只存在于 64 位，属正确约束，不算缺口。
- **用 `db` 手写 `jmpabs` 字节**：违反 INV-03，丢失门控与符号求值。

### 5. 验证方式

- `python tools/gen_insn_tables.py`、`tests/check_insn_tables.py`、
  `tools/gen_nasm_unimplemented.py --check`、`gen_cpu_tables.py` 复现。
- `nasm_syntax_matrix.py --filter tc276`：FP16 覆盖 xmm/ymm/zmm、掩码、
  广播与 ER；4FMAPS/4VNNIW 覆盖 `[reg]` 与 `[reg+disp8]`（验证 `.T16`）；
  AMX 覆盖 10 条；`jmpabs` 覆盖小值与超过 32 位的值。每条逐字节 `same`。
- `tests/unit/test_lang_asm.c`：每条助记符至少一条字节金标准；负例含
  `bits 32` 下 `jmpabs` 报 `AS121`、`cpu` 未开新键时报能力缺口。
- `tests/unit/test_lang_disasm.c`：`D5 00 A1 …` 往返为 `jmpabs 0x…`；
  其余新形式的反汇编字节回读与 NASM 一致。
- iced-x86：`jmpabs` 与 AMX 转置/复数可能不识别，登记为工具缺口，
  不得写成「iced 一致」；能识别的 FP16/4FMAPS 必须一致。
- 完整 Debug/Release CTest；文档门禁 `check_docs.py`、
  `gen_test_docs.py --check`、`doc_version.py --check`、
  `gen_diag_codes.py --check`、`git diff --check`。

## 允许改动的文件

- `tools/insns.dat`、`tools/cpus.dat`、`tools/xref_access.dat`、
  `tools/gen_insn_tables.py`
- `src/lang_asm_encode.c`
- `src/lang_disasm.c`、`src/lang_disasm_decode.c`、
  `src/lang_disasm_render.c`、`src/lang_disasm_internal.h`
- 生成物：`src/lang_insn_tables.h`、`src/lang_cpu_tables.h`、
  `tools/nasm_unimplemented.dat`、`src/lang_asm_reserved.h`（只重新生成）
- `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0201-*.md`、`docs/adr/README.md`、
  `docs/design-insn-tables.md`、`docs/syntax-v0.1.md`（仅新键说明）、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`

## 明确禁止

- 未立 ADR 就新增编码图/前缀组合。
- 手改生成物；把 iced 未覆盖写成已覆盖。
- 借机补系统/厂商指令（归 TC-277）。
- 改动既有 AMX/APX/FP16 行的编码、门控或首匹配顺序。

## 验收

- 普查中本卡 23 个助记符全部转为 `same`（AMX 以 64 位判定）。
- `jmpabs` 的汇编与反汇编往返一致；`bits 32` 拒绝。
- 两个新能力键可从 `cpu` 行使能，未启用时报能力缺口。
- 无既有 Golden 变化；完整 Debug/Release ctest 通过。

## 实际改动 / 偏离项

### 实际改动

| 文件 | 改动 |
| --- | --- |
| `tools/insns.dat` | 26 行 / 23 助记符：FP16 9 行、4FMAPS 4 行、4VNNIW 2 行、AMX 10 行、`jmpabs` 1 行 |
| `tools/cpus.dat` | `[isa]` 末尾追加 `avx5124fmaps`、`avx5124vnniw`（104→106） |
| `tools/xref_access.dat` | 补 16 条（FP16 复数、`vendscale*`、4FMAPS/4VNNIW、4 条 RS） |
| `tools/gen_insn_tables.py` | `ENC_REX2_IMM_RE` 与 kind 13 形状校验 |
| `src/lang_asm_encode.c` | `emit_rex2_imm_form()`、kind 13 分派与只限 64 位的门控 |
| `src/lang_disasm_internal.h` | `BUCKET_CLASSES` 5→6、`rex2_kind13` |
| `src/lang_disasm_decode.c` | `kind_class(13)=5`、`payload==0 && opc==0xA1` 识别 |
| `src/lang_disasm.c` | class 5 选桶、R2OK 过滤放行 kind 13 |
| `src/lang_disasm_render.c` | `render_kind13()` |
| `src/lang_insn_tables.h` 等生成物 | 1838 助记符 / 4107 形式；106 键；保留表 489 |
| `tests/unit_tests.py` | 4 个方法 / 33 条字节金标准与负例 |
| `tests/unit/test_lang_disasm.c` | `jmpabs 0x123456789` 反汇编行 |
| `tests/compare_nasm/nasm_syntax_matrix.py` | 30 条 `tc276-*` |
| `docs/` | ADR-0201、README 1.131、syntax 1.85、design-insn-tables 0.124、普查 0.4、status 2.177、log 0.359 |

### 偏离项

1. 卡内写 `tests/unit/test_lang_asm.c`，实际按 TC-274/275 先例把字节
   金标准放进 `tests/unit_tests.py`；C 侧只在 `test_lang_disasm.c`
   加一条反汇编行。白名单已补 `tests/unit_tests.py`。
2. 卡内写 `nasm_diff.py`/`iced_check.py`，二者固定 `bits 16` + `cpu 8086`，
   无法覆盖 EVEX/VEX；改用 `nasm_syntax_matrix.py` 与 `unit_tests.py`。
   iced 仅用于人工核对 `jmpabs`/AMX，未新增 CTest。
3. NASM 3.02 的 16 位广播 disp8 刻度缺陷（BUG-040）使
   `vendscaleph xmm0,[rax+0x20]{1to8},1` 与 NASM 字节不同；本仓按
   SDM 的 Tuple1 Scalar 用 N=2，矩阵以 `diff` 标签锁定，零位移仍 `same`。
4. EVEX 仍只允许 64 位（`AS234`）；FP16/4FMAPS 的 32/16 位与 NASM
   差异属既有偏离。AMX 按 SDM 只存在于 64 位，属正确约束。
5. 未提交：本轮无 Git 授权。

### 验证记录

- `gen_insn_tables.py` / `gen_cpu_tables.py` / `gen_nasm_unimplemented.py`
  与 `check_insn_tables.py` 通过。
- `nasm_syntax_matrix.py --filter tc276`：30 条，29 条 NASM 通过、
  28 条逐字节相同、1 条 BUG-040 `diff`、1 条 `nasm_err`，不符 0。
- `unit_tests.py` 443 条通过；`test_lang_asm` 14395 checks；
  `test_lang_disasm` 11115 checks。
- 普查 `--only-missing`：492 条中 383 same / 102 reject / 1 diff /
  6 no_accept；本卡 23 个助记符不在缺口内。
- Release / Debug 全量 CTest 各 287/287；文档门禁全过。
