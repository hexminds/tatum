---
card_id: TC-179
title: tests 目录地图与孤立文件核实
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-179 tests 目录地图与孤立文件核实

## 目标

补齐 `tests/AGENTS.md` 的目录地图与新增测试归属规则，让测试人员不必先
通读 `testing.md` 才能找入口；核实 `tests/Logo` 与根目录 `Logo` 的用途，
修正 `development-status.md` 中过期的「孤立文件」记录。

## 依据

- 用户指令（2026-11-30）：执行 Phase 3。
- 权威出处：`docs/testing.md` §2（目录组织）、§7（新增测试要求）。
- 核实结果：
  - `tests/Logo` 被 `tests/unit_tests.py` 读取，用于终端启动字标，
    **不是孤立文件**；
  - 根目录 `Logo` 是 2026-11-18 入库的 HEXMINDS TATUM 文本字标
    （`3240c8e`），与 `tests/Logo` 内容不同，**不是重复文件**；
  - 根目录 `nul` 当前不存在。

## 变更级别与理由

L1。只补测试目录说明与修正状态记录，不改测试逻辑、CTest 注册、语言行为、
API/CLI 或生成物；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `tests/AGENTS.md`：补目录地图、入口命令、新增测试落点与两条
     「不要删」说明；权威策略仍指向 `docs/testing.md`。
   - `docs/development-status.md`：把「根目录 `Logo` / `nul` 残留」行改为
     核实结论；新增最近完成 #149；版本 2.75→2.76。
   - `docs/development-log.md`：追加编年条目；版本 0.257→0.258。
   - 任务卡与本交接记录。
2. **取向**：`tests/AGENTS.md` 只做「地图 + 落点 + 入口」，不复制
   `testing.md` 的验证矩阵与判据；每类测试一行，指向对应目录与 CTest 名。
3. **兼容性与影响面**：不改任何测试文件、CMake 注册、语料或生成物；
   根目录 `Logo` 与 `tests/Logo` 均保留。
4. **被否决的方案与理由**：
   - 删除根目录 `Logo`：它是已入库的品牌字标，不是残留；
   - 删除 `tests/Logo`：`unit_tests.py` 依赖它；
   - 把 `testing.md` 全文复制进 `tests/AGENTS.md`：造成两份事实源。
5. **验证方式**：`tests/check_docs.py`、`gen_test_docs.py --check`、
   `doc_version.py --check`；不跑 CTest（不改测试代码）。

## 允许改动的文件（白名单）

- `tests/AGENTS.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-179-tests-map-and-orphans.md`
- `.ai/sessions/SESSION-20261130-19.md`

## 明确禁止

- 不得删除或移动 `tests/Logo`、根目录 `Logo`、`tests/corpus/`。
- 不得改测试代码、CTest 注册、生成物与验证矩阵。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。
- 红阶段命令与预期失败：不适用。
- 失败路径：目录地图与 `testing.md` 冲突、状态版本未升。

## 验收

- [x] `tests/AGENTS.md` 含目录地图、入口命令、新增测试落点
- [x] 两个 `Logo` 的用途已写清且均保留
- [x] `development-status.md` 的过期记录已修正
- [x] 文档门禁全绿
- [x] 不跑 CTest（纯文档）

## 需要同步的文档

- [x] `tests/AGENTS.md`
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

`tests/AGENTS.md` 已补目录地图、入口、落点与约定；`development-status`
已修正 `Logo`/`nul` 记录并新增 #149；`development-log` 已追加条目。
核实结论：`tests/Logo` 被 `unit_tests.py` 使用，根目录 `Logo` 是入库
品牌字标，两者均保留；`nul` 不存在。无偏离。验证：`check_docs.py` OK
（189 docs / 128 ADRs / 29 indexed）；`gen_test_docs --check` OK（285
用例）；`doc_version --check` OK（2 份升版）；站点构建 190 篇、站点
链接 293 条 OK。未提交、未推送。细节见
`.ai/sessions/SESSION-20261130-19.md`。
