---
title: 文档版本与提交锁
doc_id: PROC-DOCVER
version: 0.13
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-27
source_of_truth: true
---

# 文档版本与提交锁

> 权威约定见 [`docs/index.md`](../index.md) §4（frontmatter）与 [`../index.md`](../index.md) §1、§4。本文件说明版本的**语义**、升级规则，以及由 `tools/doc_version.py` 强制执行的"提交锁"。

## 1. 版本语义

frontmatter 的 `version` 是**文档自身的内容版本**，不是软件版本、也不替代提交哈希。

- 格式 `x.y`，两位整数，从 `0.1` 起。
- 每发生一次**实质变更**，`y` 加 1（`0.1` → `0.2`），`x` 不变。
- 不设 `1.0` 门槛：本项目文档随实现演进，`1.0` 只会变成一次性仪式。需要表达"这份文档已冻结"时用 `status: Deprecated` 指向替代者。
- **文档修订锁 vs 产品 SemVer**：frontmatter 的 `version`（`0.1 → 0.2`）仅作文档提交修订锁；工具链产品发布版本由 `CMakeLists.txt`（`project(tatum VERSION 0.1.0)`）与 `CHANGELOG.md` 按 SemVer（`MAJOR.MINOR.PATCH`）独立管理。

## 2. 什么算实质变更

| 变更 | 升版 | 更新 `last_reviewed` |
| --- | --- | --- |
| 结论、规则、边界、不变量变化 | 必须 | 必须 |
| 数字（用例数、形式数、检查项数）变化 | 必须 | 必须 |
| 新增/删除章节或条目 | 必须 | 必须 |
| 表格增行、清单增项 | 必须 | 必须 |
| 错别字、标点、断行调整 | 必须（见 §3） | 必须 |
| 只改 frontmatter 的 `version` 与 `last_reviewed` 本身 | 不适用 | 不适用 |

§3 会把"错别字也升版"解释清楚——这是有意的取舍。

## 3. 为什么不做大小改区分

本项目不区分"实质/非实质"，理由是：**判定"是否实质" 本身就是争议源**，而门禁必须能被机器判定。若允许"非实质变更不升版"，那么任何正文变动都可以自称非实质，版本号随即失去"内容变过"的含义，提交锁也就形同虚设。

代价是版本号涨得比实际内容快。可接受：读文档的人只需要知道"这份文档与上次看到的不同"，具体差异交给 `git log -p`。

## 4. 豁免对象

| 对象 | 豁免原因 |
| --- | --- |
| [`docs/test-cases.md`](../test-cases.md) | 生成物，头部由 `tools/gen_test_docs.py` 输出；手改会被下次生成冲掉 |
| [`docs/diagnostics.md`](../diagnostics.md) | 生成物，头部由 `tests/gen_diag_codes.py` 输出；同样豁免升版要求 |
| [`docs/adr/0000-template.md`](../adr/0000-template.md) | 模板，`adr_id` 为占位值 |
| `docs/superpowers/**` | 独立计划的历史记录，append-only，不属于受控文档集 |
| `docs/zh-Hans/**` | 中文译文镜像；其 `version` 与 `last_reviewed` 永远复制对应英文源，不单独升版——`tools/doc_version.py` 的 `EXEMPT_DIRS` |

`docs/zh-Hans/` 下的文档没有独立版本史。修改中文文档时（例如应用引用重映射），直接把对应英文源的 `version:` 与 `last_reviewed:` 值逐字复制过来——**永远不要单独给镜像升版本**。英文源是版本事实的唯一来源；`EXEMPT_DIRS`（`zh-Hans`）使镜像不受提交锁约束。

生成物若因用例增减而内容变化，其 `version` 由生成器常量决定；需要变更版本时改生成器，不手改文档（[`../index.md`](../index.md) §1.4）。

## 5. 提交锁（`tools/doc_version.py`）

```sh
python tools/doc_version.py --check     # 提交锁：正文变了但版本没升 → 退出码 1
python tools/doc_version.py --bump docs/high-level-design.md   # 自动 +0.1 并刷新日期
```

实现方式：对比 `HEAD` 中的旧版本与工作区文件。

- 文件在 `HEAD` 中不存在（新增文档）→ 不要求升版。
- 正文（去掉 frontmatter 的部分）变化而 `version` 未变 → 报错。
- 只有 frontmatter 变化且 `version` 已变 → 通过。
- 不在 git 仓库内（如解压的源码包）→ 打印 `skipped` 并以 0 退出。

## 6. 与钩子的关系

`.githooks/pre-commit` 执行：

1. `python tools/verify.py --docs-only`（完整 7 项 T0 文档门禁：`check_docs`、`mirror_parity`、
   `gen_test_docs --check`、`doc_version --check`、`gen_ai_index --check`、`check_context_budget`、
   `check_context_budget --boot`）
2. `python tools/format.py --check --staged`（暂存 C/H 文件的格式检查）

任一项失败即拒绝提交。钩子是**本地**配置（`git config core.hooksPath .githooks`），
克隆仓库后需自行执行一次；未安装钩子的提交仍应手动跑
[`definition-of-done.md`](definition-of-done.md) §3 的命令。

文档版本不因"改了很多文件"
而批量升版——每份文档各自判断。

## 7. 复审

`last_reviewed` 表示"最后一次有人读懂并确认内容仍然成立"的日期，
不是 "最后一次被编辑"的日期。以下情形应主动复审并只更新日期：
相关实现改了但文档描述仍正确；引用的小节号变了。
