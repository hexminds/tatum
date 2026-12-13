---
title: Diagnostic grading and stable error codes
doc_id: ADR-0056
adr_id: ADR-0056
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0056 Diagnostic grading and stable error codes

- Status: Accepted (2026-11-21, scope and format confirmed via a user card; the same day TC-080 triggered the review under §6 condition 1, tightening D2 into a mandatory contract and adding D9)
- Related: `syntax-v0.1.md` §8.4, `keywords.md` §7, `09-operations.md` §7, `guide-user-manual.md`, `TatumDiagSink` in `include/tatum/tatum.h`, `testing.md` §1.1, TC-073
- Upstream: the user's 2026-11-21 instruction "continue development" and their choice of "diagnostic grading and error codes"

## 1. Background

The **shape** of diagnostics has long been stable (`file:line:col: error: message`; INV-06 requires a source position), but there are three structural gaps:

1. **No stable codes.** Users and scripts can only match English message substrings, which break the moment the wording changes. The project has already paid this price itself: fixing one wording in TC-071 dragged along golden files and several text assertions in the docs.
2. **Grading is not a contract.** The levels in `diag.h` and the public header are three magic numbers `-1 / 0 / 1`; the public header has only prose comments and no named constants, so `TatumDiagSink`'s `level` parameter forces callers to remember which number maps to which level.
3. **The CLI sits entirely outside the diagnostic system.** `src/cli.c` has 43 raw `fprintf(stderr, "tatum: …")`: no level marker, no code, and a second format alongside in-library diagnostics. Configuration-file errors are stranger still — manually assembled into `tatum: <file>:<line>: error: msg`, disguising a "file-related" diagnostic as a "tool-itself" diagnostic.

Current scale (measured): `diag_error/warn/note` have 437 call sites in total, of which `lang_asm.c` has 296, `preproc.c` 94, and the other 10 files 47 in aggregate.

## 2. Decision

**D1 A code consists of a "two-letter stage prefix + three-digit serial", 5 characters in total, all uppercase.**

| Prefix | Belongs to | Prefix | Belongs to |
| --- | --- | --- | --- |
| `CL` | command-line parsing and configuration | `PP` | preprocessor |
| `IO` | file I/O, temp files, allocation failure | `AS` | assembly and encoding |
| `LX` | lexing and tokens | `SY` | symbol table |
| `PA` | parsing | `OB` | object-file writing |
| `EX` | execution, evaluation, macro expansion | `DS` | disassembler |
| `DB` | interactive frontend `tatum-dbg` | | |

Prefixes are divided by **the module that produces the diagnostic**, not by user-facing functionality — when troubleshooting, "which module reported it" is more useful than "what the user thought they were doing". Serial numbers are allocated consecutively from `001` within each prefix and **never reused**: retired codes stay in the code table marked "deprecated"; numbers are not deleted.

**D2 Codes are a mandatory contract; the code-less output path has been deleted.** (Tightened by TC-080; originally an "optional contract")

`error[AS014]: message` is the **only** form. The first version made codes optional in order to roll them out in seven batches by module (TC-073…079) without breaking existing goldens; after TC-079, coverage reached 586/586 = 100% and §6 condition 1 was met, so TC-080 executed the tightening:

- delete `diag_error`/`diag_warn`/`diag_note` and the three old `_at` interfaces; only the `_c` series remains internally;
- `default_sink` drops the code-less branch, and rendering converges to four forms (see D9);
- coverage rises from a "published metric" to a **hard gate** of `diag_codes_check`: any call site without a code goes red;
- the only remaining code-less diagnostic, `too many errors (limit N), stopping`, is assigned `CL016`.

**D8's granularity requirement still holds in this version**: codes bind semantics, not call sites; prefer splitting finer.

**D3 Grading is elevated to a public contract, with fixed values.**

`include/tatum/tatum.h` gains three constants whose values are the existing `-1 / 0 / 1`, with fixed semantics:

```c
#define TATUM_DIAG_NOTE    (-1)  /* Note: macro-expansion backtraces etc., not counted */
#define TATUM_DIAG_WARNING   0   /* Warning: does not change the exit code */
#define TATUM_DIAG_ERROR     1   /* Error: its presence means exit code 1 */
```

