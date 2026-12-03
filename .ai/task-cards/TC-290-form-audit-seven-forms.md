---
card_id: TC-290
title: 补 7 条形式审计残留缺口（APX ND 别名 + MSR imm32）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-03
confirmed: 2026-12-03
related_adr: [ADR-0204, ADR-0205]
related_task: 形式级缺口审计（TC-283）§11 的最新分类修正
related_inv: INV-01, INV-03, INV-04
---

# TC-290 补 7 条形式审计残留缺口

## 目标

按 ADR-0204 收口的 7 条真实缺口补码，逐字节对齐 NASM 3.02：

1. APX ND 别名 4 条：`push r64,r64`、`pushp r64,r64`、
   `pop r64,r64`、`popp r64,r64`，分别复用 `push2`/`push2p`/
   `pop2`/`pop2p` 的 EVEX map4 `NDD` 编码。
2. MSR imm32 3 条：`rdmsr r64,imm32`（VEX.F2.M7:F6/0+id，长模式）、
   `urdmsr r64,imm32`（VEX.F2.M7:F8/0+id）、
   `uwrmsr imm32,r64`（VEX.F3.M7:F8/0+id，立即数在前）。

明确不做：AMX 21 条 32 位 `AS234` 与 `pop cs`（ADR-0204 判为 NASM
宽松/超范围）。

## 设计方案

### 1. 改动点与文件

- `tools/insns.dat`：在 `push`/`pop` 的现有块内各加 1 条 EVEX 两操作数
  行；在 `pushp`/`popp` 的 REX2 行后各加 1 条 EVEX 两操作数行；
  在 `rdmsr`/`urdmsr`/`uwrmsr` 现有行后各加 1 条 VEX MAP7 +id 行。
- `tools/xref_access.dat`：`push r` → `push:1 r`、`pop w` → `pop:1 w`
  （同助记符出现两种操作数个数时必须写 `:N`）；7 条新形式全为
  寄存器/立即数，不新增访问类键。
- `tools/gen_insn_tables.py`：`MAP` 增 `M7:7`；`ENC_RE` 接受 `M7` 与
  `+id`；`FLAGS` 增 `ILEAD`、`ASMONLY`；`Form` 与生成的 `InsnForm`
  增 `imm_lead`、`no_disasm`；校验放宽 `+id` 为「XOP 或 VEX MAP7」，
  用 `ILEAD` 定位 `imm32` 与 `ModRM.rm`。
- `src/lang_asm_encode.c`：`emit_trailing_imm()` 按 `imm_lead` 从
  索引 0 取立即数；`insn_imm_selectable()` 的 imm 范围循环同步；
  VEX ModRM 的 `last` 在 `imm_lead` 时取 `nops-1`。
- `src/lang_disasm_decode.c`：`parse_vex()` 接受 `map == 7`。
- `src/lang_disasm_render.c`：`render_vex()` 对 `imm_lead` 先输出
  立即数再输出寄存器。
- `src/lang_disasm_decode.c`：`index_build()` 跳过 `no_disasm`
  别名行，保持 `push2`/`pop2` 为反汇编规范名。
