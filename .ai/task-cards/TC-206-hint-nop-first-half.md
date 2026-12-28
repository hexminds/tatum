---
id: TC-206
title: P20 第二十八批：HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0149
---

# TC-206 HINT_NOP 保留 NOP 族补口（hint_nop1～hint_nop20）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0149 已置 Accepted）

## 目标

补 20 个助记符 / 60 个形式，接上 ADR-0141 预留的 HINT_NOP 前半段：

- `hint_nop1`～`hint_nop7`：`0F 18 /1`～`/7`。
- `hint_nop8`～`hint_nop15`：`0F 19 /0`～`/7`。
- `hint_nop16`～`hint_nop20`：`0F 1A /0`～`/4`。
- 每名三个形式：`r16/m16`（`SSE.66.0F`）、`r32/m32`（`SSE.NP.0F`）、`r64/m64`（`SSE.W.NP.0F`），能力键 `-`，xref 记 `a`。

不新增能力键、CPU 预设、类型词、`BC` 标记或诊断码；不改编码器与反汇编器核心。不做 `hint_nop0`、`hint_nop44`～`hint_nop63`、掩码 VMOVW、x87 零操作数形式、KeyLocker、TBM/XOP、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（传统 SSE 编码规格、访存分类）
- ADR：ADR-0149（本批）、ADR-0141（同族上一批与范围预留）、ADR-0054、ADR-0065 D3、ADR-0115 D5
- 上游计划项：`docs/plan/roadmap.md` §12 P20

## 变更级别与理由

L2：新增 20 个语言可见助记符与 60 个编码形式，改变生成物；按 `change-control.md` §1 须有 Accepted ADR。既有 `hint_nop21`～`hint_nop43`、prefetch 六行与全部既有字节不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 60 行（新 TC-206 注释块，同助记符三行相邻）。
   - `tools/xref_access.dat`：追加 20 条 `a`。
   - `src/lang_insn_tables.h`：跑 `gen_insn_tables.py` 重新生成。
   - `tests/unit/test_lang_asm.c`：正例覆盖 20 个助记符的 `ax` 代表形、`eax`/`rax`/`[rax]`/`dword [rax]`/`r8w` 边界；负例改为 `hint_nop0`、`hint_nop44`、错误宽度/类型/操作数个数。
   - `tests/unit/test_lang_disasm.c`：DecCase 覆盖寄存器形与内存形两条裁决路径，含整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：20 条 `ax` 代表形 + 边界条目，全部用 NASM 3.02 实测通过的写法。
   - 文档：ADR-0149 与索引、`syntax-v0.1.md`、`design-insn-tables.md`、`roadmap.md`、`development-status.md`、`development-log.md`、审计报告（重新生成与 `--check`）、本卡、交接记录。
2. **取向**：纯数据补行，复用 TC-198 的 `SSE.66/NP/W.NP` 三行写法与 `-` 能力键；固定 `/reg` 由编号映射；xref 记 `a`（NOP 不读写内存）。不改行序、不改 prefetch 行。
3. **兼容性与影响面**：只在 `insns.dat` 末尾追加，既有行序与字节不变；不触碰 Golden、`--show-config`、CLI 契约与诊断码。反汇编按行序裁决：`0F 18 /1`～`/4`、`/6`、`/7` 的内存形仍由更早的 prefetch 行承载，寄存器形与 `/5` 由本批行承载，往返字节不变。审计候选与未定计数预计不变。
4. **被否决的方案与理由**：见 ADR-0149 §4——补全 0～63、只补两宽度、映射到 prefetch 助记符、新建能力键、编码器别名、调整既有 prefetch 行序。
5. **验证方式**：NASM 3.02 实测字节（ADR-0149 §2 表）+ NASM `preinsns.pl` 生成规则；单测正反例；矩阵 `same`；反汇编 DecCase + 往返；`check_insn_tables.py`；审计重新生成 + `--check`；Debug/Release 全量 CTest 与文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0149-hint-nop-first-half.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-206-hint-nop-first-half.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/SESSION-20261201-11.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得新增或修改 `tools/cpus.dat`、`src/lang_cpu_tables.h`、能力键、类型词、`BC` 标记或诊断码。
- 不得改动 `hint_nop21`～`hint_nop43`、`nop` 或 prefetch 六行的编码与行序。
- 不得补 `hint_nop0`、`hint_nop44`～`hint_nop63`。
- 不得把 `hint_nop` 系列挂非空能力键，或给内存形记 `r`/`w`。
- 不得把掩码 VMOVW、x87 零操作数形式或 KeyLocker 混入本批。

## 测试计划

### 红阶段（先失败）

- `tests/unit/test_lang_asm.c`：20 个 `ax` 代表形 + 边界正例，预期因 `AS121` 失败；同时删除 TC-198 的 `hint_nop20 ax` 负例。
- `tests/unit/test_lang_disasm.c`：DecCase + 往返，预期解码失败。
- `tests/compare_nasm/nasm_syntax_matrix.py`：新增条目预期 tatum 侧 `AS121`。

### 绿阶段

- 追加 `insns.dat` 60 行与 `xref_access.dat` 20 条，重生成表。
- `python tests/check_insn_tables.py` 通过。

### 验证

- 矩阵新增条目全 `same`；单测绿；反汇编往返绿。
- 审计重新生成 + `--check` 逐字节复现；记录候选/未定实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。

## DoD

- [x] ADR-0149 Accepted、本卡 Confirmed（用户确认后）
- [x] 红阶段失败证据留存
- [x] 60 行数据 + 20 条 xref + 生成表（1562 助记符 / 3268 形式）
- [x] 单测/矩阵/反汇编/审计全绿
- [x] 文档与数字同步（`development-status.md` 统一取数）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际追加 60 行：`hint_nop1`～`7` 为 `0F18 /1`～`/7`，`hint_nop8`～`15` 为 `0F19 /0`～`/7`，`hint_nop16`～`20` 为 `0F1A /0`～`/4`；每个三行 `r16/m16`/`r32/m32`/`r64/m64`，能力键 `-`。与方案一致，无编码偏离。
- 首轮追加脚本的 PowerShell 算术表达式被解析成数组运算，写出 60 行错误的 `/reg` 且缺能力键列；已回退原始 3915 行后重写，`gen_insn_tables.py` 与 `check_insn_tables.py` 复核通过。属工具脚本问题，未进入提交。
- 验证实测：红阶段 `test_lang_asm` 31/11791、`test_lang_disasm` 13/6006 失败、矩阵 `tc206-*` 31 条不符；绿阶段 11822 / 6087、矩阵 1010 条（986 `same`、不符 0）；审计 1156 / 122 / 599 不变且 `--check` 一致；Debug/Release 284/284。
