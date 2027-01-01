---
id: TC-214
title: P20 第三十五批：XOP /is4 四操作数族（VPCMOV/VPPERM/VPMAC）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0156
---

# TC-214 XOP /is4 四操作数族（VPCMOV/VPPERM/VPMAC）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0156 已置 Accepted，可以写实现代码）

## 目标

1. 补 14 个助记符 / 16 个形式，全部挂既有能力键 `xop`：
   - `vpcmov`（`M8:A2`，`vx` 共享 128/256，W0/W1 两行）；
   - `vpperm`（`M8:A3`，128 位，W1 规范形在前、W0 在后）；
   - 12 条 `vpmac*`（仅 W0，128 位）：`vpmacssww`(85)、`vpmacsswd`(86)、`vpmacssdql`(87)、`vpmacssdd`(8E)、`vpmacssdqh`(8F)、`vpmacsww`(95)、`vpmacswd`(96)、`vpmacsdql`(97)、`vpmacsdd`(9E)、`vpmacsdqh`(9F)、`vpmadcsswd`(A6)、`vpmadcswd`(B6)。
2. 新增生成器 `IS4` 旗标与 `Form.is4` / 生成 `InsnForm.is4` 字段；编码器把第四寄存器写进 `imm8[7:4]`、按 W 定位 `rm`；反汇编按同口径还原。
3. 省略第二源（3 操作数）由既有 ADR-0074 D3 规则自动生效。
4. 刷新 `docs/development-status.md` 的「关键数字」表到本批实测值。

不做 TBM `bextr`、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（编码种类、生成器规格语法、操作数角色）
- ADR：ADR-0156（本批）、ADR-0153（kind=11 地基）、ADR-0154（XOP 向量族与 `xop` 键）、ADR-0155（XOP 比较族与本批触发条件）、ADR-0074 D3（可省略操作数简写）、ADR-0065 D3（访存分类）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin` 实测字节（ADR-0156 §2）、iced-x86 1.22 反解复核（W0/W1 的 `Code` 区分）

## 变更级别与理由

L2：新增 14 个语言可见助记符与一种新的编码角色（`IS4`），改变生成物、编码器与反汇编接受面；按 `change-control.md` §1 须有 Accepted ADR。既有字节、公共 API、CLI 契约、诊断码与能力键均不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`ENC_XOP_RE` 旗标集合允许 `IS4`（仅 XOP）；`FLAGS` 不放行（避免 VEX/EVEX 误收）；`Form` 与头文件 `InsnForm` 各加 `is4`；XOP 分支解析 `IS4`；校验与 `rm_idx`/`imm4_idx` 口径；生成初始化器补 `.is4`。
   - `tools/insns.dat`：文件末尾 ADR-0155 小节后追加本批小节与 16 行。
   - `tools/xref_access.dat`：追加 14 条（`vpcmov`/`vpperm` 为 `- - r r`，12 条 `vpmac*` 为 `- - r -`）。
   - `src/lang_asm.c`：`emit_insn_form` 的 kind=11 路径加 is4 分支（`rm_idx`/`imm4_idx`、追加 `imm8`）。
   - `src/lang_disasm.c`：`render_kind0` 加 is4 分支（`decode_modrm` 后读 `imm8`、低 4 位须 0、`imm4` 用 `imm8>>4` 渲染）。
   - `src/lang_insn_tables.h`：只跑 `tools/gen_insn_tables.py`，不手改。
   - `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`：见测试计划。
   - 文档：`docs/adr/0156-xop-is4.md`、`docs/adr/README.md`、`docs/design-insn-tables.md`、`docs/plan/roadmap.md`、`docs/development-status.md`（含关键数字）、`docs/development-log.md`、审计报告（重新生成）、本卡、交接记录。
2. **取向**
   - 编码路径复用 `kind=11`：`emit_xop_prefix()` + `emit_vex_modrm(..., xop=true)`，ModRM 后追加 is4 字节。
   - 角色：`NDS`（vvvv=op1、reg=op0）+ `IS4`；`rm` 与 `imm4` 按 W 互换（W0：rm=op2、imm4=op3；W1：rm=op3、imm4=op2）。
   - 门控复用 ADR-0154 的 `xop` 键，不新增键、不改型号。
   - `vpcmov` 的 `L` 由 `form_ll` 从 `vx` 宽度推出；其余固定 128 位。
3. **兼容性与影响面**
   - 既有 `insns.dat` 行序、字节、助记符、能力键与诊断码不变；只在末尾追加。
   - `InsnForm` 新增一个字段，C99 指定初始化按名绑定，不会错位；反汇编索引容量不变。
   - 省略第二源走既有匹配器规则；`{vex}` 不涉及 XOP。
   - `0x8F` 的 `pop r/m` 与 ADR-0153/0154/0155 既有行判别零变化。
   - 生成物：助记符 1633→1647、形式 3430→3446、`insns.dat` 4149→约 4167 行、能力键 84 不变（以生成器实测为准）。
   - 审计计数不变（1218/60/599）：试探模板集无「四操作数 + imm4 寄存器」形态；只为运行与 `--check`，不改模板集。
4. **被否决的方案与理由**：见 ADR-0156 §4——复用 `+ib`、只改数据不改代码、`vpcmov`/`vpperm` 只写一行、`vpmac*` 写两行、拆 xmm/ymm 两行、新增类型词、复用 `sse5` 门控。
5. **验证方式**
   - 期望字节来源：NASM 3.02 实测（ADR-0156 §2 表）；iced-x86 1.22 反解核对 W0/W1 与内存形。
   - 单测正例：14 个助记符寄存器形、`vpcmov`/`vpperm` 的 W0/W1 与内存形、`vpcmov` ymm 寄存器/内存、省略第二源。
   - 负例：缺第四源、`vpperm ymm...`、`vpmacssww ... [rax]`（第四位内存）、`xmm16`、`cpu sse2` 下缺 `xop`。
   - 反汇编：§2 全部代表字节的 DecCase 与整段往返；期望文本 `vpcmov xmm5, xmm6, xmm7, xmm8`（无 `imm8`）。
   - 矩阵：`tc214-*`（W0/W1、内存、ymm、`bits 32`）全 `same`。
   - 生成物：`gen_insn_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check` 逐字节一致；计数 1218/60/599 不变。
   - 全量：Debug/Release 构建与 CTest；文档门禁；关键数字按实测刷新。

## 允许改动的文件（白名单）

- `docs/adr/0156-xop-is4.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-214-xop-is4.md`
- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `tools/xref_access.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm.c`
- `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改动 `tools/cpus.dat`：本批复用既有 `xop` 键。
- 不得给 `vpmac*` 增加 W=1 或 256 位行，不得给 `vpperm` 增加 256 位行。
- 不得改动既有 ADR-0153/0154/0155 数据行、VEX/EVEX/SSE 数据行或诊断码。
- 不得让 `{vex}` 接受 XOP 形式。
- 不得补 TBM `bextr`、KeyLocker、AMX。
- 不得更新 Golden 或放宽判据来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：14 个助记符代表形与省略第二源，预期 `AS121`；负例预期保持拒绝。
- `test_lang_disasm`：新增 DecCase 与往返预期 `DS001` 或解码失败。
- 矩阵：`tc214-*` 预期 tatum 侧拒绝或字节不符。

