---
title: APX 批次五：`arith` 其余成员的 EVEX 形式与 REX2 扩面
adr_id: ADR-0178
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0178 APX 批次五：`arith` 其余成员的 EVEX 形式

- **状态**：Accepted（2026-12-02 起草并确认；授权范围 = D1–D9 与 TC-240）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`src/lang_insn_tables.h`（重生成）、
  `tests/`、`docs/`；预计不改 `src/lang_asm.c` / `src/lang_disasm.c`
- **相关**：ADR-0174（`NFOK`/`SEL`/`{evex}`/`{nf}`）、
  ADR-0175（NDD3/NDM/`NOOPT`）、ADR-0176（`ibs`/`iz` 与批次划分）、
  ADR-0177（`R2OK` 与前缀替换）、ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

ADR-0176 §6 把批次五定为「`arith` 其余成员按 NF 能力分组」：
`or`/`and`/`sub`/`xor` 带 `NFOK`，`adc`/`sbb`/`cmp` 不带。
现状是 `add` 已有 30 条 APX EVEX 行与 11 条 `R2OK` 传统行，其余 7 条仍只有传统编码：

- `or {evex} rax, rbx`、`adc {evex} rax, rbx` 等 6 条报 `AS266`；
- 6 条的 `{nf}` 同样报 `AS266`；
- 7 条的 `{rex2}` 报 `AS267`（没有 `R2OK` 形式）；
- `cmp {evex} rax, rbx` 报 `AS266`。

2026-12-02 用 NASM 3.02 `-f bin`（`bits 64`）
逐字节复核后发现，ADR-0176 §6 的分组措辞需要收紧：**`cmp` 没有 EVEX 形式**，
而 `adc`/`sbb` 有 EVEX 形式但不接受 `{nf}`。
因此批次五实际是「6 条 EVEX + 7 条 REX2」，`cmp` 只扩 REX2。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测，
探针 `temp/probe_b5*.asm`（不入库）。取证层级按 ADR-0054，字节以 NASM 为准。

**六条 EVEX 的两操作数、三操作数与立即数**

| 源码 | NASM 3.02 | 形状 |
| --- | --- | --- |
| `or {evex} rax, rbx` | `62 f4 fc 08 0b c3` | `0b/r` |
| `and {evex} rax, rbx` | `62 f4 fc 08 23 c3` | `23/r` |
| `sub {evex} rax, rbx` | `62 f4 fc 08 2b c3` | `2b/r` |
| `xor {evex} rax, rbx` | `62 f4 fc 08 33 c3` | `33/r` |
| `adc {evex} rax, rbx` | `62 f4 fc 08 13 c3` | `13/r` |
| `sbb {evex} rax, rbx` | `62 f4 fc 08 1b c3` | `1b/r` |
| `or rax, rbx, rcx` | `62 f4 fc 18 0b d9` | NDD3，`vvvv=op0` |
| `and rax, rbx, rcx` | `62 f4 fc 18 23 d9` | NDD3 |
| `sub rax, rbx, rcx` | `62 f4 fc 18 2b d9` | NDD3 |
| `xor rax, rbx, rcx` | `62 f4 fc 18 33 d9` | NDD3 |
| `adc rax, rbx, rcx` | `62 f4 fc 18 13 d9` | NDD3 |
| `sbb rax, rbx, rcx` | `62 f4 fc 18 1b d9` | NDD3 |
| `or {evex} rax, 1` | `62 f4 fc 08 83 c8 01` | `83 /1+ibs` |
| `and {evex} rax, 1` | `62 f4 fc 08 83 e0 01` | `83 /4+ibs` |
| `sub {evex} rax, 1` | `62 f4 fc 08 83 e8 01` | `83 /5+ibs` |
| `xor {evex} rax, 1` | `62 f4 fc 08 83 f0 01` | `83 /6+ibs` |
| `adc {evex} rax, 1` | `62 f4 fc 08 83 d0 01` | `83 /2+ibs` |
| `sbb {evex} rax, 1` | `62 f4 fc 08 83 d8 01` | `83 /3+ibs` |

**`{nf}` 能力**

| 源码 | NASM 3.02 |
| --- | --- |
| `or {nf} rax, rbx` | `62 f4 fc 0c 0b c3` |
| `and {nf} rax, rbx` | `62 f4 fc 0c 23 c3` |
| `sub {nf} rax, rbx` | `62 f4 fc 0c 2b c3` |
| `xor {nf} rax, rbx` | `62 f4 fc 0c 33 c3` |
| `or {nf} rax, 1` | `62 f4 fc 0c 83 c8 01` |
| `adc {nf} rax, rbx` | 拒绝（`{nf} not available`） |
| `sbb {nf} rax, rbx` | 拒绝（`{nf} not available`） |
| `cmp {nf} rax, rbx` | 拒绝（`{nf} not available`） |

