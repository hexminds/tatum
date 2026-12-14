---
title: 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位
adr_id: ADR-0193
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0193 标量 `vreduce*`/`vrndscale*` 改为三操作数 NDS，并收口标量 `vgetmant*`/`vgetexpsh` 的省略中位

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；范围 = 本 ADR D1–D4 与 TC-256；
  修订 ADR-0192 §5 负面中「`vreduce*`/`vrndscale*` 仍是两操作数」一句，
  以及 ADR-0140（TC-197）对 `vreducesh`/`vrndscalesh` 的 vvvv 保留口径）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、
  `tools/xref_access.dat`、`src/lang_insn_tables.h`（重新生成）、
  `tests/`、`docs/`；改六条既有数据行的操作数签名与编码（旧三操作数写法的字节不再产生），
  另给四条标量行加 `NOOPT`（收窄 NASM 方言的省略中位展开）
- **相关**：ADR-0192（`vgetexpss/sd` 的三操作数修正；
  本批补齐同类）、ADR-0140（FP16 归约/缩放首次登记的两操作数口径）、
  ADR-0131（标量 `vgetmant` 首次登记）、
  ADR-0074 D3（NASM 可省略操作数）、ADR-0065 D2（xref 访问分类）

## 1. 背景与问题

`vreducess/sd`、`vrndscaless/sd` 与 FP16 的
`vreducesh`/`vrndscalesh` 自登记起按**三操作数**建模（目的、源、imm8），EVEX.vvvv 保留：

```
vreducess   xmm,xmm/m32,imm8  EVEX.LIG.66.0F3A:57/r+ib.T4
vreducesh   xmm,xmm/m16,imm8  EVEX.LIG.NP.0F3A:57/r+ib.T2
```

但 SDM 的 `VREDUCESS`/`VREDUCESD`/`VREDUCESH` 与
`VRNDSCALESS`/`VRNDSCALESD`/`VRNDSCALESH` 都是**三操作数 NDS**：
`xmm1, xmm2, xmm3/m32|m64|m16, imm8`。
旧口径把 vvvv 固定为 1111，即第三操作数恒为 `xmm0`；源码写 `xmm1` 时结果静默换源。
这与 TC-255 修正前的 `vgetexpss/sd` 是同一种错误建模。

同一批实测还发现反方向的偏差：`vgetmantss/sd/sh` 与 `vgetexpsh` 的数据行已经正确写成三操作数 NDS，
但没标 `NOOPT`。`--syntax nasm` 的省略中位展开会把
`vgetmantss xmm0, xmm1, 3` 静默补成 `xmm0, xmm0, xmm1, 3`，
而 NASM 3.02 对这几条明确拒绝两/三操作数简写。

## 2. 取证

**SDM**：六条归约/舍入标量的操作数表均为三个寄存器位置加 imm8，
编码含 `xmm2` 写入 vvvv 的 NDS 属性；元组 `ss→T4`、`sd→T8`、`sh→T2`。

**NASM 3.02（`-f bin`，`bits 64`）**：

| 源码 | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vreducess xmm0, xmm1, xmm2, 3` | `AS081`（expects 3） | `62 F3 75 08 57 C2 03` |
| `vreducess xmm0, xmm1, dword [rax], 3` | `AS081` | `62 F3 75 08 57 00 03` |
| `vreducesd xmm3, xmm4, xmm5, 2` | `AS081` | `62 F3 DD 08 57 DD 02` |
| `vrndscaless xmm0, xmm1, xmm2, 1` | `AS081` | `62 F3 75 08 0A C2 01` |
| `vrndscalesd xmm3, xmm4, xmm5, 4` | `AS081` | `62 F3 DD 08 0B DD 04` |
| `vreducesh xmm0, xmm1, xmm2, 3` | `AS081` | `62 F3 74 08 57 C2 03` |
| `vrndscalesh xmm0, xmm1, word [rax], 1` | `AS081` | `62 F3 74 08 0A 00 01` |
| `vgetmantss xmm0, xmm1, xmm2, 3` | 已接受 | `62 F3 75 08 27 C2 03` |
| `vgetexpsh xmm0, xmm1, xmm2` | 已接受 | `62 F6 75 08 43 C2` |

**省略中位（`--syntax nasm`）**：

| 源码 | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vreducess xmm3, xmm4, 3` | `62 F3 7D 08 57 DC 03`（vvvv=0） | `62 F3 65 08 57 DC 03`（vvvv=3） |
| `vrndscaless xmm3, xmm4, 1` | `62 F3 7D 08 0A DC 01`（vvvv=0） | `62 F3 65 08 0A DC 01`（vvvv=3） |
| `vgetmantss xmm0, xmm1, 3` | `62 F3 7D 08 27 C1 03`（vvvv=0） | 拒绝 |
| `vgetexpsh xmm3, xmm4` | `62 F6 65 08 43 DC`（vvvv=3） | 拒绝 |

