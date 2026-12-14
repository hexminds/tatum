---
title: P20 第三十七批：Intel Key Locker（kl/aeskle/widekl）
adr_id: ADR-0158
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0158 P20 第三十七批：Intel Key Locker（kl/aeskle/widekl）

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（11 行）、`tools/cpus.dat`（3 个 `[isa]` 键与 3 个型号行）、`tools/gen_insn_tables.py`（类型词 `m384`）、`tools/xref_access.dat`（8 行）、`src/lang_insn_tables.h` 与 `src/lang_cpu_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）、`.ai/sessions/`
- **相关**：ADR-0001（数据驱动）、ADR-0002（行序首匹配）、ADR-0044（能力键按 CPUID 位）、ADR-0065 D3（访存分类）、ADR-0144（VEX 数据批次的取证口径）、ADR-0157（上一批，本批起点）

## 1. 背景与问题

`docs/comparison/nasm-insn-coverage-audit-2026-11.md`
的候选缺口里有 11 条 Key Locker 助记符，NASM 3.02 全部接受、tatum 全部报 `AS121`：

```
encodekey128 encodekey256 loadiwkey
aesenc128kl aesdec128kl aesenc256kl aesdec256kl
aesencwide128kl aesdecwide128kl aesencwide256kl aesdecwide256kl
```

本批要补的是三件事：

1. **类型词缺 `m384`**：`aesenc/dec*k l` 的句柄是 384 位（48 字节）内存块，
   `aes*wide*k l` 也是；现有词汇表最大到 `m512`（ADR-0156 前的 `movdir64b` 等）但没有 384 位一档。
2. **能力键缺三项**：SDM 分别用 `KL`（CPUID.07H:ECX[23]）、
   `AESKLE`（CPUID.19H:EBX[0]）、`WIDE_KL`（CPUID.19H:EBX[2]）门控不同子集。
3. **形式模型差异**：`encodekey*` 只收两个 `r32`；`loadiwkey` 只收两个 `xmm`；
   `aesenc/dec*k l` 是 `xmm, m384/m512`；带 `wide` 的四个形式**只有内存操作数**，
   `ModRM.reg` 是操作码扩展 `/0`～`/3`，没有显式向量操作数（隐式 `XMM0-7`）。

## 2. 上游依据与实测字节

**SDM 的 CPUID 与模式**（Felix Cloutier 镜像，2023-12 版，与 SDM Vol.2A 同文）：

| 助记符 | 形式 | 64/32 位模式 | CPUID 列 | `#UD` 另查 |
| --- | --- | --- | --- | --- |
| `ENCODEKEY128/256` | `r32, r32` | V/V | AESKLE | KL、CR4.KL |
| `LOADIWKEY` | `xmm1, xmm2` | V/V | KL | CR4.KL |
| `AESENC/DEC128KL` | `xmm, m384` | V/V | AESKLE | KL、CR4.KL |
| `AESENC/DEC256KL` | `xmm, m512` | V/V | AESKLE | KL、CR4.KL |
| `AESENC/DECWIDE128KL` | `m384` | V/V | AESKLE、WIDE_KL | KL、CR4.KL |

`CR4.KL` 是操作系统开关，属运行时状态，`cpu` 型号无法表达；
`AESKLE` 与 `WIDE_KL` 是 CPUID 硬件位，可以建模。

**NASM 3.02 实测**（`-f bin`；`F3 0F 38` 三字节映射，`pp=F3`）：

