---
title: "Text interning pool (token text becomes borrowed)"
adr_id: ADR-0037
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0037 Text interning pool

- **Status**: Accepted (the user picked "token interning + arena" on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: new `src/lang_pool.{h,c}`; the text fields and free paths of `lang_lexer`, `lang_parser`, `lang_exec`, `lang_ast`, `lang_ir`, `lang_asm`; the contract doc [`design-text-pool.md`](../design-text-pool.md)

## 1. Background and problem

The same piece of source text is copied 3–4 times in the front end (lexing, parsing, `merge_local_refs` in assembly, `tb_push_clone` in execution), each an independent `malloc`. Measured (Release, 200,000-line synthetic corpus):

| Stage | Peak memory |
| --- | --- |
| Lexing only (`--dump-tokens`) | 87 MB |
| Full front-end pipeline (`--emit-asm`) | 156 MB |
| Full assembly | 159 MB |

NASM is 13 MB at the same scale. Per-token `malloc` header overhead and size-class rounding blow the 4-byte `mov` up to 32 bytes; four copies are 128 bytes.

## 2. Decision

### D1 A new `LangPool`: content deduplication + a chunked arena

```c
LangPool   *lang_pool_new(void);
void        lang_pool_free(LangPool *pool);
const char *lang_pool_intern(LangPool *pool, const char *s, size_t n);
```

- An open-addressing table (FNV-1a) does **content deduplication**: identical content returns the same pointer. Register names, mnemonics, punctuation, and common immediates repeat heavily, and millions of tokens converge to a few thousand distinct strings.
- The string bodies come from `8 KiB` chunked arenas, freed once by `lang_pool_free`; no per-item `free`, and no malloc header per string.
- The same FNV-1a + open-addressing scheme as `lang_symbol` (ADR-0033), xref (ADR-0034), and `Scope` (ADR-0035); the difference is that **the value itself** is pool-allocated and no longer held separately.

### D2 Token and AST text fields become borrowed

`LangTok.text`, `LangExpr.u.text`, the token text of AST/IR statements, and the assorted names in a module all become `const char *` **pointing into the pool**. The corresponding `free` calls in the free paths (`lang_tokvec_free`, `lang_toklist_free`, `lang_expr_free`, `lval_free`, `lang_ir_free`) are all deleted.

The principle is written in the contract doc §2.2: **borrow from the pool if it does not outlive one front-end run; own it yourself if it must live until the object file is written**. So the assembly symbol table (`LangSymbol.name`) and the object-file symbol and relocation names (`LangObjSym.name`, `AsmReloc.name`) keep their own `str_dup` — their lifetime is longer than the front end.

### D3 `merge_local_refs` degrades to pointer copies

It used to `malloc` the whole operand-token span and `strcpy` character by character **for every statement**. With borrowed text there is nothing to copy: with no `.` local reference it returns the original slice directly (zero allocation); with a `.` it interns once for the merged `main.label` name.

This does not change the fact that "every pass rebuilds the token array" — that is the operand-parse cache (a separate card).

### D4 Not in this batch

| Item | Why not in this batch |
| --- | --- |
| An arena for the IR / AST nodes themselves | Node lifetime is tied to the granularity of "editing one statement" and would need a rebuild of `lang_ir`, `lang_ast`; text is already the bulk, so do text first |
| Caching operand-parse results (the same statement is parsed 3–4 times) | Needs a "side table + invalidation predicate", coupled to the §3.2 pass-structure change, a separate card |
| Wiring the `%` front end's `lexer.c` into the pool too | The two front ends are independent; the `%` front end does not go through `LangTok`, so the benefit is small |

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Arena only, no interning | Deduplication is the big win: in millions of tokens' text there are only a few thousand distinct strings; swapping only the allocator saves header overhead but not the four copies |
| Interning only, no arena | Each distinct string is still one `malloc` (a few thousand), so the gain is close; but the arena makes "no free" part of the contract, the free paths can be deleted wholesale, and the code is simpler |
| Reference counting / manual shared pointers | Introduces a cross-layer ownership protocol, every front-end struct must handle counts, and the error surface is far larger than "one pool" |
| Point `LangTok.text` at the source buffer (a slice) | The source is freed right after lexing (`sbuf_free(&src)` in `lang_run_stream`), and parsing needs `\0`-terminated strings; a slice saves memory but means rewriting all the "compare by length" code |

## 4. Consequences

- **Zero output change**: all text content is identical, and bytes, diagnostics wording, and listing output are unchanged.
- Memory (measured, 200,000-line Release): full assembly 159 → **131 MB**, `--emit-asm` 156 → **128 MB**, `--dump-tokens` 87 → **69 MB**. Text copies drop from 4 to 1 (after dedup), and per-token malloc goes to zero.
- The remaining floor is **the token array itself** (three copies × ≈28 MB, compounded by `LangTokVec` doubling capacity), unrelated to text — listed as D4's follow-ups (node/array arenas, IR aliasing AST slices).
- Code: the `const char *` conversion makes "who mutates text" unwritable at the type level; free paths get shorter. The cost is that **ownership is no longer expressed by the struct itself**, so it must rely on the contract doc + pool-lifetime discipline.
- The risk is concentrated in one place: a missed `free` → double free; a missed intern → dangling pointer. Neither shows up at compile time, so it relies on full regression + memory measurement + the §2.4 checklist in the contract doc.

## 5. Review triggers

- If the front end and assembly are split into two library calls / two processes, the pool's lifetime must be split;
- If parallel compilation of multiple translation units is supported, `LangPool` needs one per unit (it already is), but sharing would break (no locking);
- If the corpus shape becomes "every token is a unique long identifier", the dedup rate drops and the §2.1 chunking strategy must be re-evaluated.

## 6. References

- [`design-text-pool.md`](../design-text-pool.md) (the ownership contract).
- Measurement and verification: the TC-038 entry in `docs/development-log.md`.
- Analysis: `comparison/nasm-gap-analysis-2026-11.md` §4.1.