归约/舍入的简写在 NASM 侧是合法的「目的兼作中位源」，省略后 vvvv 应取 **目的寄存器**；
旧的行把 vvvv 保留成 0，只有目的恰为 `xmm0` 时才碰巧相同。
`vgetmant*`/`vgetexpsh` 则相反：NASM 不提供该简写，tatum 不应自行发明。

## 3. 决策

**D1 — 六条归约/舍入标量改为四操作数 NDS，不标 `NOOPT`。
** `vreducess/sd`、`vrndscaless/sd` 改为
`xmm,xmm,xmm/m32|m64,imm8`，
`vreducesh`/`vrndscalesh` 改为 `xmm,xmm,xmm/m16,imm8`；
编码规格加 `NDS`，其余（能力键、元组、pp、W）不变。不标 `NOOPT`，
让 NASM 方言的省略中位展开继续生效：展开把目的复制到第二操作数，vvvv 即目的，与 NASM 的简写字节一致。

**D2 — `vgetmantss/sd/sh` 与 `vgetexpsh` 补 `NOOPT`。
** 这四条已是三操作数 NDS；标 `NOOPT` 后省略中位展开不适用，
`--syntax nasm` 下的简写按操作数个数诊断拒收，与 NASM 的接受面一致。
`vgetexpss/sd` 已由 ADR-0192 标过，本批不动。

**D3 — 六条 xref 改为 `- - r -`。** 第二操作数是 NDS 寄存器源，
第三操作数才是可访存位置；末尾 imm8 为 `-`。
`vgetmant*`/`vgetexpsh` 的 xref 已经是四/三位的 `-`/`r` 组合，不变。

**D4 — 反汇编随数据行自动跟随。** 归约/舍入改为渲染三个寄存器位置；
旧字节（vvvv=0）重解为 `xmm0` 源并可原样往返。不手改生成表，
只重新生成 `src/lang_insn_tables.h`。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 保留三操作数旧写法作兼容别名，同时接受四操作数 | 旧写法的字节语义是 vvvv=0，用户写 `xmm1` 却得到 `xmm0`；保留它等于把静默错源固化成合同。SDM 与 NASM 都不接受。 |
| 六条归约/舍入也标 `NOOPT` | NASM 对这几条**接受**「目的兼中位」的简写，且展开后字节逐字节相同；标 `NOOPT` 会拒收 NASM 合法的写法，制造新差异。 |
| 只改数据行，不给 `vgetmant*`/`vgetexpsh` 标 `NOOPT` | NASM 方言会把不存在的简写静默补成 `xmm0` 源；矩阵无法登记为 `same`，只能留成隐藏差异。 |
| 拆成两个 ADR/两批（归约修正、NOOPT 收口） | 两者是同一根因（操作数模型与可省略标记），合批才能让矩阵与文档一次对齐；拆开会让中间态同时存在两类差异。 |

## 5. 后果

**正面**

- 六条归约/舍入与 SDM/NASM 的三操作数口径一致，
  不再产生「源被静默换成 xmm0」的错码；
- NASM 方言的合法简写仍可用，
  且省略后的 vvvv 取目的寄存器，字节与 NASM 相同；
- `vgetmant*`/`vgetexpsh` 的接受面与 NASM 对齐；
- 不新增助记符、能力键、类型词、诊断码或编码种类，
  改动只落在数据行、xref 与生成表。

**负面**

- 默认方言下六条归约/舍入的三操作数旧写法从接受变拒收，四操作数从拒收变接受，
  属语言可见行为变更（已按 L2 走 ADR 与任务卡）；
- `--syntax nasm` 下 `vgetmant*`/`vgetexpsh` 的简写从接受变拒收；
- 旧字节仍可解码（第三操作数渲染为 `xmm0`）并往返，不破坏既有二进制。

## 6. 复审触发条件

- SDM 对六条指令的操作数表或 NDS 属性修订；
- NASM 改变归约/舍入的简写接受面，或改变 `vgetmant*`/`vgetexpsh` 的简写；
- 反汇编对 vvvv=0 的渲染规则调整（会影响旧字节的文本表达）。

## 7. 依据

- 现状：`tools/insns.dat` 的六条归约/舍入行、四条 `vgetmant*`/`vgetexpsh` 行，
  `tools/xref_access.dat` 对应条目，
  `tests/unit/test_lang_asm.c` 的 TC-048/TC-197/TC-203/TC-204 用例。
- 取证：NASM 3.02 `-f bin`（`%TEMP%/tc256_probe/*.asm`，不入库），字节见
  §2。
- 关闭对象：ADR-0192 §5 负面的「`vreduce*`/`vrndscale*` 仍是两操作数」、
  `design-insn-tables.md` 中「vvvv 保留（role=0）」
  的旧记录、`syntax-v0.1.md` §9.7 的旧口径。
