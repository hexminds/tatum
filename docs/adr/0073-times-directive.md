---
title: "Introducing the times pseudo-instruction and the $$ section-start offset: layout computes repeat counts from the current position"
adr_id: ADR-0073
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0073 Introducing the `times` pseudo-instruction and the `$$` section-start offset

- **Status**: Accepted (funnyddq 2026-11-22T23:27+08:00 chose "open a card: add `times`"; implemented the same day under TC-107. A language-visible behavior change, L2 under `process/change-control.md` §5. D7 was corrected during implementation—it originally said "the listing records each expanded item", but in fact one source statement must correspond to one listing record, so it was changed to "record one line, with the category following the body", see D7)
- **Date**: 2026-11-22
- **Impact**: `src/lang_lexer.c` (the `$$` token), `src/lang_parser.c` (`times` prefix), `src/lang_asm.c` (layout-time count evaluation, repeated encoding, listing and xref), `src/diag_codes.def` (new codes), `docs/diagnostics.md` (generated), `docs/syntax-v0.1.md`, `docs/keywords.md`, `docs/guide-user-manual.md` §9.3, `docs/03-requirements.md` (FR-102), `tests/`
- **Related**: ADR-0065 (xref access classification, whose data table already reserved "symbols in a `times` count record as `A`"), ADR-0068 (the nearest neighbor for the narrowing point and the critical concept), ADR-0039 (multi-error recovery), ADR-0027 (`org` participates in absolute-address evaluation)

## 1. Background

### 1.1 The boot sector is the minimal reproduction

The IBM PC boot sector requires the artifact to be **exactly 512 bytes** with the last two bytes `55 AA`. The standard NASM spelling relies on "compute the padding from the current position":

```asm
    times 510 - ($ - $$) db 0
    dw 0xAA55
```

This is not syntactic sugar. `510 - ($-$$)` makes the padding determined by "how many bytes have been written", so adding or removing code carries the signature along automatically. In TB-scale projects the same technique is used for struct padding, page-aligned tables, and segmented placement in firmware images.

### 1.2 Currently blocked in four places

User test (2026-11-22T23:15+08:00, `build/bin/tatum.exe`):

| Spelling | Result | Where it is blocked |
| --- | --- | --- |
| `times 4 db 0` | `PA006: unexpected token 'db' after expression` | **no `times` pseudo-instruction**; `times` is treated as an ordinary identifier |
| `db $$` | `PA006: unexpected token '$' after expression` | **no `$$`** |
| `resb 510 - $` | `AS129: resb count must be a constant expression` | the reserve count only accepts pure constants |
| `align 510` | `AS135: align argument must be a positive power of two` | alignment only accepts powers of two |

`$` itself **does** exist and evaluates correctly: under `bits 16`, writing `dw $` after `db 0xAA` yields `AA 01 00` (`$` = 1); `dq $` gives `AA 01 00 03 00 00 00 00 00 00 00` (`$` = 3). So the gap is not "no current offset" but "the reserve count does not let it in" and "no section-start symbol".

`docs/guide-user-manual.md` §9.3 already registers this difference as "`$` is not supported as a `resb` count; compute a constant by hand", and the `times` row says "does not exist (use `#repeat` or `resb`)".

### 1.3 Hand-computing works, but the layout is not self-consistent

Writing the padding as a constant does work:

```asm
bits 16
org 0x7C00
#const USED = 25
start:
    cli
    ...                  ; 25 bytes of code
resb 510 - USED
dw 0xAA55
```

Measured **512 bytes**, last two bytes `55 AA`, and the artifact boots directly. The problem is maintenance: change `mov ah, 0x0E` (2 bytes) to `mov ax, 0x0E01` (3 bytes) and the total length becomes **513 bytes**, with the signature falling at offsets 511–512. The BIOS only recognizes the two bytes at 510, so the image **is no longer bootable**, and the compiler reports nothing unusual—`USED` is a constant and it has no reason to suspect.

All the value of `times 510-($-$$)` is here: **the layout constrains itself**, and a change in code length propagates to the padding automatically. Without it, any scenario where "the artifact must have a fixed size" degrades to counting by hand.

## 2. Decision

### D1 Introduce `times <count> <statement>`, in prefix form

The syntax aligns with NASM: `times` is followed by a count expression, then by **one** statement (a data pseudo-instruction or an instruction). `times 4 db 0` produces 4 zero bytes, and `times 3 nop` produces three `90`s.

`times` is a **statement prefix** and introduces no new statement category: `start: times 3 nop` is legal (the label belongs to the whole statement), while `times 2 start: nop` is **not** (D5).

### D2 Introduce `$$`: the start offset of the current section

The value of `$$` = the base address of the current section:

| Format | `$` | `$$` | `$-$$` |
| --- | --- | --- | --- |
| `bin` (no `section`) | `org` base + current concatenation offset | `org` base + the section's concatenation start | offset within the section |
| `bin` (≥2 `section`s) | as above | absolute offset of the section's concatenation start | offset within the section |
| object formats | offset within the section | `0` | offset within the section |

