---
id: TC-215
title: P20 第三十六批：TBM 的 BEXTR 立即数形式（XOP +id）
status: Done
level: L2
phase: P20
owner: funnyddq
created: 2026-12-01
completed: 2026-12-01
adr: ADR-0157
---

# TC-215 TBM 的 BEXTR 立即数形式（XOP +id）

## 状态

Confirmed（2026-12-01 用户确认「按方案开工」；ADR-0157 已置 Accepted，可以写实现代码）

## 目标

1. 补 TBM `bextr` 的 2 个形式，挂既有能力键 `tbm`：
   - `bextr r32, r32/m32, imm32` → `XOP.L0.NP.M10:10/r+id`；
   - `bextr r64, r64/m64, imm32` → `XOP.L0.W.NP.M10:10/r+id`。
2. 生成器新增 XOP 尾随立即数后缀 `+id`（32 位）与类型词 `imm32`，`Form`/生成头 `InsnForm` 各加 `ibw`（尾随立即数字节宽度）。
3. 编码器按 `ibw` 发射尾随立即数，`+id` 走 32 位值域检查；反汇编按 `ibw` 读回。
4. 刷新 `docs/development-status.md` 的关键数字到本批实测值。

不做 `imm32` 的符号重定位、KeyLocker、AMX。

## 依据

- 规范条款：`docs/charter.md` §5（INV-01～INV-04、INV-08）
- 设计章节：`docs/design-insn-tables.md`（编码种类、生成器规格语法、操作数类型词）、`docs/insns.dat` 头部编码规格说明
- ADR：ADR-0157（本批）、ADR-0153（kind=11 与 TBM 九条）、ADR-0156 D6（本批触发）、ADR-0074 D3（可省略操作数简写）、ADR-0065 D3（访存分类）、ADR-0025/ADR-0031（立即数宽度与值域诊断）
- 上游计划项：`docs/plan/roadmap.md` §12 P20
- 取证：NASM 3.02 `-f bin`/`-f elf64` 实测（ADR-0157 §2）、iced-x86 1.22 反解复核（`Code=4171/4172`，`L=1` 无效）

## 变更级别与理由

L2：新增 2 个语言可见形式，并扩展生成器的编码规格（`+id`）与类型词词汇（`imm32`）、给 `InsnForm` 加字段，改变生成物与编码/反汇编接受面；按 `change-control.md` §1 须有 Accepted ADR。既有字节、公共 API、CLI 契约、诊断码、能力键与型号均不变。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `tools/gen_insn_tables.py`：`TYPE_WORDS` 追加 `imm32`（`K_IMM`、`E_IMM`、`H_DWQ`）；`ENC_XOP_RE` 后缀接受 `+id`；`Form` 加 `ibw` 并在生成模板输出；XOP 分支解析 `+id`（`ib=1`、`ibw=4`）；校验「`+id` 仅 XOP、末位必须是 `imm32`、`imm32` 必须带 `+id`」；`RM_TYPES` 排除 `imm32`。
   - `tools/insns.dat`：在既有 BMI1 `bextr` 两行之后追加 D1 的 2 行（同助记符连续）；头部 XOP 编码规格说明补 `+id`，类型词表补 `imm32`。
   - `src/lang_asm.c`：`emit_trailing_imm8` 泛化为按 `f->ibw` 发射；新增 `xop_imm32_operand()`（常量 32 位值域、对象格式符号报 `AS199`）；`insn_imm_selectable()` 的 `+ib` 分支按 `f->ibw` 判 `strict` 宽度。
   - `src/lang_disasm.c`：`render_kind0` 的尾随立即数按 `f->ibw` 读取。
   - `src/lang_insn_tables.h`：只跑 `tools/gen_insn_tables.py`，不手改。
   - `tests/unit/test_lang_asm.c`、`tests/unit/test_lang_disasm.c`、`tests/compare_nasm/nasm_syntax_matrix.py`：见测试计划。
   - 文档：`docs/adr/0157-tbm-bextr.md`、`docs/adr/README.md`、`docs/design-insn-tables.md`（追加本批小节）、`docs/plan/roadmap.md`（P20 追加一句）、`docs/development-status.md`（含关键数字与 `test_lang_asm`/`test_lang_disasm` 口径）、`docs/development-log.md`、审计报告（重新生成与 `--check`）、本卡、交接记录。
