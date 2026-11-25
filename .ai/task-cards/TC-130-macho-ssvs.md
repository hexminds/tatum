---
card_id: TC-130
title: Mach-O %pragma macho subsections_via_symbols 与跳转短形择优
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-25
related_adr: [ADR-0094, ADR-0074, ADR-0078, ADR-0091, ADR-0071]
related_task: [TC-127, TC-129]
related_inv: [INV-01]
---

# TC-130 Mach-O `%pragma macho subsections_via_symbols`

## 目标

在 `--syntax=nasm` + `-f macho32|macho64` 下接受
`%pragma macho subsections_via_symbols`：把头 `flags` 置
`MH_SUBSECTIONS_VIA_SYMBOLS`（`0x2000`），并按 NASM 语义**同时关闭跳转
短形择优**（所有 `jmp`/`jcc` 走近形，显式 `short`/`near`、`call`、
`loop`/`jcxz` 与立即数择优不变）。命名空间须与当前格式匹配，非 macho
格式静默无效。默认 tatum 方言、`bin`、ELF/COFF 产物的字节零变化。

## 依据

- 事实取证：ADR-0094 §2（NASM 3.02 实测头标志、命名空间矩阵、跳转编码
  表、`no_dead_strip` 恒报错）。
- 决策与理由：ADR-0094 D1–D6。
- 防漂移：`tests/unit_tests.py` 解析 mach 头 flags 与 `__text` 字节，断言
  与 NASM 实测的黄金字节一致；预处理器层另测 `PP104` 与静默路径。

## 变更级别与理由

L2：改语言可见行为（新 pragma 语义）与产物字节（跳转编码），并新增一条
诊断码。需 Accepted ADR（ADR-0094）与 Confirmed 本卡后方可写实现。

## 设计方案（编码前必填）

1. **改动点与文件**：
   - `src/pragma.h`（新）：`TatumPragmas { bool macho_subsections_via_symbols; }`。
   - `src/preproc.h/.c`：`PP` 增 `TatumPragmas *pragmas` 与
     `pp_set_pragmas()`；`handle_pragma()` 增 macho 分支（命名空间
     `macho`/`macho32`/`macho64` 且与 `pp->ofmt` 匹配才置位，子指令
     `subsections_via_symbols` 大小写不敏感；多余实参报 `PP104`）；
     `run_stream_into()` 多一个 `TatumPragmas *` 出参，`run_pipeline()`
     持有并把结果交给 `lang_run_stream()`。
   - `src/lang_run.h/.c`：`lang_run_stream()` 多一个
     `const TatumPragmas *`；写进 `LangAsmOptions`。
   - `src/lang_asm.h/.c`：`LangAsmOptions` 增
     `macho_subsections_via_symbols`；`lang_asm_assemble()` 置
     `obj->macho_subsections_via_symbols`，并把 `branch_near[]` 初值由 0
     改为 1（关掉短形择优）。
   - `src/lang_obj.h/.c`：`LangObj` 增 `macho_subsections_via_symbols`；
     `macho_write()` 的头 flags 由常量 0 改为按该字段写 `0x2000`。
   - `src/diag_codes.def`：新增 `PP104`。
2. **取向**：pragma 是全局开关（NASM 实测与位置无关）；起作用的前提是
   当前格式为 macho32/macho64；`MACHO_SECTIONS...` 只置一位、重复幂等。
3. **兼容性与影响面**：不写该 pragma 时所有路径零变化（`branch_near`
   初值仍是 0、头 flags 仍是 0）；`-E`/`-l`/`--emit-asm` 不受影响；默认
   方言里 `%pragma` 语义不变。
4. **被否决的方案与理由**：只补头标志（跳转字节全错，ADR-0094 §4 A）；
   lang 阶段重扫 `%pragma`（B）；全局变量（C）；借行标记携带（D）；
   复刻 `no_dead_strip`（E）；整份关松弛（F）。
5. **验证方式**：`tests/unit_tests.py` 新增四组用例——头 flags 与
   `__text` 黄金字节（macho64/macho32）、命名空间/格式矩阵（含 elf64 与
   bin 静默无效）、`PP104`、空 pragma 静默；再跑三判据与七道门禁。

## 允许改动的文件（白名单）

- `src/preproc.c` / `src/preproc.h` / `src/pragma.h` /
  `src/lang_run.c` / `src/lang_run.h` / `src/lang_asm.c` /
  `src/lang_asm.h` / `src/lang_obj.c` / `src/lang_obj.h` /
  `src/diag_codes.def`（生成物由脚本重生成，不手改）
