---
title: FP16 复数/4FMAPS/4VNNIW/AMX 转置与 APX JMPABS
adr_id: ADR-0201
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-03
source_of_truth: false
---

# ADR-0201 FP16 复数/4FMAPS/4VNNIW/AMX 转置与 APX JMPABS

- **状态**：Accepted（2026-12-03 用户选择「确认开工」）
- **日期**：2026-12-03
- **影响范围**：`tools/insns.dat`（26 行）、`tools/cpus.dat`、
  `tools/xref_access.dat`、`tools/gen_insn_tables.py`、
  `src/lang_asm_encode.c`、`src/lang_disasm*.c/.h`、生成物、`tests/`、`docs/`
- **相关**：ADR-0053（反汇编共用数据表）、ADR-0125（能力掩码 128 位）、
  ADR-0129（EVEX 元组）、ADR-0133（FP16 map5/6）、
  ADR-0171（REX2 kind 12）、ADR-0177（REX2 前缀替换）、ADR-0200（上一批普查收口）

## 1. 背景

2026-12 普查把 NASM 3.02 的助记符与 tatum 逐字节比对后，
FP16 复数、4FMAPS/4VNNIW、AMX 转置/复数与 APX `jmpabs` 仍为 `reject`。
用 `temp/probes/insn_census_after_tc275.json` 复核后，
实际缺口为 **23 个助记符 / 26 行**：

| 族 | 助记符 | 行数 | 依据 |
| --- | --- | ---: | --- |
| FP16 复数加法 | `vfmaddcph/csh`、`vfcmaddcph/csh` | 6 | NASM `evex.nds.*.f2/f3.map6 56/57` |
| FP16 指数缩放 | `vendscaleph/sh` | 3 | NASM `0f3a 08/0a` |
| 4FMAPS | `v4fmaddps/ss`、`v4fnmaddps/ss` | 4 | NASM `evex.dds f2 0f38 9a/aa/9b/ab` |
| 4VNNIW | `vp4dpwssd/s` | 2 | NASM `evex.dds f2 0f38 52/53` |
| AMX 转置/复数 | `t2rpntlvwz0rs/0rst1/1rs/1rst1`、`tconjtfp16`、`tconjtcmmimfp16ps`、`ttcmmimfp16ps`、`ttcmmrlfp16ps`、`ttdpfp16ps`、`ttmmultf32ps` | 10 | NASM `vex.128.*`，`NEVER` |
| APX | `jmpabs` | 1 | NASM `[i: a64 np rex2 a1 iq]` |

除 `jmpabs` 外，全部能在既有 EVEX/VEX 规格里表达；
`jmpabs` 是新的 REX2 立即数形状。

## 2. 决策

### D1 FP16 复数与指数缩放：只加助记符行

- `vfmaddcph`/`vfcmaddcph`：
  `vzx,vzx,vzx/mvzx` + `EVEX.NDS.ER.F2|F3.M6:56/r.TFV`，
  广播行 `vzx,vzx,m32bcst` + `...56/r.T4`；`ER` 仅 512 位成立，
  既有 `!lig && l != 2` 规则拒绝 128/256 的舍入，与 NASM 实测一致。
- `vfmaddcsh`/`vfcmaddcsh`：`xmm,xmm,xmm/m32` +
  `EVEX.NDS.LIG.ER.F2|F3.M6:57/r.T4`。
- `vendscaleph`：`vzx,vzx/mvzx,imm8` +
  `EVEX.NP.0F3A:08/r+ib.TFV`，广播行 `vzx,m16bcst,imm8` + `.T2`；
  与既有 `vrndscaleph` 同编码。
- `vendscalesh`：`xmm,xmm,xmm/m16,imm8` +
  `EVEX.NDS.LIG.NP.0F3A:0A/r+ib.T2`；与既有 `vrndscalesh` 同编码。
- 不写 `SAE`：NASM 3.02 实测拒绝 `vendscaleph ..., {sae}`，
  与 SDM 表格的 `|sae` 标注不一致，按实测取严。
- 2 操作数简写（`vfcmaddcph xmm0, xmm1`）
  由 ADR-0074 D3 的 NASM 可省略操作数规则自动覆盖，不写额外行。

### D2 4FMAPS/4VNNIW：固定 128 位内存 + T16

三操作数 `NDS`，第二个 `zmm`/`xmm` 进 vvvv，内存恒 `m128`：

- `v4fmaddps`：`zmm,zmm,m128` + `EVEX.NDS.L2.F2.0F38:9A/r.T16`
- `v4fnmaddps`：同形，操作码 `AA`
- `v4fmaddss`：`xmm,xmm,m128` + `EVEX.NDS.LIG.F2.0F38:9B/r.T16`
- `v4fnmaddss`：同形，操作码 `AB`
- `vp4dpwssd`：`zmm,zmm,m128` + `EVEX.NDS.L2.F2.0F38:52/r.T16`
- `vp4dpwssds`：同形，操作码 `53`

NASM 数据行的 `|rs4` 只表示第二个源是寄存器，不改变 vvvv 的编码；
`[rax+0x10]`/`[rax+0x20]` 实测 disp8 为 `1`/`2`，故元组取 `T16`。

### D3 AMX：沿用既有 VEX 规格

- `t2rpntlvwz{0,1}rs[*t1]`：`tmm,m512sib` +
  `VEX.B64.L0.NP|66.M5:F8/F9/r`。map5 已由 AMX-FP8 引入。
