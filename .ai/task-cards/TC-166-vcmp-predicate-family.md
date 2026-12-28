---
id: TC-166
title: vcmp 谓词别名全族（解析式别名入口）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-11-30
completed: 2026-11-30
adr: ADR-0118
---

# TC-166 vcmp 谓词别名全族（解析式别名入口）

## 状态

Confirmed（2026-11-30T02:13:29+08:00，用户在方案卡片上选定「批准 ADR-0118 / TC-166」）

## 目标

按 ADR-0118 把 TC-164 的静态别名表换成解析式入口，覆盖传统 SSE 的
8 个短谓词 × 4 类型（补 12 个）与 VEX 的 45 个 token × 4 类型（补 180 个），
xmm/ymm 与 k 目标两种形状都接受，产物字节与 NASM 3.02 逐字节相同；
`insns.dat`、生成器、反汇编零改动。

## 范围

- `src/lang_asm.c`：
  - 谓词表 46 项（32 规范名 + 14 短名 → imm8 0..31）；
  - `cmp_alias_lookup()` 解析 `v?cmp<token><type>`，取代 `CMP_PREDS` 静态表；
  - 分派点按「传统 2 操作数 / VEX 3 操作数」注入 imm8 后复用基础编码；
  - `lang_is_mnemonic()` 改用同一解析。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增名字加入既有 `CASES`，
  含 NASM 方言的省略中位（两操作数）写法（`vcmp2-*`）。
- `tests/unit/test_lang_asm.c`：正例（代表 token × 类型 × 模式）与负例
  （传统族 `_os` 后缀、未知 token、VEX 的 `EQ_OQ`、k 目标、拼错类型）。
- `docs/syntax-v0.1.md` §9.6：别名文法与谓词编号表入规范。

## 不在范围

- `eq_oq` 整族（VEX 形式 NASM 自拒；其 k 目标形式登记为已知接受缺口，
  进 ADR-0074 §4.2 清单）。
- `movsx`/`movzx` 短形式择优、其余 350 个 VEX/EVEX 新指令。
- `insns.dat`、`gen_insn_tables.py`、反汇编输出、新诊断码、新 CPU 键。

## 测试计划（红阶段先写）

1. 矩阵先红：从探针的 302 组成功用例中按「每个 token 至少一条、四种
   类型与 xmm/ymm 都有代表」加入 `CASES`，当前 tatum 全部 `AS121`。
2. 单测 `vcmp_predicate_family`：
   - 正例：`vcmpeqps xmm0, xmm1, xmm2`=`C5 F0 C2 C2 00`、
     `vcmplt_osps ymm0, ymm1, ymm2`=`C5 F4 C2 C2 01`、
     `vcmpnge_uqpd xmm0, xmm1, xmm2`=`C5 F1 C2 C2 19`、
     `vcmpeqps k1, xmm0, xmm1`=`62 F1 7C 08 C2 C9 00`（k 目标）、
     `cmpneqps xmm0, xmm1`=`0F C2 C1 04`、`cmpnless xmm0, xmm1`=`F3 0F C2 C1 06`；
   - 负例：`cmpneq_osps xmm0, xmm1`（传统族无 `_os`）、`vcmpnge_uqxx`、
     `vcmpeq_oqps xmm0, xmm1, xmm2` 与 `vcmpeq_oqps k1, xmm0, xmm1`
     （`eq_oq` 整族排除）、`cmpneqps xmm0`（少操作数）。
3. 回归：语法矩阵、宏矩阵 186、语料 71/71、`test_lang_asm`、双配置
   CTest 全绿、构建零 warning。

## 验收

- 新增别名与 NASM 3.02 逐字节一致；负例按预期拒绝且诊断码沿用 `AS105`/
  `AS118`/`AS121` 族。
- 文档计数（矩阵条数、`test_lang_asm` 检查项、受控文档/ID 引用/ADR 数）
  与本批实测一致；ADR-0118 状态转 Accepted。
