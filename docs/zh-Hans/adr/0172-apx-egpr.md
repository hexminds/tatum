---
title: APX EGPR R16–R31 接入（ADR-0170 批次三）
adr_id: ADR-0172
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0172 APX EGPR R16–R31 接入

- **状态**：Accepted（2026-12-02T01:51:08+08:00 用户经选项卡片选定「EGPR R16–R31」，
  2026-12-02T02:23:34+08:00 确认「按方案开工」；
  2026-12-02T03:05:00+08:00 实施完成，删去「待写码」措辞）
- **日期**：2026-12-02
- **影响范围**：`tools/regs.dat`、`src/lang_asm.c`、
  `src/lang_disasm.c`、生成表、`tests/`、`docs/`
- **相关**：ADR-0170（三批边界与 D6）、ADR-0171（REX2 两条）、
  ADR-0054（取证层级）、ADR-0003（生成物）、ADR-0115（候选不等于缺陷）

## 1. 背景与问题

TC-230（EVEX map4 四条）与 TC-231（REX2 两条）都已落地，
审计候选从 20 降到 14。APX 栈操作族剩下的缺口是 EGPR R16–R31：
当前 `regs.dat` 只有 r0–r15，
编码侧两处显式拒绝高位 GPR（`emit_rex2_form()` 的 `code < 16`、
`render_reg()` 的 `code > 15`），
EVEX map4 的 P0/P2 扩展位也只按 R0–R15 解释。
本批按 ADR-0170 D6 把 R16–R31 接入既有四条 map4 与两条 REX2 形式，不新增助记符、不改能力键。

## 2. 取证（NASM 3.02，`-f bin`，`bits 64`）

探针 `temp/probe_apx_egpr.py`，产物 `temp/probe-apx-egpr/`。

| 源码 | 字节 |
| --- | --- |
| `push2 r16, r17` | `62 fc 7c 10 ff f1` |
| `push2 r17, r16` | `62 fc 74 10 ff f0` |
| `push2 r16, r16` | `62 fc 7c 10 ff f0` |
| `push2 r31, r31` | `62 dc 04 10 ff f7` |
| `push2 rax, r16` | `62 fc 7c 18 ff f0` |
| `push2 r16, rax` | `62 f4 7c 10 ff f0` |
| `push2p r16, r17` | `62 fc fc 10 ff f1` |
| `pop2 r16, r17` | `62 fc 7c 10 8f c1` |
| `pop2p r16, r17` | `62 fc fc 10 8f c1` |
| `pushp r16` | `d5 18 50` |
| `pushp r31` | `d5 19 57` |
| `popp r31` | `d5 19 5f` |

与 R0–R15 基线（`push2 rax,rbx`=`62 f4 7c 18 ff f3`）对照，可推出：

- **EVEX map4**：vvvv（首操作数）的 bit4 在 P2 bit3（V'，补码：
  `r16`/`r31` 时该位从 1 变 0）；ModRM.rm（次操作数）的 bit3 在 P0 bit5（B3，
  补码，`r31` 时从 1 变 0），bit4 在 **P0 bit3**（`r16`/`r31` 时从 0 变 1，
  与 P0 低半字节的 map 值 4 合成 `0x0C`）。
  P1 的低 4 位仍是 `~vvvv & 0xF`，ModRM.rm 低 3 位仍是寄存器号低三位。
- **REX2**：payload 从 `0x08 | reg[3]` 扩成
  `0x08 | reg[3] | (reg[4] << 4)`，即 `08/09`（R0–15）与
  `18/19`（R16–31）；操作码仍是 `50|58 + reg[2:0]`。
- **宽度**：NASM 拒 `push2 r16d,r17d`、`push2 r16w,r17w`、
  `push2 r16b,r17b` 与 `pushp r16d/w/b`；本族只接受 r64 名字，
  不引入 r16d/r16w/r16b 别名。`{rex2} pushp r16` 与默认字节相同。

## 3. 设计决策

**D1 — `regs.dat` 只加 r16–r31 的 r64 名字，第五列挂 `apx`。
** 每行形如 `r16 8 16 <apx>`；`gen_cpu_tables.py` 已支持 code 0..31，
生成表新增 16 个 `RegDef`。不加 `r16d`/`r16w`/`r16b`：
NASM 在本族拒收这些写法，全局加入会让其它指令误收高位 GPR。
`cpu apx` 之外这些名字按既有寄存器门控路径拒绝，不静默可用。

**D2 — EVEX map4 编码按实测改扩展位落点。
** `emit_evex_prefix()` 目前只 OR `p0_ext & 0xF0`，
map4 的 rm bit4 需要 P0 bit3，故掩码放宽到 `0xF8`；
`emit_evex_modrm()` 计算 rm 高位时，map==4 的 bit4 走 `0x08`，
向量 rm 仍走原有 `0x40`（不影响既有 AVX-512 形式）。vvvv 的 bit4 已由 P2 bit3 承载，
无需新增字段。ModRM 低 3 位已按 `code & 7` 发射，不改。

**D3 — REX2 放开高位寄存器。** `emit_rex2_form()` 去掉 `code < 16` 上限，
payload 公式加上 `(code & 16) << 0` 等价的 bit4（即 `0x10`），
上限改为 `code <= 31`。
反汇编 `parse_rex2()` 接受 payload `08/09/18/19`，
按 `reg = (opc & 7) | ((payload & 1) << 3) | (((payload >> 4) & 1) << 4)`
还原。