| 源码 | 字节 |
| --- | --- |
| `bits 64` / `encodekey128 eax, ebx` | `F3 0F 38 FA C3` |
| `bits 64` / `encodekey128 r8d, r9d` | `F3 45 0F 38 FA C1` |
| `bits 64` / `encodekey256 eax, ebx` | `F3 0F 38 FB C3` |
| `bits 64` / `loadiwkey xmm1, xmm2` | `F3 0F 38 DC CA` |
| `bits 64` / `loadiwkey xmm8, xmm9` | `F3 45 0F 38 DC C1` |
| `bits 64` / `aesenc128kl xmm0, [rax]` | `F3 0F 38 DC 00` |
| `bits 64` / `aesenc128kl xmm8, [rax]` | `F3 44 0F 38 DC 00` |
| `bits 64` / `aesenc128kl xmm0, [r8+16]` | `F3 41 0F 38 DC 40 10` |
| `bits 64` / `aesdec128kl xmm0, [rax]` | `F3 0F 38 DD 00` |
| `bits 64` / `aesenc256kl xmm0, [rax]` | `F3 0F 38 DE 00` |
| `bits 64` / `aesdec256kl xmm0, [rax]` | `F3 0F 38 DF 00` |
| `bits 64` / `aesencwide128kl [rax]` | `F3 0F 38 D8 00` |
| `bits 64` / `aesdecwide128kl [rax]` | `F3 0F 38 D8 08` |
| `bits 64` / `aesencwide256kl [rax]` | `F3 0F 38 D8 10` |
| `bits 64` / `aesdecwide256kl [rax]` | `F3 0F 38 D8 18` |
| `bits 32` / `aesencwide128kl [eax+ebx*4]` | `F3 0F 38 D8 04 98` |
| `bits 16` / `encodekey128 eax, ebx` | `F3 0F 38 FA C3` |
| `bits 16` / `aesencwide128kl [bx+si]` | `F3 0F 38 D8 00` |

判读要点：`FA`/`FB` 是 `encodekey128/256`；`DC`～`DF` 是
`aesenc/dec 128/256kl`（`DC` 与 `loadiwkey` 共用，靠 `mod` 区分寄存器/内存）；
`D8` 的 `ModRM.reg` 是 `wide` 四条的扩展号 `0`～`3`。三种模式对 32 位寄存器都不发 `0x66`。

**第三方复核**：iced-x86 1.22 把上述 11 组代表字节解为 11 个不同的 `Code`（4283～4293），
长度 3～6，`AES*128KL` 的内存尺寸为 384、
`AES*256KL` 为 512；`loadiwkey` 的两个操作数均为 XMM 寄存器。

**NASM 的两处口径不可照搬**（见 BUG-044）：

- 显式宽度前缀**不校验**：`aesenc128kl xmm0, oword [rax]`、
  `dword [rax]` 与 `aesencwide128kl oword [rax]` 都被接受，
  字节不变。本实现按类型词判宽度，显式宽度不符一律报 `AS235`（与 `m512` 的既有口径一致）。
- `cpu` 门控不在正确层级：`cpu nehalem` 拒绝，
  `cpu ivybridge` 反而接受；`cpu tigerlake`/`alderlake`
  等型号名 NASM 3.02 不认识。能力仍按 SDM 自定，不跟随 NASM。

**负例实测**：`encodekey128 rax, rbx`、`encodekey128 eax, [rax]`、
`loadiwkey xmm1, [rax]`、`aesenc128kl xmm0, xmm1`、`aesencwide128kl xmm0, [rax]` 均被 NASM 拒绝；
`bits 32` 下 `aesenc128kl xmm8, [eax]` 被拒绝（32 位模式无 `XMM8+`）。

## 3. 决策

**D1 新增三个能力键，按 CPUID 位分层**（`tools/cpus.dat` 的 `[isa]`，追加在末尾）：

```text
kl        KeyLocker    -        ortho  32
aeskle    AESKLE      kl       ortho  32
widekl    WIDE_KL     aeskle   ortho  32
```

- `kl`：CPUID.07H:ECX[23]，`LOADIWKEY` 与 `ENCODEKEY*`/`AES*KL` 的 `#UD` 共同前提。
- `aeskle`：CPUID.19H:EBX[0]，`ENCODEKEY*` 与 `AESENC/DEC*KL` 的 CPUID 列要求。
- `widekl`：CPUID.19H:EBX[2]，四个 `*WIDE*` 形式额外要求。
- 型号行只挂**证据明确**的三个：`tigerlake`（SDE 8.59.0 明确加入 Key Locker 仿真）、
  `alderlake` 与 `raptorlake`（Intel 数据表「Supported Technologies
  / KeyLocker Technology」）。三者都追加 `kl,aeskle,widekl`。
