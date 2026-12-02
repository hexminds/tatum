---
card_id: TC-272
title: 把 lang_asm_encode.c 的内存编码与地址前缀拆成独立编译单元
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: [ADR-0023]
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-272 把 `lang_asm_encode.c` 的内存编码与地址前缀拆成独立编译单元

## 目标

`src/lang_asm_encode.c`（4012 行）中的内存寻址编码是一段自洽的连续
块：地址尺寸判据、`mem_analyze`、ModRM/SIB 发射、RIP 位移回填与
`0x67` 地址前缀。把 L9–485 与 L2665–2695（约 510 行）原样搬进
`src/lang_asm_mem_encode.c`；操作数匹配、形式发射与 `enc_insn_db`
核心留在原文件。编码字节、诊断与形式选择顺序全部不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`lang_asm_*` 拆分口径）、
  `docs/design-insn-tables.md`；ADR-0023（地址尺寸由操作数决定）。
- 不变量：INV-01、INV-04、INV-08。
- 级别：L1（内部搬移，不改语言可见行为）。

## 设计方案

### 1. 改动点与文件

- `src/lang_asm_mem_encode.c`（新增）：承接
  `mode_addr_bits`、`mem_addr_bits`、`want_addr_prefix`、`mem_analyze`、
  `put8`、`put_le`、`expect_nops`、`build_rex`、`want_size_prefix`、
  `emit_modrm`、`resolve_rip_fixes`、`emit_addr_prefix`。
- `src/lang_asm_encode.c`：删除上述两段；其余（MATCH 宏、emit_*、
  `enc_insn_db`、`dispatch_insn`、`encode_insn`）不动。
- `src/lang_asm_internal.h`：新增「---- lang_asm_mem_encode.c ----」段，
  声明 `mode_addr_bits`、`mem_addr_bits`、`resolve_rip_fixes`、
  `emit_addr_prefix`（原为 `static`，其余函数已在头中导出）。
- `src/CMakeLists.txt`：`tatum_core` 增 `lang_asm_mem_encode.c`。
- `docs/05-high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 以「是否只服务内存寻址」为界：`want_addr_prefix` 只被搬走的
  `emit_addr_prefix` 使用，随段保持 `static`；
  `put8`/`build_rex`/`emit_modrm`/`mem_analyze` 等原本就在内部头导出，
  搬移不新增接口。
- `emit_seg_prefix` 不搬：它依赖 `reg_is_stack_pointer` 且概念上属于
  语句级前缀，与地址尺寸是两件事。
- `mode_addr_bits`/`mem_addr_bits` 仍被保留侧的 `emit_gpr_form`/
  `emit_insn_form` 使用，故提升为跨文件可见。

### 3. 兼容性与影响面

- 不改任何编码字节、形式匹配顺序（INV-04）、诊断码/文案或 Golden。
- 内部符号可见性变化仅限四个函数；公共头 `lang_asm.h` 不变。

### 4. 被否决的方案

- **一并搬 `emit_gpr_form`/`emit_insn_form`/`enc_insn_db`**：它们共享
  MATCH 宏与十几个静态辅助，拆开只会把耦合搬到头文件，风险远大于
  收益，否决。
- **只搬 `mem_analyze`/`emit_modrm`**：留下地址尺寸辅助与 `0x67`
  发射，边界不完整，后续仍要再拆一次，否决。
- **搬 `emit_seg_prefix`**：需要额外导出 `reg_is_stack_pointer`，且与
  地址尺寸不属于同一职责，否决。

### 5. 验证方式

- 基线：改动前 Debug/Release 全量 CTest 各 286/286。
- 改动后：`test_lang_asm`（14060 检查，含内存操作数与 RIP 相对用例）、
  `nasm_diff_8086`、`iced_check_8086`、`unit_python` 与全部 CLI golden
  全绿；Debug/Release 全量 CTest 各 286/286。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（902/902）、`check_docs.py`、
  `doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/lang_asm_mem_encode.c`
- `src/lang_asm_encode.c`
- `src/lang_asm_internal.h`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-272-encode-mem-split.md`

## 明确禁止

- 不得改公共头、诊断码/文案、CLI 契约、Golden 与测试用例。
- 不得改任何解析/匹配判据、编码字节或诊断触发顺序。
- 不得改动本段之外的函数。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] `nasm_diff_8086`、`iced_check_8086` 与逐字节输出不变
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-272`

## 实际改动 / 偏离项（完成后填写）

- 实际新增 `src/lang_asm_mem_encode.c`（510 行）：原 L9–L485
  （`mode_addr_bits`、`mem_addr_bits`、`want_addr_prefix`、
  `mem_analyze`、`put8`/`put_le`、`build_rex`、`emit_modrm`、
  `resolve_rip_fixes`）与原 L2665–L2695（`emit_addr_prefix`）。
- `src/lang_asm_encode.c` 删除两段，保留 MATCH/形式发射/`enc_insn_db`/
  `encode_insn`；`mode_addr_bits` 的注释随函数移入新文件。
- `src/lang_asm_internal.h` 新增 mem_encode 段，声明
  `mode_addr_bits`、`mem_addr_bits`、`resolve_rip_fixes`、
  `emit_addr_prefix`；其余函数沿用既有导出。
- 无偏离。
- 验证：Debug/Release 全量 CTest 各 **286/286**；`nasm_diff_8086`、
  `iced_check_8086` 全绿；五个检查脚本通过，无新增警告。
