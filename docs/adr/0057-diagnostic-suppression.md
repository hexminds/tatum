---
title: Per-code diagnostic suppression
doc_id: ADR-0057
adr_id: ADR-0057
version: 0.5
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0057 Per-code diagnostic suppression

- Status: Accepted (2026-11-21, four contract trade-offs confirmed via a user card)
- Related: `ADR-0056` (diagnostic codes and grading), `09-operations.md` §7, `guide-user-manual.md` §2.2, `syntax-v0.1.md` §8.4, `diagnostics.md`
- Upstream: ADR-0056 §6 review trigger 3 ("users request per-code suppression") met

## 1. Background

After ADR-0056 made codes a mandatory contract, codes gained a second use: **users turn off the warnings they do not care about, by code**. Before that, the only means were global noise reduction like `--comment ';'`, or simply not using a feature.

There are three real needs:

1. **Corpus comparison**: when running Tatum over third-party source, some warnings are upstream style issues, not Tatum defects, and ignoring them one by one is unrealistic;
2. **Deliberate deviation**: the project itself decides to tolerate a certain warning in some scenarios (e.g. deliberately using non-standard syntax), and wants to write it explicitly in the build script rather than eyeballing stderr;
3. **CI convergence**: separating "newly appearing warnings" from "known acceptable warnings".

ADR-0056 §6 condition 3 explicitly requires: suppression needs a new ADR specifying the **scope** (single file / global / config item) and **interactions**. This ADR is that specification.

## 2. Decision

**D1 Suppression targets codes and applies only to `warning` and `note`.**

Codes at the `error` level are **not suppressible**. If `AS014` is an error, `--suppress AS014` directly reports `CL017` rather than silently having no effect. Rationale: ADR-0056 D3 made "an error's presence means exit code 1" a public contract, and INV-06 requires diagnostics to let callers see the problem; allowing errors to be suppressed would provide a configurable "erroneous but silent" state, downgrading the contract to optional.

This also determines the implementation shape: `report()` checks the level first, `error` takes the original path, and the suppression table is only consulted for `warning`/`note`.

**D2 A specification is either a "three-digit serial code" or a "two-letter prefix", case-sensitive.**

| Specification | Meaning |
| --- | --- |
| `AS014` | suppress exactly this one code |
| `AS` | suppress **all** warning/note codes under the `AS` prefix |
| `PP073,AS` | comma-separated, equivalent to writing it twice |

- Case-sensitive: codes are always uppercase; `as014` reports `CL018` (unregistered), with no case folding — folding would create the possibility of a mismatch between "the user thinks they suppressed it" and "it actually got suppressed".
- An unregistered code or prefix reports `CL018`; a two-letter prefix must be one of the 11 in ADR-0056 D1's table.
- A single specification must be 2 or 5 characters; any other length reports `CL018`.

**D3 The three sources take the union: environment variable < config file < command line.**

| Source | Form |
| --- | --- |
| Environment variable | `TATUM_SUPPRESS=AS014,PP` |
| Config file | `"suppress": ["AS014", "PP"]` |
| Command line | `--suppress AS014 --suppress PP` (repeatable; values may be comma-separated) |

**Union only, no subtraction** — there is no `--unsuppress`. The reason is that subtraction would require defining "the config suppresses A, the command line wants A back" priority and source tracking, with a benefit far smaller than the complexity. To fully bypass config suppression, use `--no-config` or delete the config item.

Invalid values from all three sources error rather than being ignored: the most dangerous thing about a mis-written suppression table is not "suppressed too much" but "thought it was suppressed when it was not" — silently ignoring would hide that deviation until much later.

**D4 Suppression is "complete discard", not "downgrade".**

A suppressed diagnostic does not enter the `errors`/`warnings` counts, does not trigger the backtrace hook, does not participate in `--max-errors`, and does not enter the sink. It is counted separately in `Diag.suppressed` (used only by unit tests and future statistics; not exposed externally in this version).

Rationale: only warnings/notes are suppressible, and they do not affect the exit code anyway; "discard" is the only handling that does not produce the secondary confusion of "counts disagree with actual output". A `--show-suppressed`-style "visible but not counted" form is not done in this version (see §3).

**D5 The effective suppression table is echoed in `--show-config actual`.**

Default operation is silent: suppressed diagnostics are neither output nor hinted at. The self-check means is one extra key in the `--show-config actual` JSON:

```json
"suppress": ["AS014", "PP"]
```

What is echoed is the **merged value of the three sources**, without source labels (consistent with other config items). This gives "why did this warning disappear" a single place to check.

**D6 The C side needs a code-level table, generated from `.def`.**

D1 requires "knowing whether a code is an error or a warning", but `src/diag_codes.def` is pure data (C does not include it, ADR-0056 D6). So a new generated artifact `src/diag_codes_table.h` is added: `gen_diag_codes.py` emits from `.def`

```c
static const DiagCodeEntry DIAG_CODE_TABLE[] = {
    {"AS014", DIAG_ERROR, "..."},
    ...
};
```

