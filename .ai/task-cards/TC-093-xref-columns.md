---
card_id: TC-093
title: 清单交叉引用精确到列
level: L2
status: Done
owner: funnyddq
created: 2026-11-21
related_adr: [ADR-0062, ADR-0028, ADR-0034]
related_task: [TC-029, TC-091]
related_inv: []
---

# TC-093 清单交叉引用精确到列

## 目标

`-l` 的 `; xref` 只给行号（ADR-0028 §5 的「不覆盖」项）。一行里出现多个
引用时定位不到具体位置（`db msg - start` 两个符号都在同一行）。本卡把列号
补进引用记录并印出来，格式按 ADR-0062 D1 定为 `行:列`。

## 依据

- ADR-0062（Accepted，2026-11-21；D1 格式、D2 列号语义、D3 去重键、D4 排序、
  D5 内存、D6 不兼容范围、D7 仍不覆盖）
- ADR-0034 D1/D2/D3（去重表、分组后组内已升序、聚合排序的第二键）
- `LangExpr` 本来就带 `col`（诊断用的就是它），数据在手边

## 变更级别与理由

L2：改 `-l` 的生成物契约（`refs` 列的格式），按 `process/change-control.md`
§1 要 ADR + 任务卡。ADR-0062 已 Accepted。

## 实现要点

1. `XrefRec` / `XrefSlot` 各加 `int col`；`xref_hash()` 多混入 `col`。
2. `asm_note_ref()` 加 `col` 参数，去重键改 `(名字, 行, 列)`；唯一调用点
   `asm_eval()` 的 `LANG_EXPR_IDENT` 分支传 `e->col`。
3. `XrefOrder` 加 `col`，`xref_order_cmp` 扩成 `(名字, 行, 列)`。
4. `XrefAgg.lines` → `XrefPos *refs`（`{int line; int col;}`），
   `xref_agg_cmp` 按 `refs[0]` 的 `(行, 列)`。
5. 渲染 `%d:%d`；释放改 `free(aggs[k].refs)`。

## 验收

- 单引用 / 多行引用 / 同行两处引用（`db msg - msg` → `4:x, 4:y`）三种场景；
- 列号取**标识符**的起始列（`mov cx, msg + 1` 记 `msg` 的列）；
- 聚合排序在同最小行时仍确定（ADR-0034 D3 回归）；
- golden `lang_listing.lst` 重生成，diff 只出现在 `; xref` 的 `refs` 列；
- 单测原有 xref 断言改成带列；Debug/Release ctest 各 262/262；七道门禁全绿；
- `syntax` §9.7、手册 md/tex、FR 与 traceability 同步。

## 实际改动 / 偏离项（完成后填写）

**改动**：`src/lang_asm.c` 的 `XrefRec`/`XrefSlot`/`XrefOrder` 各加
`int col`；`xref_hash(name, line, col)` 末尾多混一次 `col`；
`asm_note_ref()` 加 `col` 参数、去重条件补 `&& col`，唯一调用点
`asm_eval()` 的 `LANG_EXPR_IDENT` 分支传 `e->col`；`xref_order_cmp` 三级
比较、`xref_agg_cmp` 在最小行相同时再比列；`XrefAgg.lines` → `XrefPos *refs`
（`{int line; int col;}`），渲染 `%d:%d`、释放改 `free(aggs[k].refs)`。
`tests/unit/test_lang_asm.c` 三处断言（16 位 bin 的 `4:13`；ADR-0034 规模化
测试的 `A 5:8, 6:8` / `B 5:12` / `C 7:8, 7:12`，并把该测试注释的性质②
从「同行多次只记一次」改成「同行多处按列各记一条」）；golden
`lang_listing.lst` 重生成。

**偏离：无**。实现要点 1–5 按卡落地。一处实现备注：`xref_order_cmp` 里行号
不同时**先短路返回**、行号相同才比列（没有把列差直接接在行差后面）——行已
决定次序时列号无意义；写成「先比列」会被 ADR-0034 D3 的规模化测试抓到。

**测试计数 8657 → 8656（变少）**：删掉的是
`CHECK(xref && strstr(xref, "7, 7") == NULL)`——「`dw C - C` 不该出现两个 7」
是**旧口径的反例**，新口径下它本该出现，已换成正面断言
`"C                 7:8, 7:12\n"`。改口径时旧断言要跟着翻面，不能只删。

**手测**（两段式：`--frontend preproc` 出 `.pp`，再 `--frontend lang` 带 `-l`）：

```
; xref (2)              ; xref (1)
symbol  refs            symbol  refs
msg     5:8             C       3:8, 3:12
start   5:14
```

左边是 `db msg - start`（同一行两个不同符号，各记各的列）；右边是
`dw C - C`（同一符号同一行两处，按列各记一条）。

**验证**：golden diff 只有一行（`msg 6` → `msg 6:13`）；Debug/Release ctest
各 **262/262**；七道门禁全绿（`check_docs` 115 docs / 2001 id refs / 62 ADRs）；
`syntax` §9.7、手册 md/tex、FR-92、traceability、`development-{status,log}`
同步。
