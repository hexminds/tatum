---
card_id: TC-218
title: P20 第三十九批：Intel AMX-COMPLEX 与 AMX-TF32
level: L2
status: Done
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0160]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-218 Intel AMX-COMPLEX 与 AMX-TF32

## 状态

Done（2026-12-01 实现与全量验证完成；ADR-0160 Accepted）

## 目标

补 3 个助记符 / 3 个形式，全部复用 ADR-0159 已落地的 `tmm`、`VEX`、`NDS3` 与 `B64`：

- AMX-COMPLEX：`tcmmimfp16ps`、`tcmmrlfp16ps`；
- AMX-TF32：`tmmultf32ps`。

新增能力键 `amx-complex`、`amx-tf32`（父级 `amx-tile`），不挂任何型号。
编码器与反汇编预期零改动；若实现中发现必须改 C 代码，先改 ADR/本卡再动代码。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（VEX 规格、`NDS3`、`B64`、`tmm`）
- ADR：ADR-0160（本批，**须 Accepted**）；ADR-0159（基础设施来源）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02（`compiled on Jun 28 2026`）`-f bin` 实测 + `ndisasm -b 64`
  往返 + NASM 手册 F.1.102；SDM Vol.2A AMX 编码表；iced-x86 1.22 早于该编码，
  不作判据

## 变更级别与理由

L2：新增 3 个语言可见助记符与 2 个语言可见能力键（`cpu` 指令与键名闭包），
改变生成物与审计口径。编码路径、既有字节、公共 API、CLI 契约与诊断码不变。
按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：追加 3 行（ADR-0160 D1），全部 `VEX.B64.NDS3.L0.*.0F38`。
   - `tools/cpus.dat`：`[isa]` 末尾追加 `amx-complex`、`amx-tf32`（父 `amx-tile`，
     `ortho 32`）；不动任何型号行。
   - `tools/xref_access.dat`：追加 3 条 `w r r`。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器。
   - `tests/unit/test_lang_asm.c`：3 条正例、模式/操作数/能力负例。
   - `tests/unit/test_lang_disasm.c`：3 条 DecCase（含整段往返）。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc218-*`。
   - `.ai/nasm-bugs.md`：追加 BUG-045（NASM 对 `TMMULTF32PS`/`TDPBF8PS`/`TTRANSPOSED`
     缺 `LONG`/`PROT` 元数据，`bits 16`/`bits 32` 误接受）。
   - 文档：ADR-0160、`docs/adr/README.md`、`docs/design-insn-tables.md`、
     `docs/syntax-v0.1.md`（键名清单）、`docs/plan/roadmap.md`、
     `docs/development-status.md`、`docs/development-log.md`、审计报告、本卡、交接。
2. **取向**
   - 3 条全部复用既有 `VEX` 路径：`NDS3` 的 `reg`=op0、`rm`=op1、`vvvv`=op2；
     `B64` 限定长模式；`tmm` 走既有寄存器类。
   - `tcmmimfp16ps` 与 `tcmmrlfp16ps` 共用操作码 `6C`，靠 pp（66/NP）区分；
     `tmmultf32ps` 用操作码 `48`、pp=66。三者与既有行无编码冲突（已核对
     `0F38:48` 未被占用，`0F38:6C` 仅 `ttdpbf16ps` 的 F3）。
   - 能力键只作显式键，父级 `amx-tile` 是前置闭包，不自动授予子键；
     `sapphirerapids` 因此仍拒绝这三条。
3. **兼容性与影响面**
   - 纯增量：既有助记符、形式、字节、诊断码、CLI 契约不变。
   - 生成物：助记符 1683→1686、形式 3484→3487、能力键 94→96；
     类型词 91、寄存器 212 不变（预期，以生成器实测为准）。
   - 审计：候选 47→44、两侧都成功 1231→1234（预期，以实测为准）。
   - 矩阵：新增 `tc218-*`，不改变既有条目。
4. **被否决的方案与理由**：见 ADR-0160 §4——复用 `amx-tile`/`amx-transpose` 键、
   按代号挂型号、新增编码种类或 `NDS4`、做助记符别名、顺带补 OBSOLETE TRANSPOSE
   别名、跟随 NASM 允许 16/32 位编码、新增类型词。
5. **验证方式**
   - 期望字节来源：ADR-0160 §2（NASM 3.02 实测 + `ndisasm` 往返 + SDM）。
   - 正例：`tcmmimfp16ps tmm0,tmm1,tmm2` → `C4 E2 69 6C C1`；
     `tcmmrlfp16ps tmm0,tmm1,tmm2` → `C4 E2 68 6C C1`；
     `tmmultf32ps tmm0,tmm1,tmm2` → `C4 E2 69 48 C1`；另加高寄存器组合。
   - 负例：`tmm8`、两操作数、内存操作数、`xmm` 参与、`bits 32`/`bits 16` 各覆盖、
     `cpu nehalem` 缺键、`cpu sapphirerapids` 缺 `amx-complex`/`amx-tf32`。
   - 反汇编：3 条 DecCase 与整段往返；`6C` 的 pp=66/NP/F3 三义各覆盖。
   - 矩阵：`tc218-*` 全部 `same`。
   - 生成物：`gen_insn_tables.py`、`gen_cpu_tables.py` + `tests/check_insn_tables.py`。
   - 审计：候选 47、两侧都成功 1231、未定 599 均保持不变（实测）。这三条在审计
     模板中属「未定」（模板不含 `tmm` 操作数），本批不改变审计计数；报告重新生成
     后正文逐字节一致。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0160-amx-complex-tf32.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-218-amx-complex-tf32.md`
