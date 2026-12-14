---
title: APX 批次九：`test`/`imul`/`mul`/`div`/`idiv` 与 `mov cr/dr` 的 REX2 扩面
adr_id: ADR-0182
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0182 APX 批次九：REX2 的 M0=1 0F 映射与同族行扩面

- **状态**：Accepted（2026-12-02 用户选定「全族 20 行」
  与「2 操作数 `imul` 择短登记为 diff」后确认开工；授权范围 = 本 ADR D1–D7 与 TC-244）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/gen_insn_tables.py`、
  `src/lang_insn_tables.h`（重生成）、`src/lang_disasm.c`、`tests/`、`docs/`
- **相关**：ADR-0180 D5（留白清单）、ADR-0177（`R2OK`、`{rex2}`、
  通用 REX2 解码）、ADR-0181（`push`/`pop` 的 REX2）、
  ADR-0172（EGPR 与 `AS264`）、ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

批次七（ADR-0180 D5）把 `M0=1` 的 0F 映射 REX2 与
`test`/`imul`/`mul`/`div`/`idiv`、`mov cr/dr` 列为留白。现状：

- `{rex2} test rax, rbx`、`{rex2} imul rax, rbx`、`{rex2} mul rax` 等报 `AS267`；
  `test rax, r16`、`imul rax, r16`、`mul r16` 报 `AS269`；
- `{rex2} mov cr0, rax` 报 `AS105`（`mov` 虽已有 `r2ok` 行，但 `cr/dr`
  行未标）；
- 反汇编 `parse_rex2()` 明确拒绝 `payload & 0x80`（M0=1），
  因此 `D5 88 AF C3`（`{rex2} imul rax, rbx`）
  与 `D5 80 22 C0`（`{rex2} mov cr0, rax`）只能退 `db`。

本批是 `development-status.md`「下一步」
第 1 条的按族扩面，不新增编码种类、不新增形式、不新增诊断码。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_rex2_0f*.asm`，产物 `temp/probe_rex2_0f*.{bin,lst}`
（不入库）。

| 源码 | 字节 | 说明 |
| --- | --- | --- |
| `{rex2} test rax, rbx` | `D5 08 85 D8` | map0 `85/s` |
| `test rax, r16` | `D5 48 85 C0` | R4 |
| `test r16, rax` | `D5 18 85 C0` | B4 |
| `{rex2} test rax, 1` | `D5 08 F7 C0 01 00 00 00` | 走 `F7/0`，不走 `A9` |
| `{rex2} test al, 1` | `D5 00 F6 C0 01` | 走 `F6/0`，不走 `A8` |
| `{rex2} test ax, 1` | `66 D5 00 F7 C0 01 00` | `iz` 2 字节 |
| `{rex2} test qword [rax], 1` | `D5 08 F7 00 01 00 00 00` | 内存目的 |
| `{rex2} imul rax, rbx` | `D5 88 AF C3` | **M0=1** 的 `0F AF/r` |
| `imul rax, r16` | `D5 98 AF C0` | M0+W+B4 |
| `imul r16, rax` | `D5 C8 AF C0` | M0+W+R4 |
| `{rex2} imul r16, r17` | `D5 D8 AF C1` | M0+W+R4+B4 |
| `{rex2} imul ax, bx` | `66 D5 80 AF C3` | M0，无 W |
| `{rex2} imul rax, qword [rbx]` | `D5 88 AF 03` | 0F 映射内存源 |
| `{rex2} imul rax` | `D5 08 F7 E8` | map0 `F7 /5` |
| `{rex2} imul rax, 1` | `D5 08 6B C0 01` | NASM 择短 `6B/ibs` |
| `{rex2} imul rax, rbx, 1` | `D5 08 6B C3 01` | 三操作数择短 |
| `{rex2} imul r16, 0x1234` | `D5 58 69 C0 34 12 00 00` | R4+B4+W |
| `{rex2} mul rax` / `mul r16` | `D5 08 F7 E0` / `D5 18 F7 E0` | `F7 /4` |
| `{rex2} div r16` | `D5 18 F7 F0` | `F7 /6` |
| `{rex2} idiv r16` | `D5 18 F7 F8` | `F7 /7` |
| `{rex2} mov cr0, rax` | `D5 80 22 C0` | **M0=1**，W=0 |
| `mov cr0, r16` | `D5 90 22 C0` | M0+B4 |
| `{rex2} mov rax, cr0` | `D5 80 20 C0` | M0 |
| `{rex2} mov r16, cr0` | `D5 90 20 C0` | M0+B4 |
| `{rex2} mov dr0, rax` | `D5 80 23 C0` | `0F 23 /r` |

