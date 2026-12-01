---
card_id: TC-226
title: P20 第四十三批：Intel RAO-INT 指令族
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0166]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-226 Intel RAO-INT 指令族

## 状态

Confirmed（2026-12-01 用户经选项卡片选定「RAO-INT 指令族」；
ADR-0166 已置 Accepted，可以写实现代码）

## 目标

补 4 个助记符 / 8 个形式：`aadd`、`aand`、`aor`、`axor`，目的为内存、
源为同宽 GPR，操作码 `0F 38 FC`，pp 分别为 NP / 66 / F2 / F3。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（SSE、`/s`、`m32`/`m64`）、
  `docs/syntax-v0.1.md` §9（指令覆盖）
- ADR：ADR-0166（本批，**须 Accepted**）；ADR-0115（审计）、ADR-0002（行序首匹配）、
  ADR-0065 D3（访存分类）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 10 条；iced-x86 1.22 逐条解回；LLVM
  `rao-int-att.s` 的 i686 用例；CPUID.(EAX=7,ECX=1):EAX[3]

## 变更级别与理由

L2：新增 4 个助记符的语言可见行为与 1 个能力键。既有字节、公共 API、CLI
契约、诊断格式与生成物契约不变。按 `change-control.md` §1 必须有 Accepted
的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：末尾追加 8 行（每助记符 `m32,r32` 与 `m64,r64`）。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `rao-int`（父级 `i686`、`ortho`、
     `min_bits 32`），不挂型号。
   - `tools/xref_access.dat`：追加 4 条 `x r`。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器。
   - `tests/unit/test_lang_asm.c`：10 条正例 + 1 条能力键正例 + 负例。
   - `tests/unit/test_lang_disasm.c`：8 条 DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc226-*`。
   - 文档：本 ADR、ADR 索引、`syntax-v0.1.md`、`design-insn-tables.md`、
     `plan/roadmap.md`、`development-status.md`、`development-log.md`、
     审计报告、本卡、交接。
2. **取向**
   - 全部复用既有 SSE 编码路径：`SSE.NP/66/F2/F3.0F38:FC/s`，`W` 显式给
     64 位行。
   - 目的用 `m32`/`m64`（仅内存），源用 `r32`/`r64`；内存宽度可省略、
     由源操作数推出（`aadd [rax], eax` 是 32 位形态），只禁止寄存器目的。
   - 新键只追加到 `[isa]` 末尾，位序不影响既有掩码。
3. **兼容性与影响面**
   - 纯增量：既有助记符、字节、诊断码与 CLI 契约不变。
   - 生成物：形式 3511→**3519**、助记符 1700→**1704**、能力键 100→**101**；
     类型词 91 不变；`insns.dat` 4272→**4284** 行。
   - 审计：候选 43→**39**、两侧成功 1235→**1239**、未定 599 不变。
4. **被否决的方案与理由**：见 ADR-0166 §4——跟随 NASM 的 64 位限制、
   `r32/m32` 允许寄存器目的、`memg` 共享宽度、`$group` 模板、宽度混用、
   无证据挂型号、顺带做 APX。
5. **验证方式**
   - 期望字节来源：ADR-0166 §2（NASM 3.02 实测 + iced-x86 解码）。
   - 正例：12 条（32/64 位、四种前缀、`disp8`、高位寄存器、可省略的
     内存宽度）。
   - 负例：`aadd eax, ebx`、`aadd [rax], ax`、三操作数、`cpu avx2` 缺键。
   - 反汇编：8 条 DecCase 与整段往返。
   - 矩阵：`tc226-*` 全 `same`。
   - 生成物：`gen_insn_tables.py` + `gen_cpu_tables.py` +
     `tests/check_insn_tables.py`。
   - 审计：重新生成 + `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0166-rao-int.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-226-rao-int.md`
- `tools/cpus.dat`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/syntax-v0.1.md`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得改动既有 SSE 行的字节、行序优先级或诊断码。
- 不得放行寄存器目的；不得为 16 位操作数开形式。
- 不得把 `rao-int` 挂到任何 CPU 型号。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- 现二进制：四个助记符全部报 `AS121: unsupported instruction`。
- 矩阵 `tc226-*` 在 tatum 侧失败。

### 绿阶段

- 改数据 8 行 + 1 键 + 4 条 xref，重新生成两个头文件，
  `python tests/check_insn_tables.py` 通过；补单测/DecCase/矩阵。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc226-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0166 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 8 行数据、1 个能力键与 4 条 xref 落地，生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] 关键数字按实测刷新；交接记录写卡号 TC-226。

## 需要同步的文档

- [x] `docs/adr/0166-rao-int.md`（0.1，Accepted）
- [x] `docs/adr/README.md`（1.91→1.92）
- [x] `docs/syntax-v0.1.md`（1.49→1.50：ISA 键清单与指令覆盖）
- [x] `docs/design-insn-tables.md`（0.94→0.95：本批数据形态记录）
- [x] `docs/plan/roadmap.md`（0.151→0.152）
- [x] `docs/development-status.md`（2.125→2.126）
- [x] `docs/development-log.md`（0.307→0.308）
- [x] `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（0.4→0.5，重新生成）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `tools/insns.dat`：末尾追加 8 行（4 助记符 × `m32,r32` / `m64,r64`）；
  `insns.dat` 4272→**4284** 行（含 4 行注释）。
- `tools/cpus.dat`：`[isa]` 末尾追加 `rao-int`（父级 `i686`、`ortho`、
  `min_bits 32`），不挂型号；能力键 100→**101**。
- `tools/xref_access.dat`：追加 `aadd`/`aand`/`aor`/`axor` 四条 `x r`。
- `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：仅重新生成；
  助记符 1700→**1704**、形式 3511→**3519**、类型词 91 不变。
- 测试：`test_lang_asm` 12674→**12710**（12 条正例 + 1 条能力键正例 +
  5 条负例），`test_lang_disasm` 7679→**7751**（12 条 DecCase）；矩阵
  新增 `tc226-*` 12 条全 `same`。
- 审计：候选 43→**39**、两侧成功 1235→**1239**、未定 599 不变；`--check`
  复现一致。
- 文档：ADR-0166（0.1，Accepted）、ADR 索引 1.91→1.92、
  `syntax-v0.1.md` 1.49→1.50、`design-insn-tables.md` 0.94→0.95、
  `plan/roadmap.md` 0.151→0.152、`development-status.md` 2.125→2.126、
  `development-log.md` 0.307→0.308、审计报告 0.4→0.5、本卡、交接。

### 偏离项

- 计划里 `rao-int` 的父级写 `-`，红阶段发现 `cpu rao-int` 单独启用时
  `0F 38` 基线检查报「requires 80286 or later」；改为父级 `i686`
  （任何支持 RAO-INT 的处理器都具备 P6 基线），ADR/TC 已同步。
- 计划把 `aadd [rax], eax` 列为负例；实测这是合法的 32 位形态（内存宽度
  由源操作数推出，NASM 同样编成 `0F 38 FC 00`），已改为正例并同步文档。
