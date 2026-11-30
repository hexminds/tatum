---
title: "P20 第二十三批：AVX-VNNI VEX 族"
adr_id: ADR-0144
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0144 P20 第二十三批：AVX-VNNI VEX 族

- **状态**：Accepted（2026-12-01T00:56:20+08:00，用户确认「按方案开工」：
  16 行 VEX 数据、3 键、4 个型号预设，EVEX 行保持在前）
- **日期**：2026-12-01
- **影响范围**：`tools/cpus.dat`（`[isa]` 追加 3 键、4 个型号预设
  追加 `avxvnni`）、`src/lang_cpu_tables.h`（重新生成）、
  `tools/insns.dat`（16 行 VEX 形式）、`src/lang_insn_tables.h`
  （重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `.ai/sessions/`
- **相关**：ADR-0002 / INV-04（同签名形式首匹配）、ADR-0054
  （取证层级）、ADR-0115 D5（候选不等于缺陷）、ADR-0139
  （AVX10.2 EVEX VNNI 与键名分工）、ADR-0143（`{vex}` 机制）

## 1. 背景与问题

ADR-0143 落地后，AVX-VNNI 的 VEX 形式仍没有任何数据行。NASM 3.02
手册附录 F.1.79～F.1.81 共列 16 个助记符、每个 xmm/ymm 各一行
（共 32 个手册形态）。审计脚本当前模板集没有三向量操作数模板，
这 16 个助记符落在「未定」而非「候选」；基础 VNNI 的 4 条已有
EVEX 形式，缺的只是 VEX 路径。

NASM 3.02 在 `bits 64` 下默认对这 16 个助记符发 EVEX（LATEVEX），
只有显式写 `{vex}` 才发 VEX。逐字节实测（`-f bin`，寄存器形式）：

| 组 | 助记符 | pp / opcode | `{vex}` xmm | `{vex}` ymm |
| --- | --- | --- | --- | --- |
| VNNI | `vpdpbusd` / `vpdpbusds` | `66.0F38:50` / `51` | `c4 e2 71 50/51 c2` | `c4 e2 75 50/51 c2` |
| VNNI | `vpdpwssd` / `vpdpwssds` | `66.0F38:52` / `53` | `c4 e2 71 52/53 c2` | `c4 e2 75 52/53 c2` |
| INT8 | `vpdpbssd` / `vpdpbssds` | `F2.0F38:50` / `51` | `c4 e2 73 50/51 c2` | `c4 e2 77 50/51 c2` |
| INT8 | `vpdpbsud` / `vpdpbsuds` | `F3.0F38:50` / `51` | `c4 e2 72 50/51 c2` | `c4 e2 76 50/51 c2` |
| INT8 | `vpdpbuud` / `vpdpbuuds` | `NP.0F38:50` / `51` | `c4 e2 70 50/51 c2` | `c4 e2 74 50/51 c2` |
| INT16 | `vpdpwsud` / `vpdpwsuds` | `F3.0F38:D2` / `D3` | `c4 e2 72 d2/d3 c2` | `c4 e2 76 d2/d3 c2` |
| INT16 | `vpdpwusd` / `vpdpwusds` | `66.0F38:D2` / `D3` | `c4 e2 71 d2/d3 c2` | `c4 e2 75 d2/d3 c2` |
| INT16 | `vpdpwuud` / `vpdpwuuds` | `NP.0F38:D2` / `D3` | `c4 e2 70 d2/d3 c2` | `c4 e2 74 d2/d3 c2` |

同一助记符的 `[rbx]` 源操作数只把 ModRM 从 `c2` 变为 `03`，VEX
三字节与 opcode 不变。`{vex} vpdpbusd` 的 `c4 e2 71 50 c2` 与
ADR-0143 §1 的基线一致。

CPUID 依据：AVX-VNNI = `CPUID.(EAX=7,ECX=1):EAX[4]`，AVX-VNNI-INT8
= `CPUID.(EAX=7,ECX=1):EDX[4]`，AVX-VNNI-INT16 =
`CPUID.(EAX=7,ECX=1):EDX[10]`；它们与 AVX-512 VNNI 的
`CPUID.(EAX=7,ECX=0):ECX[11]` 相互独立。Ice Lake 只有后者，不能
用 `avx512vnni` 放行 VEX 形式。NASM 3.02 的 `cpu` 指令不直接接受
`AVXVNNI` 等手册特性标记，因此这里的键是 tatum 门控名，不追求
与 NASM `cpu` 名字一一对应（同 ADR-0139 的 `avx10vnniint*`）。

本批继续沿用 ADR-0143 的边界：不实现 `{evex}`、`LATEVEX`、
`NOEVEX`；不改编码器/反汇编器源码，不新增诊断码。

## 2. 决策

### D1 新增三个 VEX 能力键，并补四个型号预设

