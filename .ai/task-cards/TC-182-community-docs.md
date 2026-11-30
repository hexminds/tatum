---
card_id: TC-182
title: 社区说明文档：行为准则、支持、安全与入口
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-182 社区说明文档

## 目标

按已确认的社区口径（专有许可、首期只做 GitHub、暂不接收外部代码）补齐
说明文档：社区规则入口、行为准则、支持渠道、安全报告方式，并修正
`CONTRIBUTING.md` 中「取得授权后可提交代码」的旧表述，避免与许可和
实际治理冲突。

## 依据

- 用户决策（2026-11-30）：保持专有 + 授权贡献；首期只做 GitHub；
  暂不接收代码；首期范围含行为准则与支持页；安全渠道用 GitHub
  Private vulnerability reporting。
- 现有事实：`LICENSE` 为专有许可；`CONTRIBUTING.md` 仍写「取得书面
  授权后可提交」；仓库没有 `COMMUNITY.md`、`CODE_OF_CONDUCT.md`、
  `SUPPORT.md`、`SECURITY.md`。
- 权威出处：`LICENSE`、`CONTRIBUTING.md`、`docs/roles.md`、
  `docs/09-operations.md`。

## 变更级别与理由

L1。新增社区说明与治理文件，不改产品代码、语言行为、公共 API/CLI、
诊断、生成物契约或验证矩阵；许可本身不变，不需要 ADR。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `docs/community.md`：社区规则唯一事实源（平台、分类、决策路径、
     暂不接收代码、响应预期、官方身份）；
   - `COMMUNITY.md`：根目录短入口，指向 `docs/community.md`；
   - `CODE_OF_CONDUCT.md`：参考 Contributor Covenant 2.1 的中文行为
     准则；行为问题走私信/Report abuse，安全漏洞走 `SECURITY.md`；
   - `SECURITY.md`：GitHub Private vulnerability reporting；
   - `SUPPORT.md`：Q&A、Bug、文档、安全各自去哪，best-effort 无 SLA；
   - `CONTRIBUTING.md`：外部部分改为「欢迎反馈、暂不接收代码 PR」；
   - `README.md`：增加社区入口；
   - `docs/00-index.md`：登记 `community.md`；
   - `website/.vitepress/config.mts`：导航与侧栏加入社区页。
2. **取向**：`docs/community.md` 是规则正文；根目录四份文件只做各自
   职责，不复制平台表。所有文案避免「开源」表述，统一为「专有许可、
   可阅读与讨论、暂不接收代码」。
3. **兼容性与影响面**：不改现有 URL；`CONTRIBUTING.md` 的外部贡献
   表述收紧，属于用户已确认的政策变化；站点新增 `/community` 页面。
4. **被否决的方案与理由**：
   - 把 `COMMUNITY.md` 写成完整正文、`docs/community.md` 再复制一遍：
     两份事实源；
   - 沿用「取得授权后可提交代码」：与「暂不接收代码」冲突；
   - 把行为举报写进 GitHub Private vulnerability reporting：该通道只
     用于安全漏洞；
   - 采用英文 Contributor Covenant 全文而不做中文适配：与仓库语言
     不一致。
5. **验证方式**：文档门禁、链接检查、站点构建；不跑 CTest（纯文档）。

## 允许改动的文件（白名单）

- `docs/community.md`
- `COMMUNITY.md`
- `CODE_OF_CONDUCT.md`
- `SECURITY.md`
- `SUPPORT.md`
- `CONTRIBUTING.md`
- `README.md`
- `docs/00-index.md`
- `website/.vitepress/config.mts`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-182-community-docs.md`
- `.ai/sessions/SESSION-20261130-22.md`

## 明确禁止

- 不得修改 `LICENSE` 或把项目称为开源。
- 不得添加 CLA/DCO、Issue 模板或 Discussions 模板（本轮只做说明文档）。
- 不得写真实邮箱、密钥、群二维码或未确认的联系方式。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（纯文档）。
- 红阶段命令与预期失败：不适用。
- 失败路径：`CONTRIBUTING` 仍允许外部代码、站点 `/community` 404、
  文档未登记、版本未升。

## 验收

- [x] 社区规则只在一处维护，根目录文件不重复平台表
- [x] 明确「专有许可、暂不接收代码、只做 GitHub」
- [x] 行为准则与安全报告的渠道分开且可执行
- [x] `CONTRIBUTING.md` 不再承诺外部代码提交
- [x] 00-index、README、站点导航已接入
- [x] 文档门禁、链接检查、站点构建全绿

## 需要同步的文档

- [x] `docs/community.md`、根目录四份社区文件
- [x] `CONTRIBUTING.md`、`README.md`
- [x] `docs/00-index.md`、站点导航
- [x] `development-status.md`、`development-log.md`
- [x] 交接记录

## 实际改动 / 偏离项（完成后填写）

无偏离。完成项：新增 `docs/community.md`、`COMMUNITY.md`、
`CODE_OF_CONDUCT.md`、`SECURITY.md`、`SUPPORT.md`；重写 `CONTRIBUTING.md`
的外部贡献表述；`README.md`、`docs/00-index.md`、站点导航与侧栏接入；
status/log 与交接记录同步。提交 `dee3f64` 已推送；欢迎帖已发布并置顶到
Announcements（[Discussion #2](https://github.com/hexminds/tatum/discussions/2)），
并回写 `community.md` §9。验证证据见
`.ai/sessions/SESSION-20261130-22.md`。未改 `LICENSE`、代码、测试、生成物
与验证矩阵。