- `tconjtfp16`：`tmm,tmm` + `VEX.B64.L0.66.0F38:6B/r`。
- `tconjtcmmimfp16ps`：`tmm,tmm,tmm` + `VEX.B64.NDS3.L0.NP.0F38:6B/r`。
- `ttcmmimfp16ps` / `ttcmmrlfp16ps`：`NDS3`，`F2` / `F3`，`6B`。
- `ttdpfp16ps`：`NDS3`，`F2`，`6C`（既有 `ttdpbf16ps` 是 `F3 6C`）。
- `ttmmultf32ps`：`NDS3`，`NP`，`48`。
- 全部复用现有 `amx-transpose` 键与 `B64` 长模式约束。

### D4 APX JMPABS：第十三种编码种类

`jmpabs imm` 编码为 `D5 00 A1 <imm64>`：REX2 payload 为 0（无寄存器、
W=0），操作码 `A1`，后跟 8 字节小端绝对地址，仅 64 位模式。

- 数据行：`jmpabs imm REX2.A1+io apx`。
- 生成器：新增 `ENC_REX2_IMM_RE = ^REX2\.(<opc>)\+io$`，
  产出 `kind=13`、`map=0`、`nops=1`、`imm=8`；校验操作数恰为 `imm`。
- 编码器：新增 `emit_rex2_imm_form()`；发 `D5 00 <opc>` 后用 `put_le` 写 8 字节，
  值经 `eval_maybe_symbol(..., REF_ACC_ADDR)` 求值。
- 匹配：kind 13 与 kind 12 一样只在 64 位模式可选；
  非 64 位落既有 `AS121`。
- 反汇编：`parse_rex2()` 识别 `payload==0 && opc==0xA1` 时置 `rex2_kind13`；
  `BUCKET_CLASSES` 5→6，kind 13 独占 class 5；
  `render_kind13()` 读 8 字节并输出 `jmpabs 0x…`。

### D5 能力键与访问分类

- `tools/cpus.dat` 在 `[isa]` 末尾追加 `avx5124fmaps`、
  `avx5124vnniw`（父级 `avx512f`），104→106 键；不挂任何现有型号，位序只追加。
- `tools/xref_access.dat` 追加 16 条：FP16 复数 `- - r`、
  `vendscaleph - r -`、`vendscalesh - - r -`、4FMAPS/4VNNIW `- - r`、
  4 条 `t2rpnt…rs` 为 `w r`。纯寄存器 AMX 与 `jmpabs` 不登记。
- `--show-config` 输出的是预处理配置，不含 ISA 键；仍跑 Golden 确认不变。

### D6 验证

- 重新生成 + `check_insn_tables.py` + `gen_nasm_unimplemented.py --check`。
- `nasm_syntax_matrix.py --filter tc276`：FP16 三宽度/掩码/广播/ER，
  4FMAPS/4VNNIW 的 `[reg]` 与 `disp8`，AMX 10 条，`jmpabs` 两条值。
- `tests/unit/test_lang_asm.c` 字节金标准与 `bits 32`/能力负例；
  `tests/unit/test_lang_disasm.c` 覆盖 `jmpabs` 往返。
- iced-x86 不识别 `jmpabs` 与部分 AMX 时登记为工具缺口。
- 完整 Debug/Release CTest 与文档门禁。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| `jmpabs` 写成 `GPR.A1/n+io` | GPR 路径按传统 REX 规则发射，拿不到强制 `D5 00`，也无法表达「必须 REX2」 |
| `jmpabs` 在反汇编里走手写 `try_*` 特判 | 与 kind 12 分裂成两套，绕过桶索引的首匹配语义 |
| 4FMAPS/4VNNIW 用 `memg`/共享宽度 | 内存恒为 128 位，与目的宽度无关；`memg` 会接受错误宽度 |
| 4FMAPS 元组用 `TFV` | 512 位目的下 `TFV` 给 N=64，与实测 N=16 不符 |
| 给 `vendscaleph` 加 `SAE` | NASM 3.02 实测拒绝裸 `{sae}`，加了会与对拍不一致 |
| 按 NASM 源码整表生成 | 违反 INV-05，且会带入 NASM 私有别名 |

## 4. 后果

**正面**：普查中本卡 23 个助记符收口；
FP16 复数加法与 4FMAPS/4VNNIW 可用；AMX 转置/复数的剩余名字补齐；
APX 增加第一条立即数形式，kind 13 为后续 REX2 立即数指令留出通用通道。

**负面**：反汇编多一个桶分类（5→6）与一条 REX2 形状判定；
新增 `jmpabs` 需要生成器/编码器/反汇编器三处同步，
且反汇编的 payload 判定必须限定 `opc==0xA1`，否则会把普通 REX2 字节误认。

**已知未做**：EVEX 仍只允许 64 位（`AS234`），
32/16 位的 FP16/4FMAPS 与 NASM 的差异是既有偏离；
`jmpabs` 的 `near`/`abs` 修饰词未单独解析（NASM 的两个数据行编码相同）。

**复审触发**：① 出现第二种 REX2 立即数指令（kind 13 的 `+io` 需要泛化）；
② AMX 转置新增地图或前缀组合；
③ NASM 修正 4FMAPS 的 `rs4` 语义或 FP16 的 `SAE` 接受面。

## 5. 验收

23 个助记符在 `bits 64` 下逐字节等于 NASM；
`jmpabs` 汇编/反汇编往返一致且 `bits 32` 拒绝；两新键可由 `cpu` 启停；
既有 Golden 不变；Debug/Release CTest 全绿。
