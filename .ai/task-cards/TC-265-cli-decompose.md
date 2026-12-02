---
card_id: TC-265
title: 拆解 cli.c 的巨型 cli_main
level: L1
status: Confirmed
owner: funnyddq
created: 2026-12-02
confirmed: 2026-12-02
related_adr: []
related_task: [P22 可维护性]
related_inv: [INV-01, INV-07, INV-08]
---

# TC-265 拆解 `cli.c` 的巨型 `cli_main`

## 目标

`src/cli.c` 的 `cli_main` 是 534–1594 行、约 1061 行的单函数，约 60 个
局部变量同时承载选项累积、配置合并、前端分派与输出派生。把它拆成
「参数解析 / 配置合并 / 运行分派」三个职责单元，行为、诊断、退出码与
stdout/stderr 分流逐字节不变。

## 依据

- 规范：`docs/05-high-level-design.md` §1（`cli` 职责）。
- 不变量：INV-01、INV-07（CLI 选项名/分流/退出码是公开契约）、INV-08。
- 级别：L1（内部组织调整，不改 CLI 契约）。

## 设计方案

### 1. 改动点与文件

- `src/cli_internal.h`（新增）：`CliArgs`（命令行累积值）、`CliEnv`
  （诊断上下文）与三个阶段的函数原型。
- `src/cli_args.c`（新增）：`cli_parse_args`——遍历 `OptParser`、填充
  `CliArgs`，保留现有 `-h/--help`、`-V/--version`、`-o -`、互斥校验与
  用法错误路径。
- `src/cli_config.c`（新增）：`cli_resolve_config`——命令行 > 配置文件
  > 内置默认的合并、`--show-config`、语法/兼容/ROM/配色等字段落地。
- `src/cli_run.c`（新增）：`cli_run`——前端选择、输出名派生、
  `tatum_run_file/stream` 分派与最终 `rc`。
- `src/cli.c`：只保留 `cli_main` 的编排：控制台编码、解析、合并、运行、
  资源释放。
- `src/CMakeLists.txt`、`docs/05-high-level-design.md` §1、
  `docs/development-status.md`、`docs/development-log.md`、`.ai/sessions/`。

### 2. 取向

- 把现有 `cli_main` 的语句块**按阶段原样搬入**新函数；局部变量收进
  `CliArgs`，字段名沿用现名，减少语义漂移。
- 不改选项表、默认值、诊断文案、`done:` 清理顺序与 `rc` 取值。
- 依赖方向：`cli.c` → args/config/run；后三者只依赖 `cli_internal.h`
  与既有 `opts/config/tatum` 接口，不互相调用。

### 3. 兼容性与影响面

- 公共入口仍是 `cli.h` 的 `cli_main`；`tatum`/`tatum-dbg` 的可见行为
  不变。
- 高风险点：参数顺序、重复选项、互斥组合、`--show-config` 提前退出、
  派生输出名、stdout/stderr 分流。以现有 CLI Golden 为判据。

### 4. 被否决的方案

- **只加注释/空行切块**：不算拆分，否决。
- **把 `CliArgs` 做成公共头**：会扩大公开契约，否决。
- **重写参数解析器**：INV-07 风险过高，否决。

### 5. 验证方式

- 基线：拆分前 Debug/Release 全量 CTest 全绿（286/286）。
- 拆分后：全部 `golden_cli_*`、`--show-config`、`unit_python` 与全量
  CTest 全绿；`--help`/`--version`/错误路径的 stdout、stderr、rc 逐字节
  一致；文档与生成物检查同上。

## 允许改动的文件（白名单）

- `src/cli.c`
- `src/cli_internal.h`
- `src/cli_args.c`
- `src/cli_config.c`
- `src/cli_run.c`
- `src/CMakeLists.txt`
- `docs/05-high-level-design.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/sessions/` 本轮交接记录
- `.ai/task-cards/TC-265-cli-decompose.md`

## 明确禁止

- 不得改 `src/cli.h`、`src/opts.c`、`src/config.c`、选项表、诊断文案、
  Golden、`tests/test-cases.cmake`。
- 不得借拆分之机调整默认值或互斥规则。

## 验收

- [x] 拆分后 Debug/Release 全量 CTest 全绿且用例数不变
- [x] 全部 CLI Golden、`--show-config`、错误路径逐字节一致
- [x] 相关检查脚本通过，无新增编译警告
- [x] 受控文档已升版，提交信息含 `TC-265`

## 实际改动 / 偏离项（完成后填写）

- 实际拆分：`src/cli_args.c`（选项表/用法/解析/首次校验）、
  `src/cli_config.c`（主题/配色、配置加载与合并、`--show-config`）、
  `src/cli_run.c`（反汇编执行、前端归一化、输出名派生、前端校验与
  运行分派），外加 `src/cli_internal.h`；`src/cli.c` 只留编排；
  `src/CMakeLists.txt` 的 `tatum` 目标增 3 个编译单元。
- 偏离：共享的 `parse_suppress_value` 放在 `cli_args.c`，由
  `cli_config.c` 单向调用（无环）。
- 控制流：阶段函数返回 `-1` 继续、`>= 0` 退出；原 `goto done` 的
  `rc = 0/2` 改为直接 `return`，释放集合仍为 `derived_output`/
  `incdirs`/`defines`。
- 验证：Debug/Release 全量 CTest 各 286/286；CLI 黑盒（`unit_python`
  652 条、`unit_dbg` 70 条）与全部 golden 全绿；`check_insn_tables.py`、
  `gen_test_docs.py --check`、`gen_diag_codes.py --check`（902/902）、
  `check_docs.py`、`doc_version.py --check` 均通过，无新增警告。
