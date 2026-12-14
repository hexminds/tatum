---
title: 反汇编对 EVEX 128/256 位强制形式输出 {evex}
adr_id: ADR-0195
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-02
source_of_truth: false
---

# ADR-0195 反汇编对 EVEX 128/256 位强制形式输出 `{evex}`

- **状态**：Accepted（2026-12-02 用户要求「继续开发」；
  范围 = 本 ADR 与 TC-258）
- **日期**：2026-12-02
- **影响范围（确认后）**：`src/lang_disasm.c`、
  `tests/unit/test_lang_disasm.c`、`docs/design-disassembler.md`、
  `docs/`；不改 `tools/insns.dat`、生成表、汇编器与任何编码字节
- **相关**：ADR-0053（反汇编器与往返判据）、
  ADR-0174 D6（APX 用 `{evex}` 保住往返）、ADR-0194 D3（TC-257 登记该边界）、
  `docs/design-disassembler.md` §7.2 / §8

## 1. 背景与问题

反汇编的根本判据是「输出能被 tatum 重新汇编出**相同字节**」
（ADR-0053）。EVEX 128/256 位的强制形式与 VEX 形式操作数签名相同，
反汇编文本却不写 `{evex}`，重编按默认选择落回 VEX：

| 字节（`bits 64`） | 现行文本 | 重编结果 |
| --- | --- | --- |
| `62 F1 6C 08 58 CB` | `vaddps xmm1, xmm2, xmm3` | `C5 E8 58 CB`（VEX，4 字节） |
| `62 F3 75 08 44 C2 03` | `vpclmulqdq xmm0, xmm1, xmm2, 0x3` | `C4 E3 71 44 C2 03`（VEX，6 字节） |
| `62 F1 6E 08 58 CB` | `vaddss xmm1, xmm2, xmm3` | `C5 EA 58 CB`（VEX，4 字节） |

在文本前加 `{evex}` 后重编逐字节相同（实测：`62 F1 6C 08 58 CB`、
`62 F3 75 08 44 C2 03`、`62 F1 6E 08 58 CB` 均原样还原）。
因此这不是题面问题，而是反汇编输出缺一个编码选择装饰符。TC-257 / ADR-0194 D3
把该边界登记在 `design-disassembler.md` §8，并约定要修需另开 ADR。

## 2. 决策

**D1 — 满足下列全部条件时，在助记符前写 `{evex} `：**

1. 解码到的形式是 EVEX（kind 6），且不是 APX map4 的既有分支；
2. `EVEX.aaa == 0`、`EVEX.z == 0`、`EVEX.b == 0`——没有掩码、
   零合并、广播/舍入装饰符；这些装饰符本身已经把重编钉在 EVEX 上；
3. `LL ∈ {0,1}`（128/256）；`LL = 2` 是 512 位，VEX 编不出，不需要；
4. 同一助记符存在**操作数签名兼容**的 VEX（kind 0）
   形式——签名兼容按 §3 的保守判据；
5. 所有操作数寄存器编号 ≤ 15——高寄存器（`xmm16`–`zmm31`）
   只能由 EVEX 编码，默认重编已经落 EVEX，不必再写装饰符。

**D2 — 「签名兼容」保守判定，允许过度写 `{evex}`。
** 逐个操作数比较 `INSN_OP_DESCS`：类型族相同、向量/GPR 宽度可容纳、
固定寄存器码相同、实际是内存时 VEX 描述符允许内存。k 目标与 VEX 向量目标类型族不同，
故 `vcmpps k0, xmm1, xmm2, 0` 这类 EVEX-only 形状不写 `{evex}`。
判据宁可多写（文本稍长，字节仍对），不能漏写（往返失败）。

**D3 — 判定在运行期由派生数据完成，不改生成器与生成表。
** `InsnDef` 的 `first_form` / `n_forms` 已经给出同一助记符的全部形式，
扫描其中的 kind 0 行即可；不新增 `InsnForm` 字段，
不重新生成 `src/lang_insn_tables.h`。

**D4 — TC-257 的 3 条 `no_rt` 改回往返验证**，
并删除 `design-disassembler.md` §8.1 里「EVEX 128/256 强制形式」
这条边界说明。`{evex}` 是源码层已有的合法写法，不需要新增语法。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 所有 EVEX 128/256 一律写 `{evex}` | `vcmpps k0, …`、`ymm16+` 一类本来只能编 EVEX，装饰符纯属噪音；给每个形式加字段也只能得到同一结论。 |
| 只在助记符级判断「有没有 VEX 行」 | 会把 k 目标、EVEX-only 形状也标上，输出明显失真；签名兼容检查成本只有同 def 的形式数（个位数）。 |
| 生成器为每条 EVEX 行预计算 `need_evex` 字段 | 需要改生成器、重生成表与 `--check`，收益仅是省一次线性扫描；派生信息不应固化进生成物（ADR-0003 的反向）。 |
| 改汇编器默认优先选 EVEX | 会改变默认源码的字节与长度，破坏 NASM 一致性与全部既有 Golden（同 ADR-0194 否决项）。 |
| 维持现状，只在文档登记边界 | TC-257 已登记过一次；本批目标就是消除它，继续登记等于承认往返判据对 EVEX 短形式失效。 |

## 4. 后果

**正面**

- EVEX 128/256 位的无装饰符形式重新可往返，
  `--disasm` 与 `tatum-dbg` 的 `U` 输出可被自己的汇编器还原；
- 与 APX 的 `{evex}` 处理口径统一（ADR-0174 D6）；
- 只改反汇编文本，汇编器行为、编码字节、数据表与生成物零变化。

**负面**

- 若干既有解码期望文本与 `design-disassembler.md` §8.1 的边界计数变化；
- 「签名兼容」是保守判定，
  个别本可省略 `{evex}` 的文本会多写一个装饰符（不影响字节）；
- 依赖数据表「同一助记符 VEX 行在前」的既有默认选择；
  若将来把 EVEX 行前置，本规则只会让文本更明确，不产生错误字节。

## 5. 复审触发条件

- VEX/EVEX 的默认选择规则（行序或能力门控）改变；
- 新增 EVEX 与 VEX 同签名但编码语义不同的助记符；
- `{evex}` 装饰符的接受面或语法改变；
- 反汇编往返判据从「字节相同」改为其他口径。

## 6. 依据

- 现状：`src/lang_disasm.c` 的 `render_kind6()` 只在 APX map4 上写 `{evex}`；
  `src/lang_asm.c` 的 `enc_evex` 过滤只选 kind 6 形式。
- 取证：`tatum --disasm` 与 `--format bin` 对上述三组字节的正反向实测（2026-12-02，
  临时目录，不入库）；`{evex}` 重编字节与 SDM 编码一致。
- 验证位置：`tests/unit/test_lang_disasm.c` 的 EVEX
  解码与往返用例（含 TC-257 转正的 3 条）、
  `tests/compare_nasm/nasm_syntax_matrix.py` 的既有 `tc257-*`。
