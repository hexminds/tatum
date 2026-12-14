---
title: 双语文档站：英文为事实源
adr_id: ADR-0234
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-12
source_of_truth: false
---

# ADR-0234 双语文档站：英文为事实源

- **状态**：Accepted（funnyddq 于 2026-12-12 明确批准：先搭建
  双语文档框架；英文在根目录 + 中文置于 zh-Hans；
  英文成为事实源）
- **日期**：2026-12-12
- **影响范围**：`docs/zh-Hans/`（新增）、`README.md` / `README.zh-Hans.md`、
  `website/.vitepress/config.mts`、`website/scripts/prepare-docs.mjs`、
  `tests/check_docs.py`、`tests/doc_version.py`、`tools/docs/check_doc_links.py`、`AGENTS.md`
- **相关**：ADR-0232（文档索引架构）、ADR-0233（去
  编号）；开源准备

## 1. 背景与问题

项目正在为开源做准备。文档站点必须从
仅中文转向双语，以英文承担事实源角色：

1. 开源读者默认使用英文，因此站点的根 locale 必须是英文。
2. 中文是全部现有文档的语言，必须保留为
   第二语言——不丢弃，也不作为第二个事实源维护。
3. 若两种语言都自称权威，冲突便无裁决依据，
   二者将随时间逐渐漂移。

2026-12-12 funnyddq 做出三项明确决策：**先搭建双语
框架**（正文翻译留待后续批次）、**英文在根目录 +
中文置于 zh-Hans**、以及**英文成为事实源**。

## 2. 决策

D1. **目录与路由**：`docs/` 根目录是英文事实源，映射
    到 VitePress 根 locale（`/`）；`docs/zh-Hans/` 是中文翻译
    镜像，映射到 zh-Hans locale（`/zh-Hans/`）。翻译是
    `prepare-docs.mjs` 在构建期生成的源树副本，从不
    手工编辑。

D2. **语言标签**：站点对英文输出 `<html lang="en">`，对中文
    输出 `<html lang="zh-Hans">`（而非 `zh-CN`）。VitePress `locales` 还为
    语言切换器提供 `label`。

D3. **事实源策略**：优先级链（`AGENTS.md` §1）中的每个路径
    都指向英文源；翻译是只读的，并被排除出
    `check_docs.py` / `doc_version.py`（doc_id 唯一性、ADR 编号、索引
    登记），以避免对英文版产生重复 ID 误报。
    冲突以英文为准。

D4. **镜像与链接**：`prepare-docs.mjs` 运行两次镜像遍历，
    共享英文源 `docs/` 作为链接解析基准——翻译是
    整树副本，因此其链接文本仍遵循源布局；仅落地
    目录不同。逃出 docs 树的链接重写为 GitHub 绝对
    URL；站内相对链接保持相对。`check_doc_links.py`
    默认跳过源翻译目录，并在使用 `--site` 时于
    镜像中覆盖译文。

D5. **README 双语**：仓库根 `README.md` 是英文源，
    `README.zh-Hans.md` 是中文版；二者在文档头部带有
    指向彼此的语言切换链接。

D6. **UI 文案**：导航 / 侧栏 / 搜索 / 状态徽章 / 页脚 / 编辑链接均按
    locale 参数化。文档标题仍取自 `frontmatter.title`，
    并随正文翻译逐批替换。

D7. **默认开发语言为英文**：所有新写的代码与
    注释、开发文档、ADR、任务卡、会话交接与 git 提交
    信息均用英文。既有中文内容保留在
    `docs/zh-Hans/` 下作为译文，不追溯改写；译好的
    英文文档取代它们成为事实源。记录于 `AGENTS.md` §1。

## 3. 过渡状态与后续

框架阶段译文正文仍是初始中文内容，
与英文源相同。随着 `docs/` 根目录文档分批译为
英文，对应的 `docs/zh-Hans/` 译文必须保持
同步；一次迁移一批，而非一次性全量迁移。
翻译完整性由镜像链接检查与站点构建保证。

## 4. 备选方案（已否决）

- **A. 两种语言同为事实源**：冲突无裁决依据——否决。
- **B. 中文为事实源、英文为参考**：与开源
  默认读者及项目方向相悖——否决。
- **C. 根为语言选择页、英文置于 `en/`**：偏离 VitePress
  惯例并使链接重写复杂化——否决。

## 5. 验证

- `npm run docs:build`：英文 624 页、中文 310 页，两个 `lang` 值与
  语言切换器均正确渲染；
- `check_doc_links.py --site --docs website/.docs`：2829 条相对链接全部通过；
- `check_docs.py` / `doc_version.py` / `gen_test_docs.py` / `gen_diag_codes.py`
  与其余门禁全部通过。
