---
card_id: TC-046
title: 指令覆盖补口第二批：系统/特权、虚拟化与 CET
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: []
related_task: [P8]
related_inv: [INV-01, INV-02]
---

# TC-046 指令覆盖补口第二批

> **L1**：`insns.dat` 第一层数据行 + `cpus.dat` 的 `[isa]` 追加，不改代码。
> 承接 TC-045 的探针清单（118 个缺口助记符中剩余的 50 条）。

## 目标

| 族 | 条数 | 编码要点 |
| --- | --- | --- |
| 无操作数系统指令 | 14 | 多字节 FIXED（`FIXED.0F01C1`、`FIXED.F30F1EFA`） |
| xsave 族 | 8 | `0F AE` / `0F C7` 的 `/N`，`xsave64` 多 REX.W |
| FSGSBASE | 4（+4 个 r32） | `F3 0F AE /0../3` |
| 缓存控制 | 4 | `clflushopt`/`clwb` 是 66，`prefetchw`/`prefetchwt1` 是 NP |
| VMX | 8 | `vmread` 目的在 rm（`/s`）、`vmwrite` 在 reg（`/r`） |
| CET | 10 | `rdssp*`/`incssp*` 目的在 rm；`wrss*`/`wruss*` 是 `/s` |

## 不变式

1. 只新增行，不改既有行；`icebp`/`int1` 之外不碰别的能力层级。
2. `[isa]` 新增 `fsgsbase`、`vmx`、`cet` 三键，追加在末尾（保持位序）。
3. **`sysretq` 不登记**：助记符名以 SDM 为准（SYSRET 只有 `sysret`，
   `sysretq` 是 GAS 侧自造名），同 `tr0`/`cr1` 的判据。NASM 只是对拍
   基线，不构成命名标准。
4. 复用既有编码规格：`FIXED` 多字节串、`SSE.<pp>.<map>:<opc>/N`、`SSE.W`。

## 改动清单

- `tools/insns.dat`：50 行，插入在系统指令区（`cli`/`sti` 之后）。
- `tools/cpus.dat`：[isa] 末尾三行。
- 重新生成 `src/lang_{insn,cpu}_tables.h`（1128 助记符 / 2362 形式 / 49 features）。
- `tests/unit/test_lang_asm.c`：20 条正例（字节取自 NASM 实测）。
- **过时断言修正**：`tests/golden/fail_cases/lang_asm_insn.tasm`、
  `tests/golden/CMakeLists.txt`、`tests/test-cases.cmake`、
  `tests/unit_tests.py` 原先拿 `invept` 当「不支持的指令」样本，
  本批支持后改用 `xtest`。
- 文档：`syntax-v0.1.md` §9.3/§9.7、`development-{status,log}`、
  `nasm-gap-analysis` 的 T7 状态。

## 验收

- [x] 四个基准文件整段对拍：s64 119 + s32 29 + cet64 41 + cet32 21 =
      **210 字节**逐字节一致。
- [x] iced 回读 60 条全部解回同名助记符（`icebp`→`int1` 是同编码别名）。
- [x] 覆盖探针：`diff` 归零、`same` 114（TC-045 后是 65）。
- [x] Debug/Release 全量 ctest 各 239/239；五道门禁全绿。

## 剩余缺口

AVX-512 补口 15 条、3DNow! 24 条、x87 环境与 SSE 补充 12 条。
3DNow! 用 `0F 0F /r` + 后缀 imm8 的编码，需新增编码种类（L2 + ADR）。
