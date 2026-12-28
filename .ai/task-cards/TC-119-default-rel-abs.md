---
card_id: TC-119
title: NASM `default rel|abs` 全局寻址默认值
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
completed: 2026-11-23
related_adr: [ADR-0083, ADR-0074, ADR-0048, ADR-0078]
related_task: [TC-108]
related_inv: [INV-01]
---

# TC-119 NASM `default rel|abs`

## 目标

消掉 `nasm_syntax_matrix` 的 `gap:default-rel`：在 `--syntax=nasm` 下
支持 `default rel` / `default abs`，判据是与 NASM 3.02 逐字节相同。
默认 tatum 方言不变；`rel-address` 那条含 `global f` 的独立缺口不在本卡。

## 依据

- 事实与源码取证：ADR-0083 §2（NASM 3.02 `asm/directiv.c` 的
  `D_DEFAULT` 分支与本机 15 组逐字节样本）。
- 决策与理由：ADR-0083 D1–D7。
- 防漂移：`tests/compare_nasm/nasm_syntax_matrix.py` 删除
  `default-rel` 的 `gap`，新增回切、显式覆盖、32 位与非法参数用例。

## 方案

| 项 | 落点 |
| --- | --- |
| 伪指令 | `src/lang_asm.c` 新增 `asm_default()`，仅在 `a->nasm` 下分派 |
| 状态 | `Asm.default_mode`：`-1` 未声明 / `0` abs / `1` rel，多参数最后生效 |
| 内存编码 | `mem_operand()` 的符号位移默认分支读取 `default_mode`；显式 `[rel]`/`[abs]` 仍优先 |
| 对象格式 | `default abs` 关掉对象格式原有的默认 RIP 相对；未声明保持原口径 |
| 能力回答 | `src/preproc.c` 的 `ASM_DIR_NAMES` 加 `default` |
| 诊断 | `AS249`：`default` 缺参数或含不支持参数（`src/diag_codes.def` + 重生成） |

## 影响文件

- `src/lang_asm.c`、`src/preproc.c`、`src/diag_codes.def`、
  `src/diag_codes_table.h`（生成）、`docs/diagnostics.md`（生成）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `tests/unit/test_lang_asm.c`、`tests/unit/test_directives.c`
- `docs/adr/0074-nasm-syntax-mode.md`、`docs/macro-system.md`、
  `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`

## 验收

- `nasm_syntax_matrix`：删 `default-rel` 的 `gap`；新增用例全 `same`
  或登记为 `nasm_err`，`EXPECT` 零不符，`diff` 仍为 0。
- `nasm_corpus_syntax` 71/71、`nasm_macro_matrix` 186/183 不退化。
- Debug/Release CTest 全绿；`tests/unit_tests.py` 全绿；七道文档门禁全绿。
- 诊断码 479 → 480，覆盖表无空洞、无僵尸码。

## 不做

- `default fs rel` / `default gs abs` 与 `default bnd` / `default nobnd`。
- 方括号形式 `[default rel]`。
- 改默认 tatum 方言的寻址默认值，或把对象格式默认改成 NASM 的绝对。
- 处理矩阵里的 `rel-address`（`global f` 于 `-f bin`）缺口。
