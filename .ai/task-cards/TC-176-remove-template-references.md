---
card_id: TC-176
title: 移除现行文档中的外部模板对照
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-176 移除现行文档中的外部模板对照

## 目标

让读者不再需要了解项目建立时套用的外部模板：现行文档中的「与 lucia
对照」「lucia 无对应物」「对齐 lucia」等表述全部改为按本项目自身需要
描述。完成后，对现行文档执行 `rg -i lucia` 应为 0 命中。

## 依据

- 用户指令（2026-11-30）：清理 `00-index.md` 及其它现行文档中的
  lucia 内容，只按本项目需要组织文档。
- 规范条款：`AGENTS.md` §6（单一事实源）、§7（术语红线）；
  `docs/00-index.md` §1（文档地图）。
- 范围决定：用户选择「只清理现行文档」，历史记录与 Accepted ADR
  保留原样。

## 变更级别与理由

L1。只改现行文档的说明文字与文档框架表述，不改 00–09 的结构、文档
编号、链接目标、语言行为、API/CLI 或生成物；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `docs/00-index.md`：文档框架说明、06 拆分理由、§1.2 标题、
     2026-11-18 改名说明去掉外部模板对照。
   - `docs/03-requirements.md`：需求编号说明去掉对照。
   - `docs/07-traceability.md`：追踪矩阵说明去掉对照。
   - `docs/plan/roadmap.md`：计划唯一出处说明去掉对照。
   - `docs/plan/risks.md`：风险登记说明去掉对照。
   - `docs/process/document-versioning.md`：版本规则理由改为本项目
     自身的机器可判定理由。
   - `docs/development-status.md`：清理历史条目中的对照表述。
   - `docs/development-log.md`：追加本轮编年条目。
2. **取向**：保留 00–09 编号与现有目录结构；只把「相对模板的差异」
   改写成「本项目的事实与理由」。不新增文档，不调整章节顺序。
3. **兼容性与影响面**：不改文档 URL、锚点、ID 引用与链接；不改
   语言行为、CLI、生成物与验证矩阵；不影响 Golden 与 CTest。
4. **被否决的方案与理由**：
   - 连历史记录与 Accepted ADR 一起改写：破坏 append-only 审计痕迹，
     用户已选择不改；
   - 保持现状，只删掉 00-index 的一行：其它现行文档仍要求读者理解
     外部模板，问题没有解决。
5. **验证方式**：`rg -i lucia` 只允许命中历史记录与 ADR-0007/0008；
   `tests/check_docs.py`、`tests/gen_test_docs.py --check`、
   `tests/doc_version.py --check`；文档中心构建与站点链接检查。

## 允许改动的文件（白名单）

- `docs/00-index.md`
- `docs/03-requirements.md`
- `docs/07-traceability.md`
- `docs/plan/roadmap.md`
- `docs/plan/risks.md`
- `docs/process/document-versioning.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-176-remove-template-references.md`
- `.ai/sessions/SESSION-20261130-16.md`

## 明确禁止

- 不得改写 `docs/development-log.md` 的旧条目、`.ai/sessions/` 旧交接、
  旧任务卡、`.ai/bug-log.md` 与 ADR-0007/0008 中的历史表述。
- 不得改 `AGENTS.md`、`01-charter.md`、`03-requirements.md` 的 FR/NFR
  编号与状态、语言行为、API/CLI、生成物与验证矩阵。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。
- 红阶段命令与预期失败：不适用；用 `rg -i lucia` 作为清理是否闭合的
  检查。
- 失败路径：现行文档仍有命中、链接失效、版本未升版、索引未同步。

## 验收

- [x] 现行文档检索零命中；历史记录与 Accepted ADR 保留
- [x] `python tests/check_docs.py` 全绿
- [x] `python tests/gen_test_docs.py --check` 全绿
- [x] `python tests/doc_version.py --check` 全绿
- [x] 文档中心构建与站点链接检查通过
- [x] 不跑 CTest（纯文档）

## 需要同步的文档

- [x] `docs/00-index.md`
- [x] `docs/03-requirements.md`
- [x] `docs/07-traceability.md`
- [x] `docs/plan/roadmap.md`
- [x] `docs/plan/risks.md`
- [x] `docs/process/document-versioning.md`
- [x] `docs/development-status.md`
- [x] `docs/development-log.md`
- [x] `.ai/sessions/SESSION-20261130-16.md`

## 实际改动 / 偏离项（完成后填写）

按方案清理 7 份现行文档，无偏离。验证：现行文档检索零命中；
`check_docs.py` OK（189 docs / 128 ADRs / 3746 id refs）；
`gen_test_docs.py --check` OK（285 用例）；
`doc_version.py --check` OK（8 份文档升版）；
`npm run docs:build` rc=0（190 篇）；
`check_doc_links.py --site` OK（305 条链接）。
历史记录与 Accepted ADR 按用户选择保留原样；未提交、未推送。
细节见 `.ai/sessions/SESSION-20261130-16.md`。
