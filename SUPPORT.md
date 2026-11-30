# 获取帮助

Tatum 当前只有 GitHub 官方支持渠道；没有官方微信群、Discord、QQ 群或
Telegram 群。所有渠道均为**尽力而为**，没有 SLA。

## 先查文档

| 问题 | 先读 |
| --- | --- |
| 安装、构建、首次运行、环境报错 | [`docs/onboarding/01-environment.md`](docs/onboarding/01-environment.md) |
| 不知道改动级别、怎么开任务卡 | [`docs/onboarding/02-workflow.md`](docs/onboarding/02-workflow.md) |
| 代码地图与调试入口 | [`docs/onboarding/03-codebase-tour.md`](docs/onboarding/03-codebase-tour.md) |
| CLI、配置、退出码 | [`docs/09-operations.md`](docs/09-operations.md) |
| 诊断码 | [`docs/diagnostics.md`](docs/diagnostics.md) |
| 术语 | [`docs/02-glossary.md`](docs/02-glossary.md) |

## 按问题类型选渠道

| 类型 | 渠道 | 说明 |
| --- | --- | --- |
| 使用问题、配置、怎么实现某个语法 | GitHub Discussions → Q&A | 一条帖子说清一个问题 |
| 可复现的 Bug | GitHub Issues → Bug 报告模板 | 附最小输入、命令、期望/实际、退出码 |
| 文档错误、失效链接 | GitHub Issues → 文档问题模板 | 给出文件路径与应改成什么 |
| 功能建议、语言设计想法 | GitHub Discussions → Ideas | 不承诺进入路线图 |
| 安全漏洞 | 仓库所有者 GitHub 资料页私密联系 | 私有库不提供 Private vulnerability reporting；见 [`SECURITY.md`](SECURITY.md) |
| 行为准则问题 | GitHub 私信仓库所有者 / Report abuse | 见 [`CODE_OF_CONDUCT.md`](CODE_OF_CONDUCT.md) |

Issues 只提供「Bug 报告」与「文档问题」两个模板，空白 Issue 已关闭；
使用问题与功能想法请走 Discussions。

## Bug 报告最小信息

```text
版本 / 提交：
平台：
命令：
最小输入：
期望：
实际：
退出码 / stdout / stderr：
是否稳定复现：
```

没有最小输入与期望输出，维护者无法判断是缺陷、用法问题还是环境问题。

## 不提供的支持

- 不提供代码贡献接收（当前不接受 PR/补丁），见
  [`CONTRIBUTING.md`](CONTRIBUTING.md) 与 [`docs/community.md`](docs/community.md)；
- 不提供私有部署、定制开发或商业支持承诺；
- 不对第三方工具（NASM、iced-x86、Node、nginx）的问题负责，请同时联系
  对应上游。

## 官方身份

只有 [`docs/community.md`](docs/community.md) 列出的渠道代表 Tatum。
任何未列出的群组、账号或“官方合作”都不代表 HexMinds。