2. **取向**
   - 复用 `kind=11` 全链路：`emit_xop_prefix()` + `emit_vex_modrm(..., xop=true)`；角色 `role=0`（vvvv 保留）、`/r`（reg=op0、rm=op1）、尾随 1 个 `imm32`。
   - 宽度信息放在新字段 `ibw`（1/4），不改变 `ib` 的「尾随操作数个数」语义；`+ib2` 继续走 1 字节 ×2。
   - `L0` 显式写出（LZ），编码恒 `L=0`；反汇编借 `form_l_expected()` 拒绝 `L=1`。
   - 能力按形式挂 `tbm`，不改型号、不新增键。
3. **兼容性与影响面**
   - BMI1 `bextr` 两行保持在先，`bextr eax, ebx, ecx` 的首匹配与字节不变；TBM 只在第三操作数为立即数时命中。
   - `InsnForm` 新增字段，C99 指定初始化按名绑定，既有行零影响；反汇编索引容量不变。
   - 既有 `+ib`/`+ib2`（SSE4a、XOP 各立即数族）的发射与反汇编按 `ibw=1` 保持原样。
   - `0x8F` 的 `pop r/m` 回退、TBM M9、LWP、XOP 向量/比较/`is4` 族不受影响。
   - 生成物：助记符 1647 不变、形式 3446→3448、`insns.dat` 4169→4179 行、类型词 87→88、能力键 84 不变（以实测为准）。
   - 审计报告未列 `bextr`，计数预计不变；仍须重新生成与 `--check`。
4. **被否决的方案与理由**：见 ADR-0157 §4——复用 `imm8`、改 `ib` 为字节数、新编码种类、TBM 行前置、`bmi1+tbm` 合成键、本批做符号重定位、给 VEX/EVEX 加 `+id`。
5. **验证方式**
   - 期望字节来源：NASM 3.02 实测（ADR-0157 §2 表）；iced-x86 1.22 的 `Code=4171/4172` 与 `L=1` 无效判定。
   - 单测正例：32/64 位寄存器、内存源、`r8/r9` 高位寄存器、`bits 32`、`bits 16`；负例：16 位寄存器、`imm32` 越界（`0x100000000`）、对象格式符号立即数（`AS199`）、`cpu x64` 缺 `tbm`、`cpu bulldozer`（有 `tbm` 无 `bmi1`）下 imm 形式可编、寄存器控制形式仍报 `bmi1`。
   - 反汇编：§2 代表字节的 DecCase 与整段往返；`L=1` 变体不解。
   - 矩阵：`tc215-*`（两宽度、内存、高位寄存器、`bits 32`）全 `same`。
   - 生成物：`gen_insn_tables.py` + `check_insn_tables.py`。
   - 审计：重新生成并 `--check` 一致；记录实测计数。
   - 全量：Debug/Release `--clean-first` 构建与 CTest；文档门禁；关键数字按实测刷新。

## 允许改动的文件（白名单）

