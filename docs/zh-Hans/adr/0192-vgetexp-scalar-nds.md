---
title: 标量 `vgetexpss`/`vgetexpsd` 改为 SDM 的三操作数 NDS
adr_id: ADR-0192
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0192 标量 `vgetexpss`/`vgetexpsd` 改为 SDM 的三操作数 NDS

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围 = 本 ADR D1–D4 与 TC-255；
  取代 ADR-0146 D4 中「既有 `vgetexpss/sd` 的两操作数口径不动」的部分）
- **日期**：2026-12-02
- **影响范围（确认后）**：`tools/insns.dat`、`tools/xref_access.dat`、
  `src/lang_insn_tables.h`（重新生成）、`tests/`、
  `docs/`；改两条既有数据行的操作数签名与编码（旧两操作数写法的字节不再产生）
- **相关**：ADR-0146 D4（`vgetexpsh` 按三操作数，旧两条另案评估）、
  ADR-0048（AVX-512 补口，`vgetexpss/sd` 首次登记）、
  ADR-0065 D2（xref 访问分类）、ADR-0074 §4.2（NASM 接受面差异）

## 1. 背景与问题

`vgetexpss`/`vgetexpsd` 在 TC-048 首次登记时按**两操作数**建模：

```
vgetexpss   xmm,xmm/m32   EVEX.LIG.SAE.66.0F38:43/r.T4
vgetexpsd   xmm,xmm/m64   EVEX.LIG.W.SAE.66.0F38:43/r.T8
```

即 EVEX.vvvv 保留，源码只写目的与源。该口径被 `syntax-v0.1.md` §9.7 当作「本实现按 SDM」
的判据，并在 `comparison/nasm-gap-analysis` §7 中登记为与 NASM 的差异。
ADR-0146 D4 复核 `vgetexpsh` 时发现 SDM 与 NASM 都是三操作数，
但当时把旧两条留作「既有已注册偏离、另案评估」。

本批实测确认旧口径是**错误建模**，不是有意的方言选择：

| 源码（`bits 64`） | 改动前 tatum | NASM 3.02 |
| --- | --- | --- |
| `vgetexpss xmm0, xmm1, xmm2` | `AS081`（expects 2） | `62 F2 75 08 43 C2` |
| `vgetexpsd xmm3, xmm4, xmm5` | `AS081`（expects 2） | `62 F2 DD 08 43 DD` |
| `vgetexpss xmm0, xmm1` | `62 F2 7D 08 43 C1` | 拒绝（`invalid combination`） |
| `vgetexpsd xmm0, xmm1` | `62 F2 FD 08 43 C1` | 拒绝 |

SDM 的 `VGETEXPSS` 是 `xmm1, xmm2, xmm3/m32`、
`EVEX.NDS.128.66.0F38.W043 /r`；`VGETEXPSD` 加 W1，
同为 NDS。旧字节的 vvvv 字段是 1111，按 NDS 解码即源寄存器 0：
`62 F2 7D 08 43 C1` 被 iced-x86 解成 `vgetexpss xmm0, xmm0, xmm1`。
也就是说，旧实现只在 `xmm0` 恰为期望源寄存器时才算对，
其余情况**静默算了另一个操作数**——这是编码错误，不是「保留 vvvv」的合法变体。

## 2. 取证

- **SDM**：`VGETEXPSS`/`VGETEXPSD` 的操作数表均为
  `xmm1, xmm2,xmm3/m32|m64`，编码含 `NDS`，元组 `T4`/`T8`。
- **NASM 3.02（`-f bin`，`bits 64`）**：四张三操作数用例给出上表字节，
  内存形式 `vgetexpss xmm0, xmm1, dword [rax]` = `62 F2 75 08 43 00`、
  `vgetexpsd xmm3, xmm4, qword [rax]` = `62 F2 DD 08 43 18`；
  两操作数写法一律 `invalid combination of opcode and operands`。
- **iced-x86**：`62 F2 7D 08 43 C1` → `vgetexpss xmm0, xmm0, xmm1`；
  `62 F2 75 08 43 C2` → `vgetexpss xmm0, xmm1, xmm2`。
  前者证明旧字节并不是「无第三操作数」，而是「第三操作数恰好是 xmm0」。

## 3. 决策

