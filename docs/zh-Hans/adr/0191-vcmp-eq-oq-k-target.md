---
title: NASM 方言：`vcmpeq_oq*` 的 k 目标形式（关闭接受缺口）
adr_id: ADR-0191
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0191 NASM 方言：`vcmpeq_oq*` 的 k 目标形式（关闭接受缺口）

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；范围 = 本 ADR D1–D4 与 TC-254；
  取代 ADR-0118 D3 的 `eq_oq` 排除说明与 ADR-0074 §4.2 的对应行）
- **日期**：2026-12-02
- **影响范围（确认后）**：`src/lang_asm.c`、`tests/`、`docs/`；
  **不改** `tools/insns.dat`、`tools/regs.dat`、任何生成表与既有编码字节
- **相关**：ADR-0118 D3（`eq_oq` 整族不入表，登记为接受缺口）、
  ADR-0074 §4.2（偏离清单的写法）、ADR-0115（接受面差异逐条登记）

## 1. 背景与问题

谓词比较别名（ADR-0118）把 46 个 token 里除 `eq_oq`
外的 45 个放进了 `CMP_PRED_TOKENS`，
理由是 `eq_oq` 的 VEX 形式（xmm/ymm 目标）在 NASM 3.02 上被拒绝，
而 tatum 也拒绝即可对齐。但 NASM 同时接受它的 **k 目标（EVEX）**形式：

