---
card_id: TC-238
title: 会话启动上下文瘦身：status 压降、context-map、会话归档与体积门禁
level: L2
status: Confirmed
owner: funnyddq
created: 2026-12-02
related_adr: []
related_task: [维护性事项 / P0+P1 上下文优化]
related_inv: [INV-01, INV-02]
---

# TC-238 会话启动上下文瘦身：status 压降、context-map、会话归档与体积门禁

## 目标

新会话启动的必读上下文从约 88k tokens 降到约 6.1k（`python tools/check_context_budget.py --boot` 估算；口径为中文 0.65 token/字、其余 3.8 字符/token）：

- `docs/development-status.md` 从 230 KB / 632 行压到 ≤ 20 KB，只留阶段、现状要点、下一步、未完成（仅未收口项）、关键数字、命令与维护规则。
- 209 条「最近完成」与散落在「现状要点」下的 21 条历史条目整体迁入 `docs/development-log.md`（append-only），status 只留最近 5 条 + 链接。
- 新增 `docs/context-map.md`：大文档的章节 → 行号区间 → 体量索引，替代「整读一份 200 KB 设计文档」。
- `.ai/sessions/` 建 `INDEX.md` 并把 2026-11 的记录按月归档到 `archive/2026-11/`（移动，绝不删除）；`.ai/task-cards/` 建 `INDEX.md`（**本卡不改任何卡的状态**）。
- 新增 `tools/check_context_budget.py` 并接入 `.githooks/pre-commit`，防止体积回涨。

## 依据

- 用户 2026-12-02 确认：范围 = P0 + P1；sessions 只归档不删除；209 条迁入 development-log；任务卡只建 INDEX、暂不动状态。
- `AGENTS.md` §2（每次任务前必做）、§6（运行数字只在 status 维护）、§8（不手改生成物、不删文档）。
- `docs/process/ai-workflow.md` §2.1（新会话启动）、`docs/process/session-handoff.md` §6（保留策略）。
- `docs/00-index.md` §1.2（增补文档登记）与 §1.4（生成物清单）。

## 变更级别与理由

判为 **L2**：只改文档组织与只读导航，不改语言可见行为、公共 API/CLI 契约、生成物契约，不新增运行时依赖，不删除任何文档。

**边界说明**：若评审认为「新增导航文档 + 改阅读协议」属于 `AGENTS.md` §5 的 L3「文档框架本身」，则本卡须先补 `Accepted` 的 ADR 才能合并；`AGENTS.md` §8 禁止 AI 自行把 ADR 置为 Accepted。**用户 2026-12-02 定级为 L2，按 L2 执行，不补 ADR。**

## 设计方案

1. **改动点与文件**
   - `docs/development-status.md`：重写为 ≤ 20 KB 的热区快照；升版 2.139 → 2.140。
   - `docs/development-log.md`：末尾追加「状态文档瘦身（TC-238）」一节，逐字迁入原「最近完成（倒序）」与「现状要点」下的 21 条编号条目；升版 0.321 → 0.322。
   - `docs/context-map.md`：新增，登记大文档的章节行号区间与体量，附按需读取示例；版本 0.1。
   - `docs/00-index.md`：§1.2 登记 `context-map.md`，§2 阅读顺序改为「status（全文）→ 最新交接 → context-map 定位 → 相关章节」；升版一轮。
   - `docs/process/ai-workflow.md`：§2.1/§3 的阅读分级与加载矩阵改为引用 `context-map.md`，写明体积上限；升版一轮。
   - `docs/process/session-handoff.md`：§6 保留策略改为「按月归档到 `archive/<YYYY-MM>/`，不删除」，补归档后的定位方式；升版一轮。
   - `tests/check_docs.py`：SESSION 定义的扫描从 `glob` 改为 `rglob`，使归档后的交接记录仍能作为 ID 引用目标。
   - `tools/check_context_budget.py`：新增体积门禁；`.githooks/pre-commit` 增加一行调用。
   - `.ai/sessions/INDEX.md`、`.ai/sessions/archive/2026-11/`、`.ai/task-cards/INDEX.md`：索引与归档。
   - `.ai/sessions/README.md`：补归档路径与「不删除」规则。

2. **取向**
   - status 是**快照**：只保留当前仍有效的事实；已完成批次的过程叙述以 log 为唯一出处，status 只留最近 5 条并链接 log。
   - 关键数字**全量保留数值**（`AGENTS.md` §6 要求单一事实源在 status），只裁掉长串历史括注；口径细节回指 `testing.md` / `08-security-privacy.md`。
   - 未完成表只保留**未收口**项；已收口行删除（其历史在 log 对应批次）。
   - 导航用真实行号区间，由脚本按标题实测生成后写入，不手工估算。
   - 归档是移动，不产生删除；`INDEX.md` 提供全量一行索引，按卡号/日期可查。

