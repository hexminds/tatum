---
title: APX 批次六：一元与移位整数提升的 EVEX 形式
adr_id: ADR-0179
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0179 APX 批次六：一元与移位整数提升的 EVEX 形式

- **状态**：Accepted（2026-12-02 起草并确认；授权范围 = D1–D9 与 TC-241）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`src/lang_insn_tables.h`（重生成）、
  `tests/`、`docs/`；预计不改 `src/lang_asm.c` / `src/lang_disasm.c`、
  不改 `tools/gen_insn_tables.py`、不改 `tools/xref_access.dat`
- **相关**：ADR-0174（`NFOK`/`SEL`/`{evex}`/`{nf}`）、
  ADR-0175（EVEX role）、ADR-0176（`rN/mN!` 类型词与 `ibs`/`iz`）、
  ADR-0178（批次五与 NF 分组）、ADR-0002/0003（行序与生成物）、ADR-0054（取证层级）

## 1. 背景与问题

批次五收口后，APX 的 NF/EVEX 数据行只覆盖 `add` 与
`arith`（`or`/`and`/`sub`/`xor`/`adc`/`sbb`）。一元与移位族仍只有传统编码：

- `inc {evex} rax`、`neg {evex} rax`、
  `not {evex} rax`、`shl {evex} rax, 1` 均报 `AS266`；
- `inc {nf} rax`、`neg {nf} rax`、`shl {nf} rax, 1` 同样报 `AS266`；
- `test {evex} rax, rbx` 也报 `AS266`，但 NASM 3.02 同样拒绝。

2026-12-02 用 NASM 3.02 `-f bin`（`bits 64`）
逐条实测（探针 `temp/probe_b6*.asm`，不入库）后确认：
**这 12 条助记符里 12 条有 EVEX 形式，`test` 没有**；
`not` 有 EVEX 形式但不接受 `{nf}`（NASM 静默忽略）。因此批次六的范围是「4 条一元 + 8 条移位」，`test` 继续留白。

## 2. 上游依据与实测字节

判据：NASM 3.02 `-f bin`（`bits 64`）逐字节实测。
取证层级按 ADR-0054，字节以 NASM 为准；NASM 跨指令替换（见 D6）不当作编码依据。

**一元组**

| 源码 | NASM 3.02 | 形状 |
| --- | --- | --- |
| `inc {evex} al` | `62 f4 7c 08 fe c0` | `FE /0` |
| `inc {evex} ax` | `62 f4 7d 08 ff c0` | `FF /0` + `66` |
| `inc {evex} eax` | `62 f4 7c 08 ff c0` | `FF /0` |
| `inc {evex} rax` | `62 f4 fc 08 ff c0` | `FF /0` + W |
| `inc {evex} byte [rax]` | `62 f4 7c 08 fe 00` | `FE /0` 内存 |
| `inc {evex} qword [rax]` | `62 f4 fc 08 ff 00` | `FF /0` 内存 |
| `inc {nf} rax` | `62 f4 fc 0c ff c0` | NF=1 |
| `inc {nf} byte [rax]` | `62 f4 7c 0c fe 00` | NF=1 + 内存 |
| `dec {evex} rax` | `62 f4 fc 08 ff c8` | `FF /1` |
| `dec {evex} byte [rax]` | `62 f4 7c 08 fe 08` | `FE /1` |
| `neg {evex} al` | `62 f4 7c 08 f6 d8` | `F6 /3` |
| `neg {evex} byte [rax]` | `62 f4 7c 08 f6 18` | `F6 /3` 内存 |
| `neg {evex} rax` | `62 f4 fc 08 f7 d8` | `F7 /3` |
| `neg {evex} qword [rax]` | `62 f4 fc 08 f7 18` | `F7 /3` 内存 |
| `neg {nf} rax` | `62 f4 fc 0c f7 d8` | NF=1 |
| `neg {nf} qword [rax]` | `62 f4 fc 0c f7 18` | NF=1 + 内存 |
| `not {evex} al` | `62 f4 7c 08 f6 d0` | `F6 /2` |
| `not {evex} byte [rax]` | `62 f4 7c 08 f6 10` | `F6 /2` 内存 |
| `not {evex} rax` | `62 f4 fc 08 f7 d0` | `F7 /2` |
| `not {evex} qword [rax]` | `62 f4 fc 08 f7 10` | `F7 /2` 内存 |
| `not {nf} rax` | `48 f7 d0`（**NASM 忽略 `{nf}`**） | 传统 `F7 /2` |
| `inc {evex} r16` | `62 fc fc 08 ff c0` | EGPR |
| `inc {evex} spl` | `62 f4 7c 08 fe c4` | low8 |

