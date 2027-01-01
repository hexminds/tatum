---
title: 设计、优化、评审、开发与测试一体化流程手册
doc_id: DEV-TEST-PLAYBOOK
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: process
source_of_truth: false
---

# 设计、优化、评审、开发与测试一体化流程手册

> 本手册固化 `tatum` 经过实测验证的 **实测分析 → 设计规划 → 评审门禁 → TDD 开发/优化 → 分层测试 → 收口提交** 端到端工作流。权威规则仍以 [`AGENTS.md`](../../AGENTS.md)、[`charter.md`](../charter.md)、[`tdd-policy.md`](./tdd-policy.md)、[`ai-workflow.md`](./ai-workflow.md)、[`definition-of-done.md`](./definition-of-done.md) 和 [`testing.md`](../testing.md) 为准。

## 1. 端到端流程总览

```mermaid
flowchart LR
    S1["1. 实测与设计<br/>基线 / 定级 / ADR / 五要素卡"] --> S2["2. 开工前评审<br/>ADR 批准 / 白名单确认"]
    S2 --> S3["3. 开发与 TDD<br/>红→绿 / --only / --fast"]
    S3 --> S4["4. 分层验证<br/>python tools/verify.py"]
    S4 --> S5["5. 代码审查<br/>不变量 / 格式 / Diff"]
    S5 --> S6["6. 交接与门禁<br/>Status/Log/Sessions/INDEX + --gates-only"]
    S6 --> S7["7. 授权提交<br/>pre-commit & commit-msg"]
    S7 --> S8["8. 授权推送<br/>tatum -> matum -> atalanta"]
```

核心原则：
- **先实测、后提方案**：不凭记忆或照搬其它仓库经验猜测瓶颈，先在当前 `HEAD` 采集真实耗时与根因，按 ROI 排序。
- **先契约、后编码**：L2/L3 变更必须先有 `Accepted` ADR，黄区及以上任务卡必须写齐五要素设计方案（`AGENTS.md` §2.1）后再写实现代码。
- **分层测试、不重复全量**：迭代期用 `-R` 或 `--fast`，收口阶段统一跑一次全量 Debug + Release CTest。
- **零配置跨平台入口**：统一使用 `python tools/build.py`（仅依赖 Python 3 标准库，`INV-05`/`INV-08`），自动清理代理与 `PYTHONPATH`，Windows 下通过 `vswhere` 定位 Ninja/CMake/CTest 并用 `Launch-VsDevShell.ps1` 加载 MSVC 环境。
- **同口径举证**：优化收益必须附同一平台、同一构建树下的优化前后实测命令与数据。

## 2. 阶段一：实测与分析（摸底先行）

1. **检查仓库状态与外部参考**：先读 `.ai/STATUS.md`（自动状态看板，≤ 6 KB）与最新 `.ai/sessions/`（`docs/development-status.md` 为里程碑快照，按需查）；其它仓库（如 `matum`）一律只读。
2. **采集基线数据**：
   - 全量 CTest 墙钟耗时与最慢前 N 项（`python tools/build.py --no-build -c release --test`）。
   - 7 项 `pre-commit` / 文档门禁逐项耗时（`check_docs.py`、`mirror_parity`、`gen_test_docs.py --check`、`doc_version.py --check`、`gen_ai_index.py --check`、`check_context_budget.py`、`--boot`）。
   - 环境摩擦点（冷终端缺工具、产物 `mtime` 过期等）。
3. **区分「适用」与「不照搬」**：明确列出哪些经验适用于 `tatum`，哪些属于对方仓库特有约束（如 PS 5.1 补丁、双前端 `SkipCompiler` 标记）。

## 3. 阶段二：设计与规划

1. **变更定级**（`L0`–`L3`，`change-control.md` §1）；判断不清按高一级处理。
2. **L2/L3 先起草 ADR**（`Proposed` 状态，仅人工可批准为 `Accepted`）。
3. **编写任务卡与五要素设计方案**（`AGENTS.md` §2.1）：
   1. 改动点与文件（一句话一个文件）。
   2. 取向（分层、接口、数据流、复用模块）。
   3. 兼容性与影响面（产物字节、公共 API、CLI 契约、Golden）。
   4. 至少一条被否决的方案与理由。
   5. 验证方式（用例名 + 期望值来源）。

## 4. 阶段三：评审门禁

### 4.1 开工前评审（人工门禁）
- 黄区及以上：等任务卡 `status: Confirmed` 后再改实现代码。
- 红区 / L2–L3：等 ADR `Accepted` 且范围确认后开工。

### 4.2 代码与提交前审查清单（Code Review Checklist）
| # | 核查项 | 判定依据 |
| --- | --- | --- |
| 1 | 白名单与最小改动 | `git diff --name-only` 无越界改动与无关重构 |
| 2 | 数据表与生成物 | 禁止手改生成物（`INV-02`）；指令行为留在 `.dat` 表中（`INV-03`、`INV-04`） |
| 3 | 确定性与诊断 | 跨平台同源码逐字节一致（`INV-08`）；每条诊断带文件/行/列（`INV-06`） |
| 4 | 未削弱契约 | 未删用例、未放宽断言、未跳过失败、未改 `EXPECT` 标签 |
| 5 | 并发安全 | 并发测试使用唯一隔离目录（`f"{idx:04d}-{name}"`），保持输出顺序并在 `finally` 清理临时目录 |
| 6 | 跨平台与零依赖 | 仅 Python 3 标准库；Windows 不依赖 Git Bash（`INV-05`、`INV-08`） |
| 7 | 文档、格式与提交门禁 | `python tools/verify.py --docs-only`、`tools/format.py --check --staged` 与 `.githooks/commit-msg` 全部退出码 `0` |

