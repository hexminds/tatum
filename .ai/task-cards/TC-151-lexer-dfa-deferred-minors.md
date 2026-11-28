---
card_id: TC-151
title: 清理词法 DFA 计划的四条 deferred minors
level: L1
status: Completed
owner: funnyddq
created: 2026-11-28
related_adr: []
related_task: [docs/superpowers/plans/2026-11-11-lexer-dfa-docs.md §实施记录]
related_inv: [INV-01, INV-05]
---

# TC-151 清理词法 DFA 计划的四条 deferred minors

## 目标

把 2026-11-11 词法 DFA 实施记录里明确保留的四条低风险遗留项清掉：
让 `--dump-tokens` 的 golden 用例真正覆盖它声称的行注释；修掉网站
演示器成功结束时重复显示 `EOF`；让演示器的同一状态对多条转移标签
按静态 SVG 的多行方式渲染；把 `syntax-v0.1.md` §2.5 的「Moore 式」
术语订正为「Mealy 式」。不改词法器行为、记号种类、诊断与 CLI 契约，
不改任何 AUTOGEN 区块与生成脚本。

## 依据

- `docs/superpowers/plans/2026-11-11-lexer-dfa-docs.md` §实施记录
  「遗留问题（deferred minors，未修复）」1–4，原文逐条登记。
- `tests/test-cases.cmake` 的 `golden_lang_dump_tokens` 声称覆盖
  「行注释与跨行块注释」，但 `tests/golden/cases/lang_dump_tokens.tasm`
  实际只有 `#const`（META）与 `/* … */`（跨行块注释），期望转储中无
  行注释对应的换行证据（`//` 行注释被吞掉，只留 `NEWLINE`）。
- `docs/web/js/lexer-sim.js`：`DFA.simulate()` 已在
  `result.tokens` 末尾追加 `EOF`（`lexer-dfa.js` 约 1526 行），
  `step()` 在成功收尾时又手动 `appendChild('EOF')`，页面出现两次。
- 同一文件的 `renderGraph()` 把同一 `(from,to)` 的多条转移标签用
  `'\\n'` 拼进**一个** `<tspan>`；静态 SVG 生成器
  `tools/gen_lexer_dfa.py:label_spans()` 已用多个 `<tspan x=… dy="0|11">`
  分行，演示器未镜像。
- `docs/syntax-v0.1.md:137`（AUTOGEN 区块之外）写「记号发射是 Moore
  式的：动作挂在转移上」，与 Mealy 机的定义相反；同段其余机制描述
  正确，只订正术语标签。
- INV-01（规范/实现/测试一致）、INV-05（零第三方依赖）。

## 变更级别与理由

**L1**。只改 golden 用例及其期望、网站演示器的显示逻辑、一处规范
术语和派生文档，均属内部实现与文档订正；不改语言可见行为、CLI
选项与退出码、诊断码、生成物契约，故无需 ADR（AGENTS §5）。
按「判断不清按高一级」取 L1，并按黄区要求先有本卡 `Confirmed`
再写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `tests/golden/cases/lang_dump_tokens.tasm`：在现有内容末尾
     增加一行 `// line comment`，让用例真正覆盖行注释被吞、换行
     保留的行为；不改动其余九行。
   - `tests/golden/expected/lang_dump_tokens.dump`：按修复后的
     Debug 二进制实际 `--dump-tokens` 输出更新（新增一行
     `NEWLINE`，EOF 行号顺延），逐字节比对由既有 golden 用例守住。
   - `docs/web/js/lexer-sim.js`：成功收尾分支删掉手动追加的
     `EOF` 列表项；抽出标签渲染辅助，把同一 `(from,to)` 的多条
     转移按静态 SVG 的口径输出为多个 `<tspan x=… dy="0|11">`，
     自环与普通边两处共用。
   - `docs/syntax-v0.1.md`：仅把 §2.5 的「Moore 式」改为
     「Mealy 式」，不改 AUTOGEN 区块，不改 `tools/lexer-dfa.json`
     与 `tools/gen_lexer_dfa.py`。
   - `docs/test-cases.md`：由 `python tests/gen_test_docs.py`
     从 `tests/test-cases.cmake` 重新生成（本项用例描述不改，
     预计零差异）。
   - `docs/development-status.md`、`docs/development-log.md`、
     `.ai/sessions/SESSION-20261128-12.md`：同步状态、编年与交接。
