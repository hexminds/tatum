---
card_id: TC-094
title: 清单标注宏展开来源（源行号 + 来自宏）
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0063, ADR-0028, ADR-0062, ADR-0034]
related_task: [TC-029, TC-091, TC-093]
related_inv: []
---

# TC-094 清单标注宏展开来源（源行号 + 来自宏）

## 目标

`-l` 在三处同时升级到**源坐标**：语句行左列、`; symbols` 的 `line` 列、
`; xref` 的 `refs`——现在它们都是 `.pp` 行号，宏一展开就与源码对不上
（实测：`db 1` 源里第 2 行、调用点第 7 行，清单说第 3 行）。宏体行尾加
`; <- %<宏名>`，表头补 `(source <源文件>)`。

前置能力：`%line` 携带宏名，且 **lang 前端能消费 `%line`**——后者顺带修掉
`--line-markers` 的产物喂回 lang 报 `AS165` 的既有缺口。

## 依据

- ADR-0063（Accepted，2026-11-21；D1 通道、D2 第三字段、D3 去重键加宏名、
  D4 位置指令、D5 清单呈现、D6 坐标统一、D7 无标记不提示、D8 不加开关）
- ADR-0028（清单符号表与 xref；§5 把这条列在「不覆盖」）
- ADR-0062（`行:列` 读法；本卡在宏体外的引用沿用，宏体内只到行）
- `TraceFrame` 已带宏名 + 调用点（诊断 `PP073`/`PP074` 的既有消费者）

## 变更级别与理由

L2：改 `-l` 的生成物契约（三处行号口径 + 表头 + 行尾标注）与 preproc 的
`%line` 产物契约，按 `process/change-control.md` §1 要 ADR + 任务卡。

## 实现要点

1. **preproc**：`mark_output_line()` 取 `pp->trace` 里**最近的非 `%rep` 帧**
   的 `name`，有则发 `%line <行> "<文件>" "<宏名>"`；去重键从
   `(文件, 行)` 扩成 `(文件, 行, 宏名)`（D3，否则同行两个宏第二段不发光标）。
   前两字段的字节不动。
2. **源位置表**：`LangIr` 加 `LangSrcMap`（`{pp_from, src_line, file, macro}`
   的向量 + `pp_from` 升序二分查找）。表放 IR 而不是 `Asm`，因为它属于
   「语句从哪来」，与编码无关。
3. **消费点**：`lang_exec` 把 `%`+`line` 开头的语句**吃掉**（不入 IR、不进
   `stmts` 统计），校验 `行`（十进制）、文件（字符串）、可选宏名（字符串），
   记 `pp_from = 该语句的 .pp 行 + 1`。畸形标记报新码 `AS240`。
4. **渲染**：`render_listing()` 左列与行尾标注、`render_listing_symbols()`
   的符号 `line` 与 xref `refs` 都过一遍 `smap`；映射不到（无标记）时原样
   输出 `.pp` 行号，保证既有 golden 零改动。表头在有标记时补 `(source …)`。
5. **xref 列号**：宏体内的引用只到行（`9` 而不是 `9:5`），宏体外仍是
   `行:列`；同一符号两种形态并存时按序输出。

## 验收

- 端到端：`tatum --line-markers -o x.pp a.asm` + `tatum --frontend lang -l x.lst
  x.pp` 得到源行号与 `; <- %宏名`；同一条命令去掉 `--line-markers` 退回 `.pp`
  行号、无标注、无表头后缀（**既有 golden 全部零改动**）；
- `%line` 的三种形态：无宏名、有宏名、`%rep` 体内（取外层宏名）；
- 同行两个宏（`two three`）两段各发一条标记（D3 回归）；
- `%line` 畸形（缺参数、行号非数字、多余记号）报 `AS240`；手写 `%line` 合法；
- 符号表 / xref / 语句行三处坐标一致（同一语句在三处的行号相同）；
- `stmts` 统计不因标记而变（`%line` 不算语句）；
- 单测 + golden 重生成；Debug/Release ctest 各 262/262（或增后总数）；
  七道门禁全绿；`syntax` §9.7、`keywords.md` §`--line-markers`、
  `05-high-level-design.md`、手册 md/tex、FR-93、traceability 同步。