**REX2**

| 源码 | NASM 3.02 |
| --- | --- |
| `or {rex2} rax, rbx` | `d5 08 09 d8` |
| `and {rex2} rax, rbx` | `d5 08 21 d8` |
| `sub {rex2} rax, rbx` | `d5 08 29 d8` |
| `xor {rex2} rax, rbx` | `d5 08 31 d8` |
| `adc {rex2} rax, rbx` | `d5 08 11 d8` |
| `sbb {rex2} rax, rbx` | `d5 08 19 d8` |
| `cmp {rex2} rax, rbx` | `d5 08 39 d8` |
| `or rax, r16` | `d5 48 09 c0` |
| `cmp rax, r16` | `d5 48 39 c0` |
| `or {rex2} qword [rax], rbx` | `d5 08 09 18` |
| `or {rex2} rax, [rbx]` | `d5 08 0b 03` |
| `or {rex2} rcx, 0x7f` | `d5 08 83 c9 7f` |
| `or {rex2} rcx, 0x80` | `d5 08 81 c9 80 00 00 00` |
| `or {rex2} ax, bx` | `66 d5 00 09 d8` |

**被拒绝的形状**

| 源码 | NASM 3.02 |
| --- | --- |
| `cmp {evex} rax, rbx` | 拒绝（`instruction not encodable with {evex} prefix`） |
| `cmp {evex} rax, 1` | 拒绝（同上） |

**与 ADR-0176 §6 的口径差异**：ADR-0176 §6 把 `cmp` 放在「不带 `NFOK`」
组，读起来仍属批次五的 EVEX 范围；
实测 `cmp {evex}` 在寄存器与立即数两种形状上均被 NASM 拒绝。
本 ADR 据此把批次五收窄为 6 条 EVEX，`cmp` 只扩 REX2。
ADR-0176 已 Accepted，按 AGENTS §10 不改旧文，差异在此与 TC-240 登记。

## 3. 决策

**D1 — 批次五 EVEX 范围 = 6 条，每条 30 个形状。
** `or`/`and`/`sub`/`xor`/`adc`/`sbb` 各 30 行，
形状与 `add` 完全同构：两操作数寄存器/内存 8、三操作数 NDD3 4、三操作数 NDM 4、
两操作数立即数 7、三操作数立即数 7。合计新增 180 形式，形式数 **3561 → 3741**。

**D2 — NF 能力分组。** `or`/`and`/`sub`/`xor` 的 30 行带 `NFOK`；
`adc`/`sbb` 的 30 行不带 `NFOK`。
`{nf}` 在 `adc`/`sbb` 上报既有 `AS265`（有 EVEX 形式但不能抑制标志）。

**D3 — `cmp` 不新增 EVEX 形式。
** `cmp {evex}` /`cmp {nf}` 继续报 `AS266`（无 EVEX 形式）。`cmp` 只扩 REX2。

**D4 — `R2OK` 扩到 7 条 `arith` 的传统 11 行。
** `or`/`adc`/`sbb`/`and`/`sub`/`xor`/`cmp` 各 11 行，
共 77 行加 `GPR.R2OK.NONE:...`；不新增形式。`{rex2}` 与 EGPR 自动选择沿用 ADR-0177 D4/D5。
未标 `R2OK` 的其它族行为不变（`mov rax, r16` 仍 `AS269`）。

**D5 — 数据布局：拆成三个块，保证同一助记符的形式连续（INV-04）。**

现有 `$group arith {or, adc, sbb, and, sub, xor, cmp}` 与 11 条模板被替换为：

1. `$group arithnf {or:08, and:20, sub:28, xor:30}` + 41 条模板
   （11 条传统 + 30 条 EVEX，EVEX 行带 `NFOK`）；
2. `$group arithcc {adc:10, sbb:18}` + 41 条模板
   （11 条传统 + 30 条 EVEX，EVEX 行不带 `NFOK`）；
3. `cmp` 的 11 条传统行显式书写（带 `R2OK`），不新增 EVEX。

模板内的 opcode 用 `{p}` / `{p+1}` / `{p+2}` / `{p+3}`；
立即数组号必须用 `{p//8:X}`（`or` = `/1`、`adc` = `/2`、`sbb` = `/3`、`and` = `/4`、
`sub` = `/5`、`xor` = `/6`、`cmp` = `/7`），**不可像 `add` 一样写死 `/0`**。

