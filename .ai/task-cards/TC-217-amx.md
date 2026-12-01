---
id: TC-217
title: P20 第三十八批：Intel AMX（tmm 寄存器与 7 个子族）
status: Confirmed
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
adr: ADR-0159
---

# TC-217 Intel AMX

## 状态

Confirmed（2026-12-01 用户确认「按方案全做」；ADR-0159 已置 Accepted，可以写实现代码）

## 目标

1. 新增寄存器类 `tmm0`–`tmm7` 与类型词 `tmm`。
2. 新增类型词 `m512sib`（512 位内存，强制 SIB，变址为通用寄存器）。
3. 补 25 个助记符 / 25 个形式，覆盖 7 个子族：
   - AMX-TILE：`ldtilecfg`、`sttilecfg`、`tilerelease`、`tilezero`、
     `tileloadd`、`tileloaddt1`、`tilestored`；
   - AMX-INT8：`tdpbssd`、`tdpbsud`、`tdpbusd`、`tdpbuud`；
   - AMX-BF16：`tdpbf16ps`；AMX-FP16：`tdpfp16ps`；
   - AMX-FP8：`tdpbf8ps`、`tdphf8ps`、`tdpbhf8ps`、`tdphbf8ps`（VEX MAP5）；
   - AMX-TRANSPOSE：`ttransposed`、`ttdpbf16ps`、`t2rpntlvwz0`、
     `t2rpntlvwz0t1`、`t2rpntlvwz1`、`t2rpntlvwz1t1`；
   - AMX-MOVRS：`tileloaddrs`、`tileloaddrst1`。
4. 新增能力键 `amx-tile`、`amx-int8`、`amx-bf16`、`amx-fp16`、`amx-fp8`、
   `amx-transpose`、`amx-movrs`，`sapphirerapids` 挂前三者。
5. 生成器与编码器的基础设施：VEX 接受 `B64` 与 `M5`/`M6`；新增 `R0` 形式旗标；
   新增 `OPF_SIB` 与强制 SIB 的地址分支；反汇编渲染 tmm 与 MAP5。

不做 AMX-COMPLEX（NASM 3.02 不认）、不按代号推断 FP16/FP8 的型号归属。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01～INV-05、INV-08）
- 设计章节：`docs/design-insn-tables.md`（寄存器类、类型词、VEX 旗标）
- ADR：ADR-0159（本批）、ADR-0001、ADR-0002、ADR-0032、ADR-0044、ADR-0065 D3、ADR-0153
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测（ADR-0159 §2）；SDM Vol.2A 编码表（TILELOADD 明确
  「required to use SIB addressing」）；iced-x86 1.22 复核 `Code` 4224–4235

## 变更级别与理由

L2：新增一个寄存器类、两个类型词、25 个语言可见形式、7 个能力键，并首次让 VEX
使用 MAP5 与 64 位独占旗标；改变生成物与能力闭包。按 `change-control.md` §1 必须有
Accepted 的 ADR。既有指令字节、公共 API、CLI 契约与诊断码不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/regs.dat`：追加 `tmm0`–`tmm7`（宽度 0、code 0..7、标志 `T`）。
   - `tools/gen_cpu_tables.py`：`RegDef` 增加 `tmm` 位，解析 `T` 标志。
   - `tools/gen_insn_tables.py`：`TYPE_WORDS` 追加 `tmm` 与 `m512sib`；
     VEX 规格正则与 `FLAGS` 接受 `B64`、`M5`、`M6`；新增形式旗标 `R0`。
   - `tools/insns.dat`：追加 25 行（ADR-0159 D3）；头部补 `tmm`/`m512sib`/`R0`
     与 VEX 的 `B64`/`M5` 说明。
   - `tools/cpus.dat`：`[isa]` 追加 7 键；`sapphirerapids` 追加
     `amx-tile,amx-int8,amx-bf16`。
   - `tools/xref_access.dat`：`tileloadd`/`tileloaddt1`/`tilestored`/`t2rpntlvwz*`/
     `tileloaddrs*` 记 `- r` 或 `r -`；`ldtilecfg` 记 `- r`，`sttilecfg` 记 `r -`。
   - `src/lang_cpu_tables.h`、`src/lang_insn_tables.h`：只跑生成器。
   - `src/lang_asm.c`：`OPF_SIB` 强制 SIB；`R0` 的 ModRM 生成；tmm 走既有
     reg/rm/vvvv 编码；VEX MAP5 已可写。
   - `src/lang_disasm.c`：tmm 渲染、`R0` 校验、VEX `mmmmm=5`。
   - 测试：`tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、
     `tests/compare_nasm/nasm_syntax_matrix.py`。
   - 文档：`docs/adr/0159-amx.md`、`docs/adr/README.md`、
     `docs/design-insn-tables.md`、`docs/syntax-v0.1.md`（键名）、
     `docs/plan/roadmap.md`、`docs/development-status.md`、
     `docs/development-log.md`、审计报告、本卡、交接记录。
2. **取向**
   - 25 条全部复用既有 `VEX` 编码路径；3 操作数形式用既有 `NDS3` 角色
     （`reg`=op0、`rm`=op1、`vvvv`=op2），`tilestored` 用既有 `/s`，`tilerelease`
     用既有 `void` + `/n`。
   - 新增的只有三处：`tmm` 寄存器类、`m512sib` 的强制 SIB、`tilezero` 的 `R0`。
   - 强制 SIB 通过在地址编码里置 `has_sib=true` 并允许无变址（index=4）实现，
     比例与位移继续走既有逻辑（SDM 允许两者）。
   - `m512sib` 不输出宽度关键字，反汇编渲染裸 `[mem]`。
