---
title: Align quoted-literal escape semantics with NASM (single/double quotes do not escape, backticks do)
adr_id: ADR-0069
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0069 Align quoted-literal escape semantics with NASM

- **Status**: Accepted (funnyddq chose on 2026-11-22: single/double quotes do not process escapes, backticks process NASM's full escape set; character constants allow single quotes and backticks, double quotes are still rejected; `PP027`'s criterion is unchanged, its message gains one sentence; no compatibility switch. Language-visible behavior; per `process/change-control.md` §1 this is L2, needing an ADR + task card TC-103)
- **Date**: 2026-11-22
- **Scope**: `src/quote.c` / `src/quote.h` (new, the single decode implementation), `src/lang_lexer.c` (`scan_string`), `src/lang_asm.c` (`decode_quoted` / `decode_char_const`), `src/expr.c` (`decode_charconst` / `parse_charconst` / `expr_charconst_nbytes`), `src/preproc.c` (`string_decode`, the `PP027` message), `docs/syntax-v0.1.md` §2.4, `docs/macro-system.md` §3.1, `docs/03-requirements.md` (FR-98), `docs/07-traceability.md`
- **Related**: ADR-0031 (D7 strings and character constants), ADR-0051 (`%assign` pure numeric, D2 `PP027`), ADR-0068 (D9 unified escape semantics — **its conclusion is void in this ADR**), FR-97, TC-101 / TC-102

## 1. Background

The status quo is "all quotes de-escape", the opposite of NASM. Three measurements (2026-11-22, `build/bin/tatum.exe`, `--frontend lang`):

| Source | Tatum status quo | NASM 3.02 |
| --- | --- | --- |
| `db "Hi\n", 0` | `48 69 0A 00` | `48 69 5C 6E 00` |
| ``db `Hi\n`, 0`` | `LX004: unexpected character '`'` ×3 | `48 69 0A 00` |
| `%assign X '\n'` | folds to 10 | folds to 28252 (`5C 6E`) |

The third item and the two breaks are two sides of one root cause: **we bound "escape" to "quote" instead of to "backtick"**.

The second item also has a structural consequence: preproc's `string_encode()` (`src/preproc.c`) emits backtick strings — when `%defstr` / `%str` / `%deftok` write intermediate text back, they always wrap it in `` `...` ``. So the preproc → lang pipeline **breaks naturally on strings**: the intermediate text is legal, the backtick string is legal in preproc, but the lang lexer does not recognize backticks at all. `str_defstr.asm`, `str_str.asm`, `prefix.asm` and `define_param.asm` in `tests/golden/expected/` are all backtick forms, but they were only compared as text by `run_case.cmake` and never went through `run_pipeline.cmake`'s byte-level validation — which also explains why the break was never found.

## 2. Observation: NASM's real semantics

Per the NASM manual §3.4.2 and byte-by-byte measurements with local NASM 3.02 (`-f bin`):

