---
card_id: TC-159
title: 实现 16 位整数执行引擎与 tatum-dbg 单步/寄存器命令
level: L2
status: Completed
owner: funnyddq
created: 2026-11-29
related_adr: [ADR-0112, ADR-0052, ADR-0058]
related_task: [P18]
related_inv: [INV-01, INV-05, INV-06, INV-07, INV-08]
---

# TC-159 实现 16 位整数执行引擎与 `tatum-dbg` 单步/寄存器命令

## 目标

按 ADR-0112 授权范围与 `docs/design-execution-engine.md`，交付最小闭环：
`tatum-dbg` 的 `T [n]` 单步、`R [reg[=value]]` 查看/设置寄存器；执行限于
16 位整数白名单（§6），其余指令一律拒收且状态不变。

## 依据

- 规范：`docs/01-charter.md` §3（Non-goal 第 4 条已由 ADR-0112 改写）
- ADR：ADR-0112（**Accepted，2026-11-29T19:26:47+08:00**）§2 前置 3–4；
  ADR-0052 D4 执行部分已标注被取代；ADR-0058 诊断码规则
- 设计：`docs/design-execution-engine.md`（本批唯一事实源）
- 上游：TC-157 探针报告 §2；TC-158 方案卡（Completed）

## 变更级别与理由

L2（范围由 L3 ADR-0112 授权）：新增独立执行模块与两条交互命令，不改
`tatum` 的 CLI 契约、不改批处理产物字节、不动架构不变量。新增诊断码
DB012 属用户可见诊断接口，按 `process/change-control.md` 同步文档与生成物。

## 设计方案（编码前必填）

1. **改动点与文件**
   - `src/exec.{h,c}`（新建）：`ExecCpu` 状态、译码与执行、内存快照，
     无文件级可变状态；只依赖 C11 标准库。
   - `src/CMakeLists.txt`：把 `exec.c` 加入 `tatum_core` 源列表。
   - `src/dbg.c`：`Dbg` 持有 `ExecCpu`；新增 `cmd_reg()` / `cmd_step()` 与
     `R`/`T` 分派、帮助行；装配镜像载入内存。
   - `src/diag_codes.def`：新增 DB012（error）；`src/diag_codes_table.h` 与
     `docs/diagnostics.md` **只由生成器重新生成**，不手改。
   - `tests/unit/test_exec.c`（新建）+ `tests/unit/CMakeLists.txt`：逐指令
     与失败路径单测。
   - `tests/unit_tests_dbg.py`、`tests/test-cases.cmake`、`docs/test-cases.md`
     （生成物）：黑盒命令契约用例。
   - 受控文档：`docs/design-execution-engine.md` 若实现偏离则先改方案再改码；
     `docs/development-status.md` / `docs/development-log.md` 同步。
2. **取向**
   - 独立模块 `exec.c`，状态全部在调用方持有的 `ExecCpu` 里；不塞进
     `lang_exec.*`（那是元语言执行）也不塞进 `dbg.c`。
   - 16 位扁平内存 64 KiB，`org` 加载；CS/DS/ES/SS=0，不翻译段。
   - 译码器独立实现白名单，**不**用 `lang_disasm_one()` 的文本结果驱动执行；
     反汇编文本只用于 `T` 后的显示（复用 `lang_disasm_print_row()`）。
   - 每条指令先译码到内部 `ExecInsn` 再执行；失败路径不写任何状态。
3. **兼容性与影响面**
   - `tatum` 批处理既不动源码也不链接调用点：`tatum_core` 多一个目标文件，
     既有调用路径零变化，产物字节与全部 Golden 不变（INV-07/INV-08）。
   - `tatum-dbg` 既有 `A/D/O/B/W/Q/?/U` 的输出、诊断与 rc 逐字节不变；
     只新增 `R`/`T` 与帮助行。新增诊断码不影响既有码号。
   - 主题配色沿用既有角色，不新增配置键；管道输入仍不打印提示符。
4. **被否决的方案与理由**
   - JIT / 宿主原生执行：跨平台确定性无法保证，撞 Non-goal（ADR-0112 §3）。
   - 用反汇编文本驱动伪单步：文本无语义与副作用，无法核对寄存器结果。
   - 一次做 32/64 位与向量：违反 ADR-0112 §2 第 4 条的分批要求。
   - 把 CPU 状态做成文件级全局：破坏 `tatum_core` 可重入性。