| 源码（`bits 64`，`--syntax nasm`） | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vcmpeq_oqps k1, xmm0, xmm1` | `AS121` | `62 F1 7C 08 C2 C9 00` |
| `vcmpeq_oqps k1, ymm0, ymm1` | `AS121` | `62 F1 7C 28 C2 C9 00` |
| `vcmpeq_oqpd k2, zmm0, zmm1` | `AS121` | `62 F1 FD 48 C2 D1 00` |
| `vcmpeq_oqss k1, xmm0, xmm1` | `AS121` | `62 F1 7E 08 C2 C9 00` |
| `vcmpeq_oqsd k3, xmm0, xmm1` | `AS121` | `62 F1 FF 08 C2 D9 00` |
| `vcmpeq_oqps xmm0, xmm1, xmm2`（VEX） | `AS121` | 拒绝（`invalid combination of opcode and operands`） |

其余 45 个 token 的 k 目标形式早已随基础 `vcmpps` 的 EVEX
形式自动可用（ADR-0118 §1 事实 4），因此这是**仅 4 个名字**的接受缺口，
不是编码能力缺口。缺口登记在 ADR-0118 D3 与 ADR-0074 §4.2，长期未收口。

## 2. 取证

**NASM 3.02（`-f bin`，`bits 64`）**：

1. k 目标形式接受，编码见表 §1；四种类型（`ps`/`pd`/`ss`/`sd`）一致；
2. VEX 三操作数形式拒绝：`error: invalid combination of opcode and
   operands`；
3. 操作数个数固定为 3：`vcmpeq_oqps k1, xmm1`（省略中位）
   与 `vcmpeq_oqps k1, xmm0, xmm1, 0`（显式立即数）都被同一条错误拒绝。

**改动前本仓实测**（`tatum --syntax nasm`，`bits 64`）：
上述五种 k 目标写法全部报 `AS121 unsupported instruction`（`eq_oq` 不在谓词表）。

由此确认：该别名需要的是「只接受 k 目的」这一条**接受面约束**，
编码仍可走基础 `vcmpps` 的 EVEX 形式；不需要新增编码路径或数据表行。

## 3. 决策

**D1 — `eq_oq` 入谓词表，带 k-only 标志。
** 新增 `CMP_TOK_KONLY`（与 `CMP_TOK_VEX` 并置），
登记 `{"eq_oq", 0, CMP_TOK_VEX | CMP_TOK_KONLY}`。
它不置 `CMP_TOK_LEGACY`，
传统 SSE 的 `cmpeq_oqps` 仍不可用（与既有 8 个短名口径一致）。

**D2 — `InsnAlias` 增加 `k_only`。
** `cmp_alias_parse()` 按 token 的 `CMP_TOK_KONLY` 置位；
`pclmul_alias_parse()` 显式置 `false`。别名表中只有 `eq_oq` 为真。

**D3 — 分派处校验 k 目的。** 别名命中后、注入 imm8 之前：
若 `ca.k_only`，要求操作数恰为 3 个，
且第 1 个操作数是掩码寄存器（判据与 `OPK_KREG` 相同：`OP_REG`、
`width == 0`、非 `mmx`、非 `tmm`、`code <= 7`）；
不满足时仍报既有 `AS121 unsupported instruction`。
这样 VEX 形式（xmm/ymm 目标）保持改动前的拒收行为，不产生新的诊断码或文案。

**D4 — 关闭缺口。** `eq_oq` 的 k 目标形式由本 ADR 收口：
ADR-0118 D3 的「`eq_oq` 整族不入表」与 ADR-0074 §4.2 的对应行由本 ADR 取代，
`syntax-v0.1.md`、`design-insn-tables.md`、`development-status.md` 同步。
编码复用基础 `vcmpps` 的 EVEX 形式，`insns.dat`、生成器、反汇编零改动。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 给 `eq_oq` 只加 `CMP_TOK_VEX`，与其余 45 个 token 同样处理 | 会接受 `vcmpeq_oqps xmm0, xmm1, xmm2` 这类 VEX 写法，而 NASM 拒绝它；变成静默的接受面扩大。 |
| 为 4 个 k 目标名字另建静态别名表 | 与 ADR-0118 的解析式入口分叉，且仍需在分派处判断目的寄存器类别；多一套表只会多一处漂移点。 |
| 在 `insns.dat` 增加「隐含立即数 + k 目的」形式 | 与 ADR-0116/0118 同一否决理由：为别名扩编码规格会波及全部形式，反汇编也会多出二义。 |
| 让 k-only 只在 `--syntax=nasm` 下成立 | 其余 45 个 token 的 k 目标形式在两种方言下都可用；只对 `eq_oq` 加方言门控会让同一族名字的接受面随方言抖动，没有语义依据。 |
| 对 VEX 目的报新的专用诊断（如「只能用于掩码目的」） | 需要新增诊断码与文案、Golden 与文档，而 NASM 侧只是笼统拒绝；保持既有 `AS121` 不扩大用户可见接口。 |

## 5. 后果

**正面**

- 4 个 `vcmpeq_oq*` 名字的 k 目标形式与 NASM 逐字节相同，
  ADR-0118 D3 的已知接受缺口关闭；
- 不改数据表、生成表与任何既有编码字节，
  回归面只在别名分派的一个条件分支；
- VEX 形式的拒收行为与诊断码不变（仍 `AS121`），不引入新码。

**负面**

- 谓词表里出现第一个「接受面依赖目的操作数类别」的 token，
  解析结果多了一个 `k_only` 字段，后续新增同类 token 需要同时考虑这条分支；
- k 目标形式的操作数个数固定为 3，省略中位的 NASM 写法（`vcmpeq_oqps k1, xmm1`）
  与 NASM 一样被拒，
  但本仓报的是操作数个数不符而非 NASM 的 `invalid combination`；
- tatum 方言同步获得该 k 目标形式（与其余 45 个 token 一致），
  属语言可见行为变更，已按 L2 走 ADR 与任务卡。

## 6. 复审触发条件

- 基础 `vcmpps` 的 EVEX 形式或谓词立即数语义变更；
- NASM 后续版本接受 `vcmpeq_oq*` 的 VEX 形式；
- 谓词别名表新增其它「仅 k 目的」token，
  需要把 `k_only` 扩展成更一般的操作数类别约束；
- `OPK_KREG` 的掩码寄存器判据调整。

## 7. 依据

- 现状：`src/lang_asm.c` 的 `CMP_PRED_TOKENS`、
  `cmp_alias_parse()` 与别名分派处的 k 目的校验；`OPK_KREG` 的掩码寄存器判据。
- 取证：NASM 3.02 `-f bin`（`temp/tc254/*.asm`，
  不入库）对五种 k 目标写法给出 §1 的字节，
  对 VEX 形式与两种错误操作数个数报
  `invalid combination of opcode and operands`；改动前本仓全部 `AS121`。
- 关闭对象：ADR-0118 D3 的 `eq_oq` 排除说明、
  ADR-0074 §4.2 的「`vcmpeq_oq{ps,pd,ss,sd}` 的 k 目标形式」行。
