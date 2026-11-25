---
card_id: TC-131
title: 诊断位置的源映射（修 BUG-025：lang 阶段的行号/文件归属）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-25
related_adr: [ADR-0095, ADR-0063, ADR-0064, ADR-0071, ADR-0072]
related_task: [TC-114, TC-108]
related_inv: [INV-01]
---

# TC-131 诊断位置的源映射（BUG-025）

## 目标

让默认前端（`--frontend=asm` / `-a`）的 lang 阶段诊断报**源坐标**：
`AS…`（257 码）/`PA…`（23 码）/`EX…` 的位置从「中间流行号」换成源行，
`%include` 内错误从主文件名换成被包含文件名。`--frontend=lang` 与产物的
字节零变化。

## 依据

- 缺陷与根因：`.ai/bug-log.md` BUG-025（2026-11-23 登记，未修）。
- 实测四方证据：ADR-0095 §2（exec / parse / `%include` / 宏体四个场景的
  现状与真值，含 NASM 3.02 的主位置口径）。
- 决策与理由：ADR-0095 D1–D6（diag 单一关口、建表前移、共享解析器、
  位置口径、链留白、`LX…` 不在范围）。

## 变更级别与理由

L2：改默认前端**所有**诊断的位置（用户可见），不碰产物字节、不新增诊断
码。需 Accepted ADR（ADR-0095）与 Confirmed 本卡后方可写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/diag.h/.c`：新增 `DiagRemapFn` 与 `diag_set_remap()`（线程局部，
     与 `diag_set_trace()` 同款）；`report()` 在归一化码之后、抑制判定之前
     调用它替换 `file`/`line`/`col`；`diag_reset()` 一并清除钩子。
   - `src/lang_ir.h/.c`：新增 `lang_srcmark_parse()`（`LangSrcMarkStatus`
     + 结构化的 `LangSrcMark` 输出 + 出错记号下标 + 现成的错误文案），
     八条 `AS240` 文案搬进来**逐字不变**。
   - `src/lang_exec.c`：`exec_src_marker()` 改为调用共享解析器，
     `BAD` 时照旧 `exec_fail(… "AS240" "%s")`；**删掉
     `lang_srcmap_push()`**（表不在这里建）。
   - `src/lang_run.c`：`lang_ir_init()` 提前到 parse 之前；`lang_lex`
     成功后建表（按行扫记号，行首 `%`+`line` 即标记；遇 `BAD` 停止建表）；
     装 remap 钩子（`user` 指向 `ir.srcmap`）；出口清除。
2. **取向**：判据只有一份——建表与 exec 都走 `lang_srcmark_parse()`；
   `file`/`line` 全取标记值；`in_macro` 为真时列号置 0 不打印；
   表空/行号 ≤ 0/标记不可解析之后一行一律不映射（原样上报）。
3. **兼容性与影响面**：`--frontend=lang` 的普通输入表为空 → 零变化；
   `-l` 清单本就走表 → 逐字节不变；`--emit-asm`/`--dump-tokens` 不变；
   `PP…`/`CL…` 诊断（pp 与 CLI 阶段）不在钩子存活期，位置不变。
4. **被否决的方案与理由**：见 ADR-0095 §4（逐调用点改 / 只修 exec /
   文本扫描 / pp 旁路交接 / 行号插值 / 顺带印链串）。
5. **验证方式**：`tests/unit_tests.py` 新增 7 组用例（见「测试计划」）；
   再跑三判据、Debug/Release CTest 与七道门禁。

## 允许改动的文件（白名单）

- `src/diag.c` / `src/diag.h` / `src/lang_ir.c` / `src/lang_ir.h` /
  `src/lang_exec.c` / `src/lang_run.c`
- `tests/unit_tests.py`
- `docs/adr/0095-srcmap-diagnostic-remap.md` / `docs/adr/README.md` /
  `docs/adr/0063-listing-macro-origin.md`（D4 补一句「诊断也查表」）/
  `docs/diagnostics.md`（位置口径）/ `docs/plan/roadmap.md` /
  `docs/development-status.md` / `docs/development-log.md` /
  `.ai/bug-log.md`（BUG-025 结案）
- `.ai/sessions/` / `.ai/task-cards/TC-131-srcmap-diag-remap.md`

## 明确禁止

- 不改任何产物的字节（`-f bin|elf32|elf64|win32|win64|macho32|macho64`）。
- 不改 `PP…`/`CL…`/`DS…` 诊断的位置与文案。
- 不新增诊断码，不改 `AS240` 的八条文案。
- 不做 `LX…`（词法）位置的映射（ADR-0095 D6）。
- 不把链串印进诊断（ADR-0095 D5）。
- 不改 `-l` 清单与符号表/xref 的既有行号（它们已经查表）。

## 测试计划（先于实现填写）

- 红阶段：
  - `test_asm_frontend_exec_position`：`temp/srcmap/ln3.asm`（3 行）报
    `AS198` 的位置是 `:3:1`（现状 `:6:1`）。
  - `test_asm_frontend_parse_position`：`q3.asm` 的 `PA011` 是 `:2:1`
    （现状 `:4:1`）。
  - `test_asm_frontend_include_file`：`m.asm` + `inc/sub.asm` 报
    `inc/sub.asm:1:1`（现状 `m.asm:2:1`）。
  - `test_asm_frontend_macro_position`：宏体错误报调用行且**不带列号**
    （`mac.asm:5: error[…]`，现状 `:4:5`）。
  - `test_asm_frontend_rep_column`：顶层 `%rep` 体内的错误**保留列号**
    （`in_macro` 为假）。
  - `test_asm_frontend_stdin_position`：同样的源走 stdin 也映射
    （中间流一样带标记）。
- 绿阶段：上述 6 例全过；`--frontend=lang` 喂同一份源的 `AS198` 位置
  **与改前逐字节相同**（`test_lang_frontend_position_unchanged`）。
- 防漂移：`test_listing_matches_diag` —— 同一份输入，`-l` 清单里的行号
  与诊断里的行号必须一致（建表与 exec 判据漂移即失败）。
- 回归：`-l` 清单 golden 逐字节不变；`--line-markers` 产物喂回
  `--frontend=lang` 的诊断位置与 `--frontend=asm` 一致。

## 验收

- [x] 红阶段：新用例在改实现前失败（`git stash` 掉 src 后 6 例全红）
- [x] 绿阶段：新用例通过，`-l` 清单与产物字节零变化（C 单测 8918 项全过）
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版（ADR-0095 Accepted、索引、0063 补注、diagnostics、
      路线图、状态、日志、BUG-025 结案）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/diagnostics.md`：重生成时同步（调用点 801 → 793）