- `docs/adr/0157-tbm-bextr.md`
- `docs/adr/README.md`
- `.ai/task-cards/TC-215-tbm-bextr.md`
- `tools/gen_insn_tables.py`
- `tools/insns.dat`
- `src/lang_insn_tables.h`（仅重新生成）
- `src/lang_asm.c`
- `src/lang_disasm.c`
- `tests/unit/test_lang_asm.c`
- `tests/unit/test_lang_disasm.c`
- `tests/check_insn_tables.py`（生成头新增 `.ibw` 后，对 3DNOW 初始值片段的断言同步）
- `tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/design-insn-tables.md`
- `docs/diagnostics.md`（新增 `AS199` 调用点后重新生成）
- `docs/plan/roadmap.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `docs/comparison/nasm-insn-coverage-audit-2026-11.md`（重新生成与 `--check`）
- `.ai/sessions/`（本批交接记录）

## 明确禁止

- 不得手改 `src/lang_insn_tables.h`；只能跑生成器。
- 不得改动 `tools/cpus.dat`：本批复用既有 `tbm` 键。
- 不得改动 `tools/xref_access.dat`：既有 `bextr - r -` 已覆盖两族。
- 不得改动既有 BMI1 `bextr` 行、TBM M9/LWP 行、VEX/EVEX/SSE 数据行或诊断码。
- 不得删除或移动既有 BMI1 `bextr` 两行，也不得改变其在前的位置。
- 不得给 `imm32` 增加符号重定位路径（`AS199` 口径不变）。
- 不得给 VEX/EVEX/SSE 编码规格加 `+id`。
- 不得更新 Golden、放宽判据、删用例或跳过测试来绕过失败。

## 测试计划

### 红阶段（先失败）

- `test_lang_asm`：新增 `bextr eax, ebx, 0x12345678`、`bextr rax, rbx, 0x12345678`、内存源与 `bits 32/16` 正例，预期失败（当前 `AS105`）。
- `test_lang_disasm`：新增 ADR-0157 §2 代表字节的 DecCase 与往返，预期解码失败（`db`）。
- 矩阵：`tc215-*` 预期 tatum 侧拒绝或字节不符。

### 绿阶段

- 加 2 行数据；生成器 `+id`/`imm32`/`ibw`；编码器与反汇编按方案改；重新生成 `lang_insn_tables.h`。
- `python tools/check_insn_tables.py` 通过。

### 验证

- 单测、矩阵、反汇编往返全绿；BMI1 `bextr`、TBM M9、LWP、XOP 向量/比较/`is4` 与 `pop` 回退零变化。
- 审计重新生成 + `--check`；记录实测计数。
- Debug/Release `--clean-first` 各 0 warning/0 error，CTest 全绿；文档门禁全绿。
- 关键数字表、历史条目与生成器实测三方一致。

## DoD

- [x] ADR-0157 Accepted、本卡 Confirmed
- [x] 红阶段失败证据留存（`test_lang_asm` 10/12278、`test_lang_disasm` 8/7069）
- [x] 2 个形式数据 + 生成器/编码器/反汇编 `+id` 链路落地并通过单测（12286 / 7115）
- [x] BMI1 `bextr` 与既有 TBM/XOP 路径回归零变化（矩阵 1150 条、不符 0）
- [x] 单测/矩阵/反汇编/审计全绿（审计 1218/60/599 不变，`--check` 一致）
- [x] 文档与数字同步（4179/3448/1647/88/84；224 份文档、157 ADR）
- [x] 交接记录已写；提交待单独授权

## 实际改动 / 偏离项

- 实际改动：
  - `tools/insns.dat`：在 BMI1 `bextr` 两行后追加 2 条 TBM 行（`XOP.L0[.W].NP.M10:10/r+id`，挂 `tbm`）；头部类型词表补 `imm32`，编码规格总表由「十一类」补成「十二类」并新增 XOP 规格块（原 TC-210 漏列 XOP 是既有文档滞后，本批随 XOP `+id` 规格一并补上）。
  - `tools/gen_insn_tables.py`：`imm32` 类型词、XOP `+id` 后缀、`Form/InsnForm.ibw`、生成期校验与 `RM_TYPES` 排除；生成头增加 `ibw` 字段。
  - `src/lang_asm.c`：`emit_trailing_imm8` → `emit_trailing_imm`（按 `ibw`），新增 `xop_imm32_operand()`（32 位值域 + 对象格式符号 `AS199`），`insn_imm_selectable` 的 strict 宽度改用 `ibw`。
  - `src/lang_disasm.c`：`render_kind0` 按 `f->ibw` 读回尾随立即数。
  - 测试：`test_lang_asm` +28 项、`test_lang_disasm` +61 项（7 条 DecCase + 整段往返）、矩阵 +7 条 `tc215-*`；`tests/check_insn_tables.py` 同步生成头新增 `.ibw` 的初始值片段断言。
  - 文档：ADR-0157、ADR 索引、`design-insn-tables.md`、`plan/roadmap.md`、`development-status.md`、`development-log.md`、`docs/diagnostics.md`（AS199 新调用点后重新生成）、交接记录。
- 偏离项：
  - 白名单扩展两处：`tests/check_insn_tables.py`（生成头字段增加后的断言同步）与 `docs/diagnostics.md`（AS199 新调用点后由 `gen_diag_codes.py` 重新生成）。两者都是本批直接产生的机械同步，未改判据或文案。
  - ADR-0157/TC-215 中的 `insns.dat` 行数初稿写 4171（只算数据行），实测按文件总行数为 4179（+2 数据行、+2 注释、+5 XOP 规格块、+1 类型词）；已按实测口径改正并写入文档。
  - 反汇编不接受 `L=1` 的 XOP bextr 由 `L0` 形式旗标保证（`form_l_expected` 校验），未额外新增单测；矩阵与 iced 复核覆盖了有效编码。
  - 已知诊断边界（ADR-0157 §5）：目标 CPU 同时缺 `bmi1` 与 `tbm` 且写 imm 形式时，能力缺口提示可能指向 `bmi1`；本批不改生成器的助记符级 feat 归并规则。
  - 对象格式的符号立即数按方案报 `AS199`（与 NASM 的 `R_X86_64_32` 是已登记差异）。
