---
card_id: TC-177
title: 重排文档地图 1.3–1.8
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-177 重排文档地图 1.3–1.8

## 目标

把 `docs/00-index.md` 的 §1.3「决策、计划与流程」与 §1.4「协作运行时与
工具」拆成六节，按「决策 / 计划与流程 / 对比取证 / 测试 / 工具 / 运行时」
分开登记；用目录级映射覆盖真实的 `tests/` 与 `tools/` 结构，不再逐份罗列
长报告清单。

## 依据

- 用户指令（2026-11-30）：按已确认的 Phase 1 方案重写 §1.3–§1.8。
- 规范条款：`AGENTS.md` §6（单一事实源）、`docs/00-index.md` §5
  （文档地图只在本文件维护）。
- 现状问题：§1.3 混入对比报告与参考手册；§1.4 混入运行时、门禁、生成物
  与数据源，且未覆盖 `tests/`、`tools/` 的真实目录。

## 变更级别与理由

L1。只重排文档地图，不改 00–09 编号、文档 URL、链接目标、语言行为、
API/CLI、生成物契约或验证矩阵；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `docs/00-index.md`：§1.3–§1.4 拆为 §1.3–§1.8，并新增 §1.9
     文件归属速查；§1.2 移出两份测试生成物；开头补一句各节分工；
     版本 0.34→0.35。
   - `docs/development-status.md`：新增最近完成 #147。
   - `docs/development-log.md`：追加编年条目。
   - 任务卡与本交接记录。
2. **取向**：以目录为粒度；长清单（ADR、对比报告）只保留索引行；测试与
   工具按 `tests/`、`tools/` 的真实子目录登记；每行标明 CTest/手动/
   生成物，避免再次混淆。
3. **兼容性与影响面**：保留所有 `docs/*.md` 的文件名登记（`check_docs`
   的索引覆盖要求）；保留现有链接目标；不改 `tests/`、`tools/` 的实际
   文件与脚本。
4. **被否决的方案与理由**：
   - 只把 §1.3 的报告行移到 §1.4：仍无法区分门禁、手动对拍与一次性
     取证；
   - 逐份罗列 `tests/` 与 `tools/` 的所有文件：索引会膨胀且很快过期，
     改为目录 + README/入口。
5. **验证方式**：`tests/check_docs.py`（索引覆盖与链接）、
   `gen_test_docs.py --check`、`doc_version.py --check`；文档中心构建与
   站点链接检查。纯文档，不跑 CTest。

## 允许改动的文件（白名单）

- `docs/00-index.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-177-reorganize-doc-map.md`
- `.ai/sessions/SESSION-20261130-17.md`

## 明确禁止

- 不得移动、改名或删除 `tests/`、`tools/` 下的任何文件。
- 不得改 00–09 编号、基线文档内容、语言行为、API/CLI、生成物与验证矩阵。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。
- 红阶段命令与预期失败：不适用；用 `check_docs.py` 的索引覆盖与链接
  检查作为回归。
- 失败路径：`docs/*.md` 未登记、相对链接失效、版本未升版。

## 验收

- [x] `docs/00-index.md` §1.3–§1.8 按六类重排，§1.9 归属速查可读
- [x] `docs/*.md` 全部仍被索引登记
- [x] `python tests/check_docs.py` 全绿
- [x] `python tests/gen_test_docs.py --check` 全绿
- [x] `python tests/doc_version.py --check` 全绿
- [x] 文档中心构建与站点链接检查通过
- [x] 不跑 CTest（纯文档）

## 需要同步的文档

- [x] `docs/00-index.md`
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `.ai/sessions/SESSION-20261130-17.md`

## 实际改动 / 偏离项（完成后填写）

按方案完成 §1.3–§1.9 重排，无偏离。验证：`check_docs.py` OK（189 docs /
128 ADRs / 29 indexed / 301 links / 3742 id refs）；`gen_test_docs.py
--check` OK（285 用例）；`doc_version.py --check` OK（3 份文档升版）；
`npm run docs:build` rc=0（190 篇）；`check_doc_links.py --site` OK
（293 条链接）。未移动 `tests/`、`tools/` 文件；未提交、未推送。
细节见 `.ai/sessions/SESSION-20261130-17.md`。