The criterion is the existing basis of the listing (`syntax` §9.3: "address column = `org` base + file concatenation offset (flat binary) or 0 (elf64)")—`$$` introduces no new algorithm, it only exposes the intermediate quantity "section base" as a symbol, and `$-$$` is always the offset within the section, synonymous with NASM.

`$$` exists only during assembly, not in the pp stage (consistent with `$`, `EX007`).

### D3 The count is a critical expression: it must be evaluable at layout time

The `times` count is evaluated at **layout time** (the first pass, the one that fixes addresses), and may only depend on:

- literals and constants (numbers folded from `#const` / `%assign`);
- `$` (the start offset of this statement) and `$$`;
- labels defined and addressed **before this statement**.

Rejected: forward references (`times later - $$ db 0`, with `later` below), undefined symbols, external symbols, values requiring relocation. The reason is that Tatum's layout advances in a single pass—when placing this statement it must know how many bytes it occupies, otherwise every address after it is a guess.

This is synonymous with NASM's critical expression (manual §crit): NASM likewise rejects `times (label-$) db 0` (`label` below) and lists the `times` argument as a critical expression.

Two new diagnostic codes (numbers per the next available in `src/diag_codes.def`; written here as `AS242`/`AS243` per the current state):

| Code | Level | Message gist |
| --- | --- | --- |
| `AS242` | error | the `times` count is not evaluable at layout time; name which symbol has no address (forward references and undefined share one code; the fix is the same: move the definition earlier, or change it to a constant) |
| `AS243` | error | the `times` count is negative (`-3`); "repeat count cannot be negative" |

### D4 Bounds: 0 is legal, negatives error, the cap reuses `--max-rep`

- `times 0 db 0` is legal and produces 0 bytes (which lets `510-($-$$)` not error when exactly filled);
- negatives → `AS243`;
- the cap reuses `--max-rep` (the existing semantics of `EX042`, shared by `while`/`#repeat`/`#for`); `times 1000000000 db 0` aborts on hitting the cap, without allocating memory first.

### D5 The body is restricted to "one repeatable statement"

Allowed: data pseudo-instructions (`db`/`dw`/`dd`/`dq`/`resb`/`resw`/...), instructions.

Rejected (in the first version all report `AS242` or a dedicated syntax error): statements with labels, section switches (`section`), position directives (`org`/`align`/`bits`/`cpu`), nested `times` (`times 2 times 3 db 0`). The reason: these either lose meaning when repeated (the same label defined multiple times, the section cut N times), or make the diagnosis of the critical check lose its target. NASM allows some of them, but no known source depends on it.

### D6 The `resb` count rule is unchanged

Do not relax `AS129` just because `times` appears. `resb N` is still "reserve N elements, write no bytes", and the count must be a pure constant; `times N db 0` is "write N zero bytes". Both enlarge the file under `bin`, and under object formats they belong to `.bss` and `.data` respectively; conflating them would rob the word "reserve" of meaning. Relaxing `AS129` is a separate proposal (see alternative B in §3).

### D7 The listing records one line, with the statement category following the body

- Listing: `times 3 nop` records **1 line** (`times` is a statement prefix, one source statement corresponds to one listing record), and the byte column is all bytes of that line after expansion (`90 90 90`). This is consistent with "stmts counted by statement" in ADR-0060; recording per expanded item would turn one source statement into three lines, in turn breaking the line correspondence between listing and source.
- The statement category (`LstRec.kind`) **follows the body**: `times 3 nop` records as `INSN`, `times 4 db 0` as `DATA`, so the basis of `stmts − insns − data` stays self-consistent (one source statement occupies one slot), and `insns`/`data` in stats remain "number of statements" rather than "number of expanded elements".
- xref: symbols appearing in the count are recorded as **`A`** (address-only, no memory access), consistent with the existing ADR-0065 data table "symbols in `times`/`org`/`align`/`%rep` counts → `A`".

### D8 `times` is a context keyword; it does not occupy the name unconditionally

It is parsed as a pseudo-instruction prefix only at **statement-start position** and when followed by an expression. Thus:

- `times: db 1` is still a label named `times`;
- `db times` and `mov ax, times` still resolve as a symbol (undefined if undefined);
- existing sources need no migration—as long as `times` is not used as a statement-start pseudo-instruction, semantics are unchanged by one word.

### D9 Explicitly not done

- `times` counts in the pp stage (`%if times ...`)—`times` is a layout-time concept, and pp only knows its own constants;
- mutual nesting with `%rep` / `#repeat` (`%rep 2 times 3 db 0` works because `%rep` first copies `times 3 db 0` into two lines; this is a natural result, not a contract);
- `dup`-style `db 4 dup(0)` aliases (`resb` already covers it, and the syntax families differ).

## 3. Alternatives

**Alternative B: only relax `AS129`, letting `resb`/`resw` counts take layout-time expressions.** The minimal cut—no `times`, no `$$`; just write `resb 510 - ($ - start)` (using a section-start label instead of `$$`). Two reasons it was not chosen: first, the syntax is far from NASM, so sources migrated from NASM still need changes; second, `resb` means "reserve", and making its count depend on the current position turns the size of `.bss` into a function of layout, tangled with the definition "reserve writes no bytes". Alternative B can be evaluated independently as a later patch, without conflicting with D1.

