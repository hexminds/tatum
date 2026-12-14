---
title: 社区
doc_id: COMMUNITY
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-01
category: overview
source_of_truth: true
---

# 社区

> 本文是 Tatum 社区平台、规则与参与方式的唯一事实源。
> 根目录 [`COMMUNITY.md`](../COMMUNITY.md) 只是入口摘要；
> 两者冲突时以本文为准。

## 1. 定位

Tatum 是 **HexMinds Corporation 开发与维护的专有软件**，
不是开源项目。源码采用 [`LICENSE`](../LICENSE) 的专有许可；
社区可以阅读、讨论和报告问题，但**当前不接收外部代码贡献**。

当前只运营 GitHub 一个官方平台：

| 平台 | 用途 | 状态 |
| --- | --- | --- |
| GitHub Discussions | 问答、设计想法、开发讨论、作品展示 | 官方 |
| GitHub Issues | 可复现的 Bug、文档错误 | 官方 |
| 仓库所有者（GitHub 资料页） | 私密报告安全漏洞（私有库不提供 Private vulnerability reporting） | 官方 |
| 微信群 / Discord / QQ / Telegram | — | **暂不建立** |

没有官方微信群、Discord、QQ 群或 Telegram 群。
任何自称官方但不在本页列出的群组都不代表 Tatum；
发现冒用请通过 GitHub 联系仓库所有者。

## 2. 去哪里说什么

| 你想做什么 | 去哪里 | 不要去哪里 |
| --- | --- | --- |
| 问「怎么用」 | Discussions → Q&A | Issues |
| 提功能/语言设计想法 | Discussions → Ideas | Issues（除非已形成明确任务） |
| 讨论编译器内部实现 | Discussions → General | Q&A |
| 展示作品 | Discussions → Show and Tell | Issues |
| 报告可复现 Bug | Issues | Discussions（容易丢失） |
| 报告文档错误/失效链接 | Issues | Discussions |
| 报告安全漏洞 | 仓库所有者 GitHub 资料页的私密联系方式 | 公开 Issue / Discussions |
| 举报骚扰或歧视 | 见 [`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md) | 安全漏洞通道 |

Issues 只提供「Bug 报告」与「文档问题」两个模板；
空白 Issue 已关闭。Bug 报告至少给：版本/提交、平台、命令、
最小输入、期望、实际、退出码、stdout/stderr、是否稳定复现。
没有最小输入与期望输出，维护者无法判断是缺陷、用法问题还是环境问题。

## 3. Discussions 分类

使用 GitHub 默认分类，不自建额外分类：

| 分类 | 类型 | 用途 |
| --- | --- | --- |
| Announcements | Announcement | 官方公告、版本发布、重要通知 |
| General | Discussion | 编译器实现、测试、工具链与综合讨论 |
| Q&A | Q&A | 使用问题与技术答疑 |
| Ideas | Discussion | 功能建议、语言设计想法 |
| Show and Tell | Discussion | 用户作品与实验展示 |
| Polls | Poll | 社区投票；结果只是输入，不代替决策 |

公告由维护者发布；Q&A 的问题如果最终确认是缺陷，应转到 Issue 跟踪。
分类由仓库维护者在 GitHub Settings → Features → Discussions 中启用；
本页只规定用途，不代替平台设置。

## 4. 讨论如何变成决策

```text
Discussions（Q&A / Ideas / General）
        │  形成问题、复现或方案
        ▼
GitHub Issue（可复现缺陷）或 ADR 草案（设计变更）
        │  任务卡确认范围
        ▼
实现 / 验证 / 发布
```

社区意见是**输入**，不是路线图承诺。高赞 Ideas 不自动进入计划；
正式决策只看 `docs/adr/` 中 `Accepted` 的 ADR
与 [`docs/plan/roadmap.md`](./plan/roadmap.md)。
维护者可以把讨论整理成 Issue 或 ADR，但不承诺时间表。

## 5. 参与规则

参与 Discussions、Issues 即表示同意：

1. **尊重他人**：不人身攻击、不歧视、不骚扰、不泄露他人隐私。
2. **对事不对人**：技术分歧用可复现证据、
   规范章节或测试说话。
3. **不发垃圾内容**：广告、刷屏、无关推广、恶意链接会被删除。
4. **不贴敏感信息**：密钥、客户数据、
   未公开漏洞、个人信息不要公开。
5. **不冒充官方**：只有本页列出的渠道代表 Tatum；
   不要以官方名义建群或收款。
6. **遵守许可**：不要鼓励或协助规避 `LICENSE` 的使用限制；
   不要上传你无权授权的代码、语料或二进制。

违反规则的处理：删除内容、警告、临时限制、永久封禁，
必要时移交 GitHub。具体执行与举报方式见
[`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md)。

## 6. 贡献边界

当前**不接收外部代码贡献**（PR、
补丁、生成物、语料、二进制）。欢迎：

- 可复现的 Bug 报告；
- 文档错别字、失效链接、命令过期的反馈；
- 使用体验与设计建议（Discussions → Ideas）；
- 在你自己的项目中试用并分享结果（Show and Tell）。

原因：Tatum 是专有软件，且当前维护模式无法承担外部代码的评审、
法律授权与长期维护成本。未来若开放代码贡献，
会先更新 [`CONTRIBUTING.md`](../CONTRIBUTING.md)
并明确书面授权/CLA 方式；在那之前，请不要提交代码 PR。

## 7. 响应预期

- 社区由维护者**尽力而为**处理，
  **没有 SLA、没有 24 小时承诺**。
- 中文、英文都可以；请尽量一条帖子说清一个问题。
- 重复问题、已在文档中回答的问题，可能只给链接。
- 安全问题按 [`SECURITY.md`](../SECURITY.md) 私下报告；
  不要催公开披露。
- 维护者休假、发布窗口或 GitHub 故障期间，响应会变慢。

## 8. 官方身份

- 项目：Tatum
- 维护：HexMinds Corporation
- 仓库：<https://github.com/hexminds/tatum>
- 文档：<https://tatum.hexminds.com>
- 唯一官方社区入口：本页

公司品牌与项目品牌分开使用：HexMinds 是公司/组织品牌，
Tatum 是项目品牌；不要把公司其它项目的用户合并进 Tatum 的讨论空间。

## 9. 维护者设置清单（GitHub 手动）

仓库文件不能代替平台设置。首次开放社区时，
维护者需在 GitHub 完成：

- [x] Settings → Features → 启用 Discussions（已启用，使用默认分类）；
- [x] 确认默认分类 Announcements、General、
  Ideas、Polls、Q&A、Show and Tell 可用；
- [x] 发布并置顶欢迎帖（[Discussion #2](https://github.com/hexminds/tatum/discussions/2)），
  链接本页、`SUPPORT.md`、`SECURITY.md`、`CODE_OF_CONDUCT.md`；
- [x] Security 设置：GitHub 私有库不提供 Private vulnerability reporting，
  安全漏洞改走仓库所有者 GitHub 资料页的私密联系方式（见
  [`SECURITY.md`](../SECURITY.md)）；
- [x] 确认 Issues 只用于 Bug/文档：
  已提供两个 Issue 模板并关闭空白 Issue，功能想法引导到 Ideas；
- [ ] 至少指定一位备用管理员（若未来增加 Discussion 版主）。

## 10. 变更

社区平台、分类或规则的变更走 L1 文档流程；如果涉及许可、
是否接收外部代码或项目定位，按 `AGENTS.md` 的 L2/L3 处理，
先写 ADR 并取得 `OWNER` 批准。