**移位族**（`/N`：`rol`=0、`ror`=1、`rcl`=2、
`rcr`=3、`shl`/`sal`=4、`shr`=5、`sar`=7）

| 源码 | NASM 3.02 | 形状 |
| --- | --- | --- |
| `shl {evex} rax, 1` | `62 f4 fc 08 d1 e0` | `D1 /4` |
| `shl {nf} rax, 1` | `62 f4 fc 0c d1 e0` | NF=1 |
| `shl {evex} rax, cl` | `62 f4 fc 08 d3 e0` | `D3 /4` |
| `shl {evex} rax, 0x7f` | `62 f4 fc 08 c1 e0 7f` | `C1 /4 ib` |
| `shl {evex} rax, 0x80` | `62 f4 fc 08 c1 e0 80` | `C1 /4 ib` |
| `shl {nf} rax, 0x7f` | `62 f4 fc 0c c1 e0 7f` | NF=1 + ib |
| `shl {evex} byte [rax], 1` | `62 f4 7c 08 d0 20` | `D0 /4` 内存 |
| `shl {nf} byte [rax], 1` | `62 f4 7c 0c d0 20` | NF=1 + 内存 |
| `shl {evex} word [rax], 1` | `62 f4 7d 08 d1 20` | `D1 /4` 内存 |
| `shl {evex} qword [rax], 1` | `62 f4 fc 08 d1 20` | `D1 /4` 内存 |
| `shl {nf} al, 1` | `62 f4 7c 0c d0 e0` | NF=1 |
| `shl {nf} ax, 1` | `62 f4 7d 0c d1 e0` | NF=1 |
| `shl {nf} eax, 1` | `62 f4 7c 0c d1 e0` | NF=1 |
| `shl {nf} al, cl` | `62 f4 7c 0c d2 e0` | NF=1 + `D2` |
| `shl {nf} ax, cl` | `62 f4 7d 0c d3 e0` | NF=1 + `D3` |
| `shl {nf} eax, cl` | `C4 E2 71 F7 C0`（**VEX `shlx`**） | NASM 跨指令替换 |
| `shl {nf} rax, cl` | `C4 E2 F1 F7 C0`（**VEX `shlx`**） | NASM 跨指令替换 |
| `sal {nf} rax, cl` | `C4 E2 F1 F7 C0`（**VEX `shlx`**） | NASM 跨指令替换 |
| `shr/sar/rol/ror/rcl/rcr {evex} rax, cl` | `62 f4 fc 08 d3 e8/f8/c0/c8/d0/d8` | `D3 /5,/7,/0,/1,/2,/3` |
| `sal {evex} rax, 1` | `62 f4 fc 08 d1 e0` | 与 `shl` 同编码 |
| `shl {evex} r16, 1` | `62 fc fc 08 d1 e0` | EGPR |
| `shl {evex} r16, cl` | `62 fc fc 08 d3 e0` | EGPR |

**被拒绝的形状**

| 源码 | NASM 3.02 |
| --- | --- |
| `test {evex} rax, rbx` | 拒绝（`instruction not encodable with {evex} prefix`） |
| `test {nf} rax, rbx` | 拒绝（`{nf} not available`） |

## 3. 决策

**D1 — 范围 = 12 条助记符、112 个 EVEX 形式。
** 一元 4 条（`inc`/`dec`/`neg`/`not`）各 4 个宽度形状；
移位 8 条（`shl`/`sal`/`shr`/`sar`/`rol`/`ror`/`rcl`/`rcr`）
各 12 个形状（计数 `cl`、隐式 1、imm8 × 8/16/32/64 位）。形式数 **3741 → 3853**。

**D2 — NF 能力。** `inc`/`dec`/`neg` 与全部移位带 `NFOK`；
`not` 不带——`NOT` 不写标志，`{nf}` 没有可抑制的对象。
`not {nf}` 报既有 `AS265`（NASM 静默忽略 `{nf}`，
按 `push2 {nf}` 的既有口径登记为刻意偏离）。

**D3 — `test` 不新增 EVEX 形式。** NASM 与 SDM 都没有 `test` 的 EVEX 形式；
`test {evex}` / `test {nf}` 继续报 `AS266`。
`imul`/`mul`/`div`/`idiv` 也不在本批（见 D9）。

**D4 — 数据布局。**
- `$group incdec {inc:0, dec:1}`：在现有 4 条模板之后追加 4 条 EVEX 模板（8/16/32/64 位，
  `FE /p` 与 `FF /p`，`NFOK`+`SEL`）。
- `$group negnot {neg:3, not:2}` 拆成显式行：
  `neg` 2 条传统 + 4 条 EVEX（`NFOK`+`SEL`），`not` 2 条传统 + 4 条 EVEX（仅 `SEL`）。
