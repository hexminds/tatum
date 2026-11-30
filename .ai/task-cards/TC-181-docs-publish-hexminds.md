---
card_id: TC-181
title: 文档中心统一发布到 hexminds.com
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-07]
---

# TC-181 文档中心统一发布到 hexminds.com

## 目标

把「文档中心统一发布到 hexminds.com、不再依赖 GitHub Actions」写成可执行
的运维口径：补发布手册，停用 `docs-deploy` 的推送自动触发，修正 README
与工作流注释，避免后续会话继续把 Actions 账单当成发布阻塞。

## 依据

- 用户指令（2026-11-30）：文档中心以后不用考虑 GitHub Actions 的问题，
  统一发布到 hexminds.com，记录。
- 现有事实：`docs-deploy.yml` 仍由 `master` 推送触发，但因 GitHub
  Billing/限额在数秒内失败；站点实际已通过 SSH 发布到
  `hexminds.com:/var/www/tatum/`，由 nginx 以
  `https://tatum.hexminds.com` 提供。
- 权威出处：`docs/09-operations.md` §5、`README.md` 文档中心段、
  `.github/workflows/docs-deploy.yml`。

## 变更级别与理由

L1。改运维说明与 CI 触发方式，不改产品代码、语言行为、公共 API/CLI、
诊断或生成物契约；不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `docs/09-operations.md`：新增 §5.1「文档中心发布（hexminds.com）」，
     写构建、校验、备份、上传、属主、验证与回滚；声明 Actions 不是
     发布依赖；
   - `.github/workflows/docs-deploy.yml`：改为仅 `workflow_dispatch`，
     注释说明非默认发布路径；
   - `.github/workflows/docs-ci.yml`、`ci.yml`：注释同步；
   - `README.md`：文档中心段改为统一发布到 hexminds.com；
   - `docs/development-status.md`、`docs/development-log.md`：记录决定。
2. **取向**：发布以「本地构建 + 线上哈希/HTTP 校验」为准；Actions 只
   保留手动备用，不作为成功判据。主机、账号、密钥不入库。
3. **兼容性与影响面**：不再在每次 `master` 推送时自动尝试 docs-deploy；
   `docs-ci` 仍可在有额度时跑校验，但不阻塞发布。产品 CI 不变。
4. **被否决的方案与理由**：
   - 删除 `docs-deploy.yml`：保留手动备用，且历史记录仍有引用；
   - 继续让推送触发：每次失败制造噪音，且与「统一手工发布」矛盾；
   - 把 SSH 主机/账号写进仓库：违反安全边界。
5. **验证方式**：文档门禁；YAML 语法/触发检查；不跑 CTest（不涉代码）。

## 允许改动的文件（白名单）

- `docs/09-operations.md`
- `README.md`
- `.github/workflows/docs-deploy.yml`
- `.github/workflows/docs-ci.yml`
- `.github/workflows/ci.yml`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-181-docs-publish-hexminds.md`
- `.ai/sessions/SESSION-20261130-21.md`

## 明确禁止

- 不得写入真实主机、账号、密钥、指纹或服务器路径之外的凭据。
- 不得删除 `docs-deploy.yml` 或 `docs-ci.yml`。
- 不得改产品代码、测试、生成物与验证矩阵。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档/CI 配置）。
- 红阶段命令与预期失败：不适用。
- 失败路径：YAML 触发仍含 push、README 仍说 Actions 发布、文档未升版。

## 验收

- [x] `09-operations.md` 有可执行的 hexminds.com 发布/回滚手册
- [x] `docs-deploy` 只保留手动触发
- [x] README 与工作流注释不再把 Actions 当发布依赖
- [x] 文档门禁全绿
- [x] 不跑 CTest（不改代码）

## 需要同步的文档

- [x] `docs/09-operations.md`
- [x] `README.md`
- [x] `.github/workflows/*`
- [x] `development-status.md`、`development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

已新增 `09-operations.md` §5.1，`docs-deploy` 改为仅 `workflow_dispatch`，
README 与三份 workflow 注释同步；status #151 与 log 条目已记录。YAML 解析
通过，文档门禁全绿。未提交、未推送。细节见
`.ai/sessions/SESSION-20261130-21.md`。
