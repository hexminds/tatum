---
card_id: TC-219
title: P20 第四十批：Intel AMX-AVX512（6 个助记符 / 12 个形式）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-01
related_adr: [ADR-0161]
related_task: [P20 §12]
related_inv: [INV-01, INV-03, INV-04]
---

# TC-219 Intel AMX-AVX512

## 状态

Confirmed（2026-12-01 用户确认「确认，开始实现」；ADR-0161 已置 Accepted，可以写实现代码）

## 目标

补 6 个助记符 / 12 个形式，新增能力键 `amx-avx512`：

- `tcvtrowd2ps`、`tcvtrowps2bf16h`、`tcvtrowps2bf16l`、`tcvtrowps2phh`、
  `tcvtrowps2phl`、`tilemovrow`；
- 每个助记符两种形式：`zmm,tmm,r32`（GPR 在 `EVEX.vvvv`）与
  `zmm,tmm,imm8`（`vvvv` 保留、立即数尾随）。

与已做批次不同，本批需要：
1. EVEX 的 `vvvv` 允许通用寄存器（本批为 `r32`）；
2. EVEX 的 `ModRM.rm` 允许 `tmm`；
3. 生成器放行 EVEX 的 `B64`（当前只允许 VEX）；
4. 反汇编对 GPR 编号加 `> 15` 守卫。

## 依据

- 规范条款：`docs/01-charter.md` §5（INV-01、INV-03、INV-04）
- 设计章节：`docs/design-insn-tables.md`（EVEX、`NDS3`、`NM`、`B64`、tmm）
- ADR：ADR-0161（本批，**须 Accepted**）；ADR-0159（tmm/EVEX 基础设施）、
  ADR-0133（EVEX 口径）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测 12 条 + 高寄存器组合；`ndisasm -b 64`
  原样解回；NASM 手册 F.1.102 标 `AMXAVX512`（非 OBSOLETE）；
  SDM Vol.2A AMX-AVX512 编码表；iced-x86 1.22 早于该编码，不作判据

## 变更级别与理由