2. **取向**：
   - golden 用「补上缺失覆盖」而不是「删掉描述里的行注释」：
     `//` 行注释在 lang 前端吞掉注释文本并保留 `NEWLINE`，
     已在临时输入上实测确认；补一行即可让描述与用例一致。
   - 演示器 `EOF` 由 `DFA.simulate()` 单点产出，页面只显示数据
     已有的记号，不再在 UI 层造第二份。
   - 多标签渲染照抄静态 SVG 的 `dy="0"` / `dy="11"` 口径，
     不引入新 CSS、不依赖浏览器自动化。
   - 「Moore → Mealy」只订正名称；动作挂在转移上的机制描述
     本来就是 Mealy，不改语义文字。
3. **兼容性与影响面**：
   - C 源码、词法 DFA 数据、生成器、诊断码、CLI 与退出码零改动；
     其它 golden/对拍用例不受影响（`tests/test-cases.cmake` 中
     `golden_lang_list_dump_tokens` 复用同一输入，只校验选项互斥，
     行数变化不影响其判据）。
   - 静态 SVG、语料 `tests/lexer_diff/corpus.json` 由生成器产出，
     本卡不触碰，生成一致性门禁仍应通过。

## 验收标准

- `test_lineedit` 之外相关模块：`golden_lang_dump_tokens` 与
  `golden_lang_list_dump_tokens` 在 Debug/Release 全量 CTest 中通过；
  Debug/Release 各 283/283。
- `python tests/check_docs.py`、`python tests/gen_test_docs.py --check`、
  `python tests/doc_version.py --check` 三道门禁全绿。
- `node --check docs/web/js/lexer-sim.js` 通过；新标签辅助在
  Node 下用最小桩做一次纯函数校验（多条标签产生多个 `<tspan>`），
  不引入第三方依赖。
- 浏览器视觉确认（演示器 EOF 只出现一次、多条标签分行）按
  `file://` 人工项记载，不在无浏览器自动化环境声称通过。

## 执行清单

- [x] 红阶段：`ctest --test-dir build -C Debug -R '^golden_lang_dump_tokens$'
      --output-on-failure` → 1 项失败（实际多 `10:16 NEWLINE`、
      EOF 变为 `11:1`）
- [x] 绿阶段：更新期望后同命令通过；加上 `golden_lang_list_dump_tokens`
      共 2 项，Debug/Release 均通过
- [x] 按 `AGENTS.md` §2.2「文档/网站」行执行门禁与全量 CTest：
      Release 283/283；Debug 首轮 3 条 golden 报 `IO004` 写盘瞬态失败，
      单跑 3/3、全量重跑 283/283；两配置构建零 warning
- [x] 生成物：`docs/test-cases.md` 重新生成逐字节一致
- [x] 受控文档按本卡仅一轮 `+0.1` 升版（状态 2.40、编年 0.226、
      规范 1.10）
- [x] 提交信息含 type 前缀与编号锚点（提交时填写）
- [x] 无新增编译警告（本卡不改 C 代码）
- [x] 人工项如实标注为待回执（浏览器视觉确认），不在无自动化环境声称通过

## 需要同步的文档

- [x] `docs/development-status.md`（最近完成 + 遗留表四条标记完成）
- [x] `docs/development-log.md`（编年条目）
- [x] `docs/test-cases.md`（由生成器重写，零差异）
- [x] `.ai/sessions/SESSION-20261128-12.md`

## 实际改动 / 偏离项（完成后填写）

- 四条 deferred minors 全部按设计方案落地；未改词法器 C 源码、
  DFA 数据、生成器、AUTOGEN 区块与 CLI/诊断契约。
- `node --check docs/web/js/lexer-sim.js` 与 `temp/node-label-check.js`
  纯函数探针通过；探针只留 `temp/`，不入库。
- Debug 首轮全量 CTest 的 3 条 `IO004` 写盘失败判定为环境瞬态：
  单跑 3/3、全量重跑 283/283，与 `09-operations.md` §3 同类现象，
  未据此改代码或期望。
- 浏览器视觉确认（EOF 一次、多标签分行）无自动化覆盖，留人工回执。