The `DIAG_*` in the internal `diag.h` are changed to reference these three constants instead of each having its own copy. The exit-code stance is unchanged: `0` success, `1` some error diagnostic, `2` fatal (usage error or OOM, see `keywords.md` §7 and `09-operations.md` §7).

**D4 `TatumDiagSink` gains a `code` parameter.**

```c
typedef void (*TatumDiagSink)(void *user, int level, const char *code,
                              const char *file, int line, int col,
                              const char *message);
```

`code` is never `NULL` — after D2's tightening, codes are a mandatory contract, so sink implementations can subscript unconditionally. It is placed after `level` and before `file`: level and code are both "what this diagnostic is", position and message are "where and what it says"; the grouping order is the semantic order.

This is a **breaking API change**. The reason is that "letting library users regex the code out of the message" is unacceptable — that would base D1's stability on string formatting, exactly gap 1 listed at the start of this section. The project version is `0.1.0` with no `SOVERSION` commitment (`CMakeLists.txt`), so the breaking cost is acceptable.

**D5 CLI diagnostics move into the diagnostic system, unifying the two formats.**

- No file context (option and usage errors): `tatum: error[CL005]: no input file`
- With file context (configuration-file errors): `config.jsonc:3: error[CL012]: …`

That is, **remove the manually added `tatum: ` prefix from configuration-file errors**. This matches the existing rule that "source-file diagnostics carry no tool-name prefix", and makes each of the "with position" and "without position" forms pure. Exit codes are unchanged (usage errors remain `2`, configuration-file syntax errors remain `1`).

**D6 The code table is one X-macro data source; the code-table documentation is a generated artifact.**

`src/diag_codes.def` is the only source of truth, one `DIAG_CODE(code, level, description)` per line; `tests/gen_diag_codes.py` generates `docs/diagnostics.md`, and `--check` validates:

