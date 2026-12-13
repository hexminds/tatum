---
title: Suppression-scope review and --show-suppressed (ADR-0057 §6 conditions 2/3)
doc_id: ADR-0059
adr_id: ADR-0059
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0059 Suppression-scope review and `--show-suppressed`

- Status: Accepted (2026-11-21, three stances confirmed via a user card)
- Related: `ADR-0057` (per-code suppression; this section reviews its §6 conditions 2/3), `ADR-0056` (diagnostic codes and grading), `09-operations.md` §7, `guide-user-manual.md` §2.2/§6, `diagnostics.md`
- Upstream: ADR-0057 §6 listed "per-file/per-rule suppression" and "`--show-suppressed`" as review triggers, and stated that **a new ADR is required then**. This ADR is that review record.

## 1. Background

ADR-0057 defined suppression as "by code or by prefix, globally effective, completely discarded", and in §3 explicitly rejected "using filename globs for scope", with the reason "suppression is orthogonal to which file; users want 'I don't care about this warning', not 'I don't care about any warning in this file'".

§6 also left two review hooks:

1. condition 2: per-file/per-rule suppression is needed (`--suppress AS014:file.s`);
2. condition 3: `--show-suppressed` is needed (visible but not counted), and then evaluate whether to implement suppression as "downgrade to note" rather than "discard".

This time both hooks are reviewed together.

## 2. Decision

**D1 Condition 2, "per-file suppression", stays out.**

ADR-0057 §3's judgment still holds, and one key fact that was not written out then is added:

> **Tatum compiles only one input file at a time.** The suppression table of `tatum --frontend lang -f bin -o a.bin a.s` belongs to that one run, so `--suppress PP` is already naturally "effective only for `a.s`" — a different file is another command.

"Per-file suppression" only makes sense in the gcc/clang model of "compiling 20 `.c` files at once": then one must state "disable in `A.c`, do not disable in `B.c`". Tatum has no such model, so adding a path-matching layer is wrapping another file match around a switch that is already isolated per file.

The cost side is not small either: one would have to newly define "relative to what (cwd or the config file's directory), case sensitivity (insensitive on Windows, sensitive on Linux), whether globs apply, how `-` (stdin) is counted, whether a path in the config still matches after moving machines". Each can create "thought it was suppressed but it was not", and ADR-0057 D3 already lists this class of deviation as the most dangerous.

The three commonly cited scenarios all have simpler answers under Tatum: third-party corpora (run the comparison file by file, with `--suppress` on the command), legacy-code migration (needed only for "compile a whole directory at once", which Tatum does not do), and multiple rules in one repo (distinguish by command in the build script, clearer than globs).

**D2 Condition 3 is done, but only "counting", not "downgrading".**

After enabling `--show-suppressed`, a note is appended to stderr at the end of the run:

```text
tatum: note[CL020]: suppressed 15 diagnostics: AS014 x3, PP072 x12
```

Suppressed diagnostics are **still completely discarded** (ADR-0057 D4 unchanged): they do not enter `errors`/`warnings`, do not trigger the backtrace hook, do not participate in `--max-errors`, and do not change the exit code. What is added is only the statistic "how many were discarded".

**D3 The summary line bypasses the suppression table and goes straight to the sink.**

It is a **self-check** means. If it went through `report()` along the normal note path, a user writing `--suppress CL` (or `--suppress CL020`) would turn off the self-check itself — then "why can't I see the suppression statistics" and "why can't I see the diagnostics" would knot together into a dead end. Implementation-wise it calls `diag.c`'s internal `emit()` directly, without the suppression check.

**D4 Counting is by "the code actually hit", not by "the specification the user wrote".**

When `--suppress PP` hits `PP071` three times and `PP072` twelve times, the summary reports `PP071 x3, PP072 x12`, not `PP x15`. Rationale: the question this summary answers is "**which** codes were discarded" — reporting only the prefix would just restate the specification the user wrote, with no new information.

