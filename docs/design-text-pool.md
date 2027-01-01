---
title: Text Interning Pool and Token Text Ownership
doc_id: DESIGN-TEXT-POOL
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: design
source_of_truth: true
---

# Text Interning Pool and Token Text Ownership

> This file is the **text ownership contract**: who allocates each piece of source text, who frees it and how long it lives. Read this before changing the "text" fields in the lexer, parser, execution engine or IR, or you will run into double frees or dangling pointers. Language-visible behavior is governed by [`syntax-v0.1.md`](./syntax-v0.1.md).

## 1. Problem

Before the change, the same piece of source text was **copied 3–4 times**, each copy an independent `malloc`:

| Location | How produced | Magnitude (200k-line corpus) |
| --- | --- | --- |
| Lexer `push_tok` | `str_dup_n` once per token | ≈1.25M mallocs |
| Parser `AstStmt.toks` | another `str_dup` per token | ≈1.25M |
| Assembler `merge_local_refs` | **per statement**, copies the whole operand token slice again | ≈1.25M per pass |
| Execution `tb_push_clone` | another copy of the IR token | ≈1.25M |

A 4-byte `mov` actually occupies 16B (malloc header) + 16B (size class) ≈ 32B; four copies = 128B. Measured peak memory: **159 MB** at 200k lines, **597 MB** at 800k lines (NASM at the same scale: 13/23 MB).

**After implementation** (200k lines, Release): full assembly **159 → 131 MB**, `--emit-asm` **156 → 128 MB**, `--dump-tokens` **87 → 69 MB**. Once text copies reach zero, the remaining floor is the **token arrays themselves** — three copies of `LangTok` (lexer vector, AST raw tokens, IR tokens) at ≈28 MB each, plus `LangTokVec` doubling capacity (1.15M tokens ⇒ capacity 2.1M slots ≈ 50 MB). That belongs to the "node/token array arena" and "IR aliasing AST slices" work items (explicitly out of scope under ADR-0037 D4; requires a separate card), and is outside this contract.

## 2. Contract

### 2.1 Sole owner: `LangPool`

Add `src/lang_pool.{h,c}`:

```c
typedef struct LangPool LangPool;

LangPool   *lang_pool_new(void);
void        lang_pool_free(LangPool *pool);
const char *lang_pool_intern(LangPool *pool, const char *s, size_t n);
```

- Open-addressing hash table (FNV-1a) for content deduplication: **identical content always returns the same pointer**;
- String bodies are allocated from a chunked arena (`8 KiB` per chunk), freed all at once by `lang_pool_free`, with no per-item `free`;
- Single ownership: **pool text is immutable and never freed individually**.

### 2.2 Who borrows, who owns

| Structure | Field | Ownership |
| --- | --- | --- |
| `LangTok` | `const char *text` | **borrowed** (pool) |
| `LangExpr` | `u.text` / `u.call.name` / `u.unary.op` / `u.binary.op` | **borrowed** (pool) |
| `AstStmt` / `LangIrStmt` | `text` in the token array | **borrowed** (pool) |
| `LangStmt.u.raw.v` | the array itself | parsed statements **alias** `LangModule.toks` (`owned = false`); macro statement arguments own their arrays (`owned = true`), see table below |
| `LangIrStmt.v` | the array itself | unrewritten statements **alias** AST slices (`owned = false`); statements rewritten by `#const`/macro arguments own their arrays (`owned = true`) |
| `LangModule.toks` | lexer vector | **owned** (taken over from `LangTokVec` by `lang_parse`), freed after all statements and IR |
| Macro names, parameter names, `#const` names of `LangModule` | `const char *` | **borrowed** (pool) |
| `LangSymbol` (assembler symbol table) | `char *name` | owned (independent `str_dup`) |
| `LangObjSym` / `AsmReloc` | `char *name` | owned (object file has its own lifetime) |
| `Exec`'s `Binding.name`, fresh names, `LVal.text` | borrowed (pool) | |

Principle: **anything that does not outlive "one front-end run" borrows the pool**; anything that must survive until the object file is written (symbol names, relocation names) keeps its own ownership.

Token-array ownership is expressed by the `owned` boolean (ADR-0038 D4): when `owned == false`, the array belongs to the **upper layer** (`LangModule.toks`) and free functions **must not** `free` it.

### 2.3 Lifetime

```
lang_pool_new()
   ↓
lang_lex(…, pool, …)      lexing: all token text interned (the only allocation point)
   ↓                     the token vector itself is also formed here
lang_parse(…, mod)        parsing: token vector **handed over** to mod; ordinary statements are
   ↓                     contiguous slices of it, text still points into the pool
lang_exec(…, pool, …)     execution: unrewritten statements alias AST slices, only rewritten ones are new
   ↓
lang_asm_assemble(…)      assembly: continues using borrowed IR/AST pointers
   ↓
free order: ir → mod (including toks) → pool
```

**The order is a hard constraint**: IR aliases point into AST slices and AST slices point into `mod.toks`, so IR must be freed first, then `mod.toks`, then the pool last. `lang_run_stream` and all unit tests free in this order; `lang_ir_free` frees only arrays with `owned == true`.

`lang_parse`, `lang_parse_expr_tokens` and `lang_parse_stmt_tokens` **do not need a pool parameter**: every name they store comes from some token's `text`, already in the pool, so a plain `const char *` assignment suffices — one less parameter means one less "forgot to pass the pool" trap.

The pool must be freed **after all borrowers**: `lang_run_stream` creates it at the outermost level and releases it there too.

### 2.4 All free paths degraded

Text is no longer freed by each layer; the corresponding `free` calls are removed at these sites:

- `lang_tokvec_free` (lexer) — frees only the token array;
- `lang_toklist_free` / `lang_expr_free` (AST) — free only the nodes themselves;
- `lval_free`'s `LVAL_NAME`/`LVAL_LOCAL` branches — do not free `text`;
- `lang_ir_free` — frees only arrays with `owned == true` (rewritten statements); aliased statements point into AST slices and must not be touched.
- `lang_module_free` — frees statements first, then `mod.toks` last (statement slices point into it).

One missed `free` removal means a double free; one missed interning means a dangling pointer. Neither is exposed at compile time; only full regression and memory measurement catch them.

## 3. Difference from "parse-result caching"

This contract changes only the ownership of **text**, not "who parses operands, and how many times". `merge_local_refs` is also downgraded to **pointer copying** (returns the original slice directly when there are no `.` tokens), but the token array is still rebuilt once per pass — that is the problem for "operand parse caching" (the second half of analysis draft T5) and requires a separate card.

## 4. Review triggers

- If the front end and assembler are split into two processes or two library calls, the pool's lifetime must be split accordingly;
- If multi-threaded compilation of multiple translation units is introduced, the pool must become one per unit (it already is one per unit, but `LangPool` itself has no lock, so sharing would break);
- If interning hit rate drops due to a change in corpus shape (e.g. every token is a unique long identifier), the chunking strategy in §2.1 needs re-evaluation.

## 5. Basis

- Analysis basis: [`comparison/nasm-gap-analysis-2026-11.md`](./comparison/nasm-gap-analysis-2026-11.md) §4.1.
- Decision record: ADR-0037; measurements in the TC-038 entry of [`../tracking/development-log.md`](../tracking/development-log.md).