`tools/cpus.dat` 的 `[isa]` **末尾追加**：

```
avxvnni       AVX-VNNI        avx    ortho  32
avxvnniint8   AVX-VNNI-INT8   avx    ortho  32
avxvnniint16  AVX-VNNI-INT16  avx    ortho  32
```

- 父级取 `avx`：手册对 INT8/INT16 明列 `AVX`，基础 VNNI 也只在
  xmm/ymm 上以 VEX 编码；不额外隐含 AVX2 或 AVX-512。
- 与 ADR-0139 的 `avx10vnniint8`/`avx10vnniint16` 并存：后者管
  EVEX + AVX10.2，本批三键管 VEX；同一助记符的两种路径靠
  `{vex}` 选择，不靠改键语义。
- `alderlake`、`raptorlake`、`sapphirerapids`、`zen4` 四个已有
  型号预设的 `isa` 列表追加 `avxvnni`（硬件公开特性一致）。
  不为 INT8/INT16 改型号预设：本表没有已核实的 Sierra Forest /
  Granite Rapids 条目，显式写 `cpu avxvnniint8` 等开启即可。
- `[isa]` 78 → **81**，CPU 条目数仍 **62**；`src/lang_cpu_tables.h`
  由 `tools/gen_cpu_tables.py` 重新生成，不手改。

### D2 数据行 16 行（不是 32 行）

手册的 32 个形态按 xmm/ymm 分列；tatum 的 `vx` 类型词已表达
「同一形式内所有 vx 等宽，寄存器宽度由 VEX.L 决定」，所以每个
助记符只需一行。`tools/insns.dat` 在**每个助记符既有 EVEX 行之后**
追加一行，操作数统一写 `vx,vx,vx/mvx`：

| 助记符 | 描述符 | 键 |
| --- | --- | --- |
| `vpdpbusd` | `VEX.NDS.66.0F38:50/r` | `avxvnni` |
| `vpdpbusds` | `VEX.NDS.66.0F38:51/r` | `avxvnni` |
| `vpdpwssd` | `VEX.NDS.66.0F38:52/r` | `avxvnni` |
| `vpdpwssds` | `VEX.NDS.66.0F38:53/r` | `avxvnni` |
| `vpdpbssd` | `VEX.NDS.F2.0F38:50/r` | `avxvnniint8` |
| `vpdpbssds` | `VEX.NDS.F2.0F38:51/r` | `avxvnniint8` |
| `vpdpbsud` | `VEX.NDS.F3.0F38:50/r` | `avxvnniint8` |
| `vpdpbsuds` | `VEX.NDS.F3.0F38:51/r` | `avxvnniint8` |
| `vpdpbuud` | `VEX.NDS.NP.0F38:50/r` | `avxvnniint8` |
| `vpdpbuuds` | `VEX.NDS.NP.0F38:51/r` | `avxvnniint8` |
| `vpdpwsud` | `VEX.NDS.F3.0F38:D2/r` | `avxvnniint16` |
| `vpdpwsuds` | `VEX.NDS.F3.0F38:D3/r` | `avxvnniint16` |
| `vpdpwusd` | `VEX.NDS.66.0F38:D2/r` | `avxvnniint16` |
| `vpdpwusds` | `VEX.NDS.66.0F38:D3/r` | `avxvnniint16` |
| `vpdpwuud` | `VEX.NDS.NP.0F38:D2/r` | `avxvnniint16` |
| `vpdpwuuds` | `VEX.NDS.NP.0F38:D3/r` | `avxvnniint16` |

- **行序是硬约束**：EVEX 行保持在前。默认方言 / `cpu all` 下
  `vpdpbusd xmm0, xmm1, xmm2` 必须继续命中 EVEX，既有矩阵条目
  `avx512-vpdpbusd-x`、`tc196-vpdpbssd-128` 等字节不得变化；
  `{vex}` 由 ADR-0143 的过滤跳过 EVEX，仍能取到后置的 VEX 行。
  VEX 行的操作数词是 `vx`，EVEX 行是 `vzx`，签名不同，不触发
  生成器的「EVEX 必须跟在非 EVEX 之后」同签名校验。
- 16 行仍各自紧贴同助记符的既有行，满足生成器
  `forms of 'x' must be consecutive`；不重排任何既有形式。
- 不新增类型词、广播标记、立即数后缀或诊断码；编码器、解码器
  源码零改动，反汇编因唯一数据源自动获得 VEX 解码。

### D3 访存分类不变

`tools/xref_access.dat` 已有这 16 个助记符的 `- - r`（两个向量源
只读，第三操作数可寄存器或内存且只读），VEX 行沿用同一分类，
**不追加行**。若生成器因缺分类拒绝，先核对是否写错助记符，
不要新增重复键。

### D4 验证判据

