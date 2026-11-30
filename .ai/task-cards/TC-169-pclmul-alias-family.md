---
id: TC-169
title: PCLMULQDQ 别名族（8 个名字）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
adr: ADR-0121
---

# TC-169 PCLMULQDQ 别名族（8 个名字）

## 状态

Confirmed（2026-11-30T09:55:09+08:00，用户在方案卡片上选定
「批准并实现本批」）

## 目标

按 ADR-0121 在 `src/lang_asm.c` 增加 8 个 `pclmul*` 别名
（`pclmul{lq,hq}{lq,hq}dq` 与 `vpclmul{lq,hq}{lq,hq}dq`），
使其等价于基础 `pclmulqdq` / `vpclmulqdq` 加固定 imm8，
产物与 NASM 3.02 逐字节相同。

## 设计方案

1. **改动点与文件**
   - `src/lang_asm.c`：`CmpAlias` → `InsnAlias`（机械改名，字段不变）；
     新增 `PCLMUL_ALIASES` 静态表（8 项：名字、基础助记符、imm8 文本、
     `vex` 标志）与 `pclmul_alias_parse()`；`dispatch_insn()` 的别名分支
     改为 `cmp_alias_parse(...) || pclmul_alias_parse(...)`；
     `lang_is_mnemonic()` 同步加该解析。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：9 条用例。
   - `tests/unit/test_lang_asm.c`：字节正例、负例、门控。
   - `docs/syntax-v0.1.md`：指令覆盖清单加别名族条目与 imm8 映射。
   - `docs/comparison/…audit…md`：重新生成快照。
2. **取向**：源码层注入 imm8 后复用基础指令编码（与 ADR-0118 同一路径）；
   不碰 `insns.dat`、生成器、反汇编。静态表登记（4 个传统名 + 4 个
   `v` 名），imm8 = 首段 `lq/hq` → bit0、次段 → bit4。
3. **兼容性与影响面**：新增助记符只在源码层接受；反汇编输出仍是
   `pclmulqdq ...,imm8`（与 NASM 一致，iced 的别名展开只是命名约定，
   `iced_check.py` 的归一化不受影响）。不改任何既有字节、CLI 契约、
   诊断码；既有 Golden 无变化。
4. **被否决的方案**：写成 `insns.dat` 数据行（需新增「可选 imm8 带缺省」
   规格种类，生成器与反汇编都要多规则）；预置 `%imacro`（污染用户宏
   命名空间，且 `-E`/宏矩阵出现用户可见差异）。
5. **验证方式**：
   - 矩阵 `nasm_syntax_matrix.py` 9 条（字节取自 ADR-0121 §1 表，
     来源为 NASM 3.02 探针实测）；
   - 单测按 `pclmulqdq` 基础形式字节 + imm8 映射断言；
   - 审计报告重生成后 8 条候选消失（334→326），`--check` 复现。

## 范围

- `src/lang_asm.c`（唯一代码改动）。
- `tests/compare_nasm/nasm_syntax_matrix.py`、
  `tests/unit/test_lang_asm.c`。
- `docs/syntax-v0.1.md`、`docs/comparison/nasm-insn-coverage-audit-2026-11.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/plan/roadmap.md`、`docs/adr/README.md`。

## 不在范围

- `tools/insns.dat` / `tools/xref_access.dat` / `src/lang_insn_tables.h`。
- 反汇编输出别名（按 NASM 口径仍输出基础助记符 + imm8）。
- AVX-512 广播形态、VPCLMULQDQ 的 `LIG`/mask 语义调整。
- x87（`fstcw`/`fbld`/`fbstp`/`ficom`）、TBM、KeyLocker、
  `movdiri`/`cldemote`/`ptwrite`/`rdpid`：各自另开卡。

## 测试计划（红阶段先写）

1. 9 条矩阵用例先红（`pclmulhqhqdq xmm0, xmm1` 等目前是 `AS121`）。
2. 单测 `pclmul_alias_family`：
   - 正例：4 个传统名 → `66 0F 3A 44 C1 imm`；`pclmulhqhqdq xmm0, [ebx]`
     → `67 66 0F 3A 44 03 11`；`vpclmulhqhqdq xmm0, xmm1, xmm2`
     → `C4 E3 71 44 C2 11`；`vpclmulhqhqdq ymm0, ymm1, ymm2`
     → `C4 E3 75 44 C2 11`；`vpclmulhqhqdq zmm0, zmm1, zmm2`
     → `62 F3 75 48 44 C2 11`；
   - 负例：`pclmulhqhqdq xmm0, xmm1, 0x11`（别名不收立即数）、
     `vpclmulhqhqdq xmm0, xmm1`（tatum 方言两操作数）、
     `cpu 8086` 下报能力错误；
   - `lang_is_mnemonic("pclmulhqhqdq")` 为真、`pclmulqqdq` 为假。
3. 回归：语法矩阵 253→262、宏矩阵 186、语料 71/71、双配置 CTest、零 warning。

## 验收

- 9 条新增判据与现行三判据全绿；四道文档门禁通过。
- 审计报告 8 条候选消失（944 两侧成功 / 334→326 候选 / 599 未定），
  `--check` 逐字节复现。
- 文档计数与本批实测一致；ADR-0121 转 Accepted。