**Alternative C: external padding tool** (assemble `.text` first, then pad to 512 with a script and write the signature). This loses the single-command loop, and "fixed size" degrades from a language contract to a build-script convention. Not done.

**Alternative D: only `times`, no `$$`.** Then `510-($-$$)` still cannot be written, only `times 510-($-start) db 0` (requiring `start` to be exactly at the section start). The user explicitly wants `times 510-($-$$)` to run directly, so `$$` must be given too.

## 4. Risks

- **New keyword**: mitigation per D8. The regression surface is "statements starting with `times` followed by an expression"—such statements were already wrong under the existing syntax (`times 4 db 0` currently reports `PA006`), so working sources do not turn red.
- **Diagnostic quality of the critical check**: this is the same family as the "error location is incomprehensible" problem of `01.asm`. `AS242` must say "which symbol has no address", not just "not a constant".
- **Large counts**: `times 0x100000000 db 0` would OOM if allocated before checking. The implementation must check the cap (`--max-rep`) before encoding, and write in chunks rather than constructing the buffer at once.
- **Interaction of `$$` with `org`**: `org` must be the first assembly statement (existing constraint). If `org` is allowed later in the future, the semantics of `$$` need redefining—not addressed here, but leave a comment at implementation time.

## 5. Test basis

| Case | Expectation |
| --- | --- |
| `times 4 db 0` | 4 bytes `00 00 00 00` |
| `times 3 nop` | 3 bytes `90 90 90` |
| `times 510-($-$$) db 0` + `dw 0xAA55` (25 bytes of code) | **512 bytes**, last two bytes `55 AA` |
| `times 0 db 0` | 0 bytes, rc=0 |
| `times -1 db 0` | `AS243`, rc=1 |
| `times later-$$ db 0` (`later` below) | `AS242`, rc=1 |
| `times 2 lbl: nop` | syntax error, rc=1 |
| `times 2 times 3 db 0` | syntax error, rc=1 |
| the listing of `times 3 nop` | 1 line, bytes `90 90 90`, category `INSN` (D7) |
| byte-by-byte comparison with NASM | the same MBR source yields a product exactly matching `nasm -f bin` |

Criterion self-check requirement: change "the count must be evaluable at layout time" to "any expression is accepted", and `times later-$$ db 0` must turn red; remove the cap check, and the large-count case must time out or be blocked by OOM (showing the guard really works, rather than not being triggered by chance).

## 6. Implementation record (2026-11-22)

- `src/lang_ast.h` / `src/lang_ast.c`: add `LANG_EXPR_SECBASE` (`$$`).
- `src/lang_parser.c`: `parse_atom` recognizes `$$` by "two adjacent `$`"—the lexer splits each `$` into its own punctuation, so the criterion is that `peek(1)` is also `$`; add `lang_parse_expr_prefix()`, which parses a **prefix** expression and returns the number of consumed tokens (`lang_parse_expr_tokens` requires consuming the whole slice, whereas `times` needs "find the boundary inside a statement", so the two cannot share).
- `src/lang_asm.c`:
  - `asm_stmt_inner()` is split into "strip the label + `asm_body()`" two layers, and the `times` branch calls `asm_body()` repeatedly on the same body segment; the distinction between first and second pass remains inside `asm_body`, and `times` does not re-check it.
  - `asm_times()`: layout-time evaluation; `first_unresolved()` scans the expression before evaluation, reports forward references and undefined uniformly as `AS242` naming the symbol (rather than letting it fall into `asm_eval`'s `AS012`, whose message loses the "layout time" constraint); negatives and over-cap report `AS243`; the body whitelist rejects position pseudo-instructions, nested `times` and labeled bodies.
  - Both eval sites (scalar evaluation, evaluation with refs) gain `SECBASE`; `expr_has_symbol()` counts it as a "referenced symbol", so `align $$` is still rejected as "must be a constant".
  - The `Asm.max_rep` field + the `asm_init(..., max_rep)` parameter, with the value from `LangAsmOptions.max_rep` (0 means use `TATUM_DEFAULT_MAX_REP`).
- `src/lang_run.c`: the main path passes `opt->max_rep` into `aopt`; the interactive path (`tatum-dbg`) does not set it and uses the default.
- `src/diag_codes.def`: `AS242` (error), `AS243` (error); `docs/diagnostics.md` regenerated (446 codes / 665 call sites, coverage 665/665).
- Tests: `TestTimes` in `tests/unit_tests.py` (17 cases); goldens `golden_times_mbr`, `golden_times_mbr_grow`, `golden_times_forward_ref`.

Verification (2026-11-22T23:5x+08:00): the two MBR sources are **byte-identical** to `nasm -f bin`; `times_mbr_grow` still produces **512 bytes** after replacing a 2-byte instruction with a 3-byte one, with the signature still at offset 510 (the hand-computed-constant version becomes 513 here); criterion self-check—changing one byte in `golden_times_mbr_grow.hex` turns it red.