EVEX 段内行序镜像 `add` 的 30 行：

| 段 | 形状 | 类型词示例 | 编码 | 行数 |
| --- | --- | --- | --- | --- |
| 2op r,r/m | 8 位 | `gpr8,r8/m8` | `{p+2}/r` | 1 |
| 2op r,r/m | 16/32/64 | `gpr16,r16/m16` … | `{p+3}/r` | 3 |
| 2op m,r | 8 位 | `m8,gpr8` | `{p}/s` | 1 |
| 2op m,r | 16/32/64 | `m16,gpr16` … | `{p+1}/s` | 3 |
| 3op NDD3 | 8 位 | `gpr8,r8,r8/m8` | `{p+2}/r` | 1 |
| 3op NDD3 | 16/32/64 | `gpr16,r16,r16/m16` … | `{p+3}/r` | 3 |
| 3op NDM | 8 位 | `gpr8,m8,r8` | `{p}/r` | 1 |
| 3op NDM | 16/32/64 | `gpr16,m16,r16` … | `{p+1}/r` | 3 |
| 2op imm | 8 位 | `r8/m8!,imm8` | `80/{p//8:X}+ib` | 1 |
| 2op imm | 16/32/64 `ibs` | `r16/m16!,imm` … | `83/{p//8:X}+ibs` | 3 |
| 2op imm | 16/32/64 `iz` | `r16/m16!,imm` … | `81/{p//8:X}+iz` | 3 |
| 3op imm | 8 位 | `gpr8,r8/m8,imm8` | `80/{p//8:X}+ib` | 1 |
| 3op imm | 16/32/64 `ibs` | `gpr16,r16/m16,imm` … | `83/{p//8:X}+ibs` | 3 |
| 3op imm | 16/32/64 `iz` | `gpr16,r16/m16,imm` … | `81/{p//8:X}+iz` | 3 |

2op 行带 `SEL`；2op imm 行带 `SEL`；3op 行不带 `SEL`；3op imm 行带 `NOOPT`。
`83` 在 `81` 之前。`NFOK` 只出现在 `arithnf` 组的 30 行。

**D6 — 编码器零改动（预期）。** EVEX 路径复用
`SEL`/`NFOK`/`NOOPT`/role 4/5/`ibs`/`iz`；
REX2 路径复用 ADR-0177 的 `R2OK` 与 `D5 payload`。
若实测出现 C 代码缺口，按任务卡「偏离项」先改方案再改代码，不在本卡擅自扩容。

**D7 — 反汇编零改动（预期）。** 新行自动进入 `insns.dat` 驱动的候选索引；
`{nf}` 由 `aaa` bit2 渲染，
`{rex2}` 由 `r2ok` + REX2 路径渲染。逐条验证往返，
重点覆盖 `strict word/dword` 立即数、`{nf}` 与 `{rex2}` 文本。

**D8 — 诊断零新增。** 沿用 `AS265`（`{nf}` 无 `NFOK` 形式）、
`AS266`（无 EVEX 形式）、`AS267`–`AS270`（REX2）、
`AS166`（high-byte）、`AS264`（EGPR 内存）。负例必须钉住：
`adc {nf}` / `sbb {nf}` → `AS265`；
`cmp {evex}` / `cmp {nf}` → `AS266`；`or {rex2} ah, al` → `AS166`；
`or rax, [r16]` → `AS264`；`mov rax, r16` → `AS269`（本批不变）。

**D9 — 留白。** `cmp` 的 EVEX；`test`；
`inc`/`dec`/`neg`/`not`/`shl` 等其它整数提升成员；
REX2 的 `mov`/`push`/`jmp` 族、
M0=1 的 0F 映射、EGPR 内存基址/变址；均按族另开 ADR/TC。

## 4. 被否决的方案与理由

| 方案 | 否决理由 |
| --- | --- |
| 保留一个 `$group arith`，给 7 条统一加 30 条 EVEX 模板 | `$group` 没有逐成员能力位；统一加 `NFOK` 会让 `adc`/`sbb` 错误接受 `{nf}`，不加则 `or`/`and`/`sub`/`xor` 失去 `{nf}`，两种情况都与 NASM 字节不符。 |
| 6 条各写 30 行显式数据（共 180 行） | 与 `add` 的 30 行重复，且 opcode 与 `/N` 要手工推导 180 次；组模板把 `{p}` 与 `{p//8:X}` 收在一处。 |
| 给 `cmp` 补 EVEX NF 形式 | NASM 3.02 对 `cmp {evex} rax, rbx` 与 `cmp {evex} rax, 1` 均拒绝，没有可对拍的字节契约；SDM 的 `cmp` 也没有 EVEX 形式。 |
| REX2 扩面拆到下一张卡 | `add` 已能用 REX2 而 `sub`/`cmp` 不能，同一 `arith` 族行为不一致；且 `R2OK` 只是同一批数据行的标志，拆卡只增加一次全量回归。 |
| 给 `$group` 增加逐成员能力位 | 生成器与模板语法都要改，属额外的 L2 改动；当前 6 条只需按 NF 能力分成两组，成本更低。 |

