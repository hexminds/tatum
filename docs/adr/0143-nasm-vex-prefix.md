---
title: "P20 前置决策：NASM {vex} 语句前缀"
adr_id: ADR-0143
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0143 P20 前置决策：NASM `{vex}` 语句前缀

- **状态**：Accepted（2026-12-01T00:21:51+08:00，用户确认「按方案开工」：只做 `{vex}` 机制，不补 AVX-VNNI 数据行）
- **日期**：2026-12-01
- **影响范围**：`src/lang_asm.c`（语句入口、指令编码分派、形式匹配）、
  `src/diag_codes.def` 与 `src/diag_codes_table.h`、
  `docs/diagnostics.md`（重新生成）、`tests/unit/test_lang_asm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`docs/syntax-v0.1.md`、
  `docs/design-insn-tables.md`、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`
- **相关**：ADR-0002（形式首匹配）、ADR-0054（取证层级）、
  ADR-0074（NASM 方言逐字节判据）、ADR-0115 D5（候选补码独立开卡）

## 1. 背景与问题

审计剩余的 138 条候选中有一族 AVX-VNNI 的 VEX 形式：同一助记符
（如 `vpdpbusd`）在 NASM 3.02 下默认发 EVEX，只有显式写 `{vex}`
才发 VEX。实测（`bits 64`，`-f bin`）：

| 源码 | NASM 3.02 字节 |
| --- | --- |
| `vpdpbusd xmm0, xmm1, xmm2` | `62 f2 75 08 50 c2` |
| `{vex} vpdpbusd xmm0, xmm1, xmm2` | `c4 e2 71 50 c2` |
| `vaddps xmm0, xmm1, xmm2` | `c5 f0 58 c2` |
| `{vex} vaddps xmm0, xmm1, xmm2` | `c5 f0 58 c2` |

tatum 当前在 `asm_body()` 要求语句头必须是 `LANG_TOK_IDENT`，
`{vex} ...` 落在 `AS165`；`enc_insn_db()` 也只按行序选形式，没有
「本次必须选 VEX」的输入。现有 `insns.dat` 即使补进 VEX 数据行，也会
因为 INV-04（首匹配）与既有 EVEX 行的相对位置而拿不到 NASM 的字节；
为这批指令单独重排行序又会改变其它助记符的既有产物。

因此先补一个通用的**编码选择机制**，再开 AVX-VNNI 的数据补码批次。
本 ADR 只管机制，不引入任何新助记符、能力键或数据行。

NASM 3.02 手册 §8.11 说明 `{vex}` 强制 VEX 编码，`LATEVEX` /
`NOEVEX` 是更宽泛的语句级开关。本次边界实测补充：

- `{VEX}` 大小写均可，重复写 `{vex} {vex}` 仍通过，NASM 只发冗余
  前缀 warning，字节不变；
- `{vex} mov eax, ebx`、`{vex} vaddps xmm0{k1}, ...`、
  `{vex} rep movsb` 均被 NASM 拒绝，文案为
  `instruction not encodable with {vex} prefix`；
- `{vex}` 出现在标签之后可正常编码（`foo:\n{vex} vaddps ...`）。

## 2. 决策

1. **语法归属**：`{vex}` 是 NASM 方言的**语句级编码选择前缀**，
   不是操作数装饰器。只在 `a->nasm` 为真时识别语句头连续三个记号
   `{` / `vex`（不区分大小写）/ `}`；默认方言不识别，仍报既有
   `AS165`。重复前缀循环剥除、幂等，不新增 warning。

2. **解析落点**：在 `asm_body()` 的标签剥除之后、伪指令分派之前
   识别并剥掉 `{vex}`。剥掉后只允许走指令路径：伪指令、数据指令、
   `times`、`rep`/`lock`/段前缀跟在 `{vex}` 后面一律报 `AS259`；
   标签后接 `{vex}` 仍走同一路径，与 NASM 实测一致。

3. **编码选择**：`force_vex` 与前缀的源位置作为局部参数，经
   `encode_insn()` → `dispatch_insn()` → `enc_insn_db()` 传递，
   不写进 `Operand`、不写进 `Asm` 全局状态，避免污染两趟组装。
   `enc_insn_db()` 入口先扫该助记符是否存在 `.kind == 0` 形式；
   没有则直接报 `AS259`。匹配循环遇到 `.kind != 0` 的形式跳过，
   VEX 形式之间仍按 INV-04 首匹配，发射阶段不变。

