---
card_id: TC-260
title: 拆分 lang_asm.c 为职责单一的模块
level: L1
status: Done
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-03, INV-04, INV-08]
---

# TC-260 拆分 `lang_asm.c` 为职责单一的模块

## 目标

把 `src/lang_asm.c`（约 14k 行）拆成 9 个编译单元加 1 个内部头，使
「操作数解析 / 表达式求值与重定位 / 统一模式引擎 / 手写编码 / 名字表 /
数据伪指令 / 符号与段 / 指令 / 清单与对象收尾」各自成文件。拆分后
`tatum` 与 `tatum-dbg` 的输出、诊断、退出码与现有测试结果逐字节不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（模块职责）、§8（公共 API）。
- 不变量：INV-01（描述一致）、INV-03（数据表驱动）、INV-04（行序即语义）、
  INV-08（跨平台同字节）。
- 级别依据：`docs/process/change-control.md` §1——不改变契约的内部重构（L1）。

## 变更级别与理由

L1：只调整源文件组织与内部链接边界，不改 `lang_asm.h`、不改生成物、
不改诊断码/文案、不改编码字节与清单格式。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/lang_asm.c`：保留公共入口、两趟循环、语句分派、`times`、分支松弛、
  `LangAsmSpans` 导出。
- `src/lang_asm_internal.h`（新增）：`Asm`、`Section`、`AsmReloc`、`BranchRec`、
  `DeclEntry`、`TypeDecl`、`LstRec`、`Xref*`、`AsmEqu`、`Operand`/`OperandList`、
  `InsnAlias`、`PrefixKind` 等共享类型与跨模块原型。
- `src/lang_asm_parse.c`（新增）：寄存器表、操作数/内存/装饰符解析、
  表达式记号切分、字符字面量、`FlatBuf`。
- `src/lang_asm_eval.c`（新增）：`asm_eval`、引用感知求值、xref 收集、
  `reloc_add`/`eval_write`、宽度适配判据。
- `src/lang_asm_encode.c`（新增）：`emit_insn_form` 与全部 `kind` 分支、
  `encode_insn`、`dispatch_insn`、内存编码分析、基础字节工具。
- `src/lang_asm_encode_legacy.c`（新增）：字符串、`in`/`out`、描述符、
  SSE/整数扩展/AVX 手写编码路径。
- `src/lang_asm_names.c`（新增）：助记符、别名、前缀与段超越分类、
  `lang_is_register`/`lang_is_mnemonic`。
- `src/lang_asm_data.c`（新增）：`db/dw/dd/dq/float/double/res*/align/incbin`、
  原始字节发射。
- `src/lang_asm_symbol.c`（新增）：段管理、标签、`equ`、`global/extern/type`
  声明、`struc/istruc/at/iend`、ASM86 符号宽度/远近/相位表。
- `src/lang_asm_directive.c`（新增）：`bits/default/cpu`、`org/section`、
  ASM86 语句子集。
- `src/lang_asm_output.c`（新增）：清单渲染、`LangObj` 收尾、ROM 构建、
  `asm_dispose` 与资源释放。
- `src/CMakeLists.txt`：把新增 `.c` 加入 `tatum_core`。
- `docs/05-high-level-design.md` §1：更新 `lang_asm` 的模块说明与依赖方向。
- `docs/development-status.md`、`docs/development-log.md`、
  `.ai/sessions/`：记录本轮结构与验证数字。

### 2. 取向

- 函数体**原样搬移**，不改算法、不改注释中的决策依据；只做必要的
  `static` 边界调整与前置声明。
- 共享状态仍由 `Asm *` 显式传递；不引入全局可变状态，不改数据布局。
- 跨模块函数在 `lang_asm_internal.h` 按模块分组声明；仅模块内使用的
  函数保持 `static`。
- 依赖方向保持单向：`lang_asm.c` → 其余模块；`encode` → `eval`/`parse`/
  `names`；`output` → `symbol`/`encode`；不允许反向依赖。

### 3. 兼容性与影响面

- 公共头 `src/lang_asm.h` 不变；`LangAsmOptions`、`LangAsmSpans` 不变。
- 不触碰 `tools/`、生成表、诊断表、Golden、CTest 登记。
- 预期既有字节、清单文本、诊断文案与退出码全部不变；现有
  `test_lang_asm`/`test_lang_disasm`、Golden、NASM 对拍与 iced 检查
  即为回归判据。

### 4. 被否决的方案与理由

- **用 `#include "*.inc"` 物理切分但仍是单个 TU**：不算模块，编译期
  耦合与命名空间问题照旧，否决。