- `tests/unit_tests.py`
- `docs/adr/0094-macho-subsections-via-symbols.md` / `docs/adr/README.md` /
  `docs/adr/0074-nasm-syntax-mode.md` / `docs/syntax-v0.1.md` /
  `docs/design-object-files.md` / `docs/plan/roadmap.md` /
  `docs/development-status.md` / `docs/development-log.md` /
  `docs/comparison/nasm-macro-gap-2026-11.md`
- `.ai/sessions/` / `.ai/task-cards/TC-130-macho-ssvs.md`

## 明确禁止

- 不改默认 tatum 方言的 `%pragma` 语义与既有 `PP088` 口径。
- 不改 `bin`/`elf32`/`elf64`/`win32`/`win64` 的任何字节。
- 不改 `-O` 开关（ADR-0091）的既有行为；`-O0`/`-O1` 仍报 `CL022`。
- 不手改 `src/diag_codes_table.h` / `docs/diagnostics.md` 生成物。
- 不为 `no_dead_strip` / 空 `%pragma macho` 造语义（ADR-0094 D5）。

## 测试计划（先于实现填写）

- 红阶段：`test_pragma_macho_ssvs_flags`（头 flags 0x2000）、
  `test_pragma_macho_ssvs_jumps`（`E9`/`0F 8x` 黄金字节）、
  `test_pragma_macho_ssvs_scope`（elf64/bin 静默无效、命名空间不匹配无
  效果）、`test_pragma_macho_ssvs_bad_arg`（`PP104`）四例；当前实现
  flags 为 0、跳转为短形、多余实参静默，必然失败。
- 绿阶段：macho64/macho32 的 flags 与 `__text` 与 ADR-0094 §2.1/§2.4 的
  实测逐字节一致；显式 `jmp short` 仍 `EB`、`call` 仍 `E8`、`loop` 仍 `E2`。
- 失败路径：`%pragma macho subsections_via_symbols 1` 报 `PP104`、退出码
  非 0、不产对象；空 `%pragma macho` 静默通过（登记 gap）。

## 验收

- [x] 红阶段：新用例在改实现前失败（旧二进制四例全失败）
- [x] 绿阶段：新用例通过，既有 Mach-O/ELF 用例零变化
- [x] 完整验证：Debug/Release CTest、`unit_tests.py`、三判据与七道门禁全绿
- [x] 受控文档已升版（ADR-0094 Accepted、索引、0074/语法/对象格式/
      路线图/状态/日志/对照文档）
- [ ] 提交信息含 type 前缀与编号锚点（待用户授权）

## 需要同步的文档

- [x] `docs/adr/0074-nasm-syntax-mode.md` §4.2 的 `%pragma` 行改写
- [x] `docs/syntax-v0.1.md` §9.5 的 `%pragma` 段落
- [x] `docs/design-object-files.md` 的 Mach-O 头 flags
- [x] `docs/plan/roadmap.md` §12 P16 缺口表
- [x] `docs/development-status.md` / `docs/development-log.md`

## 实际改动 / 偏离项（完成后填写）

- 代码：`src/pragma.h`（新，`TatumPragmas`）；`src/preproc.{c,h}`
  （`PP.pragmas` + `pp_set_pragmas`、`pragma_ns_is_macho`、
  `handle_pragma_macho`、`run_stream_into` 多一个出参、`run_pipeline`
  持有并转交）；`src/lang_run.{c,h}`（`lang_run_stream` 多一个
  `const TatumPragmas *`）；`src/lang_asm.{c,h}`
  （`LangAsmOptions.macho_subsections_via_symbols`、`branch_near`
  初值、`obj->macho_subsections_via_symbols`）；`src/lang_obj.{c,h}`
  （`LangObj` 字段、`MACHO_MH_SUBSECTIONS_VIA_SYMBOLS`、头 flags 写入）；
  `src/diag_codes.def`（`PP104`）。
- 测试：`tests/unit_tests.py` 四例 + `_macho_flags`/`_macho_text` 辅助；
  全量 289 → **293**。
- 验证：Debug/Release CTest 各 280/280；语法矩阵 117（95 same / 2 gap /
  0 diff）、宏矩阵 186（183 same / 静默差 0）、语料 71/71；与 NASM 3.02
  的 13 条探针按 flags/节/符号三项比对全同；门禁全绿（148 份文档 /
  2871 处引用 / 94 ADR、490 码 / 801 覆盖）。
- 偏离项：
  - `no_dead_strip` 与空 `%pragma macho` 不造语义（3.02 恒报错 / 崩溃，
    ADR-0094 D5）。
  - pragma 与 `--syntax` 正交：默认方言里写它同样生效（ADR-0094 D3
    补充段），不写它时任何方言产物零变化。
  - macho32 的 `call extern` pc 相对加数与 NASM 不同，属 `obj32_struct.py`
    早已登记的既有差异，与本卡无关。
- 未提交：等待用户授权。