- [x] `docs/adr/0063-listing-macro-origin.md` D4：补「诊断出口也查表
      （TC-131）」一句，避免读者以为只有清单查表
- [x] `docs/plan/roadmap.md` §12 持续项：`LX…` 与「宏定义处附注」两条 gap
- [x] `docs/development-status.md` / `docs/development-log.md`
- [x] `.ai/bug-log.md` BUG-025 → 已修（指向本卡）

## 实际改动 / 偏离项（完成后填写）

> 本轮选项卡片未返回选择（交互结束）。按用户既有约定「卡片未被选 ≠ 拒绝」，
> 以**完整实现**推进；如需收窄范围可回退到「只修 exec/asm」的口径（把
> `lang_srcmap_build()` 的调用从 parse 之前挪到 exec 之前即可）。

- 代码：`src/diag.{c,h}`（`DiagRemapFn` / `diag_set_remap()`；
  `report()` 在码归一化之后、抑制判定之前调用；`diag_reset()` 一并清除）；
  `src/lang_ir.{c,h}`（`lang_srcmark_looks_like()`、`lang_srcmark_parse()`
  ——`AS240` 八条文案的唯一出处、`lang_srcmap_build()`）；
  `src/lang_exec.c`（`exec_src_marker()` 退化为校验 + `own_srcmap` 兜底
  建表；`Exec` 增一个 bool）；`src/lang_run.c`（`lang_ir_init()` 提前、
  lex 后建表、装/清钩子，`lang_run_stream` 与 `lang_run_image` 两处）。
- 测试：`tests/unit_tests.py` 新增 `TestDiagSourceMap` 共 10 例并注册进
  套件表；全量 293 → **303**。
- 验证：红阶段（`git stash` 掉 src 重建）6 例全红、4 例「不变」守卫本就
  该绿；绿阶段全过。Debug/Release CTest 各 280/280；语法矩阵 117（95
  same / 2 gap / 0 diff）、宏矩阵 186（183 same）、语料 71/71；七道门禁
  全绿（149 份文档 / 2899 处引用 / 95 ADR；490 码 / 793 调用点）。
- 偏离项：
  - **诊断调用点 801 → 793**（`exec_src_marker()` 的 8 条 `exec_fail` 折成
    1 条）；覆盖率仍 100%，码数不变。
  - **exec 保留兜底建表**：删掉它会让 C 单测里 17 处清单断言全红
    （「产出的 IR 总带位置表」是 `lang_exec()` 的契约）。生产路径仍是
    lang_run 的预建，不会重复建表。
  - 两条 gap：`LX…`（词法在表建好之前跑）与 NASM 的「宏定义处」附注
    （链里没有定义位置）。
- 未提交：等待用户授权。
