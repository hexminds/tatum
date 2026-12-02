---
card_id: TC-263
title: 按解码/渲染拆分 lang_disasm.c
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-03, INV-08]
---

# TC-263 按解码/渲染拆分 `lang_disasm.c`

## 目标

把 `src/lang_disasm.c`（3216 行、67 个函数、11 个小节）拆成入口/输出、
解码核心、文本渲染 3 个编译单元加 1 个内部头。拆分后 `lang_disasm_one`
的解码结果与输出文本逐字节不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1、`docs/design-disassembler.md`。
- 不变量：INV-01、INV-03（数据表驱动）、INV-08。
- 级别：L1（内部组织调整，不改公共 API 与解码判据）。

## 设计方案

### 1. 改动点与文件

- `src/lang_disasm.c`：公共入口 `lang_disasm_one`、输出行与缓冲工具
  （`输出缓冲` 小节、`入口`、`输出行`）。
- `src/lang_disasm_decode.c`：候选索引、解码上下文、ModRM/SIB、宽度与
  立即数（`候选索引`、`解码上下文`、`ModRM / SIB / 内存操作数`、
  `宽度与立即数` 小节）。
- `src/lang_disasm_render.c`：寄存器名、各 kind 渲染、VEX/EVEX 特殊
  前缀（`寄存器名`、`各 kind 的渲染入口`、`VEX`、`{evex}` 小节）。
- `src/lang_disasm_internal.h`（新增）：`Disasm`/解码上下文/输出缓冲等
  共享类型与跨模块原型。
- `src/CMakeLists.txt`、`docs/05-high-level-design.md` §1、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 函数体原样搬移，保持候选索引的建表顺序与「表序即优先级」语义。
- 解码上下文与输出缓冲通过显式参数传递，不引入全局可变状态。
- 依赖方向：`lang_disasm.c` → decode/render；render 只读解码结果与
  数据表，不反向调用入口。

### 3. 兼容性与影响面

- 公共头 `src/lang_disasm.h` 不变。
- 不触碰 `lang_insn_tables.h`、生成器、Golden、CTest 登记。
- 预期文本、`{evex}` 判定、`db 0xXX` 退化与往返判据全部不变。

### 4. 被否决的方案

- **`#include` 物理切分**：不算模块，否决。
- **按传统/VEX/EVEX 拆三个解码器**：三类共用 ModRM/SIB 与索引，
  会重复实现，否决。
- **重写解码器**：无法保证文本逐字节一致，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿（286/286）。
- 拆分后：`test_lang_disasm`、`iced_check_8086`、反汇编往返 Golden、
  全量 CTest 全绿；文档与生成物检查同上。
- 纯重构无新行为，不新增失败测试。

## 允许改动的文件（白名单）

- `src/lang_disasm.c`
- `src/lang_disasm_internal.h`
- `src/lang_disasm_decode.c`
- `src/lang_disasm_render.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-263-lang-disasm-module-split.md`

## 明确禁止

- 不得改 `src/lang_disasm.h`、数据表、生成器、Golden、诊断文案。
- 不得借拆分之机调整解码优先级或文本格式。

## 验收

- [x] 拆分后 Debug/Release 全量 CTest 全绿且用例数不变
- [x] 反汇编文本与拆分前逐字节一致
- [x] 相关检查脚本通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-263`

## 实际改动 / 偏离项（完成后填写）

- 实际拆分：`src/lang_disasm.c`（入口/输出缓冲/清单行）、
  `src/lang_disasm_decode.c`（候选索引、前缀/ModRM/SIB、宽度与立即数）、
  `src/lang_disasm_render.c`（寄存器名、各 kind 渲染、装饰符），外加
  `src/lang_disasm_internal.h`；`src/CMakeLists.txt` 增 2 个编译单元。
- 偏离：`evex_vex_op_ok()` 与 `evex_vex_shadow()` 留在 `lang_disasm.c`
  而非 render 模块。`INSN_FORMS`/`INSN_DEFS` 在生成头里是 `static`，
  每个编译单元各一份副本；`evex_vex_shadow()` 的 `ef - INSN_FORMS`
  只有与传入指针同副本时才成立。首次按卡拆分导致 `{evex}` 标记丢失
  （`test_lang_disasm` 21 条失败），把两函数移回入口模块后全绿。
  文本、判定结果与 `db` 退化均无变化。
- 验证：Debug/Release 全量 CTest 各 286/286；`test_lang_disasm`
  11073 检查全过；`unit_python`、`nasm_diff_8086`、`iced_check_8086`
  全绿；`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`
  均通过，无新增警告。
