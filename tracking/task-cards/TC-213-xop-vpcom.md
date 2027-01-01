---
id: TC-213
title: P20 第三十四批：XOP 比较族（VPCOM）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0155
---

# TC-213 XOP 比较族（VPCOM）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0155 已置 Accepted，可以写实现代码）

## 目标

1. 补 8 个助记符 / 8 个形式，全部挂既有能力键 `xop`，统一 `xmm,xmm,xmm/m128,imm8`：
   - `vpcomb`（`M8:CC`）、`vpcomw`（`CD`）、`vpcomd`（`CE`）、`vpcomq`（`CF`）；
   - `vpcomub`（`EC`）、`vpcomuw`（`ED`）、`vpcomud`（`EE`）、`vpcomuq`（`EF`）；
   - 编码规格 `XOP.NDS.NP.M8:<opc>/r+ib`，`W=0`、`L=0`、`pp=NP`。
2. 省略第二源（`vpcomb xmm0, xmm2, 3`）由既有 ADR-0074 D3 规则自动生效，不改代码；字节与 NASM 一致。
3. 反汇编复用 ADR-0153 的 `kind=11` 设施；红阶段用 DecCase 证明当前解不出，绿阶段预期零代码改动。
4. 顺带刷新 `docs/development-status.md` 的「关键数字」表：该表仍停在 TC-210 后的 4086/3375/1594/83 与 TC-211 的 12050/6676，与历史条目 TC-212 的 4138/3422/1625/84、12160/6866 不一致；按 AGENTS §6「运行数字必须由命令实测」改为本批实测值。

不做 `/is4` 四操作数族（`vpcmov`/`vpperm`/`vpmac*`）、TBM `bextr`、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（编码种类、生成器规格语法、操作数角色）
- ADR：ADR-0155（本批）、ADR-0153（kind=11 地基）、ADR-0154（XOP 向量族与 `xop` 键）、ADR-0074 D3（可省略操作数简写）、ADR-0065 D3（访存分类）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测字节（ADR-0155 §2）、iced-x86 1.22 反解复核

## 变更级别与理由