3. **兼容性与影响面**
   - 只追加数据与词汇；既有助记符、形式、字节、诊断码不变。
   - `TYPE_WORDS`、`RegDef` 追加在末尾，既有枚举值与生成索引不位移。
   - `FLAGS` 增加 `B64`/`R0`：`B64` 只影响显式标注的行；`R0` 只影响本批一行。
   - 能力键 87→94（仍在 128 位上限内）；既有型号闭包不变。
   - 生成物：助记符 1658→1683、形式 3459→3484、类型词 89→91、能力键 87→94，
     `insns.dat` 行数以实测为准。
4. **被否决的方案与理由**：见 ADR-0159 §4——复用 `k`/`mm`、用 VSIB、新编码种类、
   新 `NDS4` 角色、`FIXED` 表达 `tilerelease`、`/0` 表达 `tilezero`、
   照 NASM 的 `[rsp+rbx]`、按代号挂型号、本批做 AMX-COMPLEX。
5. **验证方式**
   - 期望字节来源：ADR-0159 §2 的 NASM 3.02 表；iced-x86 1.22 的 `Code` 4224–4235。
   - 单测正例：25 助记符各一条 + `tmm7`、`[r8+r9]`、`[rax]`、`[rax+rbx*2]`、
     `[rax+16]`、`[rsp+rbx]`（6 字节，base=100 即 RSP）、`tilezero tmm7`、
     `cpu sapphirerapids` 三条子族。
   - 单测负例：`tmm8`、`tileloadd xmm0, [rax+rbx]`、`tilezero [rax]`、
     `tileloadd tmm0, tmm1`、`bits 32` 与 `bits 16` 各一条、
     `cpu nehalem` 缺键、`cpu sapphirerapids` 上 `tdpfp16ps` 缺 `amx-fp16`。
   - 反汇编：25 条 DecCase 与整段往返；`49` 三义、`4B` 三义各覆盖。
   - 矩阵：`tc217-*` 覆盖 25 助记符与关键边界，全部 `same`。
   - 生成物：`gen_insn_tables.py`、`gen_cpu_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0159-amx.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-217-amx.md`
- `tools/regs.dat`
- `tools/gen_cpu_tables.py`
- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `tools/cpus.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_cpu_tables.h`（仅重新生成）
- `src/lang_asm.c`
- `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/syntax-v0.1.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h` 或 `src/lang_cpu_tables.h`；只能跑生成器。
- 不得改动既有 AES/AVX/SSE 数据行、寄存器类或诊断码。
- 不得把 `tmm` 与 `k`/`mm` 合并，或让 `k`/`mm` 类型词接受 tmm 寄存器。
- 不得为 `tileloadd` 放宽「必须 SIB」；不得照 NASM 的 `[rsp+rbx]` 无 disp32 编码。
- 不得把 VEX `B64` 扩展到未经取证的行。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：25 条正例当前全报 `AS121`。
- `test_lang_disasm`：25 条 DecCase 当前退化为 `db` 或长度不符。
- 矩阵：`tc217-*` 在 tatum 侧失败。

### 绿阶段

- 加寄存器、两个类型词、三处基础设施与 25 行数据；重新生成两个头文件；
  `python tools/check_insn_tables.py` 通过。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc217-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`。
- 全量：Debug/Release `--clean-first` 构建 + CTest 284/284；
  文档门禁（`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0159 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] tmm 寄存器类、`tmm`/`m512sib` 类型词、`B64`/`M5`/`R0`/`OPF_SIB` 与 25 行落地，
      生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] 关键数字按实测刷新；`development-log.md` 追加；交接记录写卡号 TC-217。

## 实际改动 / 偏离项

- **实施修正 1（tilerelease）**：方案写 `VEX.L0.NP.0F38:49/n`，但实测字节
  `C4 E2 78 49 C0` 含固定 ModRM `C0`，纯 `/n` 只发 4 字节。实现改为
  `/n.R0`，并把 `R0` 语义扩展为「`mod=11`、`rm=0`、`reg`=op0（无操作数时为 0）」；
  ADR-0159 D3/D4 已同步订正。
- **实施修正 2（VEX B64 写法）**：方案说不写 `B64` 语法；数据行统一写
  `VEX.B64.…`，并给生成器 VEX 规格加入 `B64`（仅 VEX 允许，XOP/EVEX 显式拒绝）。
- **实施修正 3（xref 字母）**：TC 原文的 `- r`/`r -` 只适用于 2 操作数形式；
  实际按操作数逐位登记：`ldtilecfg r`、`sttilecfg w`、`tilezero w`、2 操作数 load
  `w r`、`tilestored w r`、`ttransposed w r`、3 操作数 `w r r`。
- **测试期望订正**：`cpu sapphirerapids` 的第三条子族改用 `tdpbf16ps`（`amx-bf16`）——
  原写的 `t2rpntlvwz0` 属 `amx-transpose`，按 ADR D5 不挂 SPR；`cpu nehalem` 的
  诊断文案按形式自身键为 `requires AMX-INT8`（父键 `amx-tile` 只用于闭包）。
- **白名单外文件**：新增 AS187 调用点使诊断覆盖率从 859/859 变为 860/860，
  `tests/gen_diag_codes.py` 自动重写了 `docs/diagnostics.md`；`src/diag_codes_table.h`
  内容未变。该文档不在原白名单内，属生成物同步。
- **路径更正**：检查脚本实际位于 `tests/check_insn_tables.py`（非 `tools/`）。
- 实测：`test_lang_asm` **12438**、`test_lang_disasm` **7397**；矩阵 **1197**
  条（1173 条逐字节相同、EXPECT 不符 0）；审计 1231 成功 / 47 候选 / 599 未定；
  Debug/Release 各 **284/284**；生成物 1683 助记符 / 3484 形式 / 94 键 / 212 寄存器。