- **不挂 `sapphirerapids`**：
  未取得 4 代 Xeon 数据表对 `WIDE_KL` 的逐项证据；留作复审触发项（§6），不按代号推断。
- `CR4.KL` 是 OS 开关，不建模；这与现有 SSE/AVX 不建模 `CR4.OSFXSR` 的口径一致。

**D2 新增类型词 `m384`**（`tools/gen_insn_tables.py` 的 `TYPE_WORDS` 末尾）：

```text
("INSN_OP_M384", "384 位内存块（宽度前缀可省略）",
 K_VPATH, F_MEM_ONLY | F_NOSHARE, -1, 0, 48, E_MEM, E_VEC_ANY, H_DWQ)
```

- `mem_w=48`：匹配期允许裸内存，显式宽度不等于 48 报 `AS235`；
- `F_MEM_ONLY`：寄存器形式不命中（`AES*KL` 的源必须访存）；
- `F_NOSHARE`：不参与目的宽度推导（`xmm` 目的与 48 字节源不共享宽度）。

**D3 数据 11 行**（`tools/insns.dat`，放在 AES-NI 组之后，同助记符各一行）：

```text
encodekey128      r32,r32   SSE.F3.0F38:FA/r    kl+aeskle
encodekey256      r32,r32   SSE.F3.0F38:FB/r    kl+aeskle
loadiwkey         xmm,xmm   SSE.F3.0F38:DC/r    kl
aesenc128kl       xmm,m384  SSE.F3.0F38:DC/r    kl+aeskle
aesdec128kl       xmm,m384  SSE.F3.0F38:DD/r    kl+aeskle
aesenc256kl       xmm,m512  SSE.F3.0F38:DE/r    kl+aeskle
aesdec256kl       xmm,m512  SSE.F3.0F38:DF/r    kl+aeskle
aesencwide128kl   m384      SSE.F3.0F38:D8/0    kl+aeskle+widekl
aesdecwide128kl   m384      SSE.F3.0F38:D8/1    kl+aeskle+widekl
aesencwide256kl   m512      SSE.F3.0F38:D8/2    kl+aeskle+widekl
aesdecwide256kl   m512      SSE.F3.0F38:D8/3    kl+aeskle+widekl
```

- `SSE` 规格的 `/r` 已是「`reg=op0`、`rm=op1`」；
  `/N` 已是「`ModRM.reg=N`」，编码器与生成器都不需要新分支。
- `DC` 的两行靠操作数种类区分：`loadiwkey` 的 `rm` 是 `xmm`（`mod=3`），
  `aesenc128kl` 的 `rm` 是 `m384`（`mod!=3`）。助记符不同，表查也先按名分组。
- 助记符名与 NASM 一致；不加别名。

**D4 访存分类 8 行**（`tools/xref_access.dat`）：

```text
aesenc128kl  -  r
aesdec128kl  -  r
aesenc256kl  -  r
aesdec256kl  -  r
aesencwide128kl  r
aesdecwide128kl  r
aesencwide256kl  r
aesdecwide256kl  r
```

`encodekey128/256` 与 `loadiwkey` 无内存操作数，按既有规则不登记。

**D5 反汇编与文档**：

- `src/lang_disasm.c` **零改动**：`SSE` 分支的 `render_kind1` 已按 `/r`、
  `/N` 分派，`form_rm_ok` 用类型词判寄存器/内存；
  `m384` 的 `mem_w=48` 在 `render_reg_or_mem` 里落不到任何宽度关键字，
  输出裸 `[mem]`，与 NASM 一致。`DC` 的寄存器/内存二义由候选循环逐个校验 `form_rm_ok` 消解。
- `insns.dat` 头部类型词表与 `docs/design-insn-tables.md`
  同步登记 `m384`、三个能力键与本批取证结论。
