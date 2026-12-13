---
card_id: TC-095
title: 清单的展开链与 %rep 迭代序号
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0064, ADR-0063, ADR-0028]
related_task: [TC-094, TC-093]
related_inv: []
---

# TC-095 清单的展开链与 `%rep` 迭代序号

## 目标

TC-094 只让清单说到**最内层一层**宏，`%rep` 的轮次完全不出现：`%rep 2` 的
两轮产生两条文本相同的语句、行号相同、无标注；嵌套宏中间层丢失（`db 7`
只说 `%m`，不说它是 `outer` 第 9 行里调的）。本卡把链补全到 8 层、
`%rep` 帧写成 `@<n>`，并顺手把 xref 的引用改成按**映射后的源位置**排队。

## 依据

- ADR-0064（Accepted，2026-11-21；D1 尾随多字段由内向外、D2 上限 8 写
  `"..."`、D3 去重键变整条链、D4 `chain` + `in_macro`、D5 行尾一条链、
  D6 xref 按源位置排序、D7 不覆盖每层位置/总轮数/`%while` 序号）
- ADR-0063（`%line` 第三字段、`LangSrcMap`、清单源坐标）
- `TraceFrame` 的 `iteration` 在 `%rep` 每轮 +1、普通宏帧恒 0、`name` 为
  NULL 才是 `%rep` 帧

## 变更级别与理由

L2：改 `%line` 产物契约（尾随字段数量可变）与 `-l` 的生成物契约（行尾标注
内容 + xref 排序），按 `process/change-control.md` §1 要 ADR + 任务卡。

## 实现要点

1. **preproc**：`mark_output_line()` 沿 `pp->trace` 拼链，由内向外、
   每帧一个引号字段；`%rep` 帧写 `"@<n>"`；超过 `MARK_CHAIN_MAX`（8）写
   `"..."`。去重状态由 `last_marker_macro` 换成 `last_marker_chain`（整条链
   文本比对，D3）。
2. **lang 解析**：`%line` 的尾随字段数量不限，逐个判定 `@<十进制>` 还是宏名；
   拼成显示串存进 `LangSrcMark.chain`，同时算出 `in_macro`（链里是否有宏帧）。
3. **lang 渲染**：行尾 `  ; <- <chain>`；`src_in_macro()` 改用 `in_macro`
   位——顶层 `%rep` 的链只有 `@n`，列号必须保留。
4. **xref 排序**：每组引用先映射（无列按列 0），再按 `(行, 列)` 排序后打印，
   打印前同位置去重（ADR-0063 已有的那层）。

## 验收

- 顶层 `%rep 2`：两轮各一条标记（`"@1"`/`"@2"`），清单两行分别标
  `; <- @1` / `; <- @2`；
- 三层嵌套（`outer` → `m` → 单行宏或再一层）：链 `%m <- %outer` 完整；
  超过 8 层时尾部是 `...`；
- 顶层 `%rep` 里的符号引用**保留列**（`in_macro` 为假），宏体内仍只到行；
- xref 顺序：宏内行 9 的引用排在宏外行 5 的引用之后；
- `%line 1 "f" "@x"` / `"@0"` 报 `AS240`；
- `line_markers` / `rep_line_markers` 两份 golden 重生成（后者由一条标记
  变两条）；单测补链/截断/`@` 校验/in_macro/xref 排序；Debug/Release ctest
  各 262/262；七道门禁全绿；`syntax` §9.5.1/§9.7、`keywords.md`、
  `high-level-design`、`language-specification`、手册 md/tex、FR-94、traceability
  同步。

## 实际改动 / 偏离项（完成后填写）

**改动**：

- `src/preproc.{c,h}`：`last_marker_macro` → `last_marker_chain`（整条链文本，
  D3）；新增 `marker_chain_text()`（沿 `pp->trace` 由内向外，宏名照写、
  `%rep` 帧写 `"@<n>"`、超 `MARK_CHAIN_MAX`(8) 写 `"..."`）。
- `src/lang_ir.{c,h}`：`LangSrcMark.macro` → `chain`（池内驻留的显示串）
  + `bool in_macro`；`lang_srcmap_push()` 签名同步。
- `src/lang_exec.c`：`%line` 的尾随字段改成**不限个数**，逐段判定
  `@<n>`（必须十进制、≥1）还是宏名，拼显示串；新增 `SRC_CHAIN_MAX` /
  `SRC_CHAIN_DOTS`（与 preproc 的上限对齐，防御手写超长标记）；`AS240`
  文案改成 `["<macro>"...]`，新增 `@` 三种坏形态的报错。
- `src/lang_asm.c`：`src_in_macro()` 改用 `in_macro` 位；行尾渲染整条链；
  新增 `SrcRef` / `srcref_cmp`，xref 每组先映射再按 `(行, 列)` 重排（无列
  按列 0）。
- `tests/golden/expected/{line_markers,rep_line_markers}.asm` 重生成；
  `tests/unit/test_lang_asm.c` 加 17 条断言（嵌套链、顶层 `%rep` 列保留、
  9 层截断、三种 `@` 坏形态），并把 TC-094 的 `9, 5:8` 断言翻面成 `5:8, 9`。

**偏离 1 处**：`AS240` 的旧断言 `%line 4 "a.asm" "m" 9` 原本断「字段个数
不对」，现在尾随字段不限个数，`9` 变成「宏名必须是引号串」——期望文案随之
调整（不是行为回退，是同一码的另一类偏差）。

**已知限制（写进 `syntax` §9.7 与 ADR-0064 D7）**：每层的调用点位置不给、
`%rep` 总轮数不给、`%while`/`%for` 一类循环无序号。

**验证**：`test_lang_asm` 8686 → **8703**；`line_markers` 嵌套那条变
`"m2" "outer"`、`rep_line_markers` 由一条标记变两条；Debug/Release ctest
各 **262/262**；七道门禁全绿（`check_docs` 117 docs / 2074 id refs /
101 requirements / 64 ADRs，码表 440 / 覆盖率 **635/635**）；手测 9 层嵌套
截断为 `%m9 <- … <- %m2 <- ...`、`%rep` 套在宏里得 `"m" "@1" "outer"`。
