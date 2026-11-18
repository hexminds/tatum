---
card_id: TC-036
title: `#const` 作用域查找的规模化（小作用域线性、大作用域哈希）
level: L2
status: Confirmed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0035]
related_task: [P8]
related_inv: [INV-01]
---

# TC-036 `#const` 作用域查找的规模化

> **定为 L2 的依据**（`change-control.md` §1）：①数据结构——`Scope` 增
> 开放寻址索引（`ScopeSlot *tab` + `nbuckets`），生命周期挂到
> `scope_init`/`scope_free`；②前端主流程——`scope_lookup`/`scope_find`/
> `scope_has_local`/`scope_define` 四个函数的查找算法替换。
> 解析结果与产物**零变化**。

## 目标（ADR-0035 D1–D3）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| `n > 16` 的作用域查找 | 线性扫全部绑定 | 开放寻址索引（32 槽起、装载因子 0.7 翻倍） |
| `n <= 16` 的作用域查找 | 线性扫 | 不变（不建表，免一次 malloc） |
| 沿父链 | 每层线性 | 每层各自决定（有表走哈希、没表线性） |

## 不变式

1. **解析结果不变**：同作用域唯一（`scope_define` 仍拒绝重复）、就近遮蔽
   语义不变、`#local` 新鲜名与宏帧互不干扰。
2. **小作用域零开销**：`n <= 16` 不分配索引（宏/表达式调用帧是 1–5 项）。
3. **表项不复制名字**：`ScopeSlot.name` 指向 `Binding.name`；`slot` 是
   `v[]` 下标，`v` 的 realloc 不影响索引。
4. **不做**（ADR-0035 D4）：父链扁平化、宏名查找哈希、`decl_find`。

## 改动清单

- `src/lang_exec.c`：
  - `ScopeSlot`/`Scope.tab`/`Scope.nbuckets`；`scope_hash`（FNV-1a）、
    `scope_tab_grow`、`scope_tab_build`、`scope_tab_put`、`scope_tab_find`。
  - `scope_init`/`scope_free` 增索引的零初始化与释放。
  - `scope_lookup`/`scope_find`/`scope_has_local`：有表走哈希，无表线性。
  - `scope_define`：追加后维护索引，第 17 项起建表。
- `tests/unit/test_lang_exec.c`：大作用域（>16 常量）的查找与重复定义回归、
  嵌套遮蔽回归、`#local` 新鲜名仍生效。
- 文档：ADR-0035 与索引、FR-84、`07-traceability`、
  `development-{status,log}`、`plan/roadmap.md`、`.ai/sessions/`。

## 验收

- [ ] 全量 ctest Debug/Release 232/232（解析结果零变化的直接证据）。
- [ ] 同一语料 stash 前后各测：16k 常量从 ~0.71s 降到亚秒级以下。
- [ ] 五道文档门禁全绿。
