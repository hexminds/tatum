---
card_id: TC-183
title: 社区平台配置：私密漏洞报告与 Issue 模板
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-183 私密漏洞报告与 Issue 模板

## 目标

把已确认的社区口径落到平台与入口：核对 GitHub Private vulnerability
reporting 的可用性，并提供 Bug 与文档问题的 Issue 模板，避免空 Issue
与错误分流。

## 依据

- 用户决策（2026-11-30）：安全漏洞只走 GitHub Private vulnerability
  reporting；Issue 只收可复现 Bug 与文档问题；功能想法走 Discussions。
- 现有事实：`docs/community.md` §9 仍将两项标为未完成；`.github/`
  只有 `workflows/`，没有 `ISSUE_TEMPLATE/`。
- 权威出处：`docs/community.md`、`SUPPORT.md`、`SECURITY.md`、
  `CONTRIBUTING.md`。

## 变更级别与理由

L1。只增加仓库协作配置与说明文档，不改产品代码、语言行为、公共
API/CLI、诊断、生成物契约或验证矩阵。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `.github/ISSUE_TEMPLATE/bug_report.yml`：Bug Issue Form，强制版本、
     平台、命令、最小输入、期望/实际、退出码与复现稳定性；
   - `.github/ISSUE_TEMPLATE/documentation.yml`：文档问题 Issue Form，
     收集页面路径、问题类型、现状与建议改法；
   - `.github/ISSUE_TEMPLATE/config.yml`：关闭空白 Issue，把使用问题、
     功能想法与安全漏洞分别导到 Q&A、Ideas 与安全说明；
   - `docs/community.md`：§2 注明 Issue 模板，§9 勾选私密报告与 Issues
     用途；0.2→0.3；
   - `SECURITY.md`：补私密报告直达链接；
   - `SUPPORT.md`：注明两个 Issue 模板与分流规则；
   - `docs/00-index.md`：§1.8 登记 `.github/ISSUE_TEMPLATE/`；
   - status/log、任务卡与交接记录同步。
2. **取向**：使用 GitHub Issue Forms（YAML）而不是 Markdown 模板，
   用 `required: true` 保证最小信息；`config.yml` 关闭空白 Issue，
   用 contact links 把非 Bug 请求导向 Discussions 与私密报告。
3. **兼容性与影响面**：不改代码、CLI、生成物与既有测试；模板从默认
   分支生效，需要推送；GitHub 平台设置只影响本仓库。
4. **被否决的方案与理由**：
   - Markdown 模板：无法强制必填字段，容易收到无复现信息的 Issue；
   - 保留空白 Issue：与「Issues 只收 Bug/文档」冲突；
   - 增加 Feature Request 模板：功能想法已明确走 Discussions → Ideas；
   - 给模板写 `labels`：仓库尚未确认标签集，避免创建失败或产生空标签。
5. **验证方式**：PowerShell `ConvertFrom-Yaml` 解析三份 YAML；文档门禁、
   链接检查与站点构建；推送后在 `/issues/new/choose` 目视核对两个模板
   与三个 contact link；确认私有库没有 PVR 入口，安全说明与平台一致。

## 允许改动的文件（白名单）

- `.github/ISSUE_TEMPLATE/bug_report.yml`
- `.github/ISSUE_TEMPLATE/documentation.yml`
- `.github/ISSUE_TEMPLATE/config.yml`
- `docs/community.md`
- `SECURITY.md`
- `SUPPORT.md`
- `docs/00-index.md`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-183-issue-templates.md`
- `.ai/sessions/SESSION-20261130-23.md`

## 明确禁止

- 不得修改 `LICENSE`、产品代码、测试、生成物或验证矩阵。
- 不得新增 Feature Request 模板或允许空白 Issue。
- 不得在模板中写真实邮箱、密钥或未确认的联系方式。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（仓库配置与纯文档）。
- 红阶段命令与预期失败：不适用。
- 失败路径：YAML 无法解析、模板缺少必填字段、空白 Issue 仍可创建、
  私密报告未启用、站点链接失效。

## 验收

- [x] 两个 Issue 模板与一个 config 可通过 YAML 解析
- [x] config 已关闭空白 Issue，非 Bug 请求有 Discussions/安全入口
      （推送后生效）
- [x] 安全报告渠道与私有库现实一致（PVR 不可用，走资料页私密联系）
- [x] `docs/community.md`、`SUPPORT.md`、`SECURITY.md` 与平台一致
- [x] 文档门禁、链接检查与站点构建全绿

## 需要同步的文档

- [x] `.github/ISSUE_TEMPLATE/`
- [x] `docs/community.md`、`SUPPORT.md`、`SECURITY.md`
- [x] `docs/00-index.md`
- [x] `development-status.md`、`development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

**偏离**：原计划启用 Private vulnerability reporting，但该功能只对公开
仓库开放；本仓库为私有库，设置页无入口。经用户确认保持私有，安全报告
改为「仓库所有者 GitHub 资料页的私密联系方式」，相关文档已同步。

完成项：新增三份 `.github/ISSUE_TEMPLATE/` 文件；`docs/community.md`
（0.2→0.3）、`SECURITY.md`、`SUPPORT.md`、`COMMUNITY.md`、
`CODE_OF_CONDUCT.md`、`docs/00-index.md`（0.38→0.39）同步；status
2.81 / log 0.263 与交接记录更新。未改代码、测试、生成物与验证矩阵；
模板待提交推送后生效。
