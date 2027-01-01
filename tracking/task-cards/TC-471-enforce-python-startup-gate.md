---
card_id: TC-471
title: Enforce python>=3.10 startup gate in all tools entry points (sync matum ab8387f)
level: L1
status: Done
owner: funnyddq
created: 2026-12-28
related_fr: []
related_adr: []
related_task: [matum TC-0195, matum ab8387f]
---

# TC-471 Enforce python>=3.10 startup gate in all tools entry points

## Goal
移植 matum `ab8387f` 的「启动硬门禁」：Python 版本要求不在运行时才炸，而是
`tools/*.py` 一经启动立即校验，不满 3.10 直接退出（启动即检、不满足即退），
消除「跑着跑着才发现 Python 版本不对」的假象（PEP 604 联合类型在 3.9+
仅在语法层解析、运行到用到时才抛 `TypeError`）。

## Background
- hooks（pre-commit/commit-msg）与 doctor.py 已在 TC-470 同步 `>= (3, 10)`
  门槛；但 `tools/env_config.py` 无模块级硬门禁，各工具入口导入 env_config
  覆盖率极低（22 个顶层入口仅 build.py/doctor.py 2 个）。
- `tools/doctor.py` 已用 `MIN_PYTHON = (3, 10)` 动态文案，无需改动。
- `docs/process/environment-reproducibility.md` 残留「< 3.9」门槛，需对齐。
- matum `ab8387f` 已在本仓完成同款收口（env_config 模块级 `PYTHON_MIN=(3,10)`
  + 全部入口 `import env_config  # noqa: F401`）。

## Changes
- `tools/env_config.py`：`REPO_ROOT` 之后新增模块级门禁——`PYTHON_MIN = (3, 10)`，
  `sys.version_info < PYTHON_MIN` 时 stderr 输出 `[FATAL]` 并 `sys.exit(1)`
  （文案引用 `docs/process/environment-reproducibility.md`）。
- 补齐全部顶层 `tools/*.py` 入口的 `import env_config  # noqa: F401`。
- `docs/process/environment-reproducibility.md`：`< 3.9` -> `< 3.10`，version +0.1。

## Verification
- Python 3.9 下运行任一入口：立即输出 `[FATAL]` 且退出码 1，无中途执行。
- Python 3.10+ 下 `python tools/doctor.py`、`python tools/verify.py --docs-only` 通过。
- pre-commit 全部门禁绿色（check_docs / doc_version / gen_ai_index /
  check_context_budget / format）。

## Status Migration
- 2026-12-28: Draft -> In Progress（matum 侧发起，经用户授权直接落地 tatum）。
- 2026-12-28: In Progress -> Done（3.10+ 门禁链全绿：verify --docs-only 8 项全通、pre-commit 全绿、3.9.8 下启动即退验证通过）。