5. **验证方式**
   - C 单测 `test_exec`：白名单每条至少一例；期望值取 SDM Vol.2 对应指令页
     Operation / Flags Affected，操作码字节用 NASM 3.02 对拍；测试注释写
     手工推导式。
   - 失败路径：未支持操作码、截断、非 16 位、越界内存访问——`ExecCpu`
     逐字段快照不变。
   - Python 黑盒：`R`、`R AX`、`R AX=1234`、`T`、`T 3`、`HLT` 停机、
     `DB012` 失败；逐行 stdout、stderr 码与 rc 比对。
   - 回归：Debug/Release 全量 CTest、`check_docs` / `gen_test_docs --check` /
     `doc_version --check` / `diag_codes --check` 全绿。

## 允许改动的文件（白名单）

- `src/exec.h`, `src/exec.c`, `src/CMakeLists.txt`, `src/dbg.c`
- `src/diag_codes.def`（生成物 `src/diag_codes_table.h`、
  `docs/diagnostics.md` 由 `tests/gen_diag_codes.py` 重新生成）
- `tests/unit/test_exec.c`, `tests/unit/CMakeLists.txt`
- `tests/unit_tests_dbg.py`, `tests/test-cases.cmake`, `docs/test-cases.md`
- `docs/design-execution-engine.md`, `docs/development-status.md`,
  `docs/development-log.md`, `docs/reference/tatum-dbg.md`, `docs/00-index.md`,
  `docs/09-operations.md`（如涉及命令表）
- `.ai/bug-log.md`, `.ai/sessions/`

## 明确禁止

- 不得引入第三方运行时依赖（INV-05）；不得改 `tatum` 的 CLI 契约或产物字节。
- 不得手改生成物；不得为过测试放宽判据、删用例或改 Golden。
- 不得实现 `G`、32/64 位执行、向量、I/O、中断（属后续卡 / 新 ADR）。

## 测试计划（先于实现填写）

- 新增测试：`tests/unit/test_exec.c`；`tests/unit_tests_dbg.py` 增加
  `exec_reg_*` / `exec_step_*` 用例。
- 红阶段命令与预期失败：
  `cmake --build build --target test_exec` 因目标不存在失败；
  `ctest -R 'exec_'` 找不到用例；`unit_tests_dbg.py -k exec` 匹配 0 例。
- 失败路径：每条用例先证明当前无 `R`/`T`（`DB008` unknown command）或无
  `ExecCpu` 符号，再实现。

## 验收

- [x] `test_exec` 白名单逐指令与失败路径全绿（103 checks）
- [x] `unit_tests_dbg.py` 新增 4 例全绿，既有 46 例不变（50/50）
- [x] Debug / Release 全量 CTest 各 284/284（含 Golden 与诊断码门禁）
- [x] `tatum-dbg ?` 帮助含 `R`/`T`；`tatum --help` 与既有 Golden 零变化
- [x] `check_docs` / `gen_test_docs --check` / `doc_version --check` /
      `gen_diag_codes --check` 四道门禁全绿

## 实际改动 / 偏离项

- 新增 `src/exec.{h,c}` 并接入 `tatum_core`；`src/dbg.c` 加 `R`/`T` 与
  `Dbg.cpu`/`Dbg.mem`，镜像采纳时重置 CPU。
- `src/diag_codes.def` 加 `DB012`，生成物 `src/diag_codes_table.h` 与
  `docs/diagnostics.md` 由生成器重生成（497 码 / 823 调用点）。
- 新增 `tests/unit/test_exec.c` 与 `tests/test-cases.cmake` 条目；
  `tests/unit_tests_dbg.py` 增 4 例；`docs/test-cases.md` 重生成（285 条）。
- 受控文档：`design-execution-engine.md` 0.2（T 的输出改为「反汇编行 +
  固定字段摘要行」，实现前先改方案）、`tatum-dbg.md` 0.19、STATUS 2.54、
  LOG 0.237、00-index 0.29、adr/README 1.33、CHARTER 0.5、ADR-0052 0.2、
  ADR-0112 0.2、roadmap 0.99。
- 偏离：无。`G`、32/64 位执行、向量与 I/O 按 ADR-0112 §2 第 4 条留
  TC-160 / 新 ADR，未在本卡实现。
- 未提交（用户未授权）。
