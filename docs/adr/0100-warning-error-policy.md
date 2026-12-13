---
title: Warning grading (-W/-w option family and warning→error promotion)
adr_id: ADR-0100
version: 1.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: false
---

# ADR-0100 Warning grading (-W/-w option family and warning→error promotion)

- **Status**: Accepted (2026-11-26; the user card approved TC-137 to start on the current plan)
- **Date**: 2026-11-26
- **Scope**: `include/tatum/tatum.h`, `src/cli.{c,h}`, `src/diag.{c,h}`, `src/diag_codes.def`, `tests/`, controlled docs.
- **Related**: ADR-0056 (codes and grading), ADR-0057 (per-code suppression), ADR-0059 (suppression statistics), ADR-0068 D3 (explicitly no `-Werror` tier), ADR-0074 D3 (`--syntax` orthogonal to the CLI), `docs/comparison/nasm-gap-analysis-2026-11.md` §1 T8, NASM 3.02 measurements.

## 1. Background and evidence

### 1.1 NASM 3.02 measurements (`nasm -h -w`, 2026-11-26)

```
-w+x           enable warning x  (also -Wx)
-w-x           disable warning x (also -Wno-x)
-w[+-]error    promote all warnings to errors (also -Werror)
-w[+-]error=x  promote warning x to errors (also -Werror=x)
```

`-h -w` lists more than 60 semantic categories (`user`, `pp-macro-redef-multi`, `number-overflow`, `label-orphan` …), each annotated with its default tier `[on]` / `[off]` / `[error]`. For the same `; %warning hello-from-user / mov eax, 1`, measured case by case in separate directories:

| Option | Exit code | Artifact | stderr |
| --- | --- | --- | --- |
| none | 0 | 6 B | `a.asm:1: warning: hello-from-user [-w+user]` |
| `-Werror` / `-w+error` | 1 | none | `a.asm:1: error: hello-from-user [-w+error=user]` |
| `-Werror=user` | 1 | none | Same as above (keeps the original category tag) |
| `-Wno-user` | 0 | 6 B | empty |
| `-Werror -Wno-error=user` | 0 | 6 B | `warning … [-w+user]` |
| `-w-error` | 0 | 6 B | `warning … [-w+user]` |
| `-Wfoobar` (unknown category) | 0 | 6 B | empty (the `unknown-warning` category is off by default) |

Conclusion: NASM's `-W` family works **per semantic category**; enable/disable and promote/demote are two orthogonal sets of switches; after promotion the level becomes error, the exit code is 1, no artifact is produced, and the message still carries the original category tag.

### 1.2 Current state in Tatum

- 491 diagnostic codes, 11 two-letter prefixes (`AS CL DB DS EX IO LX OB PA PP SY`); suppression is decided by code/prefix in `src/diag.c:report()` before `emit()` (ADR-0057 D4: discarded entirely — not counted, not sent to the sink, not traced).
- Warnings do not affect the exit code (`include/tatum/tatum.h:82-88`), `--suppress` unions three sources with no subtraction (ADR-0057 D3), and `CL020` in `--show-suppressed` goes straight through `emit()`, bypassing suppression (ADR-0059 D3).
- Existing warning codes: `PP023/026/027/063/064/065/072/084/085/089/093/100/103`, `AS241` (only under `--number-overflow warn`), `DS001`–`DS005`. Note codes: `CL020`, `EX015`, `SY002`, `PP073/074/105`. **No warning is off by default** (`AS241` is an opt-in substitute code; the same site reports error `AS023` by default, see ADR-0068 D3/D4).
- ADR-0068 D3 already records that "this implementation has no `-Werror` / `-Wno-error` tier". This ADR adds exactly that tier and does not change the byte-level criteria of ADR-0068.

## 2. Decisions

### D1 CLI shape: copy NASM's spelling, switch categories to Tatum's two-letter prefixes