由此确认：

- M0=1 时 `D5 payload` 后直接跟 **0F 映射的操作码**，不再有 `0F` 字节；
  payload 的 W 仍按操作数宽度给（`mov cr/dr` 恒 W=0）。
- `test`/`imul` 的立即数与单操作数形式都在 map0；只有 `imul gprW,gprmW`（`0F AF`）
  与 `mov cr/dr`（`0F 20`–`23`）是 M0=1。
- NASM 在 REX2 下把 `test rax, imm` / `test al, imm`
  编到 `F7/0` /`F6/0`，不用累加器短形式 `A9` / `A8`；
  非 REX2 的 `test rax, 1` 仍是 `48 A9 …`。

## 3. 决策

**D1 — 只给 20 条既有行加 `R2OK`，不新增形式。**

| 族 | 行 | 编码 |
| --- | --- | --- |
| `test` | `gprm8,gpr8` / `gprmW,gprW` | `84/s`、`85/s` |
| `test` | `gprm8,imm` / `gprmW,imm` | `F6/0+ib`、`F7/0+iz` |
| `imul` | `gprm8` / `gprmW` | `F6/5`、`F7/5` |
| `imul` | `gprW,gprmW` | `0F AF/r`（M0=1） |
| `imul` | `gprW,gprmW,imm`（两条）/ `gprW,imm` | `6B/r+ibs`、`69/r+iz` |
| `mul` | `gprm8` / `gprmW` | `F6/4`、`F7/4` |
| `div` | `gprm8` / `gprmW` | `F6/6`、`F7/6` |
| `idiv` | `gprm8` / `gprmW` | `F6/7`、`F7/7` |
| `mov cr/dr` | 四条 `gpr64` 行 | `0F 20`–`23` |

`test` 的 `A8/f+ib` 与 `A9/f+iw/id` 累加器行**不标**：
REX2 下让 `F6/0`、`F7/0` 接住，与 NASM 字节一致；非 REX2 的既有字节不变。
`mov` 的 `gpr32,cr/dr` 四条是 `N64`（64 位模式不可达），
REX2 只在 64 位模式存在，故不标。`mov gpr32,tr`/`tr,gpr32` 与 `tr` 的 r64 不存在，
也不在本批。形式数、助记符数、能力键数均不变。

**D2 — 编码器零改动；生成器放开 `R2OK` 的 map0 限制。
** `emit_gpr_form()` 的通用 REX2 分支已按 `f->map != 0` 置 payload bit7，
并在 `rex2` 时跳过 `0x0F`；`/o`、`/N`、`/r`、`/s`、
立即数形状与 `mov cr/dr` 的 D64/W 规则全部复用。
`gen_insn_tables.py` 里「`R2OK` 只允许 `NONE`（map0）」
的校验是 ADR-0177 时代因反汇编未实现 M0=1 而加的防御；
本批 D3 落地后该前提消失，校验改为允许 `NONE` 与 `0F` 两种映射。
`src/lang_asm.c` 预期零改动；若红阶段证明编码器需要改，先停下补方案。

**D3 — 反汇编接受 M0=1。** `parse_rex2()` 去掉「`payload & 0x80` 直接失败」，
改为 `c->map = 1`、`c->opc = <payload 后第一个字节>`；
其余合成 REX 字段、`ext4_r`/`ext4_x`、
`r2ok` 门禁与 `{rex2}` 渲染不变。
M0=1 不会命中 kind 12（其形状校验要求 payload 不含 bit7），
`D5 88/98/C8/D8 AF …` 与 `D5 80/90 20–23 …` 因此能解成可重编文本。

**D4 — `test` 的累加器短形式在 REX2 下不参与选择。
** `A8`/`A9` 行不标 `R2OK`，`{rex2}` 与 EGPR 的匹配阶段会跳过它们，
落到 `F6/0`/`F7/0`；这与 NASM 3.02 的 REX2 字节一致，
也保证 `test rax, 1`（非 REX2，`48 A9 …`）的既有字节零变化。

**D5 — `mov cr/dr` 只开 `gpr64` 四条，W 恒 0。
** `GPR.D64` 使 payload 的 W=0，M0=1 提供 0F 映射；
`cr`/`dr` 编号恒 0–7，`R3`/`R4` 不参与；
GPR 侧的 bit3/bit4 进 `B3`/`B4`。
`mov cr0, r16` 与 `mov r16, cr0` 因此可用，EGPR 自动选择沿用既有 `R2OK` 规则。

