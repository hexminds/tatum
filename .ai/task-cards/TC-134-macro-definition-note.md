---
card_id: TC-134
title: 宏体诊断补宏定义处附注
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-25
related_adr: [ADR-0098, ADR-0095, ADR-0063, ADR-0064, ADR-0097]
related_task: [TC-131, TC-133]
related_inv: [INV-01]
---

# TC-134 宏体诊断补宏定义处附注

## 目标

补齐 ADR-0095 D5 的最后一条诊断 gap：宏体里的错误/警告之后，按
NASM 3.02 口径追加 `... from macro 'm' defined here` 附注，指向每一层
多行宏中**实际产生（或转交）诊断的宏体行**。默认前端 `asm` 与两段
`.pp` 工作流都要生效；主诊断、对象产物、清单链外观与既有
`PP073`/`PP074` 零变化。

## 依据

- ADR-0095 D5：以「链串只有宏名、没有定义位置」为由留下 gap，
  §6 明确「要给宏体诊断补定义处附注需重审 D5」。
- ADR-0098 §1 的 NASM 3.02 实测：主位置在调用行；附注按外层→内层；
  单行宏不附注；附注指向产生（或转交）诊断的宏体行，不是 `%macro`
  指令行；`%line` 已生效时按当时偏移换算。
- 现有代码：`pp_diag_trace()`（`src/preproc.c:732-749`）只有调用点
  回溯；`lang_run.c` 的 remap 钩子只换主位置，没有 trace 钩子；
  `%line` 解析唯一判据是 `lang_srcmark_parse()`。

## 变更级别与理由

L2：新增诊断码 `PP105`（note）、扩展 pp 生成的 `%line` 文本格式，
属于用户可见诊断/生成物契约变化。需 ADR-0098 转 Accepted 且本卡
转 Confirmed 后才能写实现。

## 设计方案（编码前必填）

1. **定义处记录**：
   - `src/macro.h/.c`：`Macro` 增 `char *def_file`（定义时已生效的报告
     文件名），`macro_new()` 保持零初始化，`macro_free()` 释放它。
     不存固定 `def_line`——附注行随宏体行变化。
   - `src/preproc.c` 的 `handle_macro_def()`：`m->def_file = str_dup(file)`；
     这里的 `file` 已是显示名。
2. **pp 阶段附注**：
   - `TraceFrame` 增 `const char *def_file; int def_line;`，三处建帧
     （单行宏 `:1994`、多行宏 `:7264`、`%rep` `:7556`）都显式赋值，
     只有多行宏帧从 `Macro` 拷贝 `def_file`/`def_off`，`def_line` 初始 0。
   - `exec_source()` 每取一行，按 `def_line_nums[ip-1] + def_off`
     刷新当前最内层多行宏帧的 `def_line`（跳过 `%rep` 帧）。外层帧
     停在其调用内层宏的那一行。
   - `pp_diag_trace()` 在现有 `PP073`/`PP074` 之后，沿 `pp->trace`
     **逆序**对 `def_file != NULL && def_line > 0` 的帧发 `PP105`：
     `from macro '%s' defined here`，`col = 0`。
3. **文本后缀**：
   - `marker_defs_text()` 按当前输出行生成
     `"#def" "<name>" "<def_file>" "<def_line>"` 三元组，跟在
     `marker_chain_text()` 后；上限 8 组。
   - `emit_marker()` 写出后缀并把它纳入去重键；无宏帧时输出与改前
     逐字节相同。
4. **lang 阶段附注**：
   - `src/lang_ir.h/.c`：新增 `LangMacroDef`/`LangMacroDefs`，
     `LangSrcMark` 增 `defs`；`lang_srcmark_push()` 多收两个参数并
     深拷数组；`lang_ir_free()` 与 `lang_srcmap_clear()` 释放数组。
   - `lang_srcmark_parse()` 识别 `#def`，校验三个字段与十进制行号，
     形态错误沿用 `LANG_SRCMARK_BAD`/`AS240`；`#def` 不进 `chain`。
   - `src/lang_exec.c`：`exec_src_marker()` 把 `mk.defs` 传给 push。
   - `src/lang_run.c`：`lang_diag_remap()` 命中时存线程局部
     `t_last_mark`；新增 `lang_macro_defs_trace()` 逆序发 `PP105`；
     stream 与 image 两个入口装钩子、所有出口清钩子。
   - `src/diag.c`：`diag_reset()` 清 trace 钩子，避免跨轮残留。
   - `src/diag_codes.def`：新增 `DIAG_CODE(PP105, note, ...)`；
     运行 `tests/gen_diag_codes.py` 重生成 `docs/diagnostics.md`。
5. **兼容**：`#def` 是可选后缀，旧 `%line` 继续可解析；无宏展开的
   `-E` 文本不变；对象产物与三判据的 `EXPECT` 标签不变。

## 允许改动的文件（白名单）

- `src/macro.c` / `src/macro.h`
- `src/preproc.c`
- `src/diag.c` / `src/diag.h`（如需清 hook 的声明）/
  `src/diag_codes.def`
- `src/lang_ir.c` / `src/lang_ir.h` / `src/lang_exec.c` /
  `src/lang_run.c`
- `tests/unit_tests.py` 与受影响的 `tests/golden/expected/*`
- `docs/adr/0098-macro-definition-note.md`（新）/ `docs/adr/README.md` /
  `docs/adr/0095-srcmap-diagnostic-remap.md`（只把 D5 gap 改为已补齐）/
  `docs/diagnostics.md`（生成）/ `docs/plan/roadmap.md` /
  `docs/development-status.md` / `docs/development-log.md`