| Form | Semantics |
| --- | --- |
| `-Werror` / `-w+error` | Globally promote every warning to error |
| `-Wno-error` / `-w-error` | Cancel the global promotion (the default tier) |
| `-Werror=<spec>` / `-w+error=<spec>` | Promote only the warnings matched by `<spec>` |
| `-Wno-error=<spec>` / `-w-error=<spec>` | Cancel promotion only for `<spec>` |
| `-Wno-<spec>` / `-w-<spec>` | Equivalent to `--suppress <spec>` (disable that warning/note) |

`<spec>` shares its vocabulary with `--suppress`: a two-letter prefix or a five-character code, case-sensitive. `-Werror=PP072` promotes only the script's explicit warning; `-Werror=PP` promotes the whole prefix. `-Wno-error` and `-Wno-<spec>` are two different operations (the former demotes, the latter disables); they are distinguished by spelling, with no fuzzy matching. Repeated options are processed in order of appearance.

### D2 Promote warnings only; the existing rules for notes and errors stay unchanged

`note` is additional context (the macro backtrace chain, definition-site notes, the suppression summary); promoting it would turn a normal success path into a failure path, and NASM has no note tier either. The implementation considers promotion only when `level == DIAG_WARNING`. `error` is always non-suppressible (ADR-0057 D1), and the existing `--suppress` validation and the `CL017/018/019` messages are unchanged.

### D3 Suppression precedes promotion; no `-W+<spec>` restore semantics

`report()` orders the steps as: location remapping → suppression test → promotion test → counting/output. Therefore `--suppress PP072 -Werror` still discards that diagnostic rather than producing an error; this matches NASM's `-Wno-user -Werror` (disable wins over promote).

A **pure enable** spelling such as `-W<spec>` / `-w+<spec>` reports the new code `CL023` ("warning … is enabled by default; …"), because Tatum has no warning that is off by default, so accepting it could only be a no-op; and if it had previously been turned off by `-Wno-`/`--suppress`, accepting it would also conflict with the "union, no subtraction" rule of ADR-0057 D3. A clear error beats "you think you restored it but you did not". `-Werror` / `-w+error` are promotion rather than enable and are not covered by this rule.

### D4 Promotion state: global boolean plus per-spec overrides

`Diag` keeps `warn_error_all` (default 0) and an ordered table of spec overrides (each entry is "promote/cancel" + spec code). When deciding, **an exact code wins over a two-letter prefix**, and at the same level the last occurrence wins:

| Combination | PP072 | PP023 |
| --- | --- | --- |
| `-Werror` | error | error |
| `-Werror -Wno-error=PP072` | warning | error |
| `-Werror=PP072` | error | warning |

A spec must point at at least one warning code: writing an error code or an unregistered spec reports `CL023`; a prefix/code that only covers notes also reports `CL023` (so users do not believe promotion took effect).

### D5 Implementation site and public API

- `src/diag.c:report()`: after suppression and before the error cap/counting, change `level` from `DIAG_WARNING` to `DIAG_ERROR`; the message and code are unchanged. `emit()` and `report_limit()` both see the promoted level, and the backtrace hook fires as usual.
- `TatumOptions` in `include/tatum/tatum.h` gains `int warn_error` and `const char *const *warn_error_specs` / `int n_warn_error_specs` (spec strings look like `"PP072"` / `"-PP072"`, where the minus sign means demote). The CLI fills them after parsing `-W…`; library callers that leave them unset get no promotion.
- `src/cli.c`: new options and parsing, with invalid specs uniformly reported as `CL023`; the CLI's `-Wno-<spec>` merges directly into `cfg.suppress`, reusing ADR-0057's three-source union.
- `src/diag_codes.def` gains `CL023` (error) and the code table is regenerated; `CL018` is not reused (its message is "invalid suppress spec", which would mislead).

### D6 This card adds no config-file key

NASM itself has no configuration file; the `--suppress` config key is Tatum's own extension, but the promotion tier is a direct port of CLI semantics, and adding a config key would bring a second set of goldens plus a precedence matrix. This card does CLI + public API fields only, and `--show-config` output is unchanged. Open another card if needed (see §5 revisit trigger 3).

### D7 Zero change to exit codes, artifacts and existing criteria (when not promoted)