L2：新增 8 个语言可见助记符，改变生成物与反汇编接受面；按 `change-control.md` §1 须有 Accepted ADR。既有字节、公共 API、CLI 契约、诊断码与能力键均不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/insns.dat`：文件末尾 ADR-0154 小节之后追加 8 行，同助记符各一行、按 `b/w/d/q` 与无符号族顺序连续书写。
   - `tools/xref_access.dat`：追加 8 条 `vpcom* - - r -`（只有第三操作数可访存且只读）。
   - `src/lang_insn_tables.h`：只跑 `tools/gen_insn_tables.py`，不手改。
   - 编码器与反汇编：预期零改动；若红/绿阶段实测出现缺口，先回写本节方案再改 `src/lang_asm.c` / `src/lang_disasm.c`。
   - `tests/unit/test_lang_asm.c`：8 个寄存器正例、内存第三源、省略第二源的寄存器/内存、`imm8` 边界、负例（见测试计划）。
   - `tests/unit/test_lang_disasm.c`：DecCase 与整段往返。
   - `tests/compare_nasm/nasm_syntax_matrix.py`：新增 `tc213-*` 条目。
   - 文档：`docs/adr/0155-xop-vpcom.md`、`docs/adr/README.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`（含「关键数字」表刷新）、`docs/development-log.md`、审计报告（重新生成）、本卡、交接记录。
2. **取向**
   - 编码路径完全复用 `kind=11`：`emit_xop_prefix()` + `emit_vex_modrm(..., xop=true)` + `emit_trailing_imm8()`。
   - 操作数角色：`NDS`（第二操作数进 vvvv、第三进 ModRM.rm）+ `+ib`（`last = nops-1-1 = 2`，`reg_idx = 0`）。
   - 门控：复用 ADR-0154 已建的 `xop` 键（CPUID `8000_0001H:ECX[11]`，挂 `bulldozer`/`piledriver`/`steamroller`/`excavator`），不新增键、不改型号。
   - L/W：不写旗标，`xmm` 宽度推出 `L=0`、缺省 `W=0`。
3. **兼容性与影响面**
   - 既有 `insns.dat` 行序、字节、助记符、能力键与诊断码不变；只在末尾追加。
   - 省略第二源走既有匹配器规则，不新增语法；`{vex}` 不涉及 XOP。
   - `0x8F` 的 `pop r/m` 路径与 TBM/LWP、ADR-0154 向量族的判别零变化（map 8 已由 `parse_xop` 识别）。
   - 反汇编索引表容量不变（`BUCKET_MAPS` 已是 11）；本批只增加桶内形式条目。
   - 生成物：助记符 1625→1633、形式 3422→3430、`insns.dat` 4138→4149 行（8 行数据 + 空行与 2 行小节注释）、能力键 84 不变（以生成器实测为准）。
   - 审计计数**不变**（1218/60/599）：试探模板集（`TEMPLATE_VERSION=1`）没有四操作数形态，`vpcom*` 补码前后都归「未定」；只为运行与 `--check`，不改模板集。
4. **被否决的方案与理由**：见 ADR-0155 §4——与 `/is4` 合卡、拆寄存器/内存两行、用 `NDS3`/`NDS.W`、谓词别名或新类型词、复用 `sse5` 门控、补 256 位行、`- r r` 访存键。
5. **验证方式**
   - 期望字节来源：NASM 3.02 实测（ADR-0155 §2 表）；另用 iced-x86 1.22 反解核对 8 条寄存器形与 3 条内存/简写代表字节。
   - 单测正例：8 个助记符的寄存器形（imm8=3）、内存第三源（`[rax]`；tatum 不支持 `oword` 等尺寸前缀）、省略第二源（`vpcomb xmm0, xmm2, 3`、`vpcomb xmm0, [eax], 3`）、`imm8` 0/255。
   - 负例：`vpcomb xmm0, xmm1, xmm2`（缺 imm8）、`vpcomb ymm0, ymm1, ymm2, 3`、`vpcomb eax, ebx, ecx, 0`、`cpu sse2` 下寄存器形（缺 `xop`）。
   - 反汇编：`8F E8 70 CC C2 03` 等 8 条、`67 8F E8 70 CC 00 03`、简写 `8F E8 78 CC C2 03` 的 DecCase 与整段往返；期望文本按既有渲染写作 `vpcomb xmm0, xmm1, xmm2, 0x3`。
   - 矩阵：`tc213-*`（8 寄存器、2 内存、2 省略第二源、1 `bits 32`）全 `same`。
   - 生成物：`gen_insn_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check` 逐字节一致；计数 1218/60/599 不变（`vpcom*` 落在「未定」，模板集无四操作数形态）。
   - 全量：Debug/Release 构建与 CTest；文档门禁；「关键数字」表按实测刷新。

## 允许改动的文件（白名单）

- `docs/adr/0155-xop-vpcom.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-213-xop-vpcom.md`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm.c`（仅当实测发现编码或简写缺口，改前回写方案）
- `src/lang_disasm.c`（仅当实测发现判别缺口，改前回写方案）
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/SESSION-20261201-18.md`

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改动 `tools/cpus.dat`：本批复用既有 `xop` 键，不新增能力键或型号。
- 不得给 `vpcom*` 增加 256 位、W=1 或 `NDS3` 行，也不得改写成谓词别名类型词。
- 不得改动既有 ADR-0153/0154 数据行、VEX/EVEX/SSE 数据行或诊断码。
- 不得让 `{vex}` 接受 XOP 形式。
- 不得补 `/is4`、TBM `bextr`、KeyLocker、AMX。
- 不得更新 Golden 或放宽判据来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：8 个助记符代表形与省略第二源，预期 `AS121`；负例预期保持拒绝。
- `test_lang_disasm`：新增 DecCase 与往返预期 `DS001` 或解码失败。
- 矩阵：`tc213-*` 预期 tatum 侧拒绝或字节不符。

### 绿阶段

- 加 8 行数据与 8 条 xref；重新生成 `lang_insn_tables.h`。
- 预期编码器与反汇编零代码改动；若需要改，先回写方案。
- `python tools/check_insn_tables.py` 通过。

### 验证

- 单测、矩阵、反汇编往返全绿；`pop`、TBM/LWP 与 ADR-0154 向量族既有用例零变化。
- 审计重新生成 + `--check`；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。
- 「关键数字」表与历史条目、生成器实测三方一致。

## DoD

- [x] ADR-0155 Accepted、本卡 Confirmed
- [x] 红阶段失败证据留存（`test_lang_asm` 14/12184、`test_lang_disasm` 11/6887、矩阵 13 条 `tc213-*` 不符）
- [x] 8 行数据 + 8 条 xref；`xop` 键与型号不变
- [x] 单测/矩阵/反汇编/审计全绿（12198 / 6957 / 1131 条 1107 `same` / 1218-60-599）
- [x] `pop`、TBM/LWP 与 ADR-0154 向量族路径回归零变化
- [x] 文档与数字同步（`development-status.md`「关键数字」表按实测刷新）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动：`tools/insns.dat` +8 行（另加空行与 2 行小节注释）、`tools/xref_access.dat` +8 条、`src/lang_insn_tables.h` 重新生成、`tests/` 三处用例、文档与交接记录。
- 编码器与反汇编零代码改动（`src/lang_asm.c`、`src/lang_disasm.c` 未动）：`NDS` + `+ib` 的既有路径直接覆盖，省略第二源由 ADR-0074 D3 自动生效。
- 偏离 1：审计计数**不变**（1218/60/599），不是计划中的 1226/52/599——试探模板集无四操作数形态，`vpcom*` 归「未定」；已回写 ADR §5 与本卡。
- 偏离 2：内存用例用裸 `[rax]`，不用 `oword [rax]`（tatum 无指令级尺寸前缀，TC-193 已登记）。
- 偏离 3：`development-status.md` 原有的重复编号 185（TC-211/TC-212）已修正为 185/186，本批为 187。
- 新数字：助记符 1625→**1633**；形式 3422→**3430**；`insns.dat` 4138→**4149** 行；矩阵 1118→**1131**；`test_lang_asm` **12198**、`test_lang_disasm` **6957**。