- `.ai/sessions/`、`.ai/task-cards/TC-134-macro-definition-note.md`

## 明确禁止

- 不改 `AS…`/`PA…`/`EX…`/`LX…`/`PP073`/`PP074` 的码、级别、文案与
  主位置；新附注只能追加，不能替换既有输出。
- 不改对象产物、清单链显示串、三判据 `EXPECT` 标签与 NASM 对拍口径。
- 不把 `PP105` 变成 error/warning，不计入错误/警告数。
- 不新增 CLI/配置选项，不改公共 API（`include/tatum/tatum.h`）。
- 不改 `src/lexer.c`（preproc 侧词法）与 `lang_lexer.*`（ADR-0097 已收口）。
- 不为了附注重写 `%line` 解析：判据仍只有 `lang_srcmark_parse()`。

## 测试计划（先于实现填写）

- 红阶段（新增 `TestMacroDefinitionNote`，旧实现上至少 6 红 2 绿）：
  - `test_basic`：宏体第 2 行出错、第 4 行调用，主诊断在第 4 行，
    `note[PP105]` 在第 2 行。
  - `test_body_line_not_open`：`%macro` 后留空行，出错宏体在第 3 行，
    附注必须指第 3 行而不是 `%macro` 的第 1 行。
  - `test_nested_order`：`inner` 在 `outer` 体内，`PP105` 先指 outer 体内
    调用行 5，再指 inner 体内出错行 2。
  - `test_include`：宏定义在 `defs.inc`，附注文件名是 `defs.inc`。
  - `test_line_marker_at_def`：`%line 100 "virtual.asm"` 在 `%macro` 前，
    附注指 `virtual.asm:102`。
  - `test_line_marker_only_at_call`：附注仍指真实文件名与实际宏体行。
  - `test_single_line_no_note`：`%define` 展开出的错误没有 `PP105`。
  - `test_pp_stage_note`：宏体内 `%fatal` 触发的 pp 阶段错误也带附注。
  - `test_manual_lang_marker`：`--frontend=lang` 吃手写 `%line ... "#def" ...`
    同样发附注。
  - 守卫：对象字节改前改后相同；`--suppress PP105` 后主诊断不变且
    附注消失；`-l` 清单链外观不变。
- 绿阶段：上述全过；`unit_tests.py` 全量、Debug/Release CTest、
  三判据（语法矩阵 / 宏矩阵 / 语料）与七道门禁全绿。
- 防漂移：同一输入上 `AS…` 主位置与 `PP105` 附注位置分别对应调用行与
  定义行；钩子漏清会让下一条诊断多出附注，测试要覆盖连续两次装配。

## 验收

- [x] ADR-0098 已转 Accepted，本卡已转 Confirmed（人工批准）
- [x] 红阶段：新用例在改实现前按预期失败（10 红 1 错，守卫例除外）
- [x] 绿阶段：附注按 NASM 口径输出；主诊断、清单与产物零变化
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据、七道门禁全绿
- [x] `docs/diagnostics.md` 已重生成，码数/调用点计数同步
- [x] 受控文档已升版（ADR 索引、0095 gap 注、路线图、状态、日志）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- `docs/adr/README.md`：登记 ADR-0098 并升版。
- `docs/adr/0095-srcmap-diagnostic-remap.md`：D5 的 gap 改为
  「已由 TC-134 补齐」，复审触发条件相应收窄。
- `docs/plan/roadmap.md` §12：删去宏定义处附注 gap，改为已落地。
- `docs/development-status.md` / `docs/development-log.md`：指标与编年。

## 实际改动 / 偏离项（2026-11-25T17:54:42+08:00）

- `src/macro.{c,h}`：`Macro` 加 `def_file`（owns）与 `def_off`；
  `macro_new()` 零初始化，`macro_free()` 释放。
- `src/preproc.c/.h`：`PP` 加 `last_marker_defs`；`MacroFrame` 加
  `def_file_copy`；`TraceFrame` 加 `def_file`/`def_off`/`def_line`；
  `exec_source()` 逐行刷新最内层多行宏帧坐标；`pp_defs_trace_rev()`
  由外向内发 `PP105`；`marker_defs_text()` 写 `#def` 后缀并纳入去重键。
- `src/diag.{c,h}` / `src/diag_codes.def`：新增 `PP105` 与
  `diag_get_remap()`；`diag_reset()` 一并清 trace 钩子。
- `src/lang_ir.{c,h}` / `src/lang_exec.c` / `src/lang_run.c`：
  `LangMacroDefs` 与 `#def` 解析、线程局部 active mark、`PP105` 钩子；
  exec 阶段借走 trace 槽时由 `exec_trace()` 兜底发附注。
- `tests/unit_tests.py`：新增 `TestMacroDefinitionNote` 11 例；
  `tests/golden/expected/line_markers.asm` 三处 `%line` 补 `#def`；
  `tests/unit/test_directives.c` 七处期望补 `PP105` 与 note 计数。
- 产物侧 `docs/diagnostics.md` 与 `src/diag_codes_table.h` 由
  `tests/gen_diag_codes.py` 重生成。
- **偏离**：`#def` 是 `%line` 的可选扩展后缀，旧格式继续可解析；
  路径含引号或控制字符不转义（与既有文件字段同口径）；超过 8 层
  多行宏链触发 ADR-0098 §5 复审线。未改公共 API、CLI 与主诊断。