| Spelling | Output | Verdict |
| --- | --- | --- |
| `db 'a\nb'` | `61 5C 6E 62` | single quotes **do not** process escapes |
| `db "a\nb"` | `61 5C 6E 62` | double quotes **do not** process escapes |
| ``db `a\nb` `` | `61 0A 62` | backticks process escapes |
| `db 'it''s'` | error: comma expected after operand | **no doubled-quote mechanism** |
| `db "it""s"` | error: comma expected after operand | same as above |
| ``db `a\`b` `` | `61 60 62` | `` \` `` escapes a backtick |
| ``db `\a\b\e\f\v` `` | `07 08 1B 0C 0B` | four control-character escapes exist |
| ``db `\0\101\x41` `` | `00 41 41` | octal is at most 3 digits |
| ``db `\400` `` | `00` | octal 256 → low 8 bits taken, no error |
| ``db `\x4` `` | `04` | `\x` takes 1..2 hex digits |
| ``db `\u00e9` `` | `C3 A9` | 16-bit code point → UTF-8 |
| ``db `\U0001F600` `` | `F0 9F 98 80` | 32-bit code point → UTF-8 |
| ``db `\uD800` `` | `ED A0 80` | surrogate range **not validated**, emits illegal UTF-8 |
| ``db `\U00110000` `` | `F4 90 80 80` | above 0x10FFFF **not validated** |
| ``db `\q` `` | `71` | unknown escape **silently takes the character** |
| `mov rax, ``\n``` | `B8 0A 00 00 00` | backticks can be a character constant |
| `mov rax, "A"` | `B8 41 00 00 00` | double quotes can also be a character constant |
| `mov rax, 'A'` | `B8 41 00 00 00` | single quotes can be a character constant |

Two conclusions: **escapes belong only to backticks**; **none of the four ASCII quotes has a "doubled-quote escape"**, so inside single/double-quoted strings one can express neither a `\` escape nor the quote itself (`db "a\"b"` reports unterminated string).

## 3. Decision

### D1 Escape semantics of the three quote kinds

- Single quote `'...'`: processes **no** escapes. `'a\nb'` is 4 bytes.
- Double quote `"..."`: same as above.
- Backtick `` `...` ``: processes escapes (D2).

The lexical layer follows: single/double quotes end at the same quote, and `\` does **not** skip the next character; inside backticks `\` skips the next character. **No doubled-quote implementation** — consistent with NASM, `'it''s'` is just "an empty string followed by `s` followed by an unterminated string", and a lexical error suffices.

### D2 Backtick escape set = NASM's full set

| Escape | Value | Note |
| --- | --- | --- |
| `\\` `\'` `\"` `` \` `` `\?` | the corresponding character | single-character escapes |
| `\a` `\b` `\e` `\f` `\n` `\r` `\t` `\v` | `07 08 1B 0C 0A 0D 09 0B` | control characters |
| `\NNN` (starts with `0`–`7`, at most 3 digits) | octal value | **low 8 bits taken**, `\400` = 0 (aligns with NASM) |
| `\xH` / `\xHH` | hexadecimal value | takes 1..2 digits |
| `\uHHHH` | code point → UTF-8 (1..3 bytes) | takes 1..4 digits |
| `\UHHHHHHHH` | code point → UTF-8 (1..4 bytes) | takes 1..8 digits |

`\0` goes through the octal path (value 0) and is not listed separately.

### D3 Character constants allow single quotes and backticks

A character constant in expression position (`mov rax, 'A'`, `%assign X '\n'`) accepts `'...'` and `` `...` ``, and after decoding per D1 the two are packed little-endian (1..8 bytes, the upper bound unchanged).

**Double quotes are still rejected** (`AS007` / `EX004`): NASM allows `mov rax, "A"`, we do not relax. The reason is that double quotes here are still positioned as "for data strings", and relaxing would overlap the acceptable sets of `db` context and expression context, making diagnostics harder to explain. This is a **deliberate deviation**, registered in §5.

### D4 The single decode implementation `src/quote.c`

A new `quote_decode()` is added, and the decoders in `expr.c` and `lang_asm.c` become thin wrappers responsible only for translating `QuoteStatus` into the frontend's diagnostic codes (`EX055` / `AS004`–`AS006`) and line/column numbers. The reason is the same as ADR-0068 D9: ADR-0068 D9 existed precisely because the same thing was written twice in two places; changing the semantics produced "three implementations, four stances" again, and a second copy must never be left.

`src/preproc.c`'s `string_decode()` (shared by `%strlen` / `%substr` / `%str` / `%deftok` / `%defstr`) likewise calls `quote_decode()`, otherwise `%strlen `a\x41`` and ``db `a\x41` `` would keep disagreeing.

### D5 Three deliberate deviations on the strict side

NASM **silently passes** the following three classes; we **report an error**:

1. Unknown escape (`` `\q` ``): NASM emits `71`, we report `AS006` / `EX055`.
2. Zero-digit numeric escape (`` `\x` ``, `` `\u` ``, `` `\U` `` with no hex digits following): NASM treats it as an "unknown escape" and takes the character itself; we report an error.
3. Illegal code point (`\uD800` surrogate range, `\U00110000` above 0x10FFFF): NASM emits an illegal UTF-8 sequence directly; we report an error.

The reason for staying strict: the diagnostic system is this project's core contract, and silently producing illegal UTF-8 or silently swallowing typos are both unacceptable. The "low 8 bits of `\400`" rule does **not** deviate (aligns with NASM), because it belongs to "numeric narrowing", isomorphic to ADR-0068's Family A.

### D6 `PP027`'s criterion is unchanged, its message forks