1. the code format is legal, no duplicates within a prefix, no holes (except retired codes);
2. every code appearing in the source is in `.def` (catching typo'd codes);
3. every code in `.def` is used by at least one call site (catching zombie codes);
4. one code maps to only one level (catching a script-breaking same-code-two-levels);
5. `docs/diagnostics.md` matches `.def` (generated artifact synced).

**D7 Codes roll out in seven batches by prefix (done).**

The first batch is `CL` (43 sites) + `IO` (`outfile.c` 6 sites + `diag_oom`) ≈ 50 call sites and about 25 codes. This is the only part that **completely bypasses the diagnostic system**, and converging it is itself an architectural cleanup with the most direct benefit. Then `LX`+`PA` → `EX` → auxiliary exits → `SY`+`OB` → `PP` → `AS` in two batches, with TC-079 covering all 586 call sites.

**D8 Codes bind semantics, not call sites.**

The same meaning written separately in multiple branches (e.g. "duplicate `-o`" checked at both the short and long option) shares one code. Conversely, **the same wording under different semantics must be split** — especially when the fix differs ("operand size mismatch" and "operand type unsupported" must not share a code just because the wording is similar).

**D9 The tightened shape: code-less interfaces deleted, `CL014` as fallback, coverage as a gate.**

1. **Delete the old interfaces**. `diag_error`/`diag_warn`/`diag_note` and the three `_at` variants are deleted from `src/diag.h` and `src/diag.c` together; `tests/unit/test_diag.c` switches entirely to the `_c` series and asserts the count of `code == NULL` is 0.
2. **`default_sink` has only four rendering paths left** (split by the presence of file/line/col):

   | Context | Render |
   | --- | --- |
   | file + column | `file:line:col: error[CODE]: msg` |
   | file + line | `file:line: error[CODE]: msg` |
   | file, no line | `file: error[CODE]: msg` |
   | no file | `tatum: error[CODE]: msg` |

3. **`too many errors (limit N), stopping` gets `CL016`; no new `DG` prefix**: it is triggered by the `--max-errors` option, belongs to "an option taking effect caused truncation", and fits under the command-line/config prefix; adding a 12th prefix for one termination notice would require syncing multiple copies of the prefix table and permanently reserving a slot under "never delete numbers", costing more than it gains.
4. **`CL014` doubles as the fallback code**. The `report()` entry does `if (!code) code = "CL014";`, meaning "internal error: an unhandled branch was reached". The fallback is **not silent**: the static gate catches escapes, and the runtime fallback guarantees no regression to the code-less form. A fallback hit is a code defect, not an acceptable state.
5. **Coverage is upgraded to a gate**. `gen_diag_codes.py` gains a pure function `validate_coverage(stats)`, called by both `--check` and generation mode; `--self-test` gains a "must go red when one is missing" case (5 → 6 items).
6. **The golden count regex is tightened**. `EXPECT_ERRORS` in `tests/golden/run_fail.cmake` changes from `: error(\[CODE\])?: ` to recognizing only the coded form — after the tightening, the regex itself becomes the probe for "code-less form regression".

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Splice the code into the `message` string only, without changing the sink signature | Zero API breakage, but library users can only regex the code out; it downgrades a "stable identifier" to a "string convention", the same class as gap 1's cause |
| One unique code per call site (437 codes) | The code table bloats to 400+ entries, and many codes duplicate each other's semantics; NASM's `MERR_*` is likewise by category, not by call site |
| Derive codes automatically from `__LINE__` / `__COUNTER__` | Editing one line changes the external code, directly contradicting "stable" |
| Partition codes by user-facing functionality (e.g. `SYNTAX`/`CODEGEN`) | Troubleshooting needs "which module", and functional partitioning scatters one cross-module meaning into four places |
| Keep raw `fprintf` in the CLI, code only in-library diagnostics | The 43 most user-facing diagnostics still lack level and code, leaving "grading" absent at the most critical point; and two long-coexisting formats inevitably drift |
| Give the CLI its own `CLI: error: …` format | It amounts to admitting two diagnostic systems; the CLI and the library should share the sink and counters |

## 4. Consequences

- **Visible behavior change**: CLI usage errors change from `tatum: no input file` to `tatum: error[CL005]: no input file`; configuration-file errors drop the `tatum: ` prefix. After TC-080's tightening, **the `error: message` form no longer exists**, and `too many errors` also carries `[CL016]`. The corresponding wording in `guide-user-manual.md`, `09-operations.md`, `syntax-v0.1.md` and `testing.md` has been synced.
- **Public API breakage**: the `TatumDiagSink` signature changes. All 7 sink implementation points in the repository (the cast in `preproc.c`, 6 unit-test files) are updated in step; there are no consumers outside the repository. The `code` parameter's semantics change from "may be NULL" to "never NULL" after TC-080, but the signature does not change again.
- `run_fail.cmake`'s `EXPECT_ERRORS` count regex is relaxed first, then tightened by TC-080 to recognize only the coded form: the relaxation was so batch rollout would not go red all at once, and the tightening because no second form remains.
- New `docs/diagnostics.md` (generated, registered in `00-index.md`) and one CTest gate case.
- The code table becomes an **external commitment**: once released, a code's meaning no longer changes, and retirement goes through "keep + mark" rather than deletion. Therefore D8's granularity judgment must be right the first time; prefer splitting finer.

## 5. Validation

- **Mechanism level**: unit tests cover the four coded-rendering contexts (file+column / file+line / file no line / no file), and assert the count of `code == NULL` is always 0; the `TATUM_DIAG_*` constant values match the internal enum.
- **Contract level**: the CLI Golden asserts the full prefix `tatum: error[CL005]: no input file`; configuration errors assert `: error[CL0xx]: ` and **no** `tatum: ` prefix.
- **Gate level**: `gen_diag_codes.py --check` passes; injecting four violations (duplicate code, unregistered code, zombie code, same code two levels) each goes red once.
- **Regression level**: full Debug + Release ctest is green; full round-trip numbers unchanged.

## 6. Review triggers

1. ~~All prefixes coded~~: already achieved by TC-079 (586/586 = 100%), and TC-080 completed the tightening under this condition — D2 becomes a mandatory contract, the old code-less interfaces and `default_sink`'s code-less branch are deleted, and coverage becomes a gate; landing details in D9. If new prefixes are added later, they likewise start as mandatory contracts, no longer going through the "optional first, tighten later" two-stage path.
2. A real scenario needing "one code, two levels" appears: re-evaluate D8's "one code, one level", or move the level from the code table onto code instances.
3. Users ask for per-code suppression (`--no-warn-AS014` and the like): this ADR contains no suppression mechanism; a new ADR will then be needed to specify the suppression scope (single file / global / config item) and interactions.
4. Release 1.0: the code table enters a deprecation policy (`docs/diagnostics.md` must state the version in which the stability commitment takes effect).