**D1 — 两条数据行改为三操作数 NDS，并标 NOOPT。
** 操作数表改为 `xmm,xmm,xmm/m32` / `xmm,xmm,xmm/m64`，
编码规格分别改为 `EVEX.NDS.LIG.SAE.NOOPT.66.0F38:43/r.T4`
与 `EVEX.NDS.LIG.W.SAE.NOOPT.66.0F38:43/r.T8`。
其余字段（能力键 `avx512f`、元组、SAE）不变；`vgetexpsh` 已是同构写法，
作为对照。`NOOPT` 关闭 NASM 方言的「省略中位操作数」展开——该展开按 `role` 是否非零泛化，
若不标，`--syntax nasm` 会把 `vgetexpss xmm0, xmm1`
悄悄补成 `xmm0, xmm0, xmm1`，而 NASM 对这条指令明确拒绝两操作数。

**D2 — 旧两操作数写法改为拒收。** 与 NASM/SDM 一致，
不保留兼容别名。两操作数写法落到既有的操作数个数诊断（`AS081`），不新增诊断码。

**D3 — xref 分类改为 `- - r`。
** 第 2 个操作数是 NDS 寄存器源，不可能是内存；
第 3 个操作数才是可访存位置。与 `vgetexpsh` 的 `- - r` 一致。

**D4 — 反汇编随数据行自动改为三操作数。** 旧字节流仍可解码并往返：
`62 F2 7D 08 43 C1` 渲染为 `vgetexpss xmm0, xmm0, xmm1`，
再汇编回原字节。不手改生成表，只重新生成 `src/lang_insn_tables.h`。

## 4. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 保留两操作数作为兼容别名，同时接受三操作数 | 两操作数写法的字节在语义上依赖 vvvv=0，用户写 `xmm1` 却得到 `xmm0`；保留它等于把静默错码固化成合同。SDM 与 NASM 也都不接受。 |
| 只改汇编器接受面，数据行继续两操作数 | 编码路径必须知道第 2 个操作数写进 vvvv；不改数据行就无法表达 NDS，只能再写一套硬编码，违反 INV-03。 |
| 新增一条三操作数行、旧行保留在后 | 同一助记符下两行签名不同，默认匹配会先命中旧行，三操作数写法仍被拒；且反汇编会出现二义。 |
| 同时给两操作数写法加弃用警告 | 该写法从来没有过合法语义（除 xmm0 巧合），不是需要迁移的既有用户代码；新增警告码会扩大用户可见接口而无收益。 |

## 5. 后果

**正面**

- 两条指令与 SDM/NASM 三操作数口径一致，
  不再产生「源寄存器被静默换成 xmm0」的错码；
- 可与 NASM 逐字节对拍，
  `comparison/nasm-gap-analysis` §7 的已知差异行关闭；
- 不新增助记符、能力键、类型词、诊断码或编码种类，
  改动只落在两条数据行、两条 xref 与生成表。

**负面**

- 旧两操作数写法从接受变拒收，
  属语言可见行为变更（已按 L2 走 ADR 与任务卡）；
- 手册/文档中「`vgetexp*` 标量形式是两操作数」的旧表述需要同步改写，
  `vreduce*`/`vrndscale*` 仍是两操作数，不能一并类推。

## 6. 复审触发条件

- SDM 对 `VGETEXPSS`/`VGETEXPSD` 的操作数表或 NDS 属性修订；
- NASM 改变两/三操作数接受面或字节；
- 同一族的 `vreduce*`/`vrndscale*` 也需要重新核对操作数口径；
- 反汇编对 vvvv=0 的渲染规则调整（会影响旧字节的文本表达）。

## 7. 依据

- 现状：`tools/insns.dat` 的 `vgetexpss`/`vgetexpsd` 两行、
  `tools/xref_access.dat` 的对应两条、
  `tests/unit/test_lang_asm.c` 的 TC-048 用例。
- 取证：NASM 3.02 `-f bin`（`temp/tc255/*.asm`，
  不入库）与 iced-x86 1.22 回读，字节见 §1、§2。
- 关闭对象：ADR-0146 D4 的「旧 `vgetexpss`/`vgetexpsd` 的两操作数口径与字节不动」、
  `comparison/nasm-gap-analysis` §7 的对应行、
  `development-status.md` 未完成事项中的「标量两操作数口径」行。
