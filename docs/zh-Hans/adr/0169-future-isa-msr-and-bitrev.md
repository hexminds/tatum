---
title: P20 第四十六批：URDMSR/UWRMSR 与 AVX512BMM VBITREV
adr_id: ADR-0169
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0169 P20 第四十六批：URDMSR/UWRMSR 与 AVX512BMM VBITREV

- **状态**：Accepted（2026-12-01T23:43:11+08:00 用户经选项卡片确认「按方案开工」；
  2026-12-01T23:41:02+08:00 用户选定「未来 ISA 三条」方向，
  放弃 APX push2 族——后者需 REX2 + EGPR 词法 + EVEX map4/12，
  属 L2/L3 多 ADR 改造；2026-12-02T00:01:24+08:00 实施完成，全量验证通过）
- **日期**：2026-12-01
- **影响范围**：`tools/cpus.dat`、`tools/insns.dat`、`tools/xref_access.dat`、
  两张生成表、`tests/unit/test_lang_{asm,disasm}.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、`.ai/sessions/`
- **相关**：ADR-0115（覆盖审计）、ADR-0054（取证层级）、ADR-0002（行序语义）、
  ADR-0003（生成物）、ADR-0074（NASM 方言）、ADR-0065（xref 访存分类）

## 1. 背景与问题

P20 审计剩余 23 条候选里三条是未来 ISA 指令，NASM 3.02 接受而本仓全部报
`AS121`（`temp/probe-apx/f*.asm`、`g*.asm`、`h*.asm`）。
它们与刚放弃的 APX push2 族不同：三条都落在**现有编码种类**内（`SSE` 0F38 与 `EVEX` map5/map6），
可按既有数据行补码流程一批收口，不触及编码器、词法层与反汇编器源码。

| 候选 | NASM 3.02 字节（`bits 64`） | 本批决策 |
| --- | --- | --- |
| `urdmsr rax, rbx` | `f2 0f 38 f8 d8` | D1：`SSE.F2.NP.0F38:F8/s`，`r64,r64` |
| `uwrmsr rax, rbx` | `f3 0f 38 f8 c3` | D2：`SSE.F3.NP.0F38:F8/r`，`r64,r64` |
| `vbitrev xmm0, xmm1` | `62 f6 7c 08 81 c1` | D3：`EVEX.NP.M6:81/r.TFV`，`vzx,vzx/mvzx` |

审计模板只覆盖这三条的 `rax,rbx` / `xmm0,xmm1` 形态；
补完预期候选 23→**20**、两侧成功 1255→**1258**、未定 599 不变（以实测为准）。

## 2. 上游依据与实测字节

NASM 3.02 `-f bin`（2026-12-01 实测）：

- `urdmsr rax, rbx` = `f2 0f 38 f8 d8`；
  `urdmsr rbx, rax` = `f2 0f 38 f8 c3`。ModRM `d8` = `11 011 000`：
  `reg=rbx(3)`、`rm=rax(0)`——**首操作数在 rm**，故 `/s`（存储方向）。
  手册附录 F 把 `URDMSR reg64,reg64` 同时登记在 `NOAPX` 与 `LONG,PROT,APX,X86_64` 两行，
  但前缀与字节相同（不随 `{rex2}`/ EVEX 变），本仓不做 APX 变体，只补一行。
- `uwrmsr rax, rbx` = `f3 0f 38 f8 c3`；
  `uwrmsr rbx, rax` = `f3 0f 38 f8 d8`。ModRM `c3` = `11 000 011`：
  `reg=rax(0)`、`rm=rbx(3)`——**首操作数在 reg**，故 `/r`。
  两条只差 `F2`/`F3` 强制前缀，与 `enqcmd`/`enqcmds`（F2/F3 同操作码）的既有处理同构。
- `vbitrev xmm0, xmm1` = `62 f6 7c 08 81 c1`（P0=`f6` → map6；
  P1=`7c` → W0/NP/vvvv 保留；P2=`08` → LL=0、无 z）；`ymm` 的 P2=`28`、
  `zmm` 的 P2=`48`，一条 `vzx` 形式覆盖三档（与 `vaddph` 等 `TFV` 同口径）。
  掩码：`xmm0{k1},xmm1` P2=`09`、`xmm0{k1}{z},xmm1` P2=`89`，
  `EVEX` 默认允许 `aaa`，不加 `NM`。disp8 元组实测 `[rax+128]`：xmm `40 08`、
  ymm `40 04`、zmm `40 02`，即 `128/16`、`128/32`、
  `128/64`——正是 `TFV`（16<<LL），无需 T2/T4/T8 分列。手册 F.1.115 标 `AVX512BMM`。
- 负例：`urdmsr rax,[rbx]`、`uwrmsr rax,[rbx]`、
  `urdmsr eax,ebx`、`vbitrev xmm0,1` 均被 NASM 拒绝；本批不扩大范围。
- 取证层级（ADR-0054）：NASM 3.02 逐字节实测 > NASM 手册附录 F 与 F.1.115；
  本批没有硬件实测，字节契约以 NASM 为准（与历次补码批一致）。

## 3. 设计方案

**D1 — `urdmsr` 一行，`/s` 方向。** `urdmsr r64,r64 SSE.F2.NP.0F38:F8/s`，
挂现有 `x86-64` 键（与 `syscall`/`swapgs` 同口径：长模式基线，不新增能力键）。
`r64` 在 `MEM_TYPES` 与 `REG_TYPES` 中都有，生成器校验通过；
`/s` 使首操作数落 ModRM.rm、次操作数落 ModRM.reg，与实测 `d8`/`c3` 一致。
**固定首操作数为纯寄存器**（写 `r64,r64`，不写 `r64/m64,r64`）：本仓词法与形式校验允许，
NASM 本身也拒内存形式，行序上不与 `enqcmd` 的 `A16/A32/A64` 寻址形式冲突。

**D2 — `uwrmsr` 一行，`/r` 方向。
** `uwrmsr r64,r64 SSE.F3.NP.0F38:F8/r`，同挂 `x86-64`。
首操作数落 ModRM.reg、次操作数落 ModRM.rm，与实测相反方向吻合。
手册里的 `UWRMSR imm32,reg64`（实测 `uwrmsr 1,rax` = `c4 e7 7a f8 c0 01 00 00 00`，
VEX 编码）**不在本批范围**：本仓形式模型把立即数固定在最后一个操作数，
无法表达 imm 在前；审计模板也未覆盖该形态。`urdmsr reg64,imm32` 同理留白。

**D3 — `vbitrev` 一行，`vzx` + `TFV`。
** `vbitrev vzx,vzx/mvzxEVEX.NP.M6:81/r.TFV`，
新增 `avx512bmm` 能力键（`AVX-512BMM`，双父级 `avx512f,avx512vl`，
class `ortho`、min_bits 64；`vzx` 三档含 xmm/ymm，
单挂 `avx512f` 会在 `cpu avx512bmm` 下报需 AVX-512VL），
追加到 `tools/cpus.dat` `[isa]` **末尾**（位序即声明顺序，不能插入中间）。
不挂任何现有 CPU 型号——现有型号均未实装 AVX512BMM，用户需显式 `cpu avx512bmm`；
这与 `amx-complex`/`amx-fp16` 等「有键无型号」的既有处理一致。反汇编侧因唯一源自动获得解码（`src/lang_disasm.c` 零改动）。

**D4 — 访存分类与生成物。** `insns.dat` 只新增三行，
`xref_access.dat` 为 `vbitrev` 加一行 `w r`（源寄存器读 + 目的寄存器写）；
`urdmsr`/`uwrmsr` 是纯寄存器形式，查 `xref_access.dat` 惯例是否需要显式
`- - r`——**若生成器拒绝缺访存分类则补，否则不补**（以生成/校验结果为准）。
重新生成 `src/lang_insn_tables.h` 与 CPU 表，跑 `check_insn_tables.py`；
实测形式 3520→**3523**、助记符 1704→**1707**、能力键 101→**102**（`[isa]` 102），
`insns.dat` 4287→**4292** 行。生成物由脚本产出，不手改。

**D5 — 不变项。** 编码器、反汇编器、词法层、诊断码表、CLI 契约零改动；
既有 Golden 不变（三条均为新增助记符，不改行序邻近的既有形式）。行序落点：
`urdmsr`/`uwrmsr` 放进 `insns.dat` 的 SSE 0F38 段、
`vbitrev` 放进 AVX-512 map6 段，同助记符无需相邻（三条各只有一个助记符）。

## 4. 被否决的方案与理由

- **补 APX push2 族**：需新增 REX2 前缀、EGPR R16–R31 词法、
  EVEX map4/12 三种新编码能力，属 L2/L3 多 ADR 改造，
  与「三条纯数据行」不同量级；用户 2026-12-01 选项卡片明确改做本方向。
- **补 `UWRMSR imm32,reg64` / `URDMSR reg64,imm32`**：
  imm 在前的方向本仓形式模型无法表达，需改编码器；审计模板未覆盖，收益低。
- **给 `vbitrev` 挂现有 CPU 型号**：现有型号均未实装 AVX512BMM，
  挂上等于谎报能力（违反 INV-01）；按既有「有键无型号」处理，由用户显式开启。
- **把三条合并进既有 ADR**：本批新增能力键与生成物契约变更，
  需独立 ADR 留档（ADR-0145/0168 先例）。

## 5. 验证方式

- **红阶段**：先加测试（矩阵 `tc229-*`、单测正负例），
  确认三条仍报 `AS121`；反汇编侧确认三字节序列退 `db`。
- **绿阶段期望值**（均来自 NASM 3.02 实测，见 §2）：
  - `urdmsr rax,rbx` = `f2 0f 38 f8 d8`、`urdmsr rbx,rax` = `f2 0f 38 f8 c3`
  - `uwrmsr rax,rbx` = `f3 0f 38 f8 c3`、`uwrmsr rbx,rax` = `f3 0f 38 f8 d8`
  - `vbitrev xmm0,xmm1` = `62 f6 7c 08 81 c1`、`ymm` = `62 f6 7c 28 81 c1`、
    `zmm` = `62 f6 7c 48 81 c1`、掩码 `{k1}{z}` = `62 f6 7c 89 81 c1`、
    `[rax+128]` 三档 = `62 f6 7c {08,28,48} 81 40 {08,04,02}`
  - 负例：`urdmsr rax,[rbx]`、`uwrmsr rax,[rbx]`、`vbitrev xmm0,1`、
    `vbitrev xmm0,1,2`、无 `cpu avx512bmm` 时的 `vbitrev`（报能力不足）
- **反汇编往返**：三条的字节序列解码回源文本，再汇编逐字节相等。
- **全量**：`gen_insn_tables.py` + `gen_cpu_tables.py` + 两个 `--check`；
  对拍矩阵全量无新增不符；审计重生成 + `--check` 一致；
  Debug/Release 各 284/284、0 warning；文档门禁全绿。