- `src/lang_disasm_internal.h`、`src/lang_insn_tables.h`：注释与
  生成物同步（后者只由生成器重写）。
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`：
  新增 `tc290-*` 用例。
- `docs/comparison/insn-form-gap-audit-2026-12.md` §11：
  分类改为「86 宽松 + 24 非目标 + 7 后续卡」。
- `docs/development-status.md`、`docs/development-log.md`、
  `.ai/sessions/`、本卡。

### 2. 取向

- 纯数据为主；MAP7/imm_lead 只服务三条 MSR 行，不在 EVEX 上复用。
- APX 别名与既有 `push2` 族同编码、同助记符族相邻，靠行序首匹配
  保持既有行为不变（INV-04）。
- `uwrmsr` 用 `imm_lead` 表达「立即数在前、rm 在后」，不改通用
  操作数交换机制。

### 3. 兼容性与影响面

- 既有 7 条助记符的成功输入字节不变；只新增形式。
- 生成表助记符数不变，形式约 +7；能力键不变（115）。
- 反汇编对 `uwrmsr` 的 MAP7 字节输出 `uwrmsr imm, r64`，可重编回
  相同字节；其余 MAP7 字节仍按 `db` 退化。
- 不改公共 CLI、诊断码与退出码。

### 4. 被否决的方案

- **按 §11 字面补 29 条**：见 ADR-0204，需要推翻 AMX 仅 64 位与
  `pop cs` 超范围的既有判定。
- **用通用操作数交换机制处理 `uwrmsr`**：见 ADR-0205，影响面大于
  一条数据行。
- **新增 `msrimm` 能力键**：见 ADR-0205，无型号实装证据，且会让
  默认配置拒收新形式。
- **让反汇编输出 `push`/`pop` 别名**：会改变既有 8 条反汇编 Golden，
  且 W0/W1 命名不一致（W0 出 `push`、W1 出 `push2p`）；用
  `ASMONLY` 保持四种编码均输出 `push2` 族。

### 5. 验证方式

- 7 条新增形式逐字节对照 NASM 3.02（既有实测字节：
  `push rax,rbx` = `62f47c18fff3`、`pushp` = `62f4fc18fff3`、
  `pop` = `62f47c188fc3`、`popp` = `62f4fc188fc3`、
  `rdmsr rax,0x12345678` = `c4e77bf6c078563412`、
  `urdmsr` = `c4e77bf8c078563412`、
  `uwrmsr 0x12345678,rax` = `c4e77af8c078563412`）。
- `unit_tests.py` 的 `test_tc290_*` 与矩阵 `tc290-*`（含
  `uwrmsr` 反汇编往返）。
- `check_insn_tables.py`、生成器 `--check`、形式审计复跑
  （reject 117→110）、Debug/Release 全量 CTest。

## 允许改动的文件

- `tools/insns.dat`、`tools/xref_access.dat`、`tools/gen_insn_tables.py`
- `src/lang_asm_encode.c`、`src/lang_disasm_decode.c`
- `src/lang_disasm_render.c`、`src/lang_disasm_internal.h`
- `src/lang_insn_tables.h`（仅重新生成）
- `tests/unit_tests.py`、`tests/compare_nasm/nasm_syntax_matrix.py`
- `docs/comparison/insn-form-gap-audit-2026-12.md`
- `docs/development-status.md`、`docs/development-log.md`
- `docs/adr/0204-*.md`、`docs/adr/0205-*.md`、`docs/adr/README.md`
- `.ai/sessions/`、本卡

## 明确禁止

- 手改 `src/lang_insn_tables.h` 或其它生成物。
- 给 AMX 去 `B64` 门控、补 `pop cs` 或改动 §4.2 的既有判定。
- 新增 ISA 键或把 `imm_lead` 扩到 EVEX。

## 验收

- 7 条形式逐字节等于 NASM，且 `uwrmsr` 反汇编往返成功。
- 形式审计 `gap_reject` 从 117 降到 110，剩余全部属 §4.2 的
  NASM 宽松/非目标分类。
- 完整 Debug/Release CTest 与文档门禁通过。

## 实际改动 / 偏离项

- `tools/insns.dat`：+7 行（4 条 APX ND 别名带 `ASMONLY`，
  3 条 VEX MAP7 MSR imm32）；`rdmsr` 行带 `B64`，`uwrmsr` 行带
  `ILEAD`。`tools/xref_access.dat`：`push`/`pop` 改 `push:1`/
  `pop:1`（助记符出现两种操作数个数必须写 `:N`）。
- `tools/gen_insn_tables.py`：`MAP` 加 `M7`，`ENC_RE` 收 `M7`
  与 `+id`，`FLAGS` 加 `ILEAD`/`ASMONLY`；`Form` 与 `InsnForm`
  加 `imm_lead`/`no_disasm`；`+id` 校验放宽到 VEX MAP7；
  `rm_idx` 按 `imm_lead` 取末操作数。生成表 4225→4232 形式，
  助记符 1870 不变。
- `src/lang_asm_encode.c`：`emit_trailing_imm()` 与
  `insn_imm_selectable()` 按 `imm_lead` 从索引 0 取立即数；
  VEX ModRM 的 `last` 同步。
- `src/lang_disasm_decode.c`：`parse_vex()` 收 `map == 7`；
  `index_build()` 跳过 `no_disasm` 行。
- `src/lang_disasm_render.c`：`render_vex()` 对 `imm_lead`
  先输出 `imm32` 再输出寄存器。
- `tests/unit_tests.py`：新增 `test_tc290_form_audit_seven`
  （7 条字节 + 32 位拒绝 + `uwrmsr` 反汇编往返）；矩阵新增
  `tc290-*` 7 条（2143→2150）。
- `tests/unit/test_lang_asm.c`：3 处旧负例改为正例（`uwrmsr` imm
  在前、两操作数 `pushp`/`popp`、EGPR `pushp r16,r17`）；
  `test_lang_disasm.c` 无需改 Golden（`ASMONLY` 保持 `push2` 族）。
- 偏离：`ASMONLY` 与 `no_disasm` 超出 ADR-0205 原先「只加数据行」
  的措辞，已在 ADR-0205 决策第 4 条补记。
- 验证：7 条逐字节等于 NASM；形式审计 same 10753→10760、
  reject 117→110（110 = 86 宽松 + 24 非目标，0 其他）；
  `check_insn_tables` 通过；Debug/Release CTest 各 287/287，
  编译警告 0。