The criterion is still "≥2 bytes after macro-body folding" (ADR-0051 D2 / ADR-0068 D9's narrowed form). Under the new semantics `%assign X '\n'` folds to 28252, **2 bytes**, so it reports `PP027` — which is correct: `db X` would write only `5C`, exactly the trap worth warning about.

The message forks by whether the constant contains `\`:

- without `\` (`'ab'`): keep the original message "use `%define` for a string macro".
- with `\` (`'\n'`): append "single quotes do not process escapes; `'\n'` is 2 bytes -- use a backquoted constant for the escape".

### D7 No compatibility switch

The old semantics are simply void; no `--legacy-quote-escape` is provided. Affected goldens and unit tests have their expected values changed. The project has not released 1.0, and getting the semantics right once is cheaper than carrying two branches long-term.

## 4. Rejected approaches

- **Keep "all quotes de-escape" and add backticks as an alias**: that amounts to abandoning the alignment goal, and real source like `db "C:\path"` would forever need doubled backslashes.
- **Implement doubled quotes (`'it''s'`)**: laxer than NASM, creating the ambiguity "is `''` an empty string or an escape?", and nobody writes that in NASM source.
- **Open up all three quote kinds for character constants**: the opposite of D3's reason — the acceptability difference between `db "abc"` and `mov rax, "abc"` is explicable; if all were opened, `mov rax, "abc"` would error only for exceeding 8 bytes, with the message further from the user's intent.
- **Copy NASM's laxness exactly (unknown escapes take the character, code points unvalidated)**: see D5.
- **Leave `quote_decode()` in `expr.c` as a public function**: `expr.c` is already the preproc expression evaluator, and backtick semantics are unrelated to expressions; stuffing it in would invert the dependency direction (`lang_asm.c` would depend backwards on preproc's expression module).

## 5. Consequences and deviation registry

**Behavior changes (user-visible)**:

| Source | Before | After |
| --- | --- | --- |
| `db "Hi\n"` | `48 69 0A` | `48 69 5C 6E` |
| ``db `Hi\n` `` | `LX004` error | `48 69 0A` |
| `db 'a\x41'` | `61 41` | `61 5C 78 34 31` |
| `%assign X '\n'` | 10 | 28252 + `PP027` |
| ``%assign Y `\n` `` | `EX004` rejection | 10 |
| `mov rax, `A`` | `LX004` error | `B8 41 00 00 00` |
| `mov rax, "A"` | `AS007` error | `AS007` error (unchanged) |
| `db 'it''s'` | `PA006` (split into two strings) | `PA006` (unchanged: missing comma between the two strings) |

`db 'it''s'`'s error code is unchanged, but the breakpoint moves from "after the expression" to lexical splitting: the old implementation treats `\'` as an escape and the whole thing as one string; the new one splits into `'it'` and `'s'`, and the parser then reports "missing comma between operands". This is the same error as NASM's `comma expected after operand`.

**List of deviations from NASM** (criterion in D5 / D3):

1. Double quotes are not a character constant (NASM allows it).
2. Unknown escapes error (NASM silently takes the character).
3. Zero-digit numeric escapes error (NASM treats them as unknown escapes).
4. Surrogate range and out-of-range code points error (NASM emits illegal UTF-8).

**Negative consequences** (three that must be acknowledged):

1. **The most dangerous one: silently changing bytes without an error**. `db "C:\path"` under the old semantics is `C:` + `path` (`\p` decoded to `p`), and under the new semantics is the six bytes `C:\path`. Both are legal input, and no diagnostic can catch it — users can only find out via the CHANGELOG and the migration note in `syntax` §2.4. This is the price of D7's "no compatibility switch", accepted because the old semantics were simply wrong (NASM has always been this way).
2. Unknown escapes erroring (D5) turns NASM-migrated typos like `\q` into hard errors, raising friction.
3. The frontend gains a module `src/quote.c`, `expr.c` and `lang_asm.c` each gain a layer of status translation (`QuoteStatus` → the frontend's diagnostic code), and the error path's stack gains a frame.

**Review triggers** (observable):

- Feedback from ≥3 real sources (not test corpora) depending on the old semantics, or a same-class report of "bytes changed after upgrade" in an issue → re-evaluate D7.
- Comparison finds a byte-for-byte mismatch between `quote_decode()` and NASM on escapes → go back to D2's table and check item by item (add escape corpora to `tests/comparison/`).
- A NASM major version changes the escape set (new escapes, doubled quotes introduced, code points validated) → re-align D1/D2/D5.

**Disposition of ADR-0068 D9**: D9's **infrastructure conclusions remain** (`expr_charconst_nbytes`, `EX055`, `PP027` judged by ≥2 bytes), but the **semantic conclusion** "unify to de-escaping" is **void**, superseded by this ADR's D1. ADR-0068's body adds a note to the D9 block "superseded by ADR-0069", and the index table's status appends an explanation.

**To-do**: `docs/09-operations.md` has no sanitizer-related changes, so nothing to do. `tests/corpus/libjpeg-turbo-simd/` needs no change (that corpus uses backticks or pure ASCII).
