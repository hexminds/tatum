---
card_id: TC-118
title: `-f bin` 多节按 NASM 对齐拼接
level: L2
status: Done
owner: funnyddq
created: 2026-11-23
completed: 2026-11-23
related_adr: [ADR-0082, ADR-0074, ADR-0054, ADR-0060]
related_task: [TC-109]
related_inv: [INV-01]
---

# TC-118 `-f bin` 多节按 NASM 对齐拼接

## 目标

消掉 `nasm_syntax_matrix` 唯一的 `diff:bin-section-align`：在
`--syntax=nasm -f bin` 下按 NASM 3.02 的节对齐语义拼接多个节，逐字节
相同。默认 tatum 方言仍保持紧排，对象格式不受影响。

## 依据

- 事实与源码取证：ADR-0082 §2（NASM 3.02 `output/outbin.c` 与本机
  `temp/tc118/probe_section_align.py` 实测）。
- 决策与理由：ADR-0082 D1–D6。
- 防漂移：`tests/compare_nasm/nasm_syntax_matrix.py` 删除
  `bin-section-align` 的 `diff:` 登记，并新增显式对齐、节序、`org`、
  空节与 `.bss` 正例；未登记的新用例按 `same` 判。

## 方案

| 项 | 落点 |
| --- | --- |
| 预建默认 `.text` | `asm_init()` 在 nasm+bin 下先 `sec_ensure(".text")` 并设为当前节 |
| 节属性 | `sec_ensure()` / `asm_section()` 在 nasm+bin 下默认 `align=4`；`.bss` 标 nobits；显式 `align=` 生效 |
| 布局字段 | `LangObj` 增 `bin_section_align` 与 `org_base`，`asm_finalize_obj()` 按 nasm+bin 填写 |
| bin 拼接 | `lang_obj_write_bin()` 按节对齐写零填充，跳过 nobits 与零长节，按节大小推进游标 |
| 清单 | 节内字节统计不变；节间零填充不挂到任何语句 |
| 诊断 | 不新增码，沿用 `AS147` / `AS148` / `AS153` |

## 影响文件

- `src/lang_obj.h` / `src/lang_obj.c`：布局字段与 bin writer
- `src/lang_asm.c`：默认节、bin 节默认属性、finalize 传参
- `tests/compare_nasm/nasm_syntax_matrix.py`：删 1 条 `diff`，加正例
- `tests/unit/test_lang_obj.c` / `tests/unit/test_lang_asm.c`：writer 与
  nasm+bin 语义用例
- `docs/adr/0074-nasm-syntax-mode.md`：§4 的偏离登记改为已解决
- `docs/plan/roadmap.md`、`docs/development-status.md`、
  `docs/development-log.md`、`docs/adr/README.md`

## 验收

- `nasm_syntax_matrix`：无 `diff` / `gap` 漂移，`bin-section-align` 及新增
  正例全部 `same`；`EXPECT` 零不符。
- `nasm_macro_matrix`（186 条）与 `nasm_corpus_syntax`（71/71）不退化。
- Debug/Release CTest 280+（新增用例后按实际计数）全绿；
  `tests/unit_tests.py` 全绿；七道文档门禁全绿。
- 不新增诊断码，诊断覆盖表保持 479 / 754。

## 不做

- `start=` / `follows=` / `vfollows=` / `valign=` 等 NASM bin 高级节属性。
- 让默认 tatum 方言接相同的节对齐（会改既有字节）。
- 改 `$$`、清单 xref 或统计的既有定义。
- 把 `temp/tc118/` 的取证脚本提交为常设测试；常设判据统一放矩阵与单测。