## 5. 验证方式

- **红阶段**（实现前）：`or {evex} rax, rbx`、`adc {evex} rax, rbx`、
  `cmp {evex} rax, rbx`、`or {nf} rax, rbx`、
  `or {rex2} rax, rbx` 全部按现状固化（`AS266` / `AS267`）。
- **绿阶段逐字节**：§2 表全部与 NASM 相同；
  覆盖 6 条 × 两操作数/NDD3/ NDM/立即数、8/16/32/64 位、
  `0x7f`/`0x80` 择优、`{nf}` 四条、`{rex2}` 七条、内存与 EGPR。
- **负例**：`adc {nf}` / `sbb {nf}` → `AS265`；
  `cmp {evex}` / `cmp {nf}` → `AS266`；`{rex2}` + `{evex}` → `AS268`；
  `bits 32` 的 `{rex2}` → `AS270`；`or {rex2} ah, al` → `AS166`；
  `or rax, [r16]` → `AS264`；`mov rax, r16` → `AS269`（本批不变）。
- **往返**：EVEX 反汇编文本重编字节不变（含 `{nf}`、
  NDD3、NDM、`strict word/dword`）；
  REX2 文本恒带 `{rex2}` 且重编字节不变；`cmp {rex2}` 往返。
- **门禁**：`gen_insn_tables.py --check`、
  `check_insn_tables.py`、审计 `--check`（形式数 3561 → 3741，
  报告需同步）、Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、文档门禁与 `git diff --check`。

## 6. 后果

**正面**

- `arith` 6 条获得与 `add` 同形的 APX EVEX 支持；
  `{nf}` 按指令的读标志/写标志语义正确区分。
- 7 条 `arith` 的 REX2 行为一致，`sub r16, rax` 不再报 `AS267`。
- 数据驱动，C 代码零改动，反汇编随唯一数据源自动获得解码。

**负面**

- 生成表整体重写（新增 180 个形式），审计报告数字与生成物 diff 增大。
- `$group arith` 必须拆成三块，行序与注释要重新组织；
  模板里的 `/N` 用 `{p//8:X}`，写错不会在生成期报错，只会在逐字节对拍中暴露。
- `adc`/`sbb` 与 `or`/`and`/`sub`/`xor` 分成两组后，
  将来新增 `arith` 成员必须先判定 NF 能力再决定放哪组，维护者需要知道这条规则。

## 7. 复审触发条件

- SDM 或 NASM 后续版本给 `cmp` 增加 EVEX 形式。
- `$group` 模板新增逐成员能力位，使三块可以合并。
- 其它整数提升成员（`inc`/`dec`/`neg`/`not`/`shl` 等）
  出现与 `arith` 不同的 NF/NDD 形状，需要重新划分组。

## 8. 与既有 ADR 的关系

- **ADR-0174**：`NFOK`/`SEL`/`{evex}`/`{nf}` 语义不变；本 ADR 只把
  `NFOK` 扩到 `or`/`and`/`sub`/`xor`。
- **ADR-0175**：NDD3/NDM（role 4/5）
  与 `NOOPT` 语义不变；本 ADR 把两种形状复用到 6 条。
- **ADR-0176**：`ibs`/`iz`、`rN/mN!` 类型词与 `strict` 往返不变；
  本 ADR 落地其 §6 的批次五并收窄 `cmp`。
- **ADR-0177**：`R2OK` 与前缀替换不变；
  本 ADR 把 `R2OK` 从 `add` 扩到其余 7 条 `arith`。
- **ADR-0002/0003**：不新增编码种类、不改行序语义；生成物一律重生成。

## 9. 依据

- `docs/adr/0174-apx-integer-nf-add.md` §2/§3/§6
- `docs/adr/0175-apx-add-three-operand-nd.md` §3
- `docs/adr/0176-apx-add-immediate-shapes.md` §3/§6
- `docs/adr/0177-apx-rex2-egpr-auto.md` §3
- NASM 3.02 `-f bin` 实测（探针不入库）