A promoted warning counts toward `diag_error_count()`, so the exit code is 1, it is subject to `--max-errors`, and it takes the existing "no artifact on error" path; no new output channel is added. Without any `-W` option, all goldens, the three criteria, `--show-suppressed`, object bytes, listings and `-E` output are byte-for-byte unchanged.

### D8 The category vocabulary does not copy NASM's semantic classification

No second set of category names and mapping table (`user` / `pp-macro-*` / `number-*` …) is introduced: Tatum's two-letter prefixes are already a stable category vocabulary (ADR-0056 D1), and stacking another layer would give the same code two names. This is recorded as a **deliberate deviation** from NASM: `-Werror=PP` corresponds to a group of `pp-*` categories in NASM, different in granularity but equivalent in semantics.

## 3. Rejected alternatives

- **A: copy all NASM warning categories and default tiers**. It would require recategorizing 491 codes and maintaining a second vocabulary, and most NASM categories (`float-denorm`, `reloc-abs-*` …) have no corresponding diagnostic in Tatum; the benefit is only spelling consistency at the cost of long-term double maintenance.
- **B: promote at the sink exit**. Counting, `--max-errors`, the backtrace hook and the exit code are all decided in `report()`, so promoting at the exit would produce the split state "level is error but exit code is 0".
- **C: make `-W+<spec>` subtract from the suppression table**. That would require changing ADR-0057 D3 (three-source union, no subtraction) and tracking spec provenance, touching the precedence of environment variable/config/CLI; this card avoids the existing contract and uses the explicit error from D3 instead.
- **D: add the config key at the same time**. Two sets of goldens and precedence tests, while the CLI already covers all semantics (D6).
- **E: let notes participate in promotion**. A note is an explanatory aside; promoting it would make the macro backtrace chain itself the cause of failure, and NASM has no counterpart either.

## 4. Negative consequences

- In NASM scripts, enable spellings such as `-Wuser` now report `CL023` in Tatum and must be removed; this is a deliberate deviation and goes into the comparison report.
- `-Wno-<spec>` is synonymous with `--suppress` and cannot express "suppressed in config, restored on the command line" (an existing constraint of ADR-0057 D3).
- Promoted warnings count as errors, which affects the 9 recovery/fallback paths in the repository that use `diag_error_count()` to decide "whether a new problem appeared"; this is expected under `-Werror`, but each site must be reviewed, and "silently swallowing a second diagnostic after promotion" is not allowed.
- Adding fields to `TatumOptions` is a public structure change (the project has not promised binary ABI stability).

## 5. Revisit triggers

1. Any warning code that is **off by default** appears → revisit D3's enable rejection, and define both restore semantics and precedence at that time.
2. Users request "suppress in config, restore on the command line" or `-W+<spec>` → change ADR-0057 D3 first, then this ADR.
3. Users request config-file support for the promotion tier → open a new ADR and add goldens and a precedence matrix at the same time.
4. A NASM upgrade changes `-W` semantics (current baseline 3.02) → re-measure §1.1.
5. After promotion, artifact/listing differences or unexpected changes to existing goldens appear → stop the implementation, record the deviation per `change-control.md` §4 and wait for a human decision.

## 6. Verification

1. **Evidence**: archive each of the 8 NASM measurements from §1.1, and confirm the new option spellings are documented in `nasm -h -w`.
2. **Red→green**: first add black-box cases (about 10 recommended) and confirm they all fail: global promotion, per-code promotion, per-prefix promotion, demote override, disable wins, `--suppress` not promoted, pure enable reporting `CL023`, error-code spec reporting `CL023`, notes not promoted, exit code and no artifact.
3. **Zero change**: Debug/Release CTest without `-W`, `unit_tests.py`, the three criteria (NASM syntax/macro/corpus matrices) and the seven gates all green with goldens byte-for-byte unchanged.
4. **Docs**: `syntax-v0.1.md` §9 CLI coverage table, `nasm-gap-analysis` T8, `development-status.md` / `development-log.md` / session handoff synced; the diagnostic-code count and ADR index are checked by the gates.