- **把 `Asm` 改成不透明句柄 + 大量 getter/setter**：改动面远超拆分本身，
  会引入行为风险与性能开销，否决。
- **一次性重写整个汇编器**：无法保证逐字节一致，也无法用现有测试定位
  偏差，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿，记录
  `test_lang_asm` / `test_lang_disasm` 用例数。
- 拆分后：同一套 Debug/Release 全量 CTest 全绿，用例数不变；
  `nasm_diff_8086`、`iced_check_8086` 无新增 mismatch；
  `check_insn_tables.py`、`gen_test_docs.py --check`、
  `gen_diag_codes.py --check`、`check_docs.py`、`doc_version.py --check`
  全部通过。
- 纯重构无新行为，不新增失败测试；以基线全绿作为红阶段证据，拆分后
  全绿作为绿阶段证据。

## 允许改动的文件（白名单）

- `src/lang_asm.c`
- `src/lang_asm_internal.h`
- `src/lang_asm_parse.c`
- `src/lang_asm_eval.c`
- `src/lang_asm_encode.c`
- `src/lang_asm_encode_legacy.c`
- `src/lang_asm_names.c`
- `src/lang_asm_data.c`
- `src/lang_asm_symbol.c`
- `src/lang_asm_directive.c`
- `src/lang_asm_output.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-260-lang-asm-module-split.md`

## 明确禁止

- 不得改 `src/lang_asm.h`、`include/tatum/tatum.h`、`tools/`、生成表、
  诊断表、Golden、`tests/test-cases.cmake`。
- 不得借拆分之机修改编码逻辑、诊断文案或清单格式。
- 不得手改生成物；通用禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯重构）。
- 红阶段命令与预期失败：拆分前 `ctest -C Debug` 全绿，记录用例数；
  无行为测试可先失败，故以基线作为对照。
- 失败路径：由既有负例测试覆盖，拆分不得改变其诊断码与位置。

## 验收

- [x] 红阶段：记录拆分前 Debug/Release CTest 全绿与用例数
- [x] 绿阶段：拆分后 Debug/Release CTest 全绿且用例数不变
- [x] 按 `AGENTS.md` §2.2「编码器核心代码」行执行完整验证
- [x] 未改生成物；相关检查脚本通过
- [x] 受控文档已升版且本卡只做一轮 `+0.1`
- [x] 提交信息含 `TC-260` 锚点
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/05-high-level-design.md` §1
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `.ai/sessions/` 交接记录

## 实际改动 / 偏离项（完成后填写）

- 已拆分：`lang_asm.c` 907 行；新增 `lang_asm_internal.h` 与 9 个 `.c`
  （parse 2131、eval 988、encode 3782、legacy 638、names 467、data 883、
  symbol 1139、directive 819、output 835 行，含注释与空行）。
- 共享模型：原文件全部 typedef/enum/struct 移入 `lang_asm_internal.h`；
  `static` 文件级常量表（`ST_REGS`、`STR_INSNS`、`CMP_*`、别名表、
  `pfx`、`what`、`SEG_BYTE`）留在使用它的模块。
- 链接边界：67 个仅模块内使用的函数保持 `static`；137 个被其他模块引用
  的函数去掉 `static` 并在内部头按模块分组声明；4 个公共函数仍由
  `lang_asm.h` 声明。
- **偏离项**：`emit_vex_modrm`/`emit_evex_modrm`/`emit_legacy_modrm`
  与三个前缀发射函数放在 `lang_asm_encode_legacy.c`（与「手写编码路径」
  同组），`lang_asm_encode.c` 保留 `emit_*_form`/`match_*`/`enc_insn_db`/
  `dispatch_insn`/`encode_insn`。这是对原方案 1 中「encode 负责全部
  kind 分支」的细化，未改变任何函数体。
- 验证：Debug/Release 全量 CTest 各 286/286；NASM/iced 对拍、Python
  黑盒、文档与生成物检查全绿；`lang_asm.h`、诊断、清单与字节输出未改。

