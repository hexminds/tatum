---
card_id: TC-035
title: 清单交叉引用的规模化（(名字,行) 哈希集 + 排序分组）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0034]
related_task: [P8]
related_inv: [INV-01]
---

# TC-035 清单交叉引用的规模化

> **定为 L2 的依据**（`change-control.md` §1）：①数据结构——`Asm` 新增一张
> 开放寻址哈希表（`XrefSlot *` + 槽数），生命周期挂到 `asm_init` /
> `asm_dispose`；②汇编器主流程——`asm_note_ref` 的去重算法与
> `render_listing_symbols` 的聚合算法两处替换。清单产物**逐字节不变**。

## 目标（ADR-0034 D1–D3）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| `(名字,行)` 去重 | 每条引用线性扫已收集表，O(R²) | FNV-1a 开放寻址哈希集，O(1) 摊销 |
| 渲染期按符号聚合 | 每条引用线性扫聚合表，O(R·U) | 下标数组按 `(名字,行)` 排序 + 一次分组，O(R log R) |
| 聚合内行号去重 | 每组线性扫行号 | 由 D1 的全局去重 + D2 的排序键保证，删掉 |
| 聚合排序 | 插入排序 O(U²) | `qsort`，键 `(最小行, 首次引用序)` |

## 不变式

1. **清单产物逐字节不变**：`golden_lang_listing`、单测里的行号与顺序断言
   一条都不改。
2. **顺序语义不变**：聚合按最小引用行升序，同最小行按**首次引用序**；
   组内行号升序。
3. **不开 `-l` 零成本**：`asm_note_ref` 仍以 `want_list` 早退，哈希表不分配。
4. **`#lambda`/`asm_eval` 的调用点不变**：只在 `asm_note_ref` 内部换算法。
5. **不做**（ADR-0034 D4）：名字驻留、`; symbols` 段渲染、字节列渲染。

## 改动清单

- `src/lang_asm.c`：
  - `XrefSlot`/`XrefHash`（开放寻址，(名字指针, 行号, hash)，初始 256、
    装载因子 0.7 翻倍）；`xref_hash_free` 只释放槽数组，名字归 `xrefs[]`。
  - `asm_note_ref`：先查表，未命中才追加 `XrefRec` 并登记槽。
  - `asm_init`/`asm_dispose`：表的初始化与释放。
  - `render_listing_symbols`：聚合改「下标数组排序 + 分组」；聚合排序改
    `qsort`（键 `(min_line, first_seen)`）；删掉组内行号查重与逐组 `qsort`。
- `tests/unit/test_lang_asm.c`：大规模 xref 的顺序与去重回归（同一行引用
  两个符号的并列顺序、重复引用不重复出现、组内行号升序）。
- 文档：ADR-0034 与索引、FR-83、`07-traceability`、`design-object-files.md`
  （若清单段有描述）、`development-{status,log}`、`plan/roadmap.md`、
  `.ai/sessions/`。

## 验收

- [x] 清单产物逐字节不变（golden + 既有断言零修改）。
- [x] 同一语料 stash 前后各测：10 万引用的 xref 开销从 ~10.7s 降到亚秒级。
- [x] 全量 ctest Debug/Release 232/232。
- [x] 五道文档门禁全绿。

## 验证记录

**实测环境**：Release（`temp/build-rel`），三次取最小。语料是 `L_i: nop` +
`jmp L_i` 各 N 组（引用能就地解析、全部进 `asm_note_ref`，是去重路径的最坏
情况）；对照组是同一语料**不开** `-l`。改前数字在动代码之前测得。

| 引用数 | 改前 xref 开销 | 改后 xref 开销 | 变化 |
| --- | --- | --- | --- |
| 25 000 | 0.733s | **0.052s** | −93% |
| 50 000 | 2.766s | **0.104s** | −96% |
| 100 000 | 10.658s | **0.212s** | −98% |

改前「规模 ×2 → 时间 ×3.9」（二次），改后「×2 → ×2」（线性）。

**产物零变化**：`golden_lang_listing` 与既有行号断言一条未改；三档语料的
清单文件大小逐档一致（4264 / 8561 / 17350 KiB）；全量 ctest Debug/Release
各 232/232。

**新增测试**：`test_lang_asm` 三组——①同一行引用两个符号时按首次引用序并列
（`dw A-B` 后 A 在 B 前）；②同一行重复引用（`dw C-C`）只记一次；③400 条
引用跨过初始 256 槽，翻倍重挂链后首尾项都在。8094 → **8106** 项检查。

**门禁**：`check_docs`、`gen_test_docs --check`、`check_doc_cpu_names`、
`check_insn_tables`、`doc_version --check` 全绿。
