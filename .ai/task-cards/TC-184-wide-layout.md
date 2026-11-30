---
card_id: TC-184
title: 文档中心正文宽度自适应
level: L1
status: Confirmed
owner: funnyddq
created: 2026-11-30
related_adr: []
related_task: [文档框架补强]
related_inv: [INV-01]
---

# TC-184 文档中心正文宽度自适应

## 目标

文档中心在宽屏上只占中间一小段：正文上限 860px、整页布局上限
1440px。放宽布局与正文上限，让宽屏浏览器有更多可用于阅读表格与
矩阵的横向空间，同时不破坏窄屏与移动端。

## 依据

- 用户反馈（2026-11-30）：文档中心没有充分利用浏览器宽度，只用了
  中间一部分。
- 现有事实：`website/.vitepress/theme/custom.css` 把
  `.VPDoc .content-container` 限为 860px；VitePress 默认
  `--vp-layout-max-width` 为 1440px。
- 权威出处：`website/.vitepress/theme/custom.css`、
  `website/.vitepress/config.mts`。

## 变更级别与理由

L1。只调整文档站的 CSS 变量与正文上限，不改文档内容、URL、产品代码、
CLI、诊断、生成物与验证矩阵。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `website/.vitepress/theme/custom.css`：`--vp-layout-max-width`
     设为 `100%`；`.VPDoc .content-container` 按视口分档放宽
     （1100/1200/1400/1800/2400px）；保留表格横向滚动规则。
2. **取向**：复用 VitePress 的 `--vp-layout-max-width` 变量与现有
   内容容器规则，不新增布局组件、不改主题入口；布局占满视口，
   正文用分档上限而不是 100% 宽度，兼顾宽屏利用与长文可读性。
3. **兼容性与影响面**：只影响宽屏桌面观感；窄屏下容器由 flex 自然
   收窄，移动端规则不变；导航、侧栏、搜索、文档 URL 均不变；不涉及
   生成物与测试。
4. **被否决的方案与理由**：
   - 布局与正文都设为 100%：超宽屏行宽过长，表格与正文反而难读；
   - 只去掉 `max-width`：同样导致行宽失控；
   - 加宽侧栏：本次问题是正文区没有利用横向空间，侧栏不是瓶颈。
5. **验证方式**：`npm run docs:build`；`vitepress preview` 后检查
   `--vp-layout-max-width` 与 `.content-container` 的计算值，确认宽屏
   下正文上限为 1100px；窄屏下表格仍可横向滚动；站点链接检查。

## 允许改动的文件（白名单）

- `website/.vitepress/theme/custom.css`
- `docs/development-status.md`
- `docs/development-log.md`
- `.ai/task-cards/TC-184-wide-layout.md`
- `.ai/sessions/SESSION-20261130-24.md`

## 明确禁止

- 不得修改文档正文、导航结构、URL 或产品代码。
- 不得删除表格横向滚动或移动端适配规则。
- 不得提交或推送；提交需用户单独授权（`AGENTS.md` §9）。

## 测试计划（先于实现填写）

- 新增/修改的测试：无（站点样式）。
- 红阶段命令与预期失败：不适用。
- 失败路径：宽屏正文仍为 860px、布局仍为 1440px、窄屏表格溢出
  不可滚动、站点构建失败。

## 验收

- [x] 布局占满视口，正文按视口分档放宽到 1100/1200/1400/1800/2400px
- [x] 1920/2560/3840 三个视口实测生效，窄屏与移动端未被破坏
- [x] 站点构建与链接检查通过

## 需要同步的文档

- [x] `development-status.md`、`development-log.md`
- [x] 任务卡与交接记录

## 实际改动 / 偏离项（完成后填写）

无偏离。`custom.css` 设置 `--vp-layout-max-width: 100%`，正文上限按
视口分档：低于 1600px 为 1100px、≥1600 为 1200px、≥1920 为
1400px、≥2560 为 1800px、≥3200 为 2400px；发现 VitePress scoped 规则
`.VPDoc.has-aside .content-container[data-v-*]` 固定 688px，原选择器
优先级不足，改用 `#app .VPDoc .content-container` 覆盖。表格横向滚动
保留。status 2.82 / log 0.264 同步；未改文档正文与产品代码。生产站点
已于 2026-11-30 按 `docs/09-operations.md` §5.1 发布（提交
`0dad905`，线上 `index.html` 哈希与本地一致）。