3. **兼容性与影响面**
   - 不改任何源码、指令数据、生成物与 Golden；不需重跑构建与 ctest（纯文档 + 检查脚本）。
   - 会改变 `development-status.md` 的章节结构，引用它的文档（`ai-workflow.md`、`session-handoff.md`、`00-index.md`）同批同步，保持 INV-01。
   - `docs/context-map.md` 的行号区间随文档增长会过期；`check_context_budget.py` 只校验体量与存在性，不校验行号（行号过期时按标题 grep 兜底）。
   - 归档会改变 `.ai/sessions/` 的文件位置；`check_docs.py` 改为递归扫描以避免既有 SESSION 引用变成「未定义」。

4. **被否决的方案与理由**
   - **只做 P0（改阅读习惯，不动文件）**：立即见效但 status 会继续膨胀，几周后回涨；用户已选 P0+P1。
   - **把 status 再拆成 `status` + `status-detail`**：多一份受控文档与一次生成/同步成本，且「哪份才是当前状态」会出现两处解释；改为「status 精简 + log 承载历史」。
   - **`development-log.md` 分卷**：2026-11-28 已评估并否决（打断 63 处跨文档引用、破坏 append-only），本卡沿用该结论。
   - **删除 30 天前的 sessions**：用户明确要求不删除，改为按月归档。

5. **验证方式**
   - `python tests/check_docs.py`、`python tests/gen_test_docs.py --check`、`python tests/doc_version.py --check` 全绿。
   - `python tools/check_context_budget.py` 全绿；故意把 status 改到超限时脚本应报错（自检用例）。
   - 体积实测：`development-status.md` ≤ 20 KB；启动必读合计（status + 最新交接 + `AGENTS.md`）≤ 30 KB。
   - `git status` 确认归档为 rename/移动、无删除记录。

## 允许改动的文件（白名单）

- `docs/development-status.md`
- `docs/development-log.md`
- `docs/context-map.md`（新增）
- `docs/00-index.md`
- `docs/process/ai-workflow.md`
- `docs/process/session-handoff.md`
- `tests/check_docs.py`
- `tools/check_context_budget.py`（新增）
- `.githooks/pre-commit`
- `.ai/sessions/INDEX.md`（新增）、`.ai/sessions/README.md`、`.ai/sessions/archive/2026-11/*`（移动）
- `.ai/task-cards/INDEX.md`（新增）
- `.ai/task-cards/TC-238-*.md`（本卡）
- `.ai/sessions/SESSION-20261202-*.md`（本轮交接）

## 明确禁止

- 不得删除任何 `.ai/sessions/` 记录；归档只能是移动。
- 不得修改任何既有任务卡的 `status` 字段（用户要求「暂不动状态」）。
- 不得改动源码、`tools/insns.dat`、生成物、Golden 与 `tests/test-cases.cmake`。
- 不得为了让门禁通过而放宽 `check_docs.py` 的既有校验（只允许把 SESSION 扫描改为递归，不降低覆盖）。
- 其余禁止项见 `AGENTS.md` §8。

## 测试计划（先于实现填写）

- 新增：`tools/check_context_budget.py` 的 `--selftest`（临时目录构造超限文件，验证报错与通过两条路径）。
- 红阶段：先写 `check_context_budget.py` 并对当前 230 KB 的 status 运行，预期报「status 超限」。
- 绿阶段：瘦身后重跑，预期全绿；再跑三道既有文档门禁。

## 验收

- [x] 红阶段：`check_context_budget.py` 对 230 KB status 报超限
- [x] 绿阶段：瘦身后 `check_context_budget.py` 全绿
- [ ] 按 `AGENTS.md` §2.2「纯文档/注释」行执行（文档检查；不重跑构建与 ctest）
- [x] 受控文档均已升版（status / log / 00-index / ai-workflow / session-handoff）
- [ ] 提交信息含 `docs(context): TC-238 …`（本轮无提交授权，未提交）

## 实际改动 / 偏离项

- 偏离 1：status 上限由方案初稿的 12 KB 调整为 **20 KB**。原因：`关键数字` 是运行数字的单一事实源（`AGENTS.md` §6），压到 12 KB 只能把数字迁走，反而制造第二个事实源。
- 偏离 2：未改 `AGENTS.md` §2。status 瘦身后「读全文」已不再是成本问题，改红线文档收益为零、风险最高。
- 偏离 3：压缩前的 38 行「未完成事项」表与 `关键数字` 的长括注未逐字保留；已收口行的历史出处为 log 对应批次，未收口项全部保留在新表中。
- 边界项：本卡判 L2；若评审认为属 L3「文档框架本身」，须先补 `Accepted` 的 ADR 才能合并。
- 定级结论：用户 2026-12-02 明确「按 L2 走」，本卡按 L2 收口，不补 ADR。
