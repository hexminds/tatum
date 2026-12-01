---
title: P20 第三十批：x87 零操作数隐式形式
adr_id: ADR-0151
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0151 P20 第三十批：x87 零操作数隐式形式

- **状态**：Accepted（2026-12-01 用户确认「按方案开工」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（22 个形式）、`src/lang_insn_tables.h`（重新生成）、`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、`docs/development-log.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`（仅 `--check` 复核）、`.ai/sessions/`
- **相关**：ADR-0115（P20 补码流程）、ADR-0074（NASM 方言）、ADR-0122（x87 固定形式 `FIXED` 先例）、ADR-0054（取证层级）

## 1. 背景与问题

NASM 对 x87 栈寄存器指令接受**零操作数写法**，并按固定约定补出隐含的 `st(1)`（算术族补成 `p` 形式的 `st(1), st(0)`）。Tatum 当前只登记了显式寄存器/内存形式，零操作数输入一律被拒：

```
fadd  → error[AS081]: instruction 'fadd' expects 2 operands, got 0
fld   → error[AS081]: instruction 'fld' expects 1 operand, got 0
```

既有表里 `fcom`/`fcomp`/`fucom`/`fucomp`/`fxch`/`faddp` 一族与全部无操作数 x87 常量函数已经用 `void FIXED.<bytes>` 表达隐含操作数，本批把这套既有模式补齐到其余 22 个助记符。**不改编码器、匹配器、生成器与诊断码。**

## 2. 上游依据与实测字节

SDM 的 x87 指令页把 `st(1)` 作为省略操作数时的硬件默认（`FADD ST(1), ST(0)` 等），NASM 手册 F 章同样如此。按 ADR-0054 的取证层级，语义取 SDM，逐字节判据取 NASM 3.02。**22 个助记符全部实测通过**（`bits 64`，`nasm -f bin`）：

| 助记符 | NASM 字节 | 隐含语义 |
| --- | --- | --- |
| `fld` | `D9 C1` | `fld st(1)` |
| `fst` | `DD D1` | `fst st(1)` |
| `fstp` | `DD D9` | `fstp st(1)` |
| `fadd` | `DE C1` | `faddp st(1), st(0)` |
| `fmul` | `DE C9` | `fmulp st(1), st(0)` |
| `fsub` | `DE E9` | `fsubp st(1), st(0)` |
| `fsubr` | `DE E1` | `fsubrp st(1), st(0)` |
| `fdiv` | `DE F9` | `fdivp st(1), st(0)` |
| `fdivr` | `DE F1` | `fdivrp st(1), st(0)` |
| `ffree` | `DD C1` | `ffree st(1)` |
| `fcomi` | `DB F1` | `fcomi st(0), st(1)` |
| `fcomip` | `DF F1` | `fcomip st(0), st(1)` |
| `fucomi` | `DB E9` | `fucomi st(0), st(1)` |
| `fucomip` | `DF E9` | `fucomip st(0), st(1)` |
| `fcmovb` | `DA C1` | `fcmovb st(0), st(1)` |
| `fcmove` | `DA C9` | `fcmove st(0), st(1)` |
| `fcmovbe` | `DA D1` | `fcmovbe st(0), st(1)` |
| `fcmovu` | `DA D9` | `fcmovu st(0), st(1)` |
| `fcmovnb` | `DB C1` | `fcmovnb st(0), st(1)` |
| `fcmovne` | `DB C9` | `fcmovne st(0), st(1)` |
| `fcmovnbe` | `DB D1` | `fcmovnbe st(0), st(1)` |
| `fcmovnu` | `DB D9` | `fcmovnu st(0), st(1)` |

对照既有约定：`fcom`/`fcomp` 的零操作数形式就是 `D8 D1`/`D8 D9`（`st(1)`），与上表同构。NASM 只接受零操作数写法，不接受 `fadd st` 之外的其他隐含写法；`fld`/`fst`/`fstp`/`ffree`/`fcmov*` 补的是**栈寄存器**隐含操作数，不是 `p` 形式。

## 3. 决策

1. **新增 22 条 `void FIXED.<bytes>` 行**，位置紧贴各自族（`fld`/`fst`/`fstp` 在「装载与存储」，算术六条在「x87 算术」，`ffree`/`fcomi` 一簇在「比较与控制」，8 条 `fcmov*` 在「条件移动」）。
2. **沿用 `FIXED` kind**：隐含操作数编码在固定字节里，既有 `faddp void`/`fcom void` 已经如此；不新增编码种类、类型词、`BC` 标记或诊断码。
3. **能力键写 `-`**：与全部既有 x87 行一致（`x87` 只参与 CPU 型号闭包，不进数据行）。
4. **xref 仅需消歧**：零操作数形式没有可访存操作数，不需要新条目（生成器对无访存操作数的缺项写 `acc = 0`）；但 `fld`/`fst`/`fstp` 因此多出 0 操作数个数，既有条目须按生成器要求改写为 `fld:1`/`fst:1`/`fstp:1`，语义不变。
5. **反汇编文本随唯一数据源变化**：新增 `FIXED` 行以 rank 0 胜出且同字节按行序取靠前行，全部 22 个字节模式将渲染成零操作数写法（如 `D9 C1` 的 `fld` 而非 `fld st1`、`DE C1` 的 `fadd` 而非 `faddp`），重编字节不变。既有 DecCase 未钉住这些字节（已核查），新用例覆盖全部 22 条。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 让匹配器把零操作数当作显式操作数省略（`fadd` 落到 `fadd st`） | 会编出 `D8 C1`，与 NASM 的 `DE C1` 不同；且 `fld`/`fst` 的隐含语义是 `st(1)` 而非 `st(0)`，无法统一 |
| 源码层注入默认操作数（把 `fadd` 改写成 `faddp st(1), st(0)`） | 需按助记符硬编码改写表，违反 INV-03（行为由数据表驱动）；`fld`/`fst`/`ffree`/`fcmov*` 并非 `p` 形式 |
| 只补算术六条，其余留缺口 | NASM 实测 22 个全部接受，留一半会让审计候选表长期残留；且 `fcmov*` 与 `fcomi*` 的模型相同 |
| 新增 x87 专用编码种类表达隐含操作数 | 字节固定、无 ModRM，`FIXED` 已经足够；新增种类会增加生成器与反汇编分支，收益为零 |
| 把零操作数写法限制在 `--syntax nasm` | 隐含操作数是 SDM 语义，不是 NASM 方言差异；现有 `fcom void` 也不受方言限制 |

## 5. 验证与风险

- 红阶段：22 个助记符当前均报 `AS081`（实测）；新增正例先失败。
- 绿阶段：追加 22 条数据行 → `gen_insn_tables.py` → `check_insn_tables.py`；单测逐字节对齐 NASM；矩阵 22 条全 `same`；反汇编 DecCase + 整段往返（文本→重编字节不变）。
- 风险一：反汇编文本变化（22 个字节模式）。既有 DecCase 未钉住这些字节（已核查），新用例覆盖全部 22 条；判据仍是「重编字节相同」。
- 风险二：同字节多助记符（`DE C1` 等 6 组）。汇编器按零操作数签名唯一匹配；反汇编按「rank 0 + 行序靠前」取新增零操作数行，无歧义。
- 风险三：`fcmov*` 的 CPUID 层级（P6）不在门控内，与既有 `fcmov*` 两操作数行一致，不在本批扩大。

## 6. 负面后果与复审触发

- **负面后果**：x87 零操作数写法进入两条前端都可用的语法面；反汇编文本对部分字节改用零操作数写法，依赖旧文本的下游需要适配（重编字节不受影响）。
- **复审触发**：① NASM 更改零操作数约定或拒绝其中任一条；② SDM 修订隐含 `st(1)` 规定；③ 反汇编往返测试出现新增 `db` 回退。