- Order is by **first hit** (no sorting): the diagnostic sequence itself is deterministic, and first-hit order instead shows "which class of problem appeared first".
- At most **32 distinct codes** are recorded; beyond that only the total is accumulated and `, +N more codes` is appended at the end. In real runs the number of distinct suppressed codes rarely exceeds single digits; 32 is an explosion-proof upper bound, not a target.
- Only `warning`/`note` are counted: `error` is not suppressible (ADR-0057 D1).

**D5 Location: the last step before the intended exit, and before unbinding `Diag`.**

- The batch path is before `tatum_run_file` / `tatum_run_stream` returns (where the context built by `bind_diag` is held);
- `--disasm` is before `disasm_run_file` returns (it has its own `disasm_sink` and the "offset carried on `line`" coordinate convention).

**D6 CLI switch only.**

No config key and no environment variable. `suppress` needs three sources because it must **persist** (written into `tatum.jsonc` or a CI environment, it takes effect long-term); `--show-suppressed` is something glanced at temporarily during troubleshooting, and leaving it on long-term would add a line of noise to every build.

**D7 Exit codes unchanged.**

`CL020` is a note, not counted in `errors`, and the exit-code stance of both `--disasm` and batch mode is unchanged.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| Re-output suppressed diagnostics one by one, downgraded to note | ① overturns ADR-0057 D4's "complete discard"; ② `note` in ADR-0056 has the "backtrace chain" semantics (explaining how an error came about), and mixing suppressed warnings into it would fork the level; ③ 12 `PP072` lines would put back the noise suppression was meant to remove; ④ all golden expectations involving suppression would need rewriting |
| Only put it into the `--show-config actual` JSON | `--show-config actual` is a **dry run**: measured, it prints the config and exits without compiling (`-o` produces no file), so it cannot obtain "how many were suppressed this run". This is a capability issue, not a style issue |
| Per-file suppression (condition 2) | See D1 |
| Give `--show-suppressed` three sources too | See D6: it should not persist |
| Let the summary line be suppressed like other notes | See D3: it would turn off the self-check |

## 4. Consequences

- **New code `CL020`** (`note`): suppression statistics summary. The code table goes 437 → **438**.
- **New CLI option** `--show-suppressed` (long option only, no short name); `TatumOptions` gains `show_suppressed`, programmatically enabled by library callers.
- **`Diag` gains per-code count slots** (32 `{code, n}` + an overflow count); `is_suppressed` accumulates on a hit. Memory cost is on the order of 32 × 8 bytes, negligible. `Diag` is a stack/embedded struct (`dbg.c` has a file-level instance, `preproc.c` has a local one), so it **does not allocate dynamically**.
- **`disasm_run_file` gains one parameter** (`show_suppressed`), alongside `suppress` / `n_suppress`.
- Docs: `09-operations.md` §7, `guide-user-manual.md` option table and troubleshooting section, `diagnostics.md` (generated).
- Unchanged behavior: default-run stderr is not a character different; all existing goldens need no changes.

## 5. Validation

- **Mechanism level** (`test_diag`): ① hitting two distinct codes counts them separately, in first-hit order; ② codes that are only suppressed do not appear; ③ with more than 32 distinct codes the total is truthful and `+N more codes` appears at the end; ④ the summary line is **still output** under `--suppress CL` (D3).
- **Contract level** (golden): `--suppress PP072 --show-suppressed` reports `note[CL020]: suppressed N diagnostics: PP072 xN`; without the switch, stderr is byte-for-byte identical to today.
- **Cross path**: `--disasm --suppress DS --show-suppressed` must also emit the summary (validating D5's second path).
- **Regression**: full Debug + Release ctest; `check_docs` / `doc_version` / `gen_test_docs` / `diag_codes_check` all green.

## 6. Review triggers

1. Tatum becomes "compile multiple input files at once" (many files in one invocation): D1's premise disappears, and per-file suppression is re-evaluated.
2. The summary line left on long-term in CI causes noise: change it to only go into `--show-config`, or add a threshold (output only when more than N items).
3. On real input "more than 32 distinct suppressed codes" appears: raise the limit or switch to on-demand allocation.
