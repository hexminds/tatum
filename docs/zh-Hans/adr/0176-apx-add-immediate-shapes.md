---
title: APX 批次三：`add` 的立即数形状（EVEX map4 的 `ibs`/`iz` 尾随立即数）
adr_id: ADR-0176
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0176 APX 批次三：`add` 的立即数形状

- **状态**：Accepted（2026-12-02 起草；同日用户经选项卡片选「确认，
  开工」，授权范围 = 本 ADR D1–D6 与 TC-237 卡的设计方案）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_asm.c`、`src/lang_disasm.c`、生成表、`tests/`、`docs/`
- **相关**：ADR-0175（批次二与 §6 批次划分）、
  ADR-0174（`NFOK`/`SEL`/`{evex}`/`{nf}`）、ADR-0074 D3（可省略操作数）、
  ADR-0025 D2/D3（`ibs`/`iz` 的值域与宽度）、ADR-0031 D2、
  ADR-0054 D8（`strict` 往返）、ADR-0002/0003（行序与生成物）

## 1. 背景与问题

ADR-0175 §6 把 `add` 的立即数形状列为**批次三**：

1. 两操作数 `{evex}` 形式：`add {evex} rax, 1`（`62 f4 fc 08 83 c0 01`）；
2. 三操作数 ND 形式：`add rax, rbx, 1`（`62 f4 fc 18 83 c3 01`）；
3. 8 位走 `80 /0`，16/32/64 位走 `83 /0 ibs` 与 `81 /0 iz`，含 `{nf}` 组合。

它与批次二分开的理由（ADR-0175 D8）是**失败原因不同**：
三操作数只要 `role` 与索引表，立即数形状还要动「尾随立即数」
这条共用路径。取证确认现有机制有三处缺口：

1. **EVEX 尾随立即数只有 imm8**：`ENC_EVEX_RE` 只接 `+ib`/`+ib2`，
   `emit_trailing_imm()` 宽度恒 1。
   `81 /0 iz` 在 16 位操作数上是 2 字节、32/64 位上是 4 字节，现有后缀表达不了。
2. **没有「按值择优」的形式选择**：传统 GPR 的 `83/ibs` 与 `81/iz`
   靠 `insn_imm_selectable()` 的 `imm8_ext_fits()` 选行；
   EVEX 行的 `+ib` 走的是「值域在发射期检查」的分支，同签名的两行会按行序无条件选第一行。
   `add {evex} rax, 0x80` 若落到 `83` 就静默编成 `-128`。
3. **反汇编不会按宽度取立即数字节**：`render_kind6()` 对 `+ib` 恒读 1 字节并按 1 字节渲染，
   `81` 解不回 `add rax, rbx, 0x1234`。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测，
探针 `temp/probe_apx_imm.py`、`temp/probe_apx_imm2.py`（不入库）。
取证层级按 ADR-0054，无硬件实测，字节契约以 NASM 为准。

**两操作数 `{evex}` 立即数**

| 源码 | NASM 3.02 | 说明 |
| --- | --- | --- |
| `add {evex} rax, 1` | `62 f4 fc 08 83 c0 01` | `b=0`，`vvvv` 保留，`reg=/0`，`rm=dest` |
| `add {evex} eax, 1` | `62 f4 7c 08 83 c0 01` | W=0、pp=NP |
| `add {evex} ax, 1` | `62 f4 7d 08 83 c0 01` | pp=66 |
| `add {evex} al, 1` | `62 f4 7c 08 80 c0 01` | 8 位走 `80` |
| `add {evex} rax, 0x7f` | `62 f4 fc 08 83 c0 7f` | 可放进 imm8 → `83` |
| `add {evex} rax, 0x80` | `62 f4 fc 08 81 c0 80 00 00 00` | 放不进 → `81` |
| `add {evex} rax, -1` | `62 f4 fc 08 83 c0 ff` | 符号扩展可还原 → `83` |
| `add {evex} ax, 0xff` | `62 f4 7d 08 81 c0 ff 00` | `0xff` 不当 `-1`，走 `81` |
| `add {evex} ax, 0x1234` | `62 f4 7d 08 81 c0 34 12` | imm16 |
| `add {nf} rax, 1` | `62 f4 fc 0c 83 c0 01` | `{nf}` 隐含 `{evex}`，只改 `aaa` bit2 |
| `add {nf} rax, 0x1234` | `62 f4 fc 0c 81 c0 34 12` | NF 与 `iz` 正交 |
| `add {evex} [rax], 1` | `62 f4 7d 08 83 00 01` | **NASM 缺省 word**（`66`） |
| `add {evex} qword [rax], 1` | `62 f4 fc 08 83 00 01` | 显式宽度按 qword |

**三操作数立即数**

| 源码 | NASM 3.02 | 位置分配 |
| --- | --- | --- |
| `add rax, rbx, 1` | `62 f4 fc 18 83 c3 01` | `vvvv=op0`、`reg=/0`、`rm=op1`、`b=1` |
| `add eax, ebx, 1` | `62 f4 7c 18 83 c3 01` | W=0、pp=NP |
| `add ax, bx, 1` | `62 f4 7d 18 83 c3 01` | pp=66 |
| `add al, bl, 1` | `62 f4 7c 18 80 c3 01` | 8 位走 `80` |
| `add rax, rbx, 0x12345678` | `62 f4 fc 18 81 c3 78 56 34 12` | `81 /0 iz` |
| `add ax, bx, 0x1234` | `62 f4 7d 18 81 c3 34 12` | imm16 |
| `add al, bl, 0x12` | `62 f4 7c 18 80 c3 12` | 8 位固定 imm8 |
| `add rax, [rbx], 1` | `62 f4 fc 18 83 03 01` | `rm` 为内存 |
| `add rax, [rbx+8], 1` | `62 f4 fc 18 83 43 08 01` | disp8 不压缩（tuple 缺省） |
| `add {nf} rax, rbx, 1` | `62 f4 fc 1c 83 c3 01` | `aaa` bit2=1 |
| `add [rax], rbx, 1` | — | **NASM 拒绝**（目的恒为寄存器） |

**位分解**（`62 f4 fc 18 83 c3 01`）：`P0=0xf4`（map4）、
`P1=0xfc`（W=1、`vvvv=1111` 取反即 rax）、`P2=0x18`（`b=1`、`V'=1`、
`aaa=0`）、`ModRM=0xc3`（`mod=11`、`reg=000=/0`、`rm=011=rbx`）、
imm8 `01`。两操作数形式只把 `P2` 换成 `0x08`（`b=0`），`vvvv` 保留。

