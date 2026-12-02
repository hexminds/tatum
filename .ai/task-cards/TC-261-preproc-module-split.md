---
card_id: TC-261
title: 拆分 preproc.c 为职责单一的模块
level: L1
status: Done
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-05, INV-06, INV-08]
---

# TC-261 拆分 `preproc.c` 为职责单一的模块

## 目标

把 `src/preproc.c`（约 8.5k 行）拆成 9 个编译单元加 1 个内部头，使
「展开引擎 / 条件指令 / 多行宏与上下文栈 / 指令分发 / 字符串与预处理器
函数 / 源读取 / 渲染 / 标准宏 / 依赖输出」各自成文件。拆分后 `-E` 文本、
诊断、清单与 `-M` 输出逐字节不变。

## 依据

- 规范：`docs/05-high-level-design.md` §3（展开引擎）、§8（公共 API）。
- 不变量：INV-01、INV-05（仅 C11 标准库与 CMake）、INV-06（诊断带位置）、
  INV-08（跨平台同字节）。
- 级别依据：`docs/process/change-control.md` §1——不改变契约的内部重构（L1）。

## 变更级别与理由

L1：只调整源文件组织与内部链接边界，不改 `preproc.h`、不改诊断码/文案、
不改展开结果与依赖文件格式。

## 设计方案（编码前必填）

### 1. 改动点与文件

- `src/preproc.c`：保留 `PP` 生命周期、公共入口、流/文件驱动、输出行与
  `%line` 标记、诊断绑定。
- `src/preproc_internal.h`（新增）：`CondFrame`、`MacroFrame`、`RepFrame`、
  `TraceFrame`、`Src`、`ArgList`、`StrVec` 等内部类型与跨模块原型。
- `src/preproc_expand.c`（新增）：宏实参解析/代入、展开引擎、宏解析、
  回溯帧。
- `src/preproc_cond.c`（新增）：`%if` 系列、条件栈、`%exitrep`。
- `src/preproc_macro.c`（新增）：多行宏执行、`%rep`、`%push/%pop/%repl`、
  `%stacksize/%arg/%local`、`%rotate`、`%exitmacro`。
- `src/preproc_directive.c`（新增）：`%include/%depend/%pragma/%line/%note/
  %use`、别名、`%clear/%unmacro`、MASM 改写。
- `src/preproc_string.c`（新增）：字符串工具、`%defstr/%deftok/%strcat/
  %strlen/%substr`、26 个预处理器函数。
- `src/preproc_source.c`（新增）：环形读缓冲、逻辑行、源读取。
- `src/preproc_render.c`（新增）：记号渲染。
- `src/preproc_stdmac.c`（新增）：内置标准宏与 `%use` 包。
- `src/preproc_dep.c`（新增）：依赖收集与 `-M` 输出。
- `src/CMakeLists.txt`：把新增 `.c` 加入 `tatum_core`。
- `docs/05-high-level-design.md` §1：更新 `preproc` 的模块说明与依赖方向。
- `docs/development-status.md`、`docs/development-log.md`、
  `.ai/sessions/`：记录本轮结构与验证数字。

### 2. 取向

- 函数体**原样搬移**；`PP` 仍是唯一可变状态容器，通过 `PP *` 传递。
- 内部帧类型从 `preproc.c` 移到 `preproc_internal.h`，不改变布局。
- 跨模块函数在 `preproc_internal.h` 按模块分组声明；仅模块内使用的
  函数保持 `static`。
- 依赖方向：`preproc.c` → 各子模块；`cond`/`macro`/`directive` →
  `expand`/`source`/`render`；`dep` → `source`；不允许反向依赖。

### 3. 兼容性与影响面

- 公共头 `src/preproc.h` 不变；`PP` 字段、`pp_*` API 不变。
- 不触碰 `tools/`、生成表、诊断表、Golden、CTest 登记。
- 预期 `-E` 输出、`-l` 清单、`-M` 依赖文件、诊断文案与退出码全部不变；
  现有 `test_expand`/`test_directives`/`test_macro` 与黑盒测试为回归判据。

### 4. 被否决的方案与理由

- **用 `#include "*.inc"` 物理切分但仍是单个 TU**：不算模块，否决。
- **把 `PP` 改成不透明句柄 + getter/setter**：改动面过大且会引入
  行为风险，否决。
- **把预处理器改写成新架构**：无法保证输出逐字节一致，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿，记录相关用例数。
- 拆分后：同一套 Debug/Release 全量 CTest 全绿，用例数不变；
  `unit_python`、`unit_dbg`、Golden、文档门禁全部通过。
- 纯重构无新行为，不新增失败测试；以基线全绿与拆分后全绿对照。

## 允许改动的文件（白名单）

- `src/preproc.c`
- `src/preproc_internal.h`
- `src/preproc_expand.c`
- `src/preproc_cond.c`
- `src/preproc_macro.c`
- `src/preproc_directive.c`
- `src/preproc_string.c`
- `src/preproc_source.c`
- `src/preproc_render.c`
- `src/preproc_stdmac.c`
- `src/preproc_dep.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-261-preproc-module-split.md`

## 明确禁止

- 不得改 `src/preproc.h`、`include/tatum/tatum.h`、`tools/`、生成表、
  诊断表、Golden、`tests/test-cases.cmake`。
- 不得借拆分之机修改展开语义、诊断文案、清单或依赖格式。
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
- [x] 提交信息含 `TC-261` 锚点
- [x] 无新增编译警告

## 需要同步的文档

- [x] `docs/05-high-level-design.md` §1
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `.ai/sessions/` 交接记录

## 实际改动 / 偏离项（完成后填写）

- 已拆分：`preproc.c` 1281 行；新增 `preproc_internal.h` 与 9 个 `.c`
  （expand 1420、cond 711、macro 1524、directive 1253、string 1908、
  source 303、render 145、stdmac 356、dep 94 行，含注释与空行）。
- 共享模型：原文件全部 typedef/enum/struct（含 `PpLimit`、`PpFuncEntry`）
  移入 `preproc_internal.h`；文件级常量表留在使用它的模块或改为外部链接。
- 链接边界：157 个仅模块内使用的函数保持 `static`；98 个被其他模块引用
  的函数去掉 `static` 并在内部头按模块分组声明；公共 `pp_*`/`tatum_*`
  入口仍由 `preproc.h` 声明。
- **必要适配（非行为改动）**：`USE_PKGS`、`PP_FLOATIZE_NAMES`、
  `PP_FLOAT_SPECIAL_NAMES`、`PP_ILOG2_NAMES`、`PP_LIMITS` 被多个模块引用，
  改为外部链接并在内部头 `extern`；`PP_LIMITS` 显式标为 `[3]`，使
  `stdmac_expand` 的 `sizeof` 继续成立。取值、顺序与遍历结果均未变。
- **偏离项**：`macro_resolve` 归入 `preproc_expand.c`（宏解析），
  `handle_mref_bracket`/`find_bracket`/`tokvs_equal` 亦归 expand；
  条件模块通过内部头引用它们。原方案未逐函数指定归属，此为细化。
- 验证：Debug/Release 全量 CTest 各 286/286；Python 黑盒、文档与生成物
  检查全绿；`preproc.h`、`-E`/清单/`-M` 输出与诊断未改。

