---
id: TC-200
title: P20 前置任务：NASM {vex} 语句前缀
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0143
---

# TC-200 NASM `{vex}` 语句前缀

## 状态

Confirmed（2026-12-01T00:21:51+08:00，用户确认「按方案开工」：只做 `{vex}` 机制，不补 AVX-VNNI 数据行）

## 目标

在 NASM 方言实现语句级 `{vex}` 前缀：识别、剥除、强制选择
`.kind == 0` 的 VEX 形式，并为无 VEX 形式或位置非法的情况新增
`AS259`。本批**不补** AVX-VNNI 助记符/数据行，不改指令表行序。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-02、INV-04、INV-06）
- 设计章节：`docs/design-insn-tables.md`（VEX/EVEX 形式分类）、
  `docs/syntax-v0.1.md` §9.6（EVEX 装饰符）
- ADR：ADR-0143（本批，Proposed）、ADR-0002、ADR-0054、ADR-0074、
  ADR-0115 D5
- 上游事实：审计剩余候选中 AVX-VNNI VEX 族；NASM 3.02 实测
  `vpdpbusd` 默认 EVEX / `{vex}` 为 VEX（ADR-0143 §1）

## 变更级别与理由

L2：新增 NASM 方言的语言可见语句前缀与一个 error 诊断码；按
`change-control.md` §1 需有 Accepted ADR。指令表、能力键、CLI
契约与既有指令字节均不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/lang_asm.c`：新增 `{vex}` 记号识别；`asm_body()` 剥除前缀
     并只允许后续走指令路径；`encode_insn()`、`dispatch_insn()`、
     `enc_insn_db()` 增加 `force_vex` 与前缀源位置的局部传递；
     匹配循环跳过非 VEX 形式，入口检查是否存在 VEX 形式。
   - `src/diag_codes.def`：新增 `AS259`（error），文案见 ADR-0143 §2(4)。
   - `src/diag_codes_table.h`、`docs/diagnostics.md`：只跑
     `python tests/gen_diag_codes.py` 重新生成，不手改。
   - `tests/unit/test_lang_asm.c`：新增 NASM 方言正例（大小写、
     重复前缀、标签后）、默认方言负例、无 VEX 形式负例、与
     `rep` 混写负例；断言诊断文案子串。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc200-*`
     用例，覆盖 `{vex} vaddps`、`{VEX} vaddps`、重复 `{vex}`、
     标签后 `{vex}`；均为 `same`。
   - 文档：ADR-0143 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `development-status.md`、`development-log.md`、交接记录。
2. **取向**：复用 `LANG_TOK_PUNCT` 的 `{`/`}` 与 `LANG_TOK_IDENT`
   的 `vex`，不引入新 token 种类；`force_vex` 是语句局部参数，
   不进 `Operand`、不进 `Asm` 全局状态。VEX 判定唯一依据是生成器
   产物 `.kind == 0`（`VEX.*` 描述符）。
3. **兼容性与影响面**：默认方言、既有指令字节、既有诊断码、
   `insns.dat`、`cpus.dat`、两张生成指令表均不变；唯一新增用户可见
   行为是 NASM 方言的 `{vex}` 接受面与 `AS259`。诊断码表与
   `docs/diagnostics.md` 随 `gen_diag_codes.py` 变化。
4. **被否决的方案与理由**：见 ADR-0143 §3——重排行序、操作数装饰器、
   `LATEVEX`/`NOEVEX` CPU 名、新编码种类、复用 `AS074`、重复前缀报错。
5. **验证方式**：NASM 3.02 逐字节实测（ADR-0143 §1 表）；矩阵
   `tc200-*` 全 `same`；单测正反例；`diag_codes_check`、
   `gen_diag_codes.py --check`、`check_docs.py`、
   `doc_version.py --check`、`gen_test_docs.py --check`；
   Debug/Release 完整 CTest 与 0 warning 构建。

## 允许改动的文件（白名单）

- `docs/adr/0143-nasm-vex-prefix.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-200-nasm-vex-prefix.md`
- `src/lang_asm.c`
- `src/diag_codes.def`
- `src/diag_codes_table.h`（仅重新生成）
- `docs/diagnostics.md`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-01.md`

## 明确禁止

- 不得改 `tools/insns.dat`、`tools/xref_access.dat`、`tools/cpus.dat`
  或任何生成指令表；不得重排既有形式。
- 不得实现 `{evex}`、`LATEVEX`、`NOEVEX` 或新增 CPU 键。
- 不得把 AVX-VNNI 的 16 助记符 / 32 形式混入本批。
- 不得手改 `src/diag_codes_table.h` / `docs/diagnostics.md`。
- 不得复用 `AS074` 表示 `{vex}` 错误；不得让 `{vex}` 静默吞掉伪指令
  或语句前缀。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：NASM 方言 `{vex} vaddps` 预期先报
  `AS165`；默认方言同样失败；记录失败数。
- `tests/compare_nasm/nasm_syntax_matrix.py`：约 4 条 `tc200-*`
  预期 tatum 侧 `AS165`，NASM 侧逐字节通过。

### 绿阶段

- 实现语句前缀识别、`force_vex` 传递与 VEX 形式过滤；新增 `AS259`
  并重生成诊断码表与文档。
- 新增单测/矩阵用例全绿，既有单测计数只增不减。

### 验证

- `diag_codes_check` 与文档门禁全绿；Debug/Release 各 0 warning，
  CTest 全量通过；矩阵新增条目 `same`，无 `gap`/`diff`。
- 审计候选数保持 138（本批不改数据行）；若变化须查是否误改生成物。

## DoD

- [ ] ADR-0143 Accepted、本卡 Confirmed（用户确认后）
- [ ] 红阶段失败证据留存
- [ ] `{vex}` 识别 + VEX 过滤 + `AS259` 落地
- [ ] 单测、矩阵、诊断与文档门禁全绿
- [ ] 数字同步（`development-status.md` 统一取数）
- [ ] 交接记录 + 提交（用户授权后）