**NASM 的静默截断（tatum 不跟随）**

| 源码 | NASM 3.02 | tatum 既有口径 |
| --- | --- | --- |
| `add ax, bx, 0x10000` | `62 f4 7d 18 83 c3 00`（截成 0） | `AS023` 值域错误 |
| `add al, bl, 0x100` | `62 f4 7c 18 80 c3 00`（截成 0） | `AS023` |
| `add rax, rbx, 0x123456789` | `81 c3 89 67 45 23`（截成低 32 位） | `AS200`/`AS023` |
| `add {evex} rax, 0xFFFFFFFF` | `62 f4 fc 08 83 c0 ff`（当 `-1`） | `AS200`（64 位立即数须符号扩展可还原） |

## 3. 决策

**D1 — 两操作数立即数行：`role=0` + `SEL` + `NFOK` + `NM`，
共 7 行。** `80 /0+ib`（8 位）、`83 /0+ibs` 与 `81 /0+iz`（16/32/64 位）。
`SEL` 是必需的：不带 `{evex}`/`{nf}` 时 `add rax, 1`
必须继续走传统编码 `48 83 c0 01`；`NFOK` 让 `{nf}` 命中；
`NM` 保证不挂掩码。16 位加 `66`、64 位加 `W`。

**D2 — 三操作数立即数行：`role=2`（NDD）+ `NOOPT`，共 7 行。
** 不新增 role：role 2 的索引规则是 `vvvv=op0`、`rm=末位非立即数`、
`reg=第一操作数`；立即数行把第一个 `{offs}` 定为 `/0`（`ext != 0xFF`），
`reg` 就取 `ext`，于是四个位置恰好落在 `vvvv=op0`、`reg=/0`、
`rm=op1`——与实测一致（`62 f4 fc 18 83 c3 01`）。
`NOOPT` 由生成器强制（ADR-0175 D5）：没有它，
NASM 方言的可省略操作数规则会把 `add rax, 1` 补成 `add rax, rax, 1` 并静默发出 APX 字节。

