---
card_id: TC-120
title: NASM 方括号内段超越 `[es:di]`
level: L2
status: Done
owner: funnyddq
created: 2026-11-24
completed: 2026-11-24
related_adr: [ADR-0084, ADR-0074, ADR-0009, ADR-0031]
related_task: [TC-119]
related_inv: [INV-01]
---

# TC-120 NASM 方括号内段超越 `[es:di]`

## 目标

消掉 `nasm_syntax_matrix` 的 `gap:brackets-seg`：在 `--syntax=nasm` 下
接受 `[es:di]` 一类方括号内段超越，判据是与 NASM 3.02 逐字节相同。
tatum 默认方言仍报 `AS029`（ADR-0009 §3 的刻意偏离不变）。

## 依据

- 事实与源码取证：ADR-0084 §2（NASM 3.02 逐字节样本与拒绝口径）。
- 决策与理由：ADR-0084 D1–D7。
- 防漂移：`tests/compare_nasm/nasm_syntax_matrix.py` 删除 `brackets-seg`
  的 `gap`，新增 disp/32 位/远间接/`les` 正例与错位、冲突、64 位用例。

## 方案

| 项 | 落点 |
| --- | --- |
| 语法入口 | `src/lang_asm.c` 的 `parse_mem()`：nasm 下若首位是段寄存器 + `:`，记下段超越后递归 `parse_mem(v+2, n-2)` |
| 共用校验 | 新增 `apply_seg_override()`，方括号外路径与括号内路径共用 `reg_cpu_allows`、`AS056`（64 位只认 fs/gs）、`AS228`（最多一个） |
| 错位写法 | `[bx+es:di]` 仍由 `parse_mem_flat()` 的 `AS029` 拒收；`[di:es]` 落到地址表达式错误 |
| 编码 | 不改 `emit_seg_prefix()`；前缀序与 16/32/64 位口径不变 |
| 诊断 | 不新增码；`AS029` / `AS056` / `AS228` 文案不变 |

## 影响文件

- `src/lang_asm.c`
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0074-nasm-syntax-mode.md` §4.2
- `docs/syntax-v0.1.md` §9.5、`docs/design-insn-tables.md` 的 NASM 偏离段
- `docs/guide-user-manual.md` / `docs/guide-user-manual.tex` 的段超越说明
- `docs/adr/README.md`、`docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`

## 验收

- `nasm_syntax_matrix`：`brackets-seg` 及新增正例全 `same`；错位/冲突
  转 `nasm_err`；64 位 `es:` 登记为 `gap`，`fs:` 为 `same`；`EXPECT` 零不符。
- `nasm_corpus_syntax` 71/71、`nasm_macro_matrix` 不退化。
- Debug/Release CTest 全绿；`tests/unit_tests.py` 全绿；七道文档门禁全绿。
- 诊断码仍 480，覆盖表不低于 757。

## 不做

- 让 tatum 默认方言接受 `[es:di]`（会改既有语言可见行为）。
- 64 位下照发 `es:`/`cs:`/`ss:`/`ds:` 前缀（维持 ADR-0031 D5）。
- 方括号内段超越的其它错位解释（`[bx+es:di]`、`[di:es]`）。
- 括号内 `dword` 地址尺寸与段超越的组合语义（不在本卡范围）。

## 实际改动 / 偏离项

- 按方案落地：`parse_mem()` 首位段超越剥离 + `apply_seg_override()` 共用校验；
  方括号外路径同步改用该函数，行为不变。
- 测试实际新增 10 组（6 正例 + 4 反例），矩阵 79 → 89 条；单测
  `test_lang_asm` 8813 → 8835 checks。
- 偏离项：`docs/diagnostics.md` 的诊断调用点总数随新增的共用校验调用点
  从 756 增至 **757**（覆盖率仍 100%），已重新生成；状态与日志的指标
  同步为 757。其余无偏离。
- 未覆盖（有意）：`[es:0x10]` 的 moffs 形式未进矩阵；64 位 `es:` 等前缀
  维持拒绝并登记为 `gap`。