**D4 — 反汇编只在 APX 上下文放行 GPR code>15。
** `render_reg()` 现以 `r->code > 15` 一律拒绝；
给 `RegRef` 增加 `apx` 标志（默认 0），仅 `render_kind12()`
与 EVEX map4 的 GPR 渲染路径置 1。这样 `render_reg()` 的签名与所有既有调用点不变，
非 APX 指令不会突然渲染出 r16–r31。`parse_evex()` 在 map4
下把 P0 bit3 还原为 rm bit4、P2 bit3 还原为 vvvv bit4。

**D5 — 门控与负例。** R16–R31 只在 `cpu apx` 下可用；
`bits 32/16`、非 r64 别名、内存/立即数/零或双操作数仍按 TC-230/TC-231 的口径拒绝。
`d5 18 50` / `62 fc 7c 10 ff f1`
这类字节在 `cpu apx` 之外按既有能力门控处理，不得静默编出。

**D6 — 审计计数预期不变。** 覆盖审计模板只用 R0–R15，
本批不新增助记符/形式/能力键，候选仍为 14、两侧成功仍为 1264；
验证重点是矩阵、单测与往返，不靠审计数字下降证明落地。

**D7 — EGPR 作内存基址/变址在入口拒绝（实现期新增）。** `regs.dat` 是全局名字表，
加了 `r16`–`r31` 之后 `mov rax, [r16]` 这类写法会被任何内存形式接受，
而 `emit_modrm()` 只发 `code & 7`，会静默编成 `[rax]`。
§6 已把「EGPR 进入内存寻址」列为需另立 ADR 的口子，但不能留给静默错码：
在 `dispatch_insn()` 统一入口检查 OP_MEM 的
base/index（只限宽度 1/2/4/8 的通用寄存器，VSIB 的向量变址本来就能到 31），
命中即报新诊断 `AS264`。这条不是偏离——它是 §6 留白的落地方式。

## 4. 被否决的方案与理由

- **加入 r16d/r16w/r16b 别名**：NASM 在本族拒收，
  且 `regs.dat` 是全局名字表，加入后会打开其它指令的非预期编码路径。
- **沿用向量 rm 的 P0 bit6 表达 GPR bit4**：
  NASM 实测 map4 用 P0 bit3，照搬向量路径会得到不同的字节。
- **给所有 GPR 渲染放开 code>15**：
  会让普通 EVEX/GPR 指令把非法高位寄存器解成 r16–r31，破坏「解码结果能重编」的往返判据。
- **把 EGPR 并进 TC-231**：两路编码位与寄存器门控互相牵连，
  混在一卡会让红/绿阶段无法定位失败层，也违反 ADR-0170 的拆批约定。

## 5. 负面后果

- `emit_evex_prefix()` 的掩码放宽会影响所有 EVEX 形式；
  虽因既有 `p0_ext` 的 bit3 恒为 0 而字节不变，仍须靠全量对拍与 golden 确认。
- `RegRef` 增字段与 `render_reg()` 的 APX 分支是跨解码路径的改动，
  漏置标志会让 R16–R31 解不出来，误置则会让非法字节被接受。
- 生成表新增 16 个寄存器定义，`lang_cpu_tables.h` 的寄存器计数变化；
  任何依赖该计数的文档数字都要同步。

## 6. 复审触发条件

- 若以后 APX 其它指令族的 EVEX map4 扩展位与 §2 不同，
  本 D2 的特判必须改为按形式声明的数据字段，而不是继续写死 `map == 4`。
- 若 NASM 后续接受 r16d/r16w/r16b 形式的栈操作，
  D1 需重新取证并明确这些别名只在哪些形式下可用。
- 若 EGPR 进入内存寻址（base/index=r16–r31），
  当前 `emit_modrm()` 只取 `code & 7`，必须另立 ADR 处理 X'/B' 位，不能复用本 D2。

## 7. 验证方式

- 红阶段：先加 11 条 `tc232-*` 矩阵正例（§2 表内全部字节）
  与 `test_lang_asm.c` / `test_lang_disasm.c` 用例，
  实测 23 项汇编失败、8 项反汇编失败、11 条矩阵不符。
- 绿阶段逐字节期望：§2 表所有行，另加 `pushp r24`、`popp r16`、
  `push2 rax,r16` 与 `push2 r16,rax` 的边界。
- 负例：`push2 r16d,r17d`、`pushp r16w`、`bits 32`、
  `cpu x86-64` 下的 R16–R31、`push2 [r16]`、`pushp r16, r17`。
- 门禁：生成物 `--check`、审计 `--check`、Debug/Release CTest 284/284 且 0 warning、
  三判据不退化、文档门禁与 `git diff --check`。
- 绿阶段实测：`test_lang_asm` 12911→**12949**、
  `test_lang_disasm` 7923→**8023**；矩阵 1319→**1330**（1306 `same`、
  不符 0）；`REGS[]` 212→**228**；诊断码 504→**505**（覆盖 882/882）；
  审计 1264/14/599 与 `--check` 均不变。
  两次全量各出现一次 golden 写盘瞬态（`golden_define_param`、
  `golden_disasm_unknown_bytes`），单跑与整轮重跑均 284/284，判为 `-j 16` 下的写盘竞争。