### 绿阶段

- 加 16 行数据与 14 条 xref；生成器/编码器/反汇编加 is4 分支；重新生成 `lang_insn_tables.h`。
- `python tools/check_insn_tables.py` 通过。

### 验证

- 单测、矩阵、反汇编往返全绿；`pop`、TBM/LWP 与 ADR-0154/0155 既有用例零变化。
- 审计重新生成 + `--check`；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。
- 关键数字表与历史条目、生成器实测三方一致。

## DoD

- [ ] ADR-0156 Accepted、本卡 Confirmed
- [ ] 红阶段失败证据留存
- [ ] 14 助记符 / 16 形式数据 + 14 条 xref；`xop` 键与型号不变
- [ ] 生成器 / 编码器 / 反汇编 is4 分支落地并通过单测
- [ ] 单测/矩阵/反汇编/审计全绿
- [ ] `pop`、TBM/LWP 与 ADR-0154/0155 路径回归零变化
- [ ] 文档与数字同步
- [ ] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 2026-12-01：按 ADR-0156 实施。生成器新增 `IS4` 旗标与 `Form`/`InsnForm.is4`（`tools/gen_insn_tables.py`）；`tools/insns.dat` 追加 16 行、`tools/xref_access.dat` 追加 14 条；编码器 `emit_insn_form` 加 is4 分支（按 W 定位 `rm`/`imm4`、追加 `imm8`、`imm4` 号 > 15 报 `AS187`）；反汇编 `render_kind0` 加 is4 读回与渲染（低 4 位非 0 退 `db`）；重新生成 `src/lang_insn_tables.h`。
- 偏离项：无。ADR-0155 §1 把该族记作 12 个助记符有误，实测为 14 个（`vpmacssdql`/`vpmacsdql` 与 `vpmacssdd`/`vpmacsdd`、`vpmacssdqh`/`vpmacsdqh` 都是独立助记符），已在 ADR-0156 §1 记录。
- 验证：`test_lang_asm` **12258**、`test_lang_disasm` **7054**；矩阵 1143（1119 `same`、0 不符）；审计 `--check` 一致（1218/60/599）；生成物 1647 助记符 / 3446 形式 / 4169 行 / 84 键。
