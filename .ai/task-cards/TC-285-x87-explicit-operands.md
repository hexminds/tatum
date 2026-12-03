---
card_id: TC-285
title: 补 x87 显式操作数与 XOP 省略源形式
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: -（复用既有 `st`/`st0` 类型词、`X87.*+st` 与 XOP 编码规格）
related_task: 形式级缺口审计（TC-283）承接
related_inv: INV-01, INV-03, INV-04
---

# TC-285 补 x87 显式操作数与 XOP 省略源形式

## 目标

形式级审计中 `AS081` 的 x87 显式操作数与 XOP 省略源形式：

- `fcmovb/e/be/u/nb/ne/nbe/nu` 缺单操作数 `st` 形式（NASM
  `fpureg`），只有 `void` 与 `st0,st`。
- `fcom`/`fcomp`/`fucom`/`fucomp` 缺 `st0,st` 形式；`fxch` 缺
  `st0,st` 与 `st,st0` 两种写法。
- `vfrczps/pd/ss/sd` 缺单操作数形式（NASM 的 `xmmrm*` 可省略，
  省略时源与目的同号）。

## 依据

- 审计报告 §4.1 / §6：[`insn-form-gap-audit-2026-12.md`](../../docs/comparison/insn-form-gap-audit-2026-12.md)。
- NASM 3.02 `x86/insns.dat`（行号见卡末验证）：
  - `FCMOVB fpureg` → `da c0+r`；`FCMOVB fpu0,fpureg` → 同字节。
  - `FCOM fpu0,fpureg` → `d8 d0+r`；`FXCH fpureg,fpu0` 与
    `fpu0,fpureg` 均 `d9 c8+r`。
  - `VFRCZPD xmmreg,xmmrm128*` → `xop.m9.w0.l0.p0 81 /r`。
- 本仓既有：`X87 +st` 形式以唯一的 `st` 操作数取 ModRM 低 3 位
  （`emit_x87_form`），`st0` 只约束 st(0)；XOP 两操作数形式已存在。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：
  - 8 个 `fcmov*` 各加一行 `st X87.<DA|DB>:<base>+st`，紧跟在
    既有 `st0,st` 行之后。
  - `fcom`/`fcomp` 各加 `st0,st X87.D8:<D0|D8>+st`；`fucom`/`fucomp`
    各加 `st0,st X87.DD:<E0|E8>+st`。
  - `fxch` 加 `st0,st` 与 `st,st0` 两行，编码同为 `X87.D9:C8+st`。
  - `vfrczps/pd` 各加 `vx XOP.NP.M9:<80|81>/r`；`vfrczss/sd` 各加
    `xmm XOP.NP.M9:<82|83>/r`。
- `tests/unit_tests.py`：新增 `test_tc285_x87_explicit`，覆盖字节与
  非法写法（`fcom st1,st2` 之类）。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc285-*`。
- `docs/comparison/insn-form-gap-audit-2026-12.md`：§9 复核补记。
- `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 全部走数据表（INV-03），不新增类型词、编码种类或能力键。
- x87 行复用 `st`/`st0` 与 `+st` 语义；`st,st0` 由
  `emit_x87_form` 的「首个 `st` 操作数」规则自然取到序号。
- `vfrcz*` 单操作数行让同一操作数同时充当 ModRM.reg 与 rm
  （`/r` + 单操作数），`vvvv` 保持保留值，与 NASM 的
  `8F E9 78 81 C0` 一致。
- 行序：同一助记符内紧邻既有形式，保持连续（INV-04）；不同
  操作数个数不产生首匹配歧义。

### 3. 兼容性与影响面

- 只新增形式，不改既有行、字节、CLI、诊断或 Golden。
- 生成表：助记符数不变，形式 +18（预估 4163→4181）。
- `xref_access.dat` 已有 `fcom` 等访存分类（`- r`），新增行的
  内存侧不变，无需改。
- `vfrcz*` 单操作数不涉内存，访问类沿用既有条目。

### 4. 被否决的方案

- **给 `fcom` 等把 `st0` 合并进 `st` 类型词**：会改变既有
  `st0,st` 的匹配语义，且 `fcmov` 已证明两词并存可行，不值得改。
- **用解析器特判补 `mwait eax,ecx` 与隐式 `xmm0` 别名**：FIXED
  形式只接受 `void` 或单个固定寄存器（生成器第 1556 行），
  `ecx`/`edx`/固定 `xmm0` 都需新类型词与固定形式机制；本卡列为
  非目标（见偏离项），留待单独卡。

### 5. 验证方式

- NASM 逐字节（已实测）：`fcmovb st1`=`DA C1`、
  `fcom st0,st1`=`D8 D1`、`fxch st1,st0`=`D9 C9`、
  `vfrczpd xmm0`=`8F E9 78 81 C0`、`vfrczpd ymm0`=`8F E9 7C 81 C0`。
- `unit_tests.py`：寄存器/内存与非法操作数。
- `nasm_syntax_matrix.py` 的 `tc285-*` 全 `same`。
- 生成器与 `check_insn_tables.py`；完整 Debug/Release CTest。

## 允许改动的文件

- `tools/insns.dat`
- `tools/xref_access.dat`（`vfrcz*` 由单一操作数个数变多，键改 `vfrcz*:2`）
- `tests/unit_tests.py`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-285-x87-explicit-operands.md`

## 明确禁止

- 手改生成物。
- 改既有 x87/XOP 行、首匹配顺序或门控。
- 借机新增固定寄存器类型词或解析器特判。

## 验收

- 上列 18 个形式逐字节等于 NASM。
- 生成表助记符数不变；无既有 Golden 变化。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

- `tools/insns.dat` 新增 18 行：8 个 `fcmov*` 的 `st`；`fcom`/
  `fcomp`/`fucom`/`fucomp` 的 `st0,st`；`fxch` 的 `st0,st` 与
  `st,st0`；`vfrczps/pd/ss/sd` 的单操作数。
- 生成表 4163→4190 形式、1870 助记符不变；`tests/unit_tests.py`
  增 `test_tc285_x87_explicit_operands`（21 条字节 + 3 条拒绝），
  矩阵增 `tc285-*` 12 条，全 `same`。
- 偏离：审计 §4.1 的「XOP 可选源三操作数」经复核是 VEX 的省略中位
  源；`vphadd*`/`vphsub*` 的两操作数写法已由 `enc_insn_db` 的中央
  规则在 `--syntax nasm` 下展开，无需新增数据行。`vfrcz*` 省略源
  是源与目的同号，按数据行补齐。
- 非目标：`mwait`/`mwaitx`/`tpause`/`umwait` 的显式寄存器与隐式
  `xmm0` 别名未做（缺固定 `ecx`/`edx`/`xmm0` 类型词与多操作数
  FIXED 机制），在审计 §10 与 status 中登记为后续。
- 验证：Release/Debug 全量 CTest 各 287/287；形式审计 reject
  265→187、diff 50→20。
