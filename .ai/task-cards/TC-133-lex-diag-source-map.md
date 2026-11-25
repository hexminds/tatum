---
card_id: TC-133
title: 让词法诊断（LX…）报源坐标
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-25
related_adr: [ADR-0097, ADR-0095, ADR-0063, ADR-0064]
related_task: [TC-131]
related_inv: [INV-01]
---

# TC-133 让词法诊断（LX…）报源坐标

## 目标

补齐 ADR-0095 留下的 `LX…` gap：默认前端 `asm` 下，`LX001`–`LX004`
的文件/行从**中间流坐标**改为**源坐标**；`--frontend=lang` 裸输入、
其它诊断码的位置/文案与所有产物字节不变。

## 依据

- ADR-0095 D6 明确排除 `LX…`，原因：词法在位置表建好之前跑。
- 实测与代码位置：ADR-0097 §1；7 个调用点在 `src/lang_lexer.c`，
  `lang_run.c` 的建表/装钩子在 lex 之后（`:108-109`、`:270-271`）。
- 决策：ADR-0097 D1–D4（静默试扫建早表、钩子分阶段切换、
  形态错误维持 `AS240` 口径）。

## 变更级别与理由

L2：改用户可见诊断位置（4 码），不改产物、码表与公共 API 语义。
需 ADR-0097 转 Accepted 且本卡转 Confirmed 后方可写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/lang_lexer.h/.c`：`LangLexOptions` 增 `bool quiet`（注释写明
     「仅用于早表试扫，库调用方不得设置」）；7 处 `LX…` 诊断统一改为
     `if (!lx->quiet) diag_error_c_at(...)`，其余逻辑不动。
     注意 `diag_error_c_at` 的第 2 个参数是 `lx->file`（stream 路径）或
     局部 `file`（`lang_lex_char` 一类），一律按原样保留。
   - `src/lang_run.c`：新增静态 `src_has_line_marker()`（大小写不敏感扫
     `%line`）与 `lang_srcmap_build_early()`：用 quiet 选项试扫原始源，
     `lang_srcmap_build()` 建表，返回是否建出非空表；试扫记号数组立即
     释放，早表由调用方持有。`lang_run_stream()` 在正式 `lang_lex()`
     之前装 remap 钩子（指向早表），lex 返回后立即清钩子；成功路径再
     按原样建正式表并重装，失败路径释放早表。`lang_run_image()` 同款，
     两处出口都要清钩子。
2. **取向**：试扫与正式扫共用同一个词法器与同一个
   `lang_srcmap_build()`，不另写文本版 `%line` 解析；没有 `%line`
   的输入完全跳过试扫（零额外开销）。早表只在 lex 期间存活，
   `AS…`/`PA…`/`EX…` 仍查 ADR-0095 的正式表。
3. **兼容性与影响面**：`--frontend=lang` 裸输入表为空 → 位置零变化；
   `AS240` 的八条文案与报码点不变；`--dump-tokens` 输出不变（试扫的
   记号数组不参与转储）；展开文本、`-l` 清单与对象产物零变化。
4. **被否决的方案与理由**：见 ADR-0097 §3（诊断队列 / Lexer 内即时
   push / 文本版解析 / 不改）。
5. **验证方式**：新增 `TestLexSourceMap` 类（红阶段先跑），再跑
   `unit_tests.py` 全量、Debug/Release CTest、三判据与七道门禁；
   最后用 `tools/bench` 或一次性脚本量化双扫开销并写进 ADR 的复审记录。

## 允许改动的文件（白名单）

- `src/lang_lexer.h` / `src/lang_lexer.c` / `src/lang_run.c`
- `tests/unit_tests.py`
- `docs/adr/0097-lx-diagnostic-source-map.md`（新）/
  `docs/adr/README.md` / `docs/adr/0095-srcmap-diagnostic-remap.md`（只把
  gap 标注改为「已由 TC-133 补齐」）/
  `docs/plan/roadmap.md` / `docs/development-status.md` /
  `docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-133-lex-diag-source-map.md`

## 明确禁止

- 不改 `src/lexer.c`（preproc 侧 LX 本来就报源行，不在范围）。
- 不改 `LX001`–`LX004` 的码、级别与消息文本。
- 不改 `lang_srcmap_build()` / `lang_srcmark_parse()` 的判据与 `AS240` 文案。
- 不改展开文本、清单、对象产物与三判据的 `EXPECT` 标签。
- 不把 `quiet` 暴露成 CLI/配置选项；它只服务于内部试扫。

## 测试计划（先于实现填写）

- 红阶段（新增 `TestLexSourceMap` 8 例，旧实现上 **7 红 1 绿**）：
  - `LX003`（asm 源第 2 行 `:4:9` → `:2:9`）、`LX004`（asm 源第 3 行
    `:6:1` → `:3:1`）、`LX001`/`LX002`（带 `%line` 的 lang 输入报源行）、
    `%include` 内 `LX004`（主文件 `:6:5` → `inc/sub.asm:3:5`）。
  - 守卫例：无标记 `--frontend=lang` 的 `LX004` 位置改前改后相同。
- 绿阶段：8 例全过；`--dump-tokens` 仍按中间流行转储且诊断只发一条；
  TC-131 的 `AS198`/`PA011` 位置守卫仍绿。
- 防漂移：`LX…` 与相邻 `AS…` 在同一份源上必须都报同一个源行
  （钩子切换点漏清即失败）。

## 验收

- [x] ADR-0097 已转 Accepted，本卡已转 Confirmed（人工批准）
- [x] 红阶段：新用例在改实现前 7 红 1 绿（守卫例按预期通过）
- [x] 绿阶段：`LX…` 报源坐标；其它诊断、清单与产物零变化
- [x] 完整验证：Debug/Release CTest 各 **280/280**、`unit_tests.py`
      320/320、三判据与七道门禁全绿
- [x] 双扫开销已量化并记录（ADR-0097 §7）
- [x] 受控文档已升版（ADR 索引、0095 gap 注、路线图、状态、日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- `docs/adr/README.md`：登记 ADR-0097 并升版。
- `docs/adr/0095-srcmap-diagnostic-remap.md`：§5 的 gap 改为「已由
  TC-133 补齐」，复审触发条件相应收窄。
- `docs/plan/roadmap.md` §12：删去 `LX…` gap，改为已落地。
- `docs/development-status.md` / `docs/development-log.md`：指标与编年。

## 实际改动 / 偏离项

- `src/lang_lexer.h/.c`：`LangLexOptions.quiet`、`Lexer.quiet`，7 处 `LX…`
  出口统一静默；显式 `lang_lex_options_init()` 默认值 false。
- `src/lang_run.c`：新增 `%line` 快速探测、静默试扫建早表与
  `lang_srcmap_clear()`；两个出口都在正式 lex 后立即清钩子并释放早表，
  成功路径再装 ADR-0095 的正式表。
- `tests/unit_tests.py`：新增 `TestLexSourceMap` 8 例并注册；
  `unit_tests.py` 312 → 320。
- 双扫开销见 ADR-0097 §7：小规模不可见，超长带标记输入触及复审线；
  本卡不改设计，增量建表另开卡。
- Release 构建日志只有既有的 `preproc.c` C4090 基线告警；本卡未新增告警。
