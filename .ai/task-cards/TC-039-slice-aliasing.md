---
card_id: TC-039
title: 记号数组改为切片别名（AST 别名词法向量、IR 别名 AST）
level: L2
status: Completed
owner: funnyddq
created: 2026-11-19
related_adr: [ADR-0038]
related_task: [P14]
related_inv: [INV-01]
---

# TC-039 记号数组改为切片别名

> **定为 L2 的依据**（`change-control.md` §1）：①数据结构——`LangStmt.u.raw` 与
> `LangIrStmt` 增加 `owned` 标志、`LangModule` 接管词法向量；②前端主流程——
> `lang_parse` 的参数从 `const LangTokVec *` 改为接管的 `LangTokVec *`，
> 释放顺序成为契约。语言可见行为、字节、诊断、清单**零变化**。

## 目标（ADR-0038 D1–D5）

| 项 | 改动前 | 改动后 |
| --- | --- | --- |
| AST 普通语句的记号 | 每条语句复制一份（27.6 MB）+ 一个数组（≈22 MB） | 记录 `(start, len)` 切片，指向模块拥有的词法向量 |
| 词法向量容量 | 2 的幂倍增（115 万记号 ⇒ 2.09 M 槽 ≈ 50 MB） | **不改**：精确收缩实测零收益（ADR-0038 D2，WSS 只统计触碰过的页） |
| IR 语句的记号 | 每条语句复制一份（27.6 MB） | `subst_tokens` 未改动时沿用 AST 切片 |
| 所有权表达 | 「谁分配谁释放」 | `LangStmt.u.raw.owned` / `LangIrStmt.owned` |

## 不变式

1. **产物零变化**：字节、诊断文案、`--dump-tokens`、`--emit-asm` 渲染、清单、
   xref 全不变；golden 与单测期望一条不改。
2. **生命周期**：`LangModule.toks` 晚于 AST 与 IR 释放；`owned == false` 的
   记号数组**不得** `free`。
3. **`lang_parse_stmt_tokens` 自己复制**：它的切片指向调用方的临时缓冲，
   必须 `owned = true`（宏的语句实参走这条路）。
4. **不做**（ADR-0038 §3）：语句数组 arena、源码缓冲区切片、解析期直出 IR。

## 改动清单

- `src/lang_ast.h`：`LangModule` 增 `LangTok *toks; size_t n_toks;`（拥有）；
  `LangStmt.u.raw` 增 `bool owned`；`lang_module_free` 释放 toks 与 owned 数组。
- `src/lang_ast.c`：释放逻辑按 `owned` 分支。
- `src/lang_parser.{h,c}`：`lang_parse` 参数改 `LangTokVec *`（接管）；
  `parse_raw` 改记切片；`lang_parse_stmt_tokens` 显式复制并置 `owned`。
- `src/lang_ir.{h,c}`：`LangIrStmt` 增 `bool owned`；新增 push 切片的入口。
- `src/lang_exec.c`：`subst_tokens` 增 `changed` 出参；`exec_raw` 未改动时
  push 切片；`lval_free` 的 `LVAL_TOKENS` 分支按 `owned` 释放。
- `src/lang_run.c`：不再在 parse 之后 `lang_tokvec_free`（模块接管）。
- 单测：**未改**——原计划要改的「parse 后立即 `tokvec_free`」在 TC-038 后已无
  此写法（各单测都以 `lang_module_free` 收尾），实际零改动即为证据。
- 文档：ADR-0038 与索引、`design-text-pool.md` §2/§2.3/§2.4 更新生命周期、
  FR-87、`07-traceability`、`00-index`、`development-{status,log}`、
  `plan/roadmap.md`（P14 标为已落地）。

## 验收

- [x] 产物零变化（golden + 既有断言零修改，Debug/Release ctest 各 233/233 全绿）。
- [x] 分阶段采样：解析期 102 → **60 MB**、执行期 123 → **67 MB**、峰值
      130.9 → **74.3 MB**（目标 ≤ 85 MB、进 100 MB 以内，均达成）。
- [x] 耗时同向不退化（0.262 → **0.221s**、0.297 → **0.244s**，各快 16–18%）。
- [x] 五道文档门禁全绿。

## 实测数据（Release，20 万行，`-f bin`）

| 模式 | TC-038 后 | TC-039 后 | 变化 |
| --- | --- | --- | --- |
| 峰值内存（完整汇编） | 130.9 MB | **74.3 MB** | −43% |
| `--emit-asm` 峰值 | 128.1 MB | **71.0 MB** | −45% |
| `--dump-tokens` 峰值 | 69.5 MB | 69.5 MB | 不变（该路径不建 AST/IR） |
| 完整汇编耗时 | 0.262 s | **0.221 s** | −16% |
| `--emit-asm` 耗时 | 0.297 s | **0.244 s** | −18% |

累计（TC-037 之前 159 MB → 74.3 MB）：**−53%**，已进 100 MB 以内。