- `$group shift4 {shl:4, shr:5, sar:7}` 与
  `$group rot{rol:0, ror:1, rcl:2, rcr:3}`：
  各在现有 6 条模板之后追加 12 条 EVEX 模板（全部 `NFOK`+`SEL`）。
- `sal` 不是组宏成员（与 `shl` 同编码），按同一行序追加 12 条 EVEX 行。
- 所有 EVEX 行都排在同一助记符的传统行之后（生成器强制），
  且计数 1 的 `D0/D1` 行排在 imm8 的 `C0/C1` 行之前（NASM 择优）。

**D5 — 移位 12 个形状。
** 每个移位助记符按三档计数各 4 个宽度：

| 计数组 | 8 位 | 16 位 | 32 位 | 64 位 |
| --- | --- | --- | --- | --- |
| `cl` | `D2 /N` | `D3 /N` + `66` | `D3 /N` | `D3 /N` + W |
| 隐式 1 | `D0 /N +n1` | `D1 /N +n1` + `66` | `D1 /N +n1` | `D1 /N +n1` + W |
| imm8 | `C0 /N +ibu` | `C1 /N +ibu` + `66` | `C1 /N +ibu` | `C1 /N +ibu` + W |

操作数类型用 `r8/m8!` … `r64/m64!`：
裸内存必须显式宽度（与 ADR-0176 的 `rN/mN!` 同口径），
8 位也不例外（一元只有一个操作数，缺宽度时无法从别处推）。

**D6 — 32/64 位 `{nf} shift, cl` 不跟随 NASM 的 VEX 替换。
** NASM 对 8/16 位 `{nf} sum, cl` 发 EVEX（`D2`/`D3` + NF），
对 32/64 位改发 VEX `shlx`（3 字节、需 BMI2，且把「抑制标志」
偷换成「换指令」）。本仓按同一 EVEX `D3` + NF 编码（`shl {nf} rax, cl`
= `62 f4 fc 0c d3 e0`）：`{nf}` 的语义是抑制标志，
不是跨指令替换；8/16 位的 NASM 字节已证明该族 CL 形式允许 NF。
矩阵把 32/64 位 CL 的 `{nf}` 用例标为 `gap`，不标 `same`。

**D7 — 实现期需补三处定位逻辑（原预期零改动，实测有缺口）。
** 一元是纯数据；但「rm 在前、`cl` 在后」
的移位形式超出了既有 EVEX 路径「末位是 rm」的假设，落地时补了三处同口径的小改动：

1. `tools/gen_insn_tables.py`：EVEX 校验计算 `rm_idx` 时跳过末尾 `cl`；
   EVEX 编码规格补 `+ibu`/`+n1` 后缀，与 `+ibs`/`+iz` 同分支。
2. `src/lang_asm.c`：`emit_evex` 用 `rm_last`（跳过末尾 `cl`）
   定位 ModRM.rm；`emit_trailing_imm` 对 `IMM_N1` 不写字节。
3. `src/lang_disasm.c`：EVEX 解码同样用 `rm_last` 定位 rm（渲染仍覆盖 `cl`）；
   尾随立即数按 `n1 → 无字节、输出 1` 处理。

三处都沿用 `emit_gpr_form` / `roles_of` 对 `modrm == 2` 与 `n1` 的既有口径，
不改既有形式字节。EGPR 在 EVEX 路径已可用（`inc {evex} r16`
与 `add {evex} rax, r16` 的 P0 规则一致），无需新代码。

**D8 — 诊断零新增。** 沿用 `AS265`（`not {nf}`）、
`AS266`（`test {evex}`）、
`AS198`（`inc {evex} [rax]` 一类裸内存缺宽度）、
`AS201`（移位计数 `-1` 越界，与既有传统行一致）。不新增码、不改既有文案。

**D9 — 留白。** `test`；`imul`/`mul`/`div`/`idiv`；
一元/移位族的 REX2（`R2OK`）；移位族若 SDM 另有 NDD 形状；
`bt`/`bts` 等位串指令；均按族另开 ADR/TC。

## 4. 被否决的方案与理由

