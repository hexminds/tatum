---
card_id: TC-253
title: P21 批次十七：`{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 冲突诊断收口
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: [ADR-0190, ADR-0177, ADR-0143, ADR-0174]
related_task: [P21 APX]
related_inv: [INV-01, INV-06]
---

# TC-253 `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 冲突诊断收口

## 状态

Confirmed（2026-12-02 用户在上一批完成后要求「执行吧」，授权本批
ADR-0190 + TC-253 的执行范围）。

## 目标

让 `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 的**任意组合**统一报 `AS268`
（装饰符冲突），不再按排列顺序落到 `AS259`（缺 VEX 形式）或 `AS267`
（缺 REX2 形式）；`AS268` 文案补齐 `{vex}`。属语言可见诊断行为 → L2，
需要 ADR（本批为 ADR-0190）。

## 依据

- 语义：REX2（APX 传统形式前缀）与 VEX/EVEX 是互斥的编码路径，
  冲突不依赖助记符有没有某种形式（ADR-0190 D1）。
- 留白来源：ADR-0183 D5、ADR-0185 D5、ADR-0187 D4、ADR-0188 D4
  的「`{rex2}` 与 `{vex}`/`{evex}` 组合」，由 ADR-0190 D4 取代。
- 取证：NASM 3.02 对六种写法全部报 `instruction has conflicting
  prefixes`（`temp/tc253/*.asm`，不入库）。

## 改动前实测（`bits 64`，`--syntax nasm`）

| 源码 | 诊断 |
| --- | --- |
| `{rex2} {vex} add eax, ebx` | `AS259` |
| `{rex2} {vex} add rax, rbx` | `AS259` |
| `{vex} {rex2} add rax, rbx` | `AS259` |
| `{vex} vaddps {rex2} xmm0, xmm1, xmm2` | `AS267` |
| `{evex} {rex2} add rax, rbx` | `AS268`（文案缺 `{vex}`） |
| `{rex2} {nf} add rax, rbx` | `AS268`（文案缺 `{vex}`） |

## 变更级别与理由

L2：改语言可见诊断行为与文案（`AS268` 的触发面与文案），属
`change-control.md` §1 的「语言可见行为」；ADR-0190 已 Accepted。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm.c`：`encode_insn()` 在 `parse_operands()` 之后、分派
  之前新增统一冲突判定并报 `AS268`；删除 `enc_insn_db()` 的旧 AS268
  分支，更新其 `{rex2}` 块注释。
- `src/diag_codes.def`：`AS268` 描述加 `{vex}`；重新生成
  `docs/diagnostics.md`（生成物不得手改）。
- `tests/unit/test_lang_asm.c`：TC-239 负例块补 `{vex}` 组合断言。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc253-*`（全部
  `nasm_err`）。
- `docs/syntax-v0.1.md` §9.7 与装饰符说明、`docs/design-insn-tables.md`
  留白与新批次记录、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`。
- 本卡、ADR-0190、`.ai/sessions/` 交接与 INDEX。

### 2. 取向

- **判定点放在操作数解析之后**：`{rex2}` 可写在语句头或紧邻助记符
  之后（后者由 `extract_tail_decorator()` 在 `parse_operands()` 里记录），
  只有解析完成后两个标志都可靠；该位置也在数据库/手写/字符串指令
  全部分派之前，一处覆盖所有路径。
- **冲突优先于形式检查**：先报「两个前缀不能同时用」，再谈「有没有
  VEX/REX2 形式」。
- **`{nf}` 不单列**：它已置 `enc_evex`，判定只看 `enc_evex`。
- **文案只保留一份**：`AS268` 的消息与 `.def` 描述同时加 `{vex}`，
  `docs/diagnostics.md` 由生成器重出。

### 3. 兼容性与影响面

- 只改诊断码选择与文案，不改任何接受面、产物字节、数据表或生成表；
- `{rex2}` 单独使用、`{evex}`/`{nf}` 单独使用的行为不变；
- `bits 32` 下 `{rex2} {vex}` 由 `AS270` 改为 `AS268`（冲突更根本，
  见 ADR-0190 §5 负面项）；
- 既有 `tc239-rex2-evex` / `tc240-rex2-evex` 等矩阵条目仍为
  `nasm_err`，不受影响。

### 4. 被否决的方案与理由

- **只在 `enc_insn_db()` 顶部判定**：覆盖不到手写编码器与字符串指令，
  且两层判定会分叉（ADR-0190 §4）。
- **只在语句头前缀循环判定**：助记符后的 `{rex2}` 此时尚未记录，
  `{vex} vaddps {rex2} …` 会漏判。
- **维持 `AS259`/`AS267`**：诊断指向错误原因，且 `AS268` 文案继续
  缺 `{vex}`，INV-01/INV-06 无法收口。
- **接受组合并自选前缀**：无架构依据，静默改变用户意图。

### 5. 验证方式

- 单测：`{rex2} {vex}`（两种顺序、有/无 VEX 形式）、`{vex} vaddps
  {rex2}`、`{evex} {rex2}`、`{rex2} {nf}` 均断言
  `cannot be combined with '{vex}'`；保留既有 evex/nf 用例。
- 矩阵：`--filter tc253` 全部符合 `nasm_err`；再跑全量，确认既有条目
  无非预期变化。NASM 侧期望值来自 `temp/tc253` 实测（冲突前缀）。
- 门禁：`check_docs.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`doc_version.py --check`、
  `git diff --check`。
- 构建测试：Debug/Release 全量 CTest。

## 允许改动的文件（白名单）

- `src/lang_asm.c`、`src/diag_codes.def`、`docs/diagnostics.md`（生成物，经生成器）
- `tests/unit/test_lang_asm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/adr/0190-apx-rex2-vex-conflict.md`、`docs/adr/README.md`
- `docs/syntax-v0.1.md`、`docs/design-insn-tables.md`
- `docs/development-status.md`、`docs/development-log.md`
- `.ai/task-cards/TC-253-*.md`、`.ai/sessions/`

## 明确禁止

- 不得新增/修改 `tools/insns.dat`、`tools/regs.dat`、任何生成表或编码字节。
- 不得让 `{rex2} {vex}` 组合被接受，也不得静默择一前缀。
- 不得手改 `docs/diagnostics.md`（改 `.def` 后重新生成）。
- 不得改 `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（冻结快照）。
- 通用禁止项见 `AGENTS.md` §8。

## 验收

- [x] 六种组合均报 `AS268`，文案含 `{vex}`、`{evex}`、`{nf}`
- [x] 单测与 `tc253-*` 矩阵通过，全量矩阵不符 0
- [x] `docs/diagnostics.md` 由生成器重出且 `--check` 通过
- [x] syntax / design / status / log / ADR 索引口径一致
- [x] Debug/Release 全量 CTest 通过，无新增 warning
- [x] 受控文档各只升一轮
- [ ] 提交信息含 type 前缀与编号锚点（等用户授权后提交）

## 实际改动 / 偏离项（完成后填写）

- 实际改动与白名单一致：`lang_asm.c` 把冲突判定前移到 `encode_insn()`
  的 `parse_operands()` 之后并删除 `enc_insn_db()` 的旧分支；
  `diag_codes.def` 的 `AS268` 描述补 `{vex}`，`diagnostics.md` 由
  `gen_diag_codes.py` 重出；单测补 5 条组合负例并更新 3 处旧文案断言；
  矩阵补 `tc253-*` 6 条（全部 `nasm_err`）。
- 验证：`test_lang_asm` 14019→**14029**；矩阵 `--filter tc253` 6/6，
  完整矩阵 1767→**1773**（NASM 通过 1703、逐字节相同 1668、不符 0）；
  Debug/Release 各 **284/284**、0 failed；`check_docs.py`（259 docs /
  5214 id refs / 190 ADRs）、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（511 码 / 893/893）、
  `doc_version.py --check`（5 份变更文档均已升版）与
  `git diff --check` 全绿。
- 偏离项：ADR-0183/0185/0187/0188 的留白正文未回改，由 ADR-0190 D4
  声明取代（与 ADR-0189 的做法一致）；`bits 32` 下 `{rex2} {vex}`
  现在报 `AS268` 而非 `AS270`，已在 ADR-0190 §5 登记。