It is **committed to the repository** (the same pattern as `docs/diagnostics.md`) and checked by `diag_codes_check` for "consistency with `.def`"; thus the build does not depend on Python, but drift is caught by the gate. The number of checks rises from 5 to 6.

The generated artifact holds only codes and levels, not descriptions — descriptions remain in `.def` and `diagnostics.md`, avoiding a third copy.

**D7 The first version does not cover `tatum-dbg`.**

`tatum-dbg` takes no command-line options (it is an interactive session) and has no config-file entry, so its suppression table is empty and its behavior is unchanged. Its diagnostic codes use the `DB` prefix; if support is needed later, one interactive command suffices, outside this ADR's scope.

## 3. Alternatives and rejection reasons

| Approach | Rejection reason |
| --- | --- |
| GCC-style `--no-warn-<CODE>`, one option per code | Suppressing a whole prefix would take a dozen lines; and it is inconsistent with the existing "`--noun value`" option-table style. The ADR leaves room for extension: if needed later, it can be added as an alias on top of `--suppress` |
| Allow suppressing errors, exit code still 1 | "Fails but no output" is harder to troubleshoot than "extra output"; and it gives users the ability to turn off correctness checks |
| Allow suppressing errors, exit code becomes 0 | Equivalent to providing `--no-check`, directly conflicting with INV-06 |
| Subtraction between config and command line (`--unsuppress`) | Requires source tracking and priority definition, small benefit; `--no-config` already covers extreme cases |
| Downgrade suppressed diagnostics to note output | Changes the output stream, dragging goldens and log parsing along; and "a note also carries a position" would confuse the original "note is a backtrace chain" semantics |
| Hardcode the suppression table in code only (no CLI) | Does not satisfy the two real needs of "CI convergence" and "corpus comparison" |
| Use filename globs for scope | Suppression is orthogonal to "which file"; users want "I don't care about this warning", not "I don't care about any warning in this file" |

## 4. Consequences

- **New CLI option** `--suppress <code|prefix>` (repeatable) and environment variable `TATUM_SUPPRESS`; the config file gains a top-level key `"suppress"` (array of strings).
- **Three new codes**: `CL017` (this code's level is error, not suppressible), `CL018` (code or prefix unregistered / illegal length), `CL019` (number of suppression specifications exceeds the limit of 64).
- **New generated artifact** `src/diag_codes_table.h`; `diag_codes_check` gains a 6th check (byte-for-byte consistency with `.def`), and `--self-test` gains one case (a dirty table goes red).
- **`TatumOptions` gains two fields** (`suppress` / `n_suppress`), programmatically settable by library callers; when not set, behavior is exactly as now.
- `Diag` gains a `suppress` table and a `suppressed` count; `report()` does one more prefix/exact match (linear scan, upper bound 64 entries, few runtime diagnostics, negligible cost).
- Docs: `09-operations.md` §7, `guide-user-manual.md` §2.2 option table and §6 troubleshooting, `syntax-v0.1.md` §8.4, the contract section of `diagnostics.md` (generated).

## 5. Validation

- **Mechanism level**: unit tests cover ① exact-code suppression takes effect and `errors/warnings` do not increase; ② prefix suppression covers all warning/note under that prefix; ③ suppressing an error code is rejected (`CL017`); ④ unregistered code/lowercase code/illegal length are rejected (`CL018`); ⑤ the union of three sources is deduplicated; ⑥ more than 64 entries reports `CL019`.
- **Contract level**: a golden case asserts that under `--suppress PP072` the `%warning` does not appear and the exit code is unchanged; `--suppress PP071` (error) outputs `tatum: error[CL017]: …`.
- **Gate level**: `gen_diag_codes.py --check` covers the 6th check; injecting a dirty table goes red.
- **Regression level**: full Debug + Release ctest is green; without suppression arguments the output is byte-for-byte unchanged (this is the most important item).

## 6. Review triggers

1. A real scenario needing "suppress an error" appears: re-evaluate D1, at minimum requiring that "suppressing an error must simultaneously change the exit-code semantics", not just the output.
2. Per-file/per-rule suppression is needed (`--suppress AS014:file.s`): this ADR explicitly does not do scope subdivision; a new ADR will be needed then. **Already reviewed (ADR-0059 D1, 2026-11-21): kept out** — the key fact added is that "Tatum compiles one input file at a time, so the suppression table is already file-scoped", and adding path globs would only introduce new bugs like "relative to what / case sensitivity / how `-` counts". Reopen when Tatum compiles multiple files at once.
3. `--show-suppressed` is needed (visible but not counted): then evaluate whether to implement suppression as "downgrade to note" rather than "discard", and sync all goldens. **Already reviewed and landed (ADR-0059 D2, 2026-11-21): no downgrade**, only one statistics note (`CL020`) is added; D4's "complete discard" is unchanged, so existing goldens need no changes.
4. The environment variable conflicts across tools (set by another tool in CI): switch to recognizing only a more specific name under the `TATUM_` prefix, or degrade to CLI only.
