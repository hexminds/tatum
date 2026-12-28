---
card_id: TC-262
title: 按输出格式拆分 lang_obj.c
level: L1
status: Done
owner: funnyddq
created: 2026-12-02
completed: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-02, INV-08]
---

# TC-262 按输出格式拆分 `lang_obj.c`

## 目标

把 `src/lang_obj.c`（1820 行）按目标格式拆成 4 个编译单元加 1 个内部头：
IR 构造与 flat binary、ELF、COFF、Mach-O 各自成文件。拆分后所有 writer
的输出字节逐字节不变。

## 依据

- 规范：`docs/high-level-design.md` §1（`lang_obj` 模块职责）。
- 不变量：INV-01、INV-02（生成物）、INV-08（跨平台同字节）。
- 级别：`docs/process/change-control.md` §1——不改契约的内部重构（L1）。

## 设计方案

### 1. 改动点与文件

- `src/lang_obj.c`：IR 构造/释放（`lang_obj_init/free/add_section/add_sym/
  set_debug_file/add_reloc`）、`align_up`、`lang_obj_write_bin`。
- `src/lang_obj_elf.c`：`elf_sym_info/other`、`put_u8/u16/u32/u64`、
  `lang_obj_write_elf64`、`elf32_*`、`lang_obj_write_elf32`。
- `src/lang_obj_coff.c`：`coff_*`、`coff_write`、
  `lang_obj_write_win64/win32`。
- `src/lang_obj_macho.c`：`macho_*`、`put_ptr`、`macho_write`、
  `lang_obj_write_macho64/32`。
- `src/lang_obj_internal.h`（新增）：跨模块原型；`put_u*` 等被三个
  writer 共用的字节原语声明。
- `src/CMakeLists.txt`：加入 3 个新 `.c`。
- `docs/high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`：同步结构与验证数字。

### 2. 取向

- 函数体原样搬移，不改字段写入顺序、对齐算法或重定位判据。
- 共享字节原语（`put_u8/u16/u32/u64`、`align_up`）只保留一份定义，
  在内部头声明；仅模块内使用的辅助函数保持 `static`。
- 依赖方向：writer → `lang_obj_internal.h` → `lang_obj.h`；writer 之间
  不互相调用。

### 3. 兼容性与影响面

- 公共头 `src/lang_obj.h` 不变；`LangObj` 布局不变。
- 不触碰生成表、诊断、Golden、CTest 登记。
- 预期 `-f bin/elf64/win64/macho64/elf32/win32/macho32` 输出全部不变。

### 4. 被否决的方案

- **用 `#include "*.inc"` 仍是单个 TU**：不算模块，否决。
- **按 32/64 位拆**：ELF/COFF/Mach-O 内部本就共用大量常量与辅助函数，
  会制造重复，否决。
- **重写 writer**：无法保证逐字节一致，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿（286/286）。
- 拆分后：同一套全量 CTest 全绿；`test_lang_obj`、对象格式 Golden、
  `unit_python` 全绿；`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`。
- 纯重构无新行为，不新增失败测试。

## 允许改动的文件（白名单）

- `src/lang_obj.c`
- `src/lang_obj_internal.h`
- `src/lang_obj_elf.c`
- `src/lang_obj_coff.c`
- `src/lang_obj_macho.c`
- `src/CMakeLists.txt`
- `docs/high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-262-lang-obj-module-split.md`

## 明确禁止

- 不得改 `src/lang_obj.h`、`include/tatum/tatum.h`、生成表、诊断表、
  Golden、`tests/test-cases.cmake`。
- 不得顺带修改任何格式的字段顺序或重定位规则。

## 验收

- [x] 拆分后 Debug/Release 全量 CTest 全绿且用例数不变
- [x] 各格式输出与拆分前逐字节一致
- [x] 相关检查脚本通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-262`

## 实际改动 / 偏离项（完成后填写）

- 实际拆分：`src/lang_obj.c`（IR 构造/释放 + flat binary）、
  `src/lang_obj_elf.c`（ELF64/ELF32 + `put_u*` + `elf_sym_*`）、
  `src/lang_obj_coff.c`、`src/lang_obj_macho.c`，外加
  `src/lang_obj_internal.h`；`src/CMakeLists.txt` 增 3 个编译单元。
- 偏离 1：跨模块共享的分配器由 `xmalloc`/`xrealloc` 改名
  `obj_xmalloc`/`obj_xrealloc`——`lang_asm`（TC-260）已导出同名
  `xmalloc`，同库内会重复定义；仅改名，无行为变化。
- 偏离 2：`put_u8/u16/u32/u64` 的实际定义落在 `lang_obj_elf.c`，
  由 `lang_obj_internal.h` 导出供 COFF/Mach-O 使用（单一实现，符合设计）。
- 验证：Debug/Release 全量 CTest 各 286/286；`test_lang_obj`、
  `unit_python`、`nasm_diff_8086`、`iced_check_8086` 全绿；
  `check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`
  均通过，无新增警告。
