---
title: SSE 谓词比较助记符别名
adr_id: ADR-0116
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-11-30
source_of_truth: false
---

# ADR-0116 SSE 谓词比较助记符别名

- **状态**：Accepted（2026-11-30T00:33:01+08:00，用户在选项卡片上选定
  「批准完整方案」，即批准 D1–D5 与 TC-164 实施）
- **日期**：2026-11-30
- **影响范围**：`src/lang_asm.c`（静态别名表与分派点、名字判定）、
  `tests/compare_nasm/nasm_syntax_matrix.py`（判据用例一份）、
  `tests/unit/test_lang_asm.c`、`docs/syntax-v0.1.md` §9.x
- **相关**：ADR-0115 §2 D5（候选不等于缺陷，补码须另开卡定判据）、
  TC-163 审计报告 §候选缺口、ADR-0054（取证层级）、ADR-0031（别名先例）、
  ADR-0074 §4.3（NASM 逐字节判据口径）

## 1. 背景与问题

TC-163 审计报告给出 520 个「NASM 3.02 手册列出、本机 NASM 接受、
tatum 拒绝」的候选：其中 350 个是 `v*` 开头的 VEX/EVEX 新扩展、
135 个属其他新扩展，逐条补码工作量大且需要新编码规格。余下 20 个
`cmp<cc>{ps,pd,ss,sd}` 是 SSE/SSE2 的**谓词比较别名**，是日常 SIMD
代码里的常用写法；`movsx`/`movzx` 族虽只有 7 个，但牵涉 CBW/CWDE
短形式择优（NASM `movsx ax, al` 编 `66 98`，tatum 编
`66 0F BE C0`），语义等价而字节不同，不适合与别名同批。

预探针（`temp/`，只读）对 20 个别名逐一在 `bits 16/32/64` 下实测：
NASM 的 `cmp<cc>ps xmm0, xmm1` 与 tatum 的
`cmpps xmm0, xmm1, <imm8>` **60/60 逐字节相同**；imm8 映射为
`eq=0, lt=1, le=2, unord=3, ord=7`。基础助记符、CPU 门控与编码规格
均已存在，缺的只是源码层的别名入口。

## 2. 决策

- **D1 范围只含 20 个谓词别名**：`cc ∈ {eq, lt, le, unord, ord}` ×
  `{ps, pd, ss, sd}`。不补 `movsx`/`movzx` 族，不补 350 个 VEX/EVEX
  新指令，不为它们重开覆盖审计。
- **D2 在源码层做别名改写，不改编码规格**。复用
  `src/lang_asm.c` 既有手写分派族模式（`STR_INSNS` / `string_lookup()` /
  `enc_string()`）：新增静态 `CmpPredDef` 表 `{别名, 基础助记符, imm8,
  CPU 特性}`，在 `asm_stmt_inner()` 的同一分派点识别别名，向已构建的
  `OperandList` 末尾注入一个 imm8 操作数后走普通表格编码路径。
  `tools/insns.dat` 与 `tools/gen_insn_tables.py` 零改动。
- **D3 判据沿用现行三套，不新建**。把这 20 条加入
  `tests/compare_nasm/nasm_syntax_matrix.py` 的既有 `CASES`（用例表只有
  一份，探针与矩阵共用），判据是 `tatum -f bin` 与 `nasm 3.02 -f bin`
  逐字节相同；单测另加三模式正例与负例（错误操作数个数、CPU 能力不足、
  别名拼错）。`lang_is_mnemonic()` 同步识别新别名，保持高亮分类与汇编
  接受口径一致。
- **D4 反汇编输出不变**。反汇编仍渲染基础助记符与 imm8，P12 的
  「反汇编文本能重编出相同字节」判据不受影响；别名只进不出。
- **D5 诊断与清单保留别名原文**。错误定位到源码所写的别名，清单
  源码列不改写；CPU 门控复用基础指令的 `sse`/`sse2` 标记，不新增码
  （沿用 `AS` 既有能力不足诊断）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 在 `insns.dat` 加 20 行、给 `gen_insn_tables.py` 加「隐含立即数」规格 | 编码规格要新增字段与分派分支，只服务 20 条；违反最小改动，且生成器改动会波及全部 2465 个形式 |
| 先补 `movsx`/`movzx` 族 | `movsx ax, al` 的短形式择优属另一类改动（编码长度选择），与别名入口无关；混在一张卡里会同时改两处判据 |
| 补 350 个 VEX/EVEX 新指令 | 多为 FP16/BF16 等新扩展，需新类型词与 CPU 特性；一条一条定判据的工作量远超本批，须单独审计与 ADR |
| 在反汇编侧也输出别名 | 会改变 P12 既有往返判据覆盖的文本形态，且别名与基础形式同编码时产生二义；无收益 |

## 4. 后果

**正面**：以极小的源码层改动补上 20 个常用 SIMD 助记符，判据可复现
（60/60 实测），不动指令表与反汇编，风险局限在 `lang_asm.c` 分派点。

**负面**：别名表与基础表存在两份名字来源；将来若改基础指令的 imm8
语义，必须同步别名表，否则会静默编出不同谓词。复审触发：基础
`cmpps/pd/ss/sd` 的编码或 CPU 门控改动时，本表须逐条重验。

**验收**：预探针的 60 条三模式用例全部转为判据用例；现行三判据
（语法矩阵 / 宏矩阵 / 语料）与 CTest 全绿、构建零 warning。
