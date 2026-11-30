---
card_id: TC-180
title: 新人入门手册与 30 天 tutorial
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-180 新人入门手册与 30 天 tutorial

## 目标

以新人视角建立一套可执行的入门材料：环境与首次构建、协作流程与外部
贡献边界、代码地图、30 天 tutorial。每一步给命令、预期输出与交付物，
让有经验的开发人员在 1 天内跑通，在 30 天内能独立完成 L1 任务并参与
L2 评审。

## 依据

- 用户指令（2026-11-30）：以新人视角检查项目，提供详细入门细则、
  外部社区开发者规则、逐步示例与 30 天 tutorial；必要时建文件夹归纳。
- 权威出处：`README.md`、`docs/09-operations.md`、`docs/testing.md`、
  `docs/process/*`、`docs/roles.md`、`LICENSE`、`.github/workflows/*`。
- 现状：`guide-onboarding.md` 只有 1 页速览，缺环境排错、代码地图、
  外部贡献法律边界与逐日计划。

## 变更级别与理由

L1。新增指南与站点入口，不改语言行为、公共 API/CLI、诊断、生成物契约
或验证矩阵；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - 新增 `docs/onboarding/README.md`：入门索引、法律边界、路线图；
   - 新增 `docs/onboarding/01-environment.md`：环境、构建、首次运行、
     首次测试、排错；
   - 新增 `docs/onboarding/02-workflow.md`：角色、L0–L3 示例、任务卡、
     DoR/DoD、TDD、验证矩阵、提交/评审、外部贡献；
   - 新增 `docs/onboarding/03-codebase-tour.md`：目录地图、流水线、
     按改动类型找入口、`mov eax, 60` 追踪示例；
   - 新增 `docs/onboarding/04-tutorial-30-days.md`：30 天逐日计划与
     验收物；
   - 新增根目录 `CONTRIBUTING.md`：外部贡献者最短路径与许可提示；
   - `docs/guide-onboarding.md` 改为入门索引（详细内容移入
     `onboarding/`）；
   - `docs/00-index.md` §1.2 登记 5 份新文档；
   - `README.md` 的「参与开发」增加 `CONTRIBUTING.md` 与
     `docs/onboarding/` 入口；
   - `website/.vitepress/config.mts`：导航指向 `/onboarding/`，侧栏新增
     「入门」组，补 `onboarding/README.md` 重写。
2. **取向**：入门文档只给路径、命令、示例与交付物；策略/矩阵仍指向
   `testing.md`、`process/*`、`09-operations.md`。外部开发者先讲许可
   边界，再讲操作，避免暗示可直接贡献。
3. **兼容性与影响面**：不改现有文档 URL（`guide-onboarding` 保留）；
   新增子目录页面；站点侧栏与导航调整；不改代码、测试与生成物。
4. **被否决的方案与理由**：
   - 把全部内容塞进 `guide-onboarding.md`：单页过长，环境/流程/代码
     地图/30 天计划职责不同；
   - 只写 30 天计划不写环境与流程：新人仍无法独立跑通；
   - 把外部贡献写成标准 PR 流程：当前许可为专有软件且无公开 CLA/PR
     流程，会误导。
5. **验证方式**：`check_docs.py`、`gen_test_docs.py --check`、
   `doc_version.py --check`、`check_doc_links.py`、站点构建与站点链接
   检查；不跑 CTest（纯文档）。

## 允许改动的文件（白名单）

- `docs/onboarding/README.md`
- `docs/onboarding/01-environment.md`
- `docs/onboarding/02-workflow.md`
- `docs/onboarding/03-codebase-tour.md`
- `docs/onboarding/04-tutorial-30-days.md`
- `docs/guide-onboarding.md`
- `docs/00-index.md`
- `README.md`
- `CONTRIBUTING.md`
- `website/.vitepress/config.mts`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-180-onboarding-handbook.md`
- `.ai/sessions/SESSION-20261130-20.md`

## 明确禁止

- 不得改代码、测试、CMake、生成物或验证矩阵。
- 不得删除 `guide-onboarding.md` 或改变其 URL。
- 不得把专有许可写成开源许可，不得虚构 CLA、行为准则或公开 PR 流程。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。
- 红阶段命令与预期失败：不适用。
- 失败路径：新文档未登记、站内链接失效、侧栏链接 404、版本未升。

## 验收

- [x] 5 份入门文档与 `CONTRIBUTING.md` 可独立阅读
- [x] 每个关键步骤有命令、预期结果与交付物
- [x] 30 天计划逐日可执行，含每周验收
- [x] 外部贡献的许可边界写清，不误导
- [x] 00-index、README、站点导航与侧栏已接入
- [x] 文档门禁、站点构建与链接检查全绿

## 需要同步的文档

- [x] `docs/00-index.md`
- [x] `docs/guide-onboarding.md`
- [x] `README.md`、`CONTRIBUTING.md`
- [x] `website/.vitepress/config.mts`
- [x] `development-status.md`、`development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

已按方案新增 `docs/onboarding/` 五篇与 `CONTRIBUTING.md`，`guide-onboarding`
改为入口页，00-index/README/站点导航与侧栏接入。外部贡献按许可写为
「未授权只读 / 获授权后执行」两条路径，未虚构 CLA/PR 流程。无偏离。
验证：`check_docs.py` OK（194 docs / 128 ADRs / 29 indexed）；
`gen_test_docs --check` OK（285 用例）；`doc_version --check` OK（4 份
升版）；`check_doc_links --docs` OK（363 条）；站点构建 195 篇；站点
链接 332 条 OK。未跑 CTest（纯文档）。未提交、未推送。细节见
`.ai/sessions/SESSION-20261130-20.md`。