## 5. 阶段四：开发与优化（TDD + 小步推进）

- **正确性 / 修 bug 任务**：严格走 TDD 红 → 绿 → 重构（`tdd-policy.md`），先记录真实红阶段失败输出再修复。
- **性能 / 工具链优化**：
  - 优先处理实测占比最大的瓶颈（循环子进程、串行差分矩阵、重复全量构建）。
  - 并发化后必查竞态（如重名用例共享同一临时目录）。
  - 保持 stdout 格式、退出码与既有 CLI 选项完全兼容。

## 6. 阶段五：分层验证矩阵

| 档位 | 命令 | 覆盖范围 | 何时使用 |
| --- | --- | --- | --- |
| **T0 纯文档** | `python tools/verify.py --docs-only` | 8 项文档/镜像/用例文档/版本/索引/上下文预算/架构门禁（无 CMake） | 仅改文档、流程或交接记录时 |
| **T0+ 门禁复验** | `python tools/verify.py --gates-only` | 同 T0 的 8 项秒级门禁，不触发 CMake/CTest | T3 通过后，Handoff 补完文档与交接记录时的最终复验 |
| **T1 定向** | `python tools/verify.py --only <regex>` | 构建并只跑匹配 CTest（单目标构建可用 `build.py -t <target> -R <regex>`） | TDD 红/绿迭代 |
| **T2 快测** | `python tools/verify.py --fast` | 构建 + 跳过 5 个最重套件（`nasm_syntax_matrix`、`web_demo_smoke`、`lexer_dfa_diff`、`nasm_macro_matrix`、`insn_tables_gen`） | 跨模块改动中途自测 |
| **T3 收口** | `python tools/verify.py` | 8 项文档门禁 + Debug 与 Release 全量构建 + 全部 CTest（通过后写 `.verify_stamp.json`，代码未变自动 `[SKIP]`；加 `--force` 强制重跑） | 代码/数据表任务冻结时（单卡一次） |
| **仅复跑** | `python tools/verify.py --no-build --only <regex>` | 跳过配置与构建，直跑 CTest | 排查单个失败用例 |

> `-j <n>` 控制构建并行度（默认 6），`--test-jobs <n>` 控制 CTest 并行度（默认 16，或 `CTEST_PARALLEL_LEVEL`）。
> `SKIP 77` 既非通过也非失败，涉及平台/依赖跳过时须显式说明。

## 7. 阶段六：两段式收口与提交

1. **第一段（代码冻结与唯一一次 T3）**：代码/测试/数据表冻结后，跑 **1 次** `python tools/verify.py`（跑完 8 项文档门禁 + Debug & Release CTest 并写入 `.verify_stamp.json`），记录实测数字。
2. **第二段（Handoff 同步与秒级门禁复验，严禁重跑全量）**：
   - 用 `python tools/doc_version.py --bump <file>` 为受控文档升版一次（提交前不得二次升版）。
   - 更新任务卡与 `.ai/sessions/SESSION-YYYYMMDD-XX.md`（日常 L0/L1/L2 任务**不再手工改写** `docs/development-status.md` 或 `tracking/development-log.md`，仅大阶段里程碑切换时更新）。
   - 运行 `python tools/gen_ai_index.py` 重生成 `.ai/` 索引与 `.ai/STATUS.md`。
   - 确认 `python tools/verify.py --gates-only` 退出码 `0`（代码未变时重跑 `python tools/verify.py` 也会在过完 8 项门禁后打印 `[SKIP]` 复用结果；可选提示音：`python tools/notify.py --type done`）。
3. 仅在获明确授权后提交（`AGENTS.md` §9）；提交信息用英文 `<type>(<scope>): <anchor> <summary>`（由 `.githooks/commit-msg` 自动校验），PowerShell 下使用单引号 here-string `@'...'@` 保留反引号；严禁 `--no-verify`。
4. **推送远程（红区）**：须获 owner 明确许可；涉及三仓联动改动时按 **`tatum → matum → atalanta`** 自底向上顺序推送，并重编 `build/release` + `build/debug` 保持下游 `doctor.py` 探针全绿。

## 8. 实战参考：TC-428 优化实测（2026-12-26，Windows Release）

| 项目 | 实测根因 | 优化前 | 优化后 | 提速 |
| --- | --- | --- | --- | --- |
| `tools/doc_version.py --check` | 循环调用 355 次 `git show HEAD:<rel>` | 12.51 s | 0.12 s（4 份改动时 0.30 s） | 104× |
| `nasm_syntax_matrix.py`（2278 条） | 串行起子进程 + 未清理临时目录 + 重名冲突（`avx10-mask`） | 56.37 s | 8.13 s | 6.9× |
| `nasm_macro_matrix.py`（186 条） | 串行起子进程 + 重名风险（`stdmac-file`、`stdmac-output-format`） | 11.11 s | 0.72 s | 15.4× |
| `python tools/build.py --docs-only` | 主要耗时来自 `doc_version.py` | 14.73 s | 1.97 s | 7.5× |
| `python tools/build.py --no-build -c release --fast` | 新增 T2 快测档（跳过 5 个最重套件） | — | 13.68 s（324 条通过） | — |
| 全量 Release CTest（329 条） | 尾延迟由 `nasm_syntax_matrix` 独占（99.96%） | 56.39 s | 19.00 s（329/329） | 3.0× |