4. **诊断**：新增 `AS259`（error）：「NASM `{vex}` 前缀不能用于该指令
   或位置」。两类文案共用该码：`'{vex}' requires a VEX-encoded form
   of '%s'` 与 `'{vex}' must directly precede an instruction`。
   由 `tests/gen_diag_codes.py` 重生成 `src/diag_codes_table.h` 与
   `docs/diagnostics.md`；不复用 `AS074`，因为 `{vex}` 不是装饰器，
   报「不认识的装饰器」会把用户引向操作数写法。

5. **不做**：`{evex}`、`LATEVEX`、`NOEVEX`、新 CPU 键、
   `tools/insns.dat` / `tools/xref_access.dat` 数据行、生成指令表，
   以及 AVX-VNNI 的 16 助记符 / 32 形式；这些在后续独立 ADR/TC 落地。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 把 VEX 行插到 EVEX 行之前，靠行序让默认选 VEX | 改变既有助记符的默认字节，违反 INV-04；AVX-VNNI 的 NASM 默认恰恰是 EVEX |
| 在 `parse_decorators()` 里把 `{vex}` 当操作数装饰器 | `{vex}` 出现在助记符之前且影响整条指令的形式选择，放进 `Operand` 会在别名展开与操作数复制时丢语义 |
| 新增 `LATEVEX`/`NOEVEX` CPU 名，靠 `cpu` 指令全局切换 | 改变 `cpu` 命名空间并让同一文件后续所有指令默认变 VEX，影响面远大于显式前缀 |
| 在 `tools/insns.dat` 增加新的编码种类标记 | 生成器与生成物契约都要改；`.kind == 0` 已由生成器明确对应 VEX，无需第二份分类 |
| 复用 `AS074`，文案写「unknown decorator」 | 与 `asm_body()` 的语句头位置不符，诊断会误导到 `{k1}`/`{z}` 一类操作数装饰器 |
| 重复 `{vex}` 报 error | NASM 只发 warning 且字节不变；本批无对应 warning 通道，幂等接受更贴近判据 |

## 4. 后果

**正面**

- AVX-VNNI VEX 族可以纯补数据行，不改指令表行序，既有字节零变化。
- NASM 方言获得一个通用、可复用的 VEX 强制开关，后续 late-VEX 族不必再改解析器。
- 无 VEX 形式时给专门诊断，而不是零字节输出或误导性的操作数类型错误。

**负面**

- 新增一个诊断码，诊断文档与码表都要重生成；三个静态函数签名变化。
- `{vex}` 只在 NASM 方言可用；默认方言用户必须切方言，不能混写。
- NASM 对重复 `{vex}` 发 warning，tatum 幂等接受且不发 warning；作为已登记偏离写入语法文档。
- 强制 VEX 时即便指令有可用 EVEX 形式也拒绝；这是刻意语义，不是缺陷。

## 5. 复审触发条件

满足任一条件时重新评估本决策：

- 需要 `{evex}`、`LATEVEX` 或 `NOEVEX` 中的任一项；
- NASM 对拍出现 `{vex}` 两侧都通过但字节不同的用例；
- 出现语义上属 VEX 但生成物 `.kind` 不是 0 的数据行；
- `{vex}` 与别名族、立即数装饰器组合时出现静默选错形式。

## 6. 依据

- NASM 3.02 手册 §8.11（编码前缀）与附录 F（特性标记）。
- 本文 §1 的 NASM 3.02 逐字节实测；`iced-x86` 不作判据。
- `src/lang_asm.c`：`asm_body()`、`encode_insn()`、`dispatch_insn()`、
  `enc_insn_db()` 与 `parse_decorators()` 的现有分层。
- `tools/gen_insn_tables.py`：`VEX.*` 描述符生成 `.kind = 0`，
  `EVEX.*` 描述符生成 `.kind = 6`。
- `docs/01-charter.md` §5 INV-02/INV-04/INV-06。
