---
card_id: TC-267
title: 统一三份内存分配器为一份实现
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-267 统一三份内存分配器为一份实现

## 目标

`src/lang_asm.c` 的 `xmalloc/xrealloc`、`src/lang_exec_value.c` 的
`exec_xmalloc/exec_xrealloc`、`src/lang_obj.c` 的
`obj_xmalloc/obj_xrealloc` 是同一套「分配失败即 `diag_oom()`」逻辑的三份
实现。抽出一份 `src/alloc.c/.h` 承载唯一实现，三处只保留一层薄转发，
消除重复；分配语义（`n == 0` 按 1 字节处理、失败即终止）保持不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（模块职责）、`src/diag.h`
  （`diag_oom` 契约）。
- 不变量：INV-01、INV-05、INV-08。
- 级别：L1（内部去重，不改公共头、诊断与输出）。

## 设计方案

### 1. 改动点与文件

- `src/alloc.h`（新增）：声明
  `void *tatum_xmalloc(size_t n);`、`void *tatum_xrealloc(void *p, size_t n);`。
- `src/alloc.c`（新增）：唯一实现，`n == 0` 按 1 分配，失败调 `diag_oom()`。
- `src/lang_asm.c`：`xmalloc/xrealloc` 函数体改为一行转发；
  签名与可见性（内部头已声明）不变。
- `src/lang_exec_value.c`：`exec_xmalloc/exec_xrealloc` 改为转发。
- `src/lang_obj.c`：`obj_xmalloc/obj_xrealloc` 改为转发。
- `src/CMakeLists.txt`：`tatum_core` 增 `alloc.c`。
- `docs/05-high-level-design.md` §1、`docs/development-status.md`、
  `docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 共享层只做「malloc/realloc + 失败终止」，不引入对齐、零填充或统计。
- 保留三个模块原有的名字作为转发层：调用点分布在 3 个模块的十余个
  文件里，全部改名只会放大 diff、不改变语义；转发层让实现只剩一份。
- 分配器属于运行时基础设施，不放进面向字符串的 `strutil`。

### 3. 兼容性与影响面

- 不改任何公共头（`include/tatum/*`）与 `src/*.h` 的既有声明。
- 不改诊断码、文案、CLI、生成物与 Golden。
- 行为完全一致：空尺寸处理、失败路径、返回值均不变。

### 4. 被否决的方案

- **把所有调用点改名为 `tatum_xmalloc`**：跨 10+ 文件、数十处替换，
  diff 大且容易误伤 `obj_xmalloc`/`exec_xmalloc` 前缀，否决。
- **在内部头里用 `#define xmalloc tatum_xmalloc`**：宏会污染整个编译
  单元，且与已有 `exec_`/`obj_` 名字并存时更易混淆，否决。
- **并进 `strutil.c`**：`strutil` 是字符串工具，与分配器职责不同，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 各 286/286。
- 改动后：Debug/Release 全量 CTest 全绿且用例数不变；
  `test_lang_asm`、`test_lang_exec`、`test_lang_obj` 与全部 CLI golden 全绿。
- 检查脚本：`check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`。

## 允许改动的文件（白名单）

- `src/alloc.h`
- `src/alloc.c`
- `src/lang_asm.c`
- `src/lang_exec_value.c`
- `src/lang_obj.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-267-shared-allocator.md`

## 明确禁止

- 不得改任何公共头、诊断码/文案、CLI 契约、Golden 与测试用例。
- 不得改变空尺寸或失败路径的既有语义。
- 不得顺手合并其它重复代码。

## 验收

- [x] Debug/Release 全量 CTest 全绿且用例数不变
- [x] 三处分配器行为逐字节一致（空尺寸、失败终止）
- [x] 五个检查脚本全部通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-267`

## 实际改动 / 偏离项（完成后填写）

- 实际新增 `src/alloc.h`（`tatum_xmalloc`/`tatum_xrealloc`）与
  `src/alloc.c`；`lang_asm.c`、`lang_exec_value.c`、`lang_obj.c` 的
  分配器改为单行转发，`alloc.c` 进 `tatum_core`。
- 偏离：保留三处原名转发而非把全部调用点改名。调用点分布在 10+ 文件，
  全量改名只放大 diff，不改变「实现只剩一份」的目标。
- 验证：Debug/Release 全量 CTest 各 **286/286**；五个检查脚本通过，
  无新增警告。