**D3 — EVEX 尾随立即数接纳 `+ibs` 与 `+iz`，按 `imm` 码判语义。
** 生成器在 EVEX 行上把 `+ibs`/`+iz` 记为 `imm = IMM_CODES[...]`、
`ib = 1`；`+ib`/`+ib2` 保持现状（`imm = 0`）。编码侧：

- **选择**（`insn_imm_selectable`）：
  `f->imm == ibs` 时用 `imm8_ext_fits(v, imm_target_width(a, gw))` 判，
  不满足即让位给后面的 `81/iz` 行；`iz` 恒可选。符号引用按现规则在第一趟取 0（两趟长度稳定）。
- **发射**（`emit_trailing_imm`）：`ibs` 写 1 字节，越界报 `AS023`；
  `iz` 按 `gw == 2 ? 2 : 4` 写，值域按 16/32 位判；
  64 位操作数的 imm32 仍要求 `(int32_t)v == v`，否则 `AS200`（与 GPR 路径同口径）。
- `f->ibw` 对这些行保持 1，不新增字段；语义差异由 `f->imm` 承载。

**D4 — 内存目的必须显式宽度（新增 `rN/mN!` 类型词）。
** 两操作数行的目的既可以是寄存器也可以是内存，用 4 个新类型词 `r8/m8!`、
`r16/m16!`、`r32/m32!`、`r64/m64!`（宽度固定 + `F_MEM_REQ`）。
`match_gpr_desc()` 的内存分支补一句：
宽度缺失且类型带 `OPF_MEM_REQ` 时返回 `MATCH_NEED_SIZE`（该标志此前只在向量分支生效）。
于是 `add {evex} [rax], 1` 报 `AS119 operand size required`，
而不是静默按 8/16/32/64 中的某一行编码。三操作数行的宽度由目的寄存器给出，
内存源可以省略宽度（`add rax, [rbx], 1`），与 NASM 一致。

**D5 — 反汇编按 `imm` 码取立即数字节并保留 `strict`。
** `render_kind6()` 的尾随立即数宽度改为：`ibs` → 1；
`iz` → `pp == 66 ? 2 : 4`；其余 → 1。
生成器的 `imm_short_flag()` 从「只认 kind 4」扩到 kind 6（同 kind、
同 `ibs` 值、操作数类型兼容），使 `81` 行里的小值在反汇编时输出 `strict word/dword`，
重编不会择优成 `83`（ADR-0054 D8 的往返约束）。
`strict` 的宽度校验对 kind 6 的 `iz` 用「16 位操作数 2 字节、其余 4 字节」
（`imm_code_width(iz)` 固定 4）：否则 `add ax, bx, strict word 0x7f` 既选不中 `iz`（4）
也选不中 `ibs`（1），反汇编出的文本无法重编。GPR 的 `81/iz`
有同类缺口（`add word [rax], strict word 0x7f` 仍报错），不在本批范围，保持现状并登记。

**D6 — 行序与形状表。** 两操作数 7 行、三操作数 7 行，
必须与 `add` 其余形式相邻且 `83` 在 `81` 之前（invariant INV-04）。形式 3547 → **3561**。

