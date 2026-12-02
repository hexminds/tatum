---
card_id: TC-264
title: 按值/表达式/宏/语句拆分 lang_exec.c
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-08]
---

# TC-264 按值/表达式/宏/语句拆分 `lang_exec.c`

## 目标

把 `src/lang_exec.c`（2075 行、61 个函数、15 个小节）拆成 4 个编译单元
加 1 个内部头：入口与语句控制、值与作用域、表达式求值、宏定义与调用。
拆分后 `lang_exec` 产出的 IR、诊断与退出码不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`lang_exec` 职责）。
- 不变量：INV-01、INV-05（仅 C11 + CMake）、INV-08。
- 级别：L1（内部组织调整，不改执行语义）。

## 设计方案

### 1. 改动点与文件

- `src/lang_exec.c`：`lang_exec` 入口、`exec_stmt/list/block`、`#local`、
  源标记、`#while`/`#repeat`/`#for`、清理与诊断入口。
- `src/lang_exec_value.c`：`LVal` 生命周期、`Scope`/`Binding`/作用域哈希、
  `TokBuf`、定义查找。
- `src/lang_exec_expr.c`：`eval_expr`、特殊形式、`#expr` 调用与参数绑定。
- `src/lang_exec_macro.c`：宏定义校验、注册、实参切分/绑定、`call_macro`、
  `subst_tokens`、展开帧与回溯。
- `src/lang_exec_internal.h`（新增）：`Exec`、`Scope`、`Binding`、`LVal`、
  `MacroDef`、`Ctrl` 等共享类型与跨模块原型。
- `src/CMakeLists.txt`、`docs/05-high-level-design.md` §1、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 函数体原样搬移；`Exec *` 仍是唯一可变状态容器，显式传递。
- 跨模块函数去 `static` 并在内部头声明；模块内私有函数保持 `static`。
- 依赖方向：`lang_exec.c` → 其余三者；`expr`/`macro` → `value`；
  不允许 `value` 反向依赖。

### 3. 兼容性与影响面

- 公共头 `src/lang_exec.h` 不变。
- 不触碰生成表、诊断表、Golden、CTest 登记。
- 预期 IR 文本、诊断码/位置、退出码完全不变。

### 4. 被否决的方案

- **`#include` 物理切分**：否决。
- **把 `Exec` 改成不透明句柄 + getter/setter**：改动面过大且引入行为
  风险，否决。
- **按语句种类逐个文件**：会造成大量交叉依赖，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿（286/286）。
- 拆分后：`test_lang_exec`、`unit_python`、`--emit-asm` Golden 与全量
  CTest 全绿；文档与生成物检查同上。
- 纯重构无新行为，不新增失败测试。

## 允许改动的文件（白名单）

- `src/lang_exec.c`
- `src/lang_exec_internal.h`
- `src/lang_exec_value.c`
- `src/lang_exec_expr.c`
- `src/lang_exec_macro.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-264-lang-exec-module-split.md`

## 明确禁止

- 不得改 `src/lang_exec.h`、`include/tatum/tatum.h`、生成表、诊断表、
  Golden、`tests/test-cases.cmake`。
- 不得借拆分之机修改作用域、宏展开或控制流语义。

## 验收

- [x] 拆分后 Debug/Release 全量 CTest 全绿且用例数不变
- [x] `--emit-asm` 输出与诊断逐字节一致
- [x] 相关检查脚本通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-264`

## 实际改动 / 偏离项（完成后填写）

- 实际拆分：`src/lang_exec.c`（入口/语句控制/源标记/清理）、
  `src/lang_exec_value.c`（值/作用域/记号缓冲/定义查找）、
  `src/lang_exec_expr.c`（表达式与 `#expr`）、
  `src/lang_exec_macro.c`（宏定义/注册/实参绑定/展开帧），外加
  `src/lang_exec_internal.h`；`src/CMakeLists.txt` 增 3 个编译单元。
- 偏离 1（名称冲突）：`xmalloc`/`xrealloc` 与 `lang_asm` 导出符号冲突，
  `decl_find`/`split_args` 与 `lang_asm_symbol`/`preproc_macro` 冲突；
  改名为 `exec_xmalloc`/`exec_xrealloc`/`exec_decl_find`/`exec_split_args`。
  无行为变化。
- 偏离 2（白名单外，已获用户确认）：`tests/gen_diag_codes.py` 只在辅助
  出口定义文件内统计其调用点；拆分把 `exec_fail` 的 33 个调用点分散到
  value/expr/macro 后，覆盖率被误算成 869/869。改为按符号可见性计数
  （`static` 仅本文件、导出则全仓），覆盖率恢复 902/902；随后重新生成
  `docs/diagnostics.md` 与 `src/diag_codes_table.h`。门禁强度未变。
- 验证：Debug/Release 全量 CTest 各 286/286；`test_lang_exec`、
  `unit_python`、`nasm_diff_8086`、`iced_check_8086` 全绿；
  `check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`（902/902）、`check_docs.py`、
  `doc_version.py --check` 均通过，无新增警告。