## 实际改动 / 偏离项（完成后填写）

**改动**：

- `src/preproc.{c,h}`：`PP` 加 `last_marker_macro`；新增 `marker_macro_name()`
  （沿 `pp->trace` 取最近的非 `%rep` 帧）与 `marker_macro_same()`；
  `mark_output_line()` 在有宏名时发 `%line <行> "<文件>" "<宏名>"`，去重键扩成
  「文件 + 行 + 宏名」。
- `src/lang_ir.{c,h}`：`LangSrcMark` / `LangSrcMap`（`{pp_line, src_line, file,
  macro}`，`pp_line` 升序二分查找）；`LangIr` 加 `srcmap` 字段并在 init/free 里
  处理（文本借用池，只释放数组）。
- `src/lang_exec.c`：`exec_raw()` 入口拦 `%` + `line`，`exec_src_marker()` 校验并
  登记，**不入 IR**；新增 `AS240`（一类六文案）；补 `#include "compat.h"`（MSVC
  的 `strcasecmp` 在这个头里映射到 `_stricmp`，漏了会 LNK2019）。
- `src/lang_asm.c`：`src_line_of()` / `src_in_macro()` 两个映射助手；
  `render_listing()` 表头补 `(source …)`、中途换源文件打 `; source`、行号列与
  宏体 `; <- %名`；`render_listing_symbols()` 签名加 `smap`，符号 `line` 与
  xref `refs` 都过映射，宏体内不带列、映射后同位置再去重。
- `src/diag_codes.def` + 生成的 `docs/diagnostics.md` / `src/diag_codes_table.h`：
  `AS240`；码表 439 → **440**、覆盖率 626 → **632/632**。
- `tests/unit/test_lang_asm.c`：一个源位置块（30 条断言，含表头、三处坐标、
  宏名标注、统计不变）+ 六条 `AS240` 形态错。
- `tests/golden/cases/line_markers.tasm` 加一段嵌套宏，期望文件重生成
  （`%line 8 … "m"`、`%line 17 … "m2"` 与 `"outer"`）。

**偏离 2 处**：

1. **D7 从「无标记时给提示」改成「不提示」**。写到渲染期才发现默认两段式流程
   就是没有标记，提示行会让**每一份既有清单 golden 都多一行**，而这对本来没
   宏的输入是纯噪声。改成「有标记才补表头后缀」，既有 golden 零改动。ADR-0063
   D7 已按此改写（把提示方案记为否决项）。
2. **跨文件（`%include`）不塞进表头**。表头只点第一个源文件并写 `+N more`，
   中途换文件用 `; source <文件>` 行标出——表头放不下多个文件名，而 per-statement
   的文件名在 include 场景是必需信息。

**已知限制（已写进 `syntax` §9.7 与 ADR-0063 §5）**：完整展开链不给（只最内层
名字 + 最外层调用点）、`%rep` 迭代序号不显示、xref 的打印顺序仍按 `.pp` 位置
（宏内行 9 可能排在宏外行 5 之前）。

**验证**：`test_lang_asm` 8656 → **8686**；`golden_line_markers` 重生成并通过、
`golden_rep_line_markers` **一字未改**（`%rep` 帧不参与宏名、同位置仍单条标记，
反向确认没波及）；Debug/Release ctest 各 **262/262**；七道门禁全绿
（`check_docs` 116 docs / 2034 id refs / 100 requirements / 63 ADRs）；
端到端手测 `tatum --line-markers -o x.pp a.asm` + `--frontend lang -l x.lst`
得到 `; tatum listing for x.pp (source a.asm)`、源行号、`; <- %use`、
`msg 9, 5:8`。