- 不新增诊断码、不改寄存器类、不改 CLI、不改既有数据行。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 只加 `kl` 与 `widekl` 两个键，把 `AESKLE` 并入 `kl` | SDM 明确把 `AESKLE` 列为独立 CPUID 位并参与 `#UD`；`LOADIWKEY` 只查 `KL`，`ENCODEKEY`/`AES*KL` 查 `AESKLE`，合并会让能力描述与规范不一致（INV-01） |
| 只加 `kl` 一个键 + 代码里特判 `wide` | 违反 INV-03；`wide` 的额外能力要求应在数据行表达，而不是在 C 里按助记符分支 |
| 复用 `m` 或 `m512` 表示 384 位句柄 | `m` 不校验宽度，会把 `oword [rax]` 之类的错误宽度放进来；`m512` 的 64 字节口径会把 48 字节说成 64 字节，诊断与反汇编都会错 |
| 给 `wide` 形式虚构一个显式 `xmm0` 操作数 | 编码里没有该字段（隐式 `XMM0-7`），虚构操作数会改变语法与往返文本 |
| 新开编码种类 | 全部落在既有 `SSE`（`F3 0F 38` 传统映射）内，新增 kind 只会重复前缀/ModRM 逻辑 |
| 照 NASM 接受显式宽度前缀 | NASM 对这批行完全不校验宽度；本项目的 `m512` 已确立「显式宽度必须相符」的严格口径，不能倒退 |
| 按 NASM 的 `cpu` 结果挂型号 | NASM 在 `cpu ivybridge` 下也接受 Key Locker，且不认识 `tigerlake` 等型号名，不能作为型号归属依据 |
| 把 `sapphirerapids` 一并挂上 | 目前只有产品页与代号，没有数据表逐项证据；按 AGENTS「不猜」原则留待复审 |
| 本批顺带做 AMX | 需要 `tmm` 寄存器类与 base+stride 特殊寻址，风险与改动面完全不同，应独立立卡 |

## 5. 验证与风险

- **红阶段**：`test_lang_asm` 的 18 条正例当前全报 `AS121`；
  `test_lang_disasm` 的代表字节当前退化为 `db`；矩阵 `tc216-*` 在 tatum 侧失败。先写用例并留存失败输出。
- **绿阶段**：只加数据（11 行 + 8 行 xref + 3 键 + 型号行）与一个类型词；
  重新生成两个头文件；`python tools/check_insn_tables.py` 通过。
- **字节来源**：NASM 3.02 实测（§2 表）+ iced-x86 1.22 反解（`Code` 4283～4293）。
- **单测正例**：`eax/ebx`、`r8d/r9d`、`xmm/xmm`、`xmm,[rax]`、`xmm8,[rax]`、
  `[r8+16]`、`bits 32` 的 SIB、`bits 16` 的 `[bx+si]`；四个 `wide` 的扩展号各一条。
- **单测负例**：`encodekey128 rax, rbx`、`encodekey128 eax, [rax]`、
  `loadiwkey xmm1, [rax]`、`aesenc128kl xmm0, xmm1`、`aesencwide128kl xmm0, [rax]`、
  `qword` 宽度不符（`AS235`）、`cpu nehalem` 缺键（`requires KeyLocker…`）。
- **反汇编**：15 条 `DecCase`（含 `bits 32`/`bits 16`）与整段往返；
  `DC /3` 解为 `loadiwkey`、`DC /0` 解为 `aesenc128kl`，`D8 /0..3` 解为四个 wide 形式。
- **矩阵**：`tc216-*` 覆盖 11 个助记符与两种模式，全部 `same`。
- **审计**：预期候选缺口 60 → 49、两侧都成功 1218 → 1229、
  未定 599 不变；以重新生成的实测为准，并跑 `--check`。
- **风险**：型号归属只覆盖三个证据明确的 Intel 型号；若用户目标 CPU 是 Sapphire Rapids，
  需先补型号证据再使用（§6）。其余风险低：无 C 代码路径改动。

## 6. 复审触发条件

- 取得 4 代/5 代 Xeon 数据表对 `KeyLocker Technology` 与 `WIDE_KL` 的逐项证据后，
  补 `sapphirerapids` 等型号行。
- 若未来需要表达 `CR4.KL` 或 `CPUID.19H:ECX`（KeySource）
  等运行时状态，另立 ADR，不在本批扩展。
- 若 NASM 修正了这批行的宽度前缀校验或 `cpu` 层级，重新核对 §2 的口径差异。
