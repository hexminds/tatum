---
title: 文本驻留池与记号文本所有权
doc_id: DESIGN-TEXT-POOL
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# 文本驻留池与记号文本所有权

> 本文件是**文本所有权契约**：源码里的每一段文字由谁分配、谁释放、活到什么时候。改词法、解析、执行或 IR 的「文本」字段前先读这里，否则会踩成双重释放或悬垂指针。语言可见行为以 [`syntax-v0.1.md`](./syntax-v0.1.md) 为准。

## 1. 问题

改动前，同一段源码文字会被**复制 3–4 次**，每份都是独立 `malloc`：

| 位置 | 产生方式 | 量级（20 万行语料） |
| --- | --- | --- |
| 词法 `push_tok` | `str_dup_n` 每个记号一次 | ≈125 万次 malloc |
| 解析 `AstStmt.toks` | 每个记号再 `str_dup` 一份 | ≈125 万次 |
| 汇编 `merge_local_refs` | **每条语句**把操作数记号整段再复制一遍 | 每趟 ≈125 万次 |
| 执行 `tb_push_clone` | IR 记号再复制一份 | ≈125 万次 |

每个 4 字节的 `mov` 实际占 16B（malloc 头）+ 16B（size class）≈ 32B；四份就是 128B。实测峰值内存 20 万行 **159 MB**、80 万行 **597 MB**（同规模 NASM 13/23 MB）。

**落地后**（20 万行，Release）：完整汇编 **159 → 131 MB**、`--emit-asm` **156 → 128 MB**、`--dump-tokens` **87 → 69 MB**。文本副本归零后剩下的地板是**记号数组本身**——三份 `LangTok`（词法向量、AST 原始记号、IR 记号）各 ≈28 MB，加上 `LangTokVec` 倍增容量（115 万记号 ⇒ 容量 210 万槽 ≈ 50 MB）。那是「节点/记号数组 arena」与「IR 别名 AST 切片」两件事的地盘（ADR-0037 D4 明确不做，需另立卡），不在本契约内。

## 2. 契约

### 2.1 唯一持有者：`LangPool`

新增 `src/lang_pool.{h,c}`：

```c
typedef struct LangPool LangPool;

LangPool   *lang_pool_new(void);
void        lang_pool_free(LangPool *pool);
const char *lang_pool_intern(LangPool *pool, const char *s, size_t n);
```

- 开放寻址哈希表（FNV-1a）做内容去重：**相同内容永远返回同一个指针**；
- 字符串本体从分块 arena 分配（`8 KiB` 一块），`lang_pool_free` 一次性释放，不做逐项 `free`；
- 单一所有权：**池里的文本一律不可写、不单独释放**。

### 2.2 谁借用、谁拥有

| 结构 | 字段 | 所有权 |
| --- | --- | --- |
| `LangTok` | `const char *text` | **借用**（池） |
| `LangExpr` | `u.text` / `u.call.name` / `u.unary.op` / `u.binary.op` | **借用**（池） |
| `AstStmt` / `LangIrStmt` | 记号数组里的 `text` | **借用**（池） |
| `LangStmt.u.raw.v` | 数组本身 | 模块解析出的语句**别名** `LangModule.toks`（`owned = false`）；宏的语句实参自带数组（`owned = true`），见下表 |
| `LangIrStmt.v` | 数组本身 | 未改写的语句**别名** AST 切片（`owned = false`）；被 `#const`/宏参数改写的自带数组（`owned = true`） |
| `LangModule.toks` | 词法向量 | **拥有**（由 `lang_parse` 从 `LangTokVec` 接管），晚于所有语句与 IR 释放 |
| `LangModule` 的宏名、参数名、`#const` 名 | `const char *` | **借用**（池） |
| `LangSymbol`（汇编符号表） | `char *name` | 拥有（独立 `str_dup`） |
| `LangObjSym` / `AsmReloc` | `char *name` | 拥有（对象文件自有生命周期） |
| `Exec` 的 `Binding.name`、新鲜名、`LVal.text` | 借用（池） | |

原则：**只要活不过「一次前端跑完」的，就借用池**；要活到对象文件写出的（符号名、重定位名），继续自己持有。

记号数组的归属用 `owned` 布尔表达（ADR-0038 D4）：`owned == false` 时数组归**上一层**（`LangModule.toks`），自由函数里**不得** `free` 它。

### 2.3 生命周期

```
lang_pool_new()
   ↓
lang_lex(…, pool, …)     词法：所有记号文本驻留（唯一分配点）
   ↓                     记号向量本身也在这里成形
lang_parse(…, mod)       解析：记号向量**移交** mod；普通语句是它的连续切片，
   ↓                     文本仍指向池
lang_exec(…, pool, …)    执行：未改写的语句别名 AST 切片，改写过的才新建
   ↓
lang_asm_assemble(…)     汇编：沿用 IR/AST 的借用指针
   ↓
释放顺序：ir → mod（含 toks）→ pool
```

**顺序是硬约束**：IR 的别名指向 AST 切片、AST 的切片指向 `mod.toks`，所以必须 IR 先、`mod.toks` 次、池最后。`lang_run_stream` 与全部单测都按这个顺序释放；`lang_ir_free` 只释放 `owned` 的数组。

`lang_parse` 与 `lang_parse_expr_tokens` / `lang_parse_stmt_tokens` **不需要池参数**：它们保存的每一个名字都来自某个记号的 `text`，而记号文本已经在池里，`const char *` 直接赋值即可——少一层参数就少一处「忘了传池」的坑。

池必须**晚于所有借用者**释放：`lang_run_stream` 在最外层建、最外层释放。

### 2.4 释放路径全部退化

文本不再由各层释放，以下调用点删掉对应 `free`：

- `lang_tokvec_free`（词法）——只释放记号数组；
- `lang_toklist_free` / `lang_expr_free`（AST）——只释放节点本身；
- `lval_free` 的 `LVAL_NAME`/`LVAL_LOCAL` 分支——不释放 `text`；
- `lang_ir_free`——只释放 `owned == true` 的数组（改写过的语句）；别名语句指向 AST 切片，不能动。
- `lang_module_free`——先释放语句，最后释放 `mod.toks`（语句的切片指向它）。

漏删一处 `free` 就是双重释放；漏加一处驻留就是悬垂指针。两者都不会在编译期暴露，只能靠全量回归与内存实测。

## 3. 与「解析结果缓存」的区别

本契约只改**文本**的所有权，不改「谁解析操作数、解析几次」。`merge_local_refs` 顺便降级为**指针复制**（无 `.` 记号时直接返回原切片），但每趟仍会重建一次记号数组——那是「操作数解析缓存」（分析稿 T5 的后半段）要解决的问题，另立卡。

## 4. 复审触发条件

- 若前端与汇编拆成两个进程/两条库调用，池的生命周期要跟着拆；
- 若引入多线程编译多个翻译单元，池需要改为每单元一份（现在是每单元一份，但 `LangPool` 本身不含锁，共享会出问题）；
- 若驻留表命中率因语料形态变化而下降（例如每个记号都是唯一的长标识符），§2.1 的分块策略要重新评估。

## 5. 依据

- 分析依据：[`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md) §4.1。
- 决策记录：ADR-0037；实测见 [`../../tracking/development-log.md`](./development-log.md) 的 TC-038 条目。