- **红→绿**：先加失败用例并记录红灯，再加数据行。红阶段预期
  `test_lang_asm`、`test_lang_disasm` 与 `tc201-*` 矩阵条目失败；
  绿阶段全过。
- `nasm_syntax_matrix`：新增 32 条 `tc201-*`（16 助记符 ×
  xmm/ymm，全部 `{vex} ...` 期望 `same`），另加 4 条**不带**
  `{vex}` 的 EVEX 守卫（覆盖基础/INT8/INT16 各一族）；矩阵
  总数 851 → 883。
- `test_lang_asm`：16 行各至少覆盖 xmm/ymm 寄存器与内存源，
  断言 NASM 实测字节；负例覆盖 `cpu avx512vnni` / `cpu
  avx10vnniint8` 下 `{vex}` 不可编、`cpu avxvnni` 编不了 INT8/
  INT16、zmm 与 `{k}` 不能走 VEX。默认不带 `{vex}` 的既有字节
  必须逐字节不变。
- `test_lang_disasm`：16 个 VEX DecCase（xmm/ymm 各一代表）+
  整段往返；EVEX 既有解码路径不变。
- 审计脚本重生成 `--check`：本批补的是三向量操作数，超出当前
  `TEMPLATES` 覆盖范围，故候选仍 138、未定仍 599；不把审计计数
  当作本批验收判据，逐字节验收由矩阵和单测承担。
- `check_insn_tables.py`、`check_doc_cpu_names.py`、
  `gen_diag_codes.py --check`、文档门禁、Debug/Release 全量
  CTest，构建 0 warning / 0 error。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 把 VEX 行放到 EVEX 行之前，靠首匹配拿 VEX | 改变默认字节（NASM 默认是 EVEX），ADR-0143 §3 已否决 |
| 复用 `avx512vnni` / `avx10vnniint*` 放行 VEX | CPUID 位独立；Ice Lake 有 AVX-512 VNNI 而无 AVX-VNNI，会放行不存在的能力 |
| 每个助记符写 `xmm,xmm,xmm/m128` 与 `ymm,ymm,ymm/m256` 两行 | `vx` 已按 VEX.L 表达等宽，双写只是重复数据，徒增类型词与维护面 |
| 在编码器里普遍「有 EVEX 就优先 EVEX」 | 影响所有 VEX/EVEX 共存族（如 `vmpsadbw`），超出本批范围 |
| 为 INT8/INT16 也改 CPU 型号预设 | 表中无已核实型号；显式 `cpu avxvnniint8/16` 足够，避免凭推断改硬件语义 |
| 新开 VEX 专用诊断码 | `AS259` 已覆盖 `{vex}` 无 VEX 形式/位置非法，无需第二套文案 |

## 4. 后果

**正面**

- 覆盖 NASM 手册 F.1.79～F.1.81 全部 16 个 VEX 助记符；审计因
  模板集缺三向量操作数而计数不变，已在本 ADR 登记为口径边界。
- 默认字节、既有矩阵、既有反汇编输出零变化；只新增显式
  `{vex}`（或 `cpu avxvnni*`）路径。
- 与 ADR-0143 的机制完全解耦：本批只加数据和键，不改源码。

**负面**

- `[isa]` 增 3 键、4 个 CPU 预设改特性列表，需要同步
  `lang_cpu_tables.h` 与 `check_doc_cpu_names.py` 登记。
- 行序（EVEX 先、VEX 后）是隐性契约，后续维护者若按其他族
  「VEX 先」的直觉重排会改坏默认字节；已写入 ADR 与语法文档。
- `{vex}` 只在 NASM 方言可用；默认方言用户仍无法主动选 VEX。

## 5. 复审触发条件

- NASM 新版本改变这些助记符的默认编码（VEX ↔ EVEX）；
- 出现需要广播、掩码或 `{sae}` 的 VEX 变体；
- `vx` 类型词不再按 VEX.L 区分 128/256 位；
- 审计模板扩展后这 16 个助记符出现新的候选形态。

## 6. 依据

- NASM 3.02 手册附录 F.1.79～F.1.81（助记符、形态、特性标记）
  与 §8.11（`{vex}`）；`temp/nasmdoc.txt` 为本地提取文本。
- 本文 §1 的 NASM 3.02 `-f bin` 逐字节实测（`bits 64`，
  `{vex} <mn> xmm0/ymm0, xmm1/ymm1, xmm2/ymm2|[rbx]`）；
  `iced-x86` 不作判据（ADR-0054）。
- CPUID 位取 Intel SDM Table 3-17（经 Felix Cloutier `cpuid`
  交叉验证），与 ADR-0139 §1 的 INT8/INT16 位一致。
- `tools/gen_insn_tables.py`：`VEX.*` → `.kind = 0`，
  `EVEX.*` → `.kind = 6`，签名与行序约束见 `sig_line` 校验。
- `docs/01-charter.md` §5 INV-02 / INV-04 / INV-06。
