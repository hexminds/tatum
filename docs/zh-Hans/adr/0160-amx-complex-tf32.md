---
title: P20 第三十九批：Intel AMX-COMPLEX 与 AMX-TF32
adr_id: ADR-0160
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# ADR-0160 P20 第三十九批：Intel AMX-COMPLEX 与 AMX-TF32

- **状态**：Accepted（2026-12-01 用户确认「确认，开始实现」）
- **日期**：2026-12-01
- **影响范围**：`tools/insns.dat`（3 行）、`tools/cpus.dat`（2 个 `[isa]` 键）、
  `tools/xref_access.dat`（3 条）、`src/lang_insn_tables.h` 与 `src/lang_cpu_tables.h`（重新生成）、
  `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
  `tests/compare_nasm/nasm_syntax_matrix.py`、`.ai/nasm-bugs.md`（BUG-045）、
  `docs/design-insn-tables.md`、`docs/syntax-v0.1.md`、`docs/plan/roadmap.md`、
  `docs/development-status.md`、`docs/development-log.md`、
  `docs/comparison/nasm-insn-coverage-audit-2026-11.md`、`.ai/sessions/`
- **相关**：ADR-0159（上一批 AMX，本批基础）、ADR-0001（数据驱动）、
  ADR-0002（行序首匹配）、ADR-0032（VEX 批次口径）、
  ADR-0044（能力键口径）、ADR-0065 D3（访存分类）

## 1. 背景与问题

ADR-0159 / TC-217 已补 25 条 AMX 形式，
但按当时的探测结论把 AMX-COMPLEX（`tcmmimfp16ps`、`tcmmrlfp16ps`）留在范围外，
理由是「NASM 3.02 不认这些助记符，无法取证」。本轮重新用同一份 NASM 3.02（`compiled on Jun 28 2026`）
实测，**该前提不成立**：三条活跃指令全部可以汇编，且 `ndisasm` 能原样解回。

同时发现 NASM 手册 F.1.102 把三条指令标为：

- `TCMMIMFP16PS` / `TCMMRLFP16PS`：`LONG,PROT,AMXCOMPLEX,X86_64`；
- `TMMULTF32PS`：只有 `AMXTF32`（**缺 `LONG`/`PROT`/`X86_64`**）。

因此本批要做的是 **3 个助记符 / 3 个形式**：

1. AMX-COMPLEX：`tcmmimfp16ps`、`tcmmrlfp16ps`；
2. AMX-TF32：`tmmultf32ps`。

**对既有 ADR 的更正**：ADR-0159 §4 表格最后一行与 §6 第三条基于早先的探测结果，
其事实前提已证伪。本 ADR 完成 §6 所说的「另立卡」，并更正该事实前提；
ADR-0159 的任何编码决策与已登记字节均不改变，也不改写其历史正文。

**NASM 元数据缺口**：`TMMULTF32PS`（以及既有的 `TDPBF8PS`、
`TTRANSPOSED`）在 NASM 3.02 中被 `bits 16`/`bits 32` 接受并编出与 `bits 64` 相同的字节，
而 AMX 按 SDM 只在 64 位模式合法。本批按 SDM 与既有 `B64` 口径处理，
并登记 BUG-045；**不以 NASM 的接受范围作为模式判据**。

## 2. 上游依据与实测字节

**NASM 3.02 `-f bin` 实测**（全部 `bits 64`，`C4` 三字节 VEX）：

| 源码 | 字节 | 字段判读 |
| --- | --- | --- |
| `tcmmimfp16ps tmm0, tmm1, tmm2` | `C4 E2 69 6C C1` | `E2`：map=2（0F38）；`69`：W=0、`~vvvv`=2、L=0、pp=66；`C1`：mod=11、reg=0、rm=1 |
| `tcmmrlfp16ps tmm0, tmm1, tmm2` | `C4 E2 68 6C C1` | 同上，仅 pp=NP |
| `tmmultf32ps tmm0, tmm1, tmm2` | `C4 E2 69 48 C1` | 操作码 `48`，pp=66，其余同上 |

判读：

- 三条都是 3 操作数，编码角色与既有 `NDS3` 完全一致：`ModRM.reg`=目的（op0）、
  `ModRM.rm`=第二源（op1）、`VEX.vvvv`=第三源（op2）。
- `tcmmimfp16ps` 与 `tcmmrlfp16ps` 共用操作码 `6C`，只靠强制前缀区分；
  `tmmultf32ps` 用操作码 `48`。三者与既有 `ttdpbf16ps`（`6C` + F3）都不冲突。
- `ndisasm -b 64` 对三串字节原样解回上述三个助记符，无歧义。
- NASM 边界：`tmm8` 报 `symbol 'tmm8' not defined`；两操作数、内存操作数、
  `xmm` 参与均报 `invalid combination of opcode and operands`；
  `tcmm*` 在 `bits 16`/`bits 32` 下报 `instruction not supported in ... mode`；
  **`tmmultf32ps` 在 `bits 16`/`bits 32` 下被接受**（NASM 元数据缺 `LONG`，BUG-045）。
- 第三方复核：iced-x86 1.22 早于这些编码，未作为判据；
  判据为「SDM Vol.2A 的 AMX 编码表 + NASM 实测字节 + `ndisasm` 往返」。

## 3. 决策

**D1 数据 3 行**（全部带 `B64`，复用既有 `VEX`/`NDS3`/`tmm`）

```text
tcmmimfp16ps     tmm,tmm,tmm       VEX.B64.NDS3.L0.66.0F38:6C/r  amx-complex
tcmmrlfp16ps     tmm,tmm,tmm       VEX.B64.NDS3.L0.NP.0F38:6C/r  amx-complex
tmmultf32ps      tmm,tmm,tmm       VEX.B64.NDS3.L0.66.0F38:48/r  amx-tf32
```

**D2 能力键 2 个**（`[isa]` 末尾追加，键 94→96，父级 `amx-tile`）

```text
amx-complex    AMX-COMPLEX    amx-tile     ortho 32
amx-tf32       AMX-TF32       amx-tile     ortho 32
```

**不把新键挂到任何型号**（含 `sapphirerapids`）：
没有逐项数据表证据表明现有型号支持 AMX-COMPLEX / AMX-TF32，
按 AGENTS「不猜」原则只提供显式键。父级 `amx-tile` 是前置闭包，不自动授予子键。

**D3 交叉引用**：`xref_access.dat` 追加 3 条 `w r r`（目的写、两源读）。

**D4 编码器与反汇编零改动**：`tmm` 渲染、`B64` 模式校验、VEX map 2、
`NDS3` 角色与三操作数 `reg/rm/vvvv` 均已由 ADR-0159 落地；
本批预期只改数据、生成物与测试。若实现中发现必须改 C 代码，先改本 ADR 与任务卡再动代码。

**D5 生成物与文档**：只跑 `tools/gen_insn_tables.py`、
`tools/gen_cpu_tables.py` 重新生成两张头文件，并用 `tests/check_insn_tables.py` 校验；
同步 `design-insn-tables.md`、`syntax-v0.1.md` 的键名清单、`roadmap.md`、
`development-status.md`、`development-log.md`、审计报告与 ADR 索引。

## 4. 被否决的方案

| 方案 | 否决理由 |
| --- | --- |
| 把 3 条挂到既有 `amx-tile` 或 `amx-transpose` 键 | AMX-COMPLEX / AMX-TF32 在 SDM 与 NASM 中都是独立特性；复用会让 `sapphirerapids`（已有 `amx-tile`）误接受，违反 INV-01 |
| 按代号挂到 `graniterapids`/`diamondrapids` | 无逐项数据表证据，按 AGENTS「不猜」原则留待复审 |
| 新增编码种类或 `NDS4` 角色 | 实测字节与既有 `NDS3` 逐字段一致，新增只会复制前缀/ModRM 路径，违反「数据驱动、不复制路径」 |
| 复用 `ttdpbf16ps` 的 `6C` 行或做助记符别名 | 前缀不同（66/NP/F3）、助记符不同；别名会让反汇编无法唯一还原，违反 INV-01 |
| 顺带补 NASM 的 OBSOLETE TRANSPOSE 别名（`ttcmmimfp16ps`、`ttmmultf32ps`、`ttdpfp16ps` 等） | 手册明确标 `OBSOLETE,NEVER`，无架构状态证据；不属本批范围 |
| 跟随 NASM 允许 `tmmultf32ps` 在 `bits 16`/`bits 32` 编码 | AMX 按 SDM 只在 64 位模式合法；跟随会破坏既有 `B64` 口径，构成语言行为错误 |
| 为三条新增类型词或内存形式 | 三条都是纯 `tmm,tmm,tmm` 寄存器形式，无新操作数种类 |

## 5. 验证与风险

- **红阶段**：`test_lang_asm` 的 3 条正例当前报 `AS121`（未知助记符）；
  `test_lang_disasm` 的 3 条 DecCase 退化为 `db` 或长度不符；
  矩阵 `tc218-*` 在 tatum 侧失败。
- **绿阶段**：D1–D5 落地，重新生成两张头文件，
  `python tests/check_insn_tables.py` 通过。
- **正例**：3 个助记符各至少一条；覆盖 `tmm7` 与不同寄存器组合。
- **负例**：`tmm8`、两操作数、内存操作数、`xmm` 参与；
  `bits 32`/`bits 16` 下三条全部拒绝（`B64`）；`cpu nehalem` 缺键；
  `cpu sapphirerapids` 缺 `amx-complex`/`amx-tf32` 时拒绝。
- **反汇编**：3 条 DecCase 加整段往返；`6C` 的 pp=66/NP/F3 三义各覆盖。
- **矩阵**：`tc218-*` 覆盖 3 个助记符与寄存器边界，全部 `same`。
- **审计**：候选保持 47、两侧都成功保持 1231、未定 599。
  这三条在审计脚本的试探模板里归入「未定」（模板不含 `tmm` 操作数），
  新增数据行不改变审计计数；报告重新生成后正文与提交版逐字节一致（实测）。
- **生成物**：助记符 1683→1686、形式 3484→3487、
  能力键 94→96；类型词 91 与寄存器 212 不变（预期，以生成器实测为准）。
- **风险**：纯增量数据，既有助记符、字节、诊断码与 CLI 契约不变；
  唯一的行为差异是新增两个键的接受集合。
  NASM 的 `LONG` 元数据缺口记录为 BUG-045，明确以 SDM 为准。

## 6. 复审触发条件

- 取得 Granite Rapids / Diamond Rapids 等型号对
  AMX-COMPLEX / AMX-TF32 的逐项数据表证据后，补对应型号行。
- NASM 修正 `TMMULTF32PS`/`TDPBF8PS`/`TTRANSPOSED` 的 `LONG` 元数据后，
  复核 BUG-045 与十六/三十二位负例。
- iced-x86 增加这几条编码后，补第三方解码复核。
- SDM 扩展 AMX-COMPLEX（超过两条指令）或修改编码时，另立批次。