| 方案 | 否决理由 |
| --- | --- |
| 给 `not` 也标 `NFOK` | `NOT` 不写标志，NF 位没有语义；NASM 对 `not {nf}` 是**静默丢弃**，不是编码，标 `NFOK` 会发出无意义的 NF 位并让 `{nf}` 假装生效。 |
| 跟随 NASM 把 32/64 位 `{nf} shift, cl` 编成 VEX `shlx` | 这是跨指令替换：把 `{nf}` 的「抑制标志」偷换成「换一条 BMI2 指令」，还引入额外的能力键依赖；本仓 `{nf}` 语义由 ADR-0174 固定，不能按 NASM 的便利选择改写。 |
| 把 `test` 纳入本批 | NASM 与 SDM 都没有 EVEX 形式，没有可对拍的字节契约。 |
| 与 REX2 扩面合并 | REX2 只改传统行标志，与 EVEX 数据行的影响面、验证方式不同；合并会让一批同时动编码器/反汇编与数据表。 |
| `$shift4`/`$rot` 拆成显式行 | 组内成员能力完全一致（都带 `NFOK`+`SEL`），组宏天然保证「每成员 × 全模板」连续；拆开只会重复 84 行数据。 |
| 一元 EVEX 行不用 `rN/mN!` | 一元只有一个操作数，裸内存无宽度可推；不用 `!` 会让 `inc {evex} [rax]` 静默落成 8 位。 |

## 5. 验证方式

- **红阶段**：`inc {evex} rax`、`neg {evex} rax`、
  `not {evex} rax`、`shl {evex} rax, 1`、
  `sal {evex} rax, 1`、`inc {nf} rax` 全部按现状固化 `AS266`。
- **绿阶段逐字节**：§2 表全部与 NASM 相同；覆盖一元 4 条 × 8/16/32/64 位与内存、
  移位 8 条 × 三档计数 × 四宽度、EGPR（`inc {evex} r16`、
  `shl {evex} r16, cl`）、low8。
- **负例**：`not {nf}` → `AS265`；`test {evex}` / `test {nf}` → `AS266`；
  `inc {evex} [rax]` → `AS198`；`shl {evex} [rax], 1` → `AS198`；
  `shl al, -1` → `AS201`（既有行为，不因 EVEX 行改变）。
- **往返**：EVEX 文本重编字节不变（含 `{evex}`/`{nf}`、
  三档计数、显式宽度）；传统无装饰符字节不变（`inc rax` = `48 ff c0`、
  `shl rax, 1` = `48 d1 e0`）。
- **门禁**：`gen_insn_tables.py --check`、
  `check_insn_tables.py`、审计 `--check`（形式数 3741 → 3853，
  报告需同步）、Debug/Release 全量 CTest、`nasm_syntax_matrix.py`、
  `iced_check.py`、文档门禁与 `git diff --check`。

## 6. 后果

**正面**

- 一元与移位族获得与 `arith` 同形的 APX EVEX 支持，
  `{nf}` 按「是否写标志」正确区分（`not` 拒绝）。
- 以数据行为主，C 侧只补 `cl`/`n1` 的三处定位逻辑；
  反汇编由 `insns.dat` 驱动自动获得解码。
- `sal` 与 `shl` 同编码，按同一模板追加，不会出现两侧行为分叉。

**负面**

- 生成表再增 112 个形式，`INSN_DEFS` 与候选表 diff 继续变大。
- 32/64 位 `{nf} shift, cl` 与 NASM 字节不同（NASM 发 `shlx`），
  矩阵必须保留 `gap` 标签；使用者若对照 NASM 输出会看到 3/4 字节差异。
- `not {nf}` 与 NASM 的「静默忽略」不同（本仓报错），
  需在 `syntax-v0.1.md` §9.7 与矩阵中同时登记。

## 7. 复审触发条件

- SDM 或 NASM 后续版本确认 32/64 位 `{nf} shift, cl` 的 EVEX 编码，
  或确认该形状不允许 NF（届时改 D6 与矩阵标签）。
- `test` 出现 EVEX 形式。
- 一元/移位族需要 REX2 或 NDD 形状（另开 ADR/TC）。

## 8. 与既有 ADR 的关系

- **ADR-0174**：`NFOK`/`SEL`/`{evex}`/`{nf}` 语义不变；
  本 ADR 把 `NFOK` 扩到一元（除 `not`）与全部移位。
- **ADR-0175**：本批全部是两操作数以内的 EVEX，不新增 role。
- **ADR-0176**：复用 `rN/mN!` 的「内存必须显式宽度」
  语义；本批不新增立即数后缀。
- **ADR-0178**：沿用批次五的 NF 分组思路；
  `not` 与 `adc`/`sbb` 同属「有 EVEX 但无 NFOK」。
- **ADR-0002/0003**：不新增编码种类；生成物一律重生成。

## 9. 依据

- `docs/adr/0174-apx-integer-nf-add.md` §2/§3
- `docs/adr/0175-apx-add-three-operand-nd.md` §3
- `docs/adr/0176-apx-add-immediate-shapes.md` §3
- NASM 3.02 `-f bin` 实测（探针 `temp/probe_b6*.asm`，不入库）