**D6 — 诊断零新增。** 本批转正 `AS267`/`AS269` 的上述族；
`test r16, [rax]` 一类 EGPR 内存基址仍报 `AS264`；
`push`/`pop` 立即数与段寄存器、
`{rex2}` 与 `{vex}` 的组合继续留白。
`{rex2}` 无形式、非 64 位、high-byte 的既有诊断不变。

**D7 — 2 操作数 `imul gprW,imm` 的择短差异登记为 diff。
** tatum 对 `imul rax, 1` 既发 `69/iz`（7 字节），
NASM 发 `6B/ibs`（4 字节）；该差异与本批 REX2 无关，用户已确认不在本批修复。
矩阵把 `{rex2} imul rax, 1` 登记为 `diff` 并在 `syntax-v0.1.md` §9.7 写明。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 为 M0=1 复制一套 REX2 数据行 | 与 ADR-0177 D1 同理：同操作码、同 ModRM，只差前缀；复制会改形式数与生成物 diff，并让行序/宽度规则失去自动复用。 |
| 只开 `imul 0F AF` 与 `mov cr/dr`（6 行） | `test`/`mul`/`div`/`idiv` 的 map0 行只差一个标志位，同一族拆两批会让矩阵与文档反复改动，且用户已选定全族。 |
| 给 `test` 的 `A8`/`A9` 也标 `R2OK` | REX2 下 tatum 会发 `D5 08 A9 …`，与 NASM 的 `D5 08 F7 C0 …` 不同；还要额外处理累加器短形式的反汇编择优。 |
| 给 `mov` 的 `gpr32,cr/dr` 也标 `R2OK` | 这四行是 `N64`，64 位模式不可达；REX2 只在 64 位模式存在，标了没有可编路径。 |
| 本批顺带修复 2 操作数 `imul` 的 `6B` 择短 | 会改既有非 REX2 字节（`48 69 C0 …` → `48 6B C0 …`），属独立编码择优问题；用户已确认登记 diff。 |
| 反汇编继续拒绝 M0=1 | 自己发出的 `D5 88 AF …` / `D5 80 22 …` 解不回可重编文本，破坏 ADR-0174 D6 的往返约束。 |
| 生成器继续拒绝 `R2OK` + `0F` | 该限制的理由是「反汇编未实现 M0=1」；本批 D3 已补上，继续保留会让 `imul 0F AF` 与 `mov cr/dr` 无法打标。 |

## 5. 后果

**正面**

- `test`/`imul`/`mul`/`div`/`idiv` 与
  `mov cr/dr` 的传统形式接受 `{rex2}` 与 EGPR 自动选择；
  `imul rax, r16`、`mul r16`、`mov cr0, r16` 不再报错。
- 编码器零改动，改动集中在 20 个数据行标志位与反汇编的一处 M0 判定。
- 反汇编把 `D5 <M0> …` 的 0F 映射字节解成可重编文本，
  与 NASM 字节一致。

**负面**

- `InsnForm` 的 `r2ok` 形式从 110 增加到 130，生成表 diff 扩大。
- M0=1 解码放开后，任意 `D5 80–FF xx` 都会进入 0F 桶；
  靠 `r2ok` 过滤控制影响面，仍需 fuzz/往返用例确认不会误认。
- 2 操作数 `imul` 立即数与 NASM 的择短差异在 REX2 下同样存在，
  需在矩阵与 `syntax-v0.1.md` §9.7 登记。
- `test` 的 `A8`/`A9` 行保持非 REX2，
  多一条「哪些行可 REX2」的行级例外，后续扩张时要记得不要顺手标记。

## 6. 复审触发条件

- SDM / NASM 后续版本改变 REX2 的 M0 语义或
  `test` 在 REX2 下的形式选择（届时改 D3/D4）。
- 2 操作数 `imul` 的 `6B`
  择短被单独修复（届时把 D7 的 diff 翻成 `same`）。
- EGPR 内存基址（`AS264`）放开时，本族内存形式的 REX2 字节判据需重定。
- `mov cr/dr` 的 `gpr32` 行或 `tr` 族在未来版本获得 REX2 路径。

## 7. 依据

- 现状与留白：ADR-0180 D5、ADR-0177 D6/D8、
  `docs/development-status.md`「下一步」第 1 条。
- 既有机制：`tools/insns.dat` 的 `R2OK`、`src/lang_asm.c` 的
  `emit_gpr_form()`（M0 与 `0x0F` 跳过）、`src/lang_disasm.c` 的
  `parse_rex2()` / `render_reg_apx()`。
- 取证：NASM 3.02 `-f bin` 实测（`temp/probe_rex2_0f*.asm`，不入库）。