- `tools/insns.dat`
- `tools/cpus.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `.ai/nasm-bugs.md`
- `docs/design-insn-tables.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得改动既有 AMX/AVX/SSE 数据行、寄存器类、能力键或诊断码。
- 不得把 `amx-complex`/`amx-tf32` 挂到任何型号（含 `sapphirerapids`）。
- 不得放宽 `B64`；不得跟随 NASM 在 `bits 16`/`bits 32` 接受 `tmmultf32ps`。
- 不得顺带做 TRANSPOSE 的 RS/RST1 四条漏项、6 条 OBSOLETE transpose 形式、
  AMX-AVX512 的 6 条 `zmm`+`tmm` 形式。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：3 条正例当前报 `AS121`（未知助记符）。
- `test_lang_disasm`：3 条 DecCase 当前退化为 `db` 或长度不符。
- 矩阵：`tc218-*` 在 tatum 侧失败。

### 绿阶段

- 追加 3 行数据、2 个键、3 条 xref；重新生成两个头文件；
  `python tests/check_insn_tables.py` 通过。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc218-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release `--clean-first` 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0160 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 3 行数据、2 个键、3 条 xref 落地，生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] BUG-045 已登记；关键数字按实测刷新；交接记录写卡号 TC-218。

## 需要同步的文档

- [x] `docs/adr/0160-amx-complex-tf32.md`（0.1，Accepted）
- [x] `docs/adr/README.md`（1.85→1.86）
- [x] `docs/design-insn-tables.md`（0.91→0.92）
- [x] `docs/syntax-v0.1.md`（1.46→1.47，键名清单）
- [x] `docs/plan/roadmap.md`（0.147→0.148）
- [x] `docs/development-status.md`（2.119→2.120）
- [x] `docs/development-log.md`（0.301→0.302）
- [x] `.ai/nasm-bugs.md`（BUG-045，append-only）

## 实际改动 / 偏离项（完成后填写）

- **数据**：`tools/insns.dat` 追加 3 行（`tcmmimfp16ps`/`tcmmrlfp16ps` 的 `VEX.B64.NDS3.L0.66/NP.0F38:6C`，`tmmultf32ps` 的 `VEX.B64.NDS3.L0.66.0F38:48`）；`tools/cpus.dat` 追加 `amx-complex`/`amx-tf32`（父 `amx-tile`，键 94→96），不挂型号；`tools/xref_access.dat` 追加 3 条 `w r r`。`src/lang_asm.c`、`src/lang_disasm.c` **零改动**。
- **生成物**：`gen_insn_tables.py` → 1686 助记符 / 3487 形式；`gen_cpu_tables.py` → 96 键 / 212 寄存器；`tests/check_insn_tables.py` 通过。
- **红阶段**：`test_lang_asm` 8 of 12460 失败（6 条正例 + 2 条能力负例），`test_lang_disasm` 3 of 7403 失败；矩阵 `tc218-*` 未跑（tatum 侧无此助记符）。
- **绿阶段**：`test_lang_asm` **12466**、`test_lang_disasm` **7415** 全绿；矩阵 1197→**1203**（NASM 通过 1183、逐字节相同 1179、EXPECT 不符 0）；Debug/Release 各 **284/284**；文档门禁全绿。
- **偏离项 1（审计预期）**：原方案预期候选 47→44、两侧成功 1231→1234。实测三项均**不变**：审计脚本的试探模板不含 `tmm` 操作数，这三条一直归「未定」（599），本次不改变候选与成功计数；报告正文与提交版逐字节一致（仅脚本重写了 frontmatter，已恢复原值）。ADR-0160 §5、本卡与交接已按实测订正。
- **偏离项 2（NASM 前提）**：ADR-0159 记录的「NASM 3.02 不认 AMX-COMPLEX」被本轮实测证伪；已在 ADR-0160 §1 更正，不改写 ADR-0159 正文。
- **新增 BUG-045**：NASM 对 `tmmultf32ps`（及既有 `tdpbf8ps`、`ttransposed`）缺 `LONG`/`PROT` 元数据，`bits 16`/`bits 32` 误接受；本仓按 SDM 用 `B64` 拒绝。
- **实测字节**：`tcmmimfp16ps tmm0,tmm1,tmm2`=`C4 E2 69 6C C1`、`tcmmrlfp16ps`=`C4 E2 68 6C C1`、`tmmultf32ps`=`C4 E2 69 48 C1`；高寄存器组合与 NASM、`ndisasm` 一致。