| 行 | 类型词 | 编码 | flags |
| --- | --- | --- | --- |
| 2op 8 | `r8/m8!,imm` | `80/0+ib` | `EVEX.LIG.NFOK.SEL.NM.NP.M4` |
| 2op 16 ibs | `r16/m16!,imm` | `83/0+ibs` | `…66…` |
| 2op 32 ibs | `r32/m32!,imm` | `83/0+ibs` | `…NP…` |
| 2op 64 ibs | `r64/m64!,imm` | `83/0+ibs` | `…W…` |
| 2op 16 iz | `r16/m16!,imm` | `81/0+iz` | `…66…` |
| 2op 32 iz | `r32/m32!,imm` | `81/0+iz` | `…NP…` |
| 2op 64 iz | `r64/m64!,imm` | `81/0+iz` | `…W…` |
| 3op 8 | `gpr8,r8/m8,imm` | `80/0+ib` | `EVEX.LIG.NDD.NFOK.NOOPT.NM.NP.M4` |
| 3op 16 ibs | `gpr16,r16/m16,imm` | `83/0+ibs` | `…66…` |
| 3op 32 ibs | `gpr32,r32/m32,imm` | `83/0+ibs` | `…NP…` |
| 3op 64 ibs | `gpr64,r64/m64,imm` | `83/0+ibs` | `…W…` |
| 3op 16 iz | `gpr16,r16/m16,imm` | `81/0+iz` | `…66…` |
| 3op 32 iz | `gpr32,r32/m32,imm` | `81/0+iz` | `…NP…` |
| 3op 64 iz | `gpr64,r64/m64,imm` | `81/0+iz` | `…W…` |

## 4. 否决方案

- **沿用 `+ib` 并让 `81` 行也写 `+ib`**：
  `iz` 的字节宽度不是 1，反汇编与发射都需要宽度；而且两行同签名时无法按值择优。
- **用 `+iw`/`+id` 拆固定宽度**：`81 /0` 的立即数宽度随**操作数宽度**，
  16 位是 2 字节、32/64 位是 4 字节；
  拆成两组固定宽度会与 `iz` 语义脱节，并在 16 位行多出一个与原形式无法互选的编码。
- **两操作数寄存器/内存各拆一行**：行数从 7 变 14，
  且 8 位行与 `iz` 行的 `ibs` 选择会重复；
  用 `rN/mN!` 一个类型词同时表达「寄存器或内存」与「内存必须显式宽度」更贴近既有 `m32!` 的写法。
- **跟随 NASM 的裸内存 word 缺省**：需要一条「只有 16 位行接住裸内存」
  的不对称规则，与 tatum 的 `AS198`/`AS119` 显式宽度原则相反；
  本仓已有的 `add [rax], 1` 在默认方言报错、
  NASM 方言按 byte，也不一致。按既有原则统一要求显式宽度，作为登记偏离。
- **新增 role 6 承载「立即数三操作数」**：
  role 2 + `/0` 已经给出完全相同的四个位置，新增 role 只增加编码器与反汇编两处索引分支。
- **把 `{nf}` 两操作数行拆出单独一套**：
  `{nf}` 只是 `aaa` bit2，与编码宽度正交，同一行加 `NFOK` 即可。

## 5. 验证方式

- **红阶段**（未改代码前）：`add {evex} rax, 1`、`add {nf} rax, 1`、
  `add rax, rbx, 1`、`add rax, [rbx], 1`、`add al, bl, 0x12` 全部被拒；
  `add rax, 1` 仍为 `48 83 c0 01`，`add rax, rbx` 仍为 `48 01 d8`。
- **绿阶段**：§2 两表逐字节相同；`0x7f`/`0x80`/`-1`/`0xff` 的择优边界；
  `{nf}` 三种组合；三操作数与内存源；
  `add rax, rbx` 在两种方言下都不得变成 APX（`NOOPT` 生效）。
