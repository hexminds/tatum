---
title: 预处理器与汇编器共用一个可执行程序、两个前端
adr_id: ADR-0006
version: 0.5
status: Superseded
owner: funnyddq
last_reviewed: 2026-12-23
source_of_truth: true
---

# ADR-0006 预处理器与汇编器共用一个可执行程序、两个前端

- **状态**：**Superseded**（2026-12-23，由 ADR-0260 取代：`--frontend`/`-a`/`--assemble` 被移除，`--syntax` 成为唯一选择器，将各方言绑定到各自的宏/展开流水线）
- **日期**：2026-11-15（回溯记录）
- **取代者**：ADR-0260
- **影响范围**：`src/main.c`、`src/opts.c`、`include/tatum/tatum.h`、CLI 契约
- **相关**：`docs/high-level-design.md` §1、`docs/syntax-v0.1.md` §1

## 1. 背景与问题

项目前身是一个宏预处理器（读汇编源、展开宏、输出文本给下游汇编器）。之后在同一仓库里长出了新语言前端（自带词法、语法、IR、执行与编码，直接产出二进制或 ELF64）。两者共享同一个诊断设施、参数解析与输出文件管理。

问题是：继续共用一个可执行程序，还是拆成两个程序。

## 2. 决策

**一个可执行程序、两个前端**，由 `--frontend <preproc|lang>` 选择；默认 `preproc` 保持既有行为不变。库层面通过 `TatumOptions.frontend`（`TATUM_FRONTEND_PREPROC` / `TATUM_FRONTEND_LANG`）表达同一选择。

两个前端共享 `opts`（GNU 风格参数解析）、`diag`（诊断上下文与格式）、`outfile`（输出文件与安全写入）、`strutil`；词法与语法模块彼此独立（`lexer` vs `lang_lexer`，`preproc` vs `lang_parser`）。

## 3. 备选方案与否决理由

| 方案 | 否决理由 |
| --- | --- |
| 拆成两个可执行文件 | 诊断格式、参数解析、输出安全逻辑要重复实现或抽成库；使用与文档成本翻倍，且两者共享的语义（注释、换行、诊断位置）容易分叉 |
| 只保留新前端，废弃预处理模式 | 既有用户工作流与全部测试基线依赖 `preproc` 行为；默认前端切换属于破坏性变更 |
| 用编译期开关分别构建两个变体 | 同一份源码产出两个二进制，测试与发布矩阵翻倍，收益不抵成本 |

## 4. 后果

**正面**

- 诊断、参数、输出安全逻辑只有一份实现，两个前端行为天然一致。
- 默认前端不变，既有脚本与测试不受影响。

**负面**

- CLI 选项表同时服务两个前端，共享选项与专用选项的归属需要文档明确（例如 `--emit-asm`、`--dump-tokens`、`-f elf64` 只对 `lang` 有效）。
- 两个前端共享 `diag`/`opts`，改共享层时回归面覆盖两者，测试必须同时跑 preproc 与 lang 两组用例。
- `main.c` 的分支会随前端增加而变复杂。

## 5. 复审触发条件

- 第三个前端出现，或某个前端需要独立的依赖/构建配置。
- 共享层改动反复只对其中一个前端生效（说明耦合点没找准）。
- 需要单独发布其中之一（例如把预处理器作为独立工具分发）。

## 6. 依据

- `docs/high-level-design.md` §1 模块划分（`TatumOptions.frontend` 与 `tatum_run_file` / `tatum_run_stream`）。
- `tatum --help` 的 `--frontend <preproc|lang>` 与 `-f, --format <bin|elf64>`。
- `docs/syntax-v0.1.md` §1 文档定位。