L2：新增 6 个语言可见助记符、12 个形式与 1 个语言可见能力键；首次让 EVEX
在 `vvvv` 放 GPR、在 `ModRM.rm` 放 tmm，改变生成物与审计口径。既有字节、
公共 API、CLI 契约与诊断码不变。按 `change-control.md` §1 必须有 Accepted 的 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：追加 12 行（ADR-0161 D1）；头部说明补「EVEX 的
     `NDS3` 可把第三操作数（GPR）写入 `vvvv`」并更正「B64 不接受于
     EVEX」的旧措辞（实际只拒绝 XOP）。
   - `tools/gen_insn_tables.py`：EVEX 规格放行 `B64`（XOP 仍拒绝）。
   - `tools/cpus.dat`：`[isa]` 末尾追加
     `amx-avx512 AMX-AVX512 amx-tile,avx512f ortho 64`；不动型号行。
   - `src/lang_asm.c`：
     - `emit_evex_modrm` 的寄存器分支放行 `RegDef.tmm`（code 0..7）；
     - EVEX 的 `vvvv` 检查在既有向量寄存器之外允许 `reg_is_gpr()`。
   - `src/lang_disasm.c`：`render_reg` 的 GPR 分支拒绝 `code > 15`
     （EVEX `V'=0` 会把 `vvvv` 解成 16..31）。
   - `src/lang_insn_tables.h`、`src/lang_cpu_tables.h`：只跑生成器。
   - `tests/unit/test_lang_asm.c`：12 条正例 + 高寄存器 + 负例。
   - `tests/unit/test_lang_disasm.c`：12 条 DecCase（含整段往返）。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc219-*`。
   - `.ai/nasm-bugs.md`：新增 BUG-046（NASM 对 `AMXAVX512` 缺 `LONG` 元数据）。
   - 文档：本 ADR、ADR 索引、`design-insn-tables.md`、`syntax-v0.1.md`
     （键名）、`plan/roadmap.md`、`development-status.md`、
     `development-log.md`、审计报告、本卡、交接。
2. **取向**
   - 12 条全部复用既有 EVEX 路径；`zmm` 在 `reg`、`tmm` 在 `rm`、
     `r32` 在 `vvvv`（`NDS3` 角色）；imm8 形式无 `NDS3`，`vvvv` 保留。
   - 不新增编码种类、角色或类型词；tmm/GPR 的放行按操作数类型与
     `RegDef.tmm` 判定，不靠新旗标。
   - `NM` 拒绝掩码与广播；`B64` 限定长模式；`zmm` 已把 EVEX.LL 定为 2，
     不写 `L2`。
   - 无内存操作数，因此**不新增 xref 条目**（生成器自动填 `-`）。
3. **兼容性与影响面**
   - 纯增量：既有助记符、形式、字节、诊断码、CLI 契约不变。
   - EVEX 的两处放行只在形式显式声明 `tmm`/GPR 时生效，其余 EVEX 行不受影响。
   - 生成物：助记符 1686→**1692**、形式 3487→**3499**、能力键 96→**97**；
     类型词 91、寄存器 212 不变；`insns.dat` 4241→约 **4254** 行。
   - 审计：候选 47、两侧成功 1231、未定 599 预期不变（试探模板不含
     `zmm`+`tmm`），以实测为准。
4. **被否决的方案与理由**：见 ADR-0161 §4——新增 `AMX` 编码种类/`NDS3G` 角色、
   新增类型词、单父级键、按代号挂型号、imm8 形式写 `NDS3`、加 `L2`/掩码/广播、
   跟随 NASM 的 16/32 位接受、顺带补 OBSOLETE TRANSPOSE 别名。
5. **验证方式**
   - 期望字节来源：ADR-0161 §2（NASM 3.02 实测 + `ndisasm` 往返 + SDM）；
     高寄存器 `62 62 16 48 4A FF`、`62 63 7E 48 07 FF 7F` 等。
   - 正例：12 个形式各一条；`zmm31`/`tmm7`/`r13d`、`0x7F` 立即数。
   - 负例：`tmm8`、`ax`、两操作数、`tmm`/`zmm` 顺序颠倒、imm8 越界、
     `bits 32`/`bits 16`、`cpu sapphirerapids`/`cpu nehalem` 缺键、
     掩码装饰符。
   - 反汇编：12 条 DecCase 与整段往返；`0F3A:07` 的 pp 三义、
     `0F38:6D` 的 pp 四义各覆盖。
   - 矩阵：`tc219-*` 覆盖 12 个形式与高寄存器，全部 `same`。
   - 生成物：`gen_insn_tables.py`、`gen_cpu_tables.py` + `tests/check_insn_tables.py`。
   - 审计：重新生成并 `--check`，记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁。

## 允许改动的文件（白名单）

- `docs/adr/0161-amx-avx512.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-219-amx-avx512.md`
- `tools/insns.dat`
- `tools/gen_insn_tables.py`
- `tools/cpus.dat`
- `src/lang_asm.c`
- `src/lang_disasm.c`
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
- 不得把 `amx-avx512` 挂到任何型号（含 `sapphirerapids`）。
- 不得放宽 `B64`；不得跟随 NASM 在 `bits 16`/`bits 32` 接受这些形式。
- 不得给这 12 行加掩码/广播/`L2`，或把 imm8 形式写成 `NDS3`。
- 不得顺带补 TRANSPOSE 的 `*rs/*rst1` 或 OBSOLETE 别名。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：12 条正例当前报 `AS121`（未知助记符）。
- `test_lang_disasm`：12 条 DecCase 当前退化为 `db` 或长度不符。
- 矩阵：`tc219-*` 在 tatum 侧失败。

### 绿阶段

- 先改编码器两处放行与反汇编守卫；追加 12 行与 1 个键；重新生成两个头文件；
  `python tests/check_insn_tables.py` 通过。

### 验证

- 单测：`test_lang_asm`、`test_lang_disasm` 全绿；记录新增用例数。
- 矩阵：`tc219-*` 全 `same`；全量矩阵无新增不符。
- 审计：重新生成报告并 `--check`，记录候选/成功数实测值。
- 全量：Debug/Release `--clean-first` 构建 + CTest；文档门禁
  （`check_docs.py`、`gen_test_docs.py --check`、`doc_version.py --check`）。

## DoD

- [x] ADR-0161 置 Accepted；本卡置 Confirmed 后再写实现。
- [x] 12 行数据、1 个键、两处编码器放行与一处反汇编守卫落地，
      生成器 `--check` 通过。
- [x] 红阶段失败证据与绿阶段全量结果记录在交接。
- [x] 单测、矩阵、审计、双配置 CTest、文档门禁全部通过。
- [x] BUG-046 已登记；关键数字按实测刷新；交接记录写卡号 TC-219。

## 需要同步的文档

- [x] `docs/adr/0161-amx-avx512.md`（0.1，Accepted）
- [x] `docs/adr/README.md`（1.86→1.87）
- [x] `docs/design-insn-tables.md`（0.92→0.93）
- [x] `docs/syntax-v0.1.md`（1.47→1.48，键名清单）
- [x] `docs/plan/roadmap.md`（0.148→0.149）
- [x] `docs/development-status.md`（2.120→2.121）
- [x] `docs/development-log.md`（0.302→0.303）
- [x] `.ai/nasm-bugs.md`（BUG-046，append-only）

## 实际改动 / 偏离项（完成后填写）

### 实际改动

- `tools/insns.dat`：追加 12 行（`insns.dat` 4241→**4256** 行，含头部说明调整）；头部
  `NDS3` 说明补「EVEX 的 AMX-AVX512 也用它，`vvvv` 可为通用寄存器」，
  `B64` 说明改为「XOP 不接受此旗标（EVEX 允许）」。
- `tools/cpus.dat`：`[isa]` 在 `amx-tf32` 后追加
  `amx-avx512 AMX-AVX512 amx-tile,avx512f ortho 64`；键 96→**97**。
- `tools/gen_insn_tables.py`：删除 EVEX 分支的 `B64` 拒绝，EVEX 接受 `B64`
  （XOP 仍拒绝）。
- `src/lang_asm.c`：EVEX 的 `vvvv` 检查在向量寄存器之外允许 `reg_is_gpr()`；
  `emit_evex_modrm` 增加 `rm->reg->tmm && code <= 7` 分支。
- `src/lang_disasm.c`：`render_reg` 的 GPR 分支加 `code > 15` 守卫。
- `src/lang_insn_tables.h` / `src/lang_cpu_tables.h`：仅重新生成；助记符
  1686→**1692**、形式 3487→**3499**、键 96→**97**、类型词 91、寄存器 212 不变。
- 测试：`test_lang_asm` 新增 17 条正例（12 基础 + 5 高寄存器）与 10 条负例；
  `test_lang_disasm` 新增 12 条 DecCase；矩阵新增 16 条 `tc219-*`（全 `same`）。
- `.ai/nasm-bugs.md`：新增 BUG-046（NASM 对 AMX-AVX512 缺 `LONG` 元数据）。
- 文档：ADR-0161（0.1，Accepted）、ADR 索引 1.86→1.87、
  `design-insn-tables.md` 0.92→0.93、`syntax-v0.1.md` 1.47→1.48、
  `plan/roadmap.md` 0.148→0.149、`development-status.md` 2.120→2.121、
  `development-log.md` 0.302→0.303、本卡、交接 SESSION-20261201-24。
- 另按用户指示完成**缺陷台账拆分**：`.ai/bug-log.md` 的 9 条 NASM 缺陷
  （BUG-015/033/038/040/041/042/044/045/046）迁入新建 `.ai/nasm-bugs.md`，
  编号不变，bug-log 留指针，`tests/check_docs.py` 同时扫描两文件。

### 偏离项

1. **pp 编码订正**：初稿把 EVEX 的 `F2`/`F3` 写反（按 `10=F2`/`11=F3`），
   首轮 10 条 asm、9 条 disasm 失败；按 `00=NP / 01=66 / 10=F3 / 11=F2`
   订正 7 处数据行与 ADR-0161 §2 表、TC 方案，复跑全绿。
2. **生成器放行 `B64`**：原方案未列此改动，实测 EVEX 分支显式拒绝 `B64`
   并报 `B64 is only valid for VEX forms`；按 AGENTS.md §2.1 先更新 ADR/TC
   方案（新增放行项），再删检查，重新生成通过。
3. **Disasm imm8 文本**：`tcvtrowd2ps zmm1,tmm1,imm8` 的 `0F3A:07` 解回时
   立即数按 `0x3` 渲染，与原方案的 `3` 不同；以既有 EVEX imm8 渲染口径为准，
   DecCase 期望值用 `0x3`。
4. **审计计数**：候选 47、两侧成功 1231、未定 599 三项均不变（试探模板不含
   `zmm`+`tmm`）；ADR-0161 §5 与 status 已按实测记录。
5. **审计报告 frontmatter**：重新生成会重置为 0.1/2026-11-30；正文未变，
   已恢复 0.2/2026-12-01 使文件与 HEAD 一致。