- **往返**：`62 f4 fc 08 83 c0 01` ⇄ `{evex} add rax, 0x1`、
  `62 f4 fc 0c 81 c0 34 12` ⇄ `{nf} add rax, 0x1234`、
  `62 f4 fc 18 83 c3 01` ⇄ `add rax, rbx, 0x1`、
  `62 f4 7d 18 81 c3 34 12` ⇄ `add ax, bx, 0x1234`、
  `62 f4 7d 18 81 c3 7f 00` ⇄ `add ax, bx, strict word 0x7f`、
  `81` 小值 → `strict word/dword` 后重编字节不变。
- **负例**：`add {evex} [rax], 1` 报 `AS119`（缺宽度）；
  `add [rax], rbx, 1` 被拒；`add ax, bx, 0x10000` 报 `AS023`；
  `add rax, rbx, 0x123456789` 报 `AS200`/`AS023`；
  `{nf}` 用在不支持的形式上仍报既有诊断。
- **回归**：VEX/EVEX 既有 `+ib` 行（`vpslld`/`vcmpps` 等）
  字节与反汇编不变；BMI2 可省略操作数不退化；完整 Debug/Release CTest、
  对拍矩阵、审计 `--check`、`check_insn_tables.py`、宏矩阵与语料全绿。

## 6. 后续批次

1. **批次四**：`{rex2}` 与 EGPR 自动选择，
   含 `add rax, r16` 静默截断成 `r8` 的独立缺陷（ADR-0175 §6 第 2 条）。
2. **批次五**：`arith` 其余成员按 NF 能力分组（`or`/`and`/`sub`/`xor` 带 `NFOK`，
   `adc`/`sbb`/`cmp` 不带）。

## 7. 负面后果

- **生成器多两个立即数后缀**：`+ibs`/`+iz` 在 kind 6 上与 `+ib` 并存，
  新增行必须同时写对 `imm` 与 `ib`；
  漏写 `imm` 会落回「imm8 恒 1 字节」的老行为，且只在 16 位/大值用例上暴露。
- **`imm` 字段从 kind 4 专用变成 kind 4/6 共用**：
  注释与 `insn_imm_selectable` 的分支要同步，否则将来新增 EVEX 立即数行会踩到同一处。
- **新类型词 4 个**（`rN/mN!`）：类型词总数 91 → **95**，
  `docs/high-level-design.md` 与生成器注释要同步；`match_gpr_desc()` 的 `OPF_MEM_REQ` 是新行为。
- **与 NASM 的裸内存缺省不一致**：`add {evex} [rax], 1` 在 NASM 里编 word、
  在 tatum 里报错；这是**故意的收紧**，
  要进 `syntax-v0.1.md` §9.7 的偏离清单，对拍矩阵对应条目标 `deviation`。
- **GPR 的 16 位 `81/iz` + `strict word` 缺口仍在**：
  本批只修了 kind 6 的 `strict` 宽度判据；
  `add word [rax], strict word 0x7f` 这种既有写法继续报错（`add ax` 的累加器形式除外）。
  修它要动 GPR 的 `iz` 判据，属另一批行为变更，先登记不混入。
- **形式数 3547 → 3561**：`add` 的候选计数变化，
  审计报告须重生成并 `--check` 逐字节一致。

## 8. 与既有 ADR 的关系

- **ADR-0175**：本 ADR 落地其 §6 的批次三；
  D2 的 role 2 复用其 §3 D1 的索引表，D5 的 `NOOPT` 继续由生成器强制。
- **ADR-0174**：`SEL`/`NFOK`/`{evex}`/`{nf}` 的语义不变；
  §2 的 `add {evex} rax, 5` 一行在本 ADR 中才真正落地。
- **ADR-0074 D3**：可省略操作数规则不变，三操作数行以 `NOOPT` 退出该规则。
- **ADR-0025 D2/D3、ADR-0031 D2**：
  `ibs`/`iz` 的值域与「64 位立即数须符号扩展可还原」沿用，不另立口径。
- **ADR-0054 D8**：`strict` 往返扩展到 EVEX 行的 `81/iz`。
