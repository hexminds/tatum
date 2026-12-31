---
title: "Configurable input-size and line-length ceilings (default unlimited) (L2)"
adr_id: ADR-0301
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
source_of_truth: false
---

# ADR-0301 Configurable input-size and line-length ceilings (default unlimited) (L2)

- **Status**: Accepted (2027-01-01; owner approved in chat: "批准")
- **Date**: 2026-12-31
- **Scope**: Add two opt-in configuration keys and CLI options to `tatum`:
  - `--max-input-bytes` / `max-input-bytes` (default `0` = unlimited)
  - `--max-line-bytes` / `max-line-bytes` (default `0` = unlimited)
  with new diagnostic codes (`IO008` for input bytes, `IO009` for line bytes — exact IDs confirmed
  against `src/diag_codes.def` at implementation time), plus config/doc/`--show-config` Golden
  updates.
- **Related**: `docs/security-privacy.md` §2 (`T-02`), §2.1, §3; `docs/charter.md` §7;
  `docs/plan/p30-toolchain-maturity-plan.md` §6 (`D-02`); `docs/keywords.md` §7; `INV-06`,
  `INV-07`, `INV-08`.

## 1. Context and problem

`tatum` already enforces hard limits on recursion and expansion (`--max-depth` 256,
`--max-include` 64, `--max-rep` 1,000,000; see `docs/security-privacy.md` §3). However, input
file size and single-line length remain uncapped (`T-02`).

Measured Release memory baselines (`docs/security-privacy.md` §2.1) show peak working set grows
linearly with source text at ~19× source bytes + 9.7 MB startup floor (e.g., 26.7 MB source →
521.7 MB peak; 20.0 MB single line → 414.7 MB peak). Disassembly peaks at ~2× input bytes
(64 MB → 137.9 MB).

For normal local builds this matches NASM, so imposing a non-zero default ceiling would be a
breaking CLI contract change (`INV-07`) that can reject valid large generated files. At the same
time, callers running `tatum` on untrusted input (CI, playgrounds, embedded pipelines) need a
built-in, deterministic, diagnosable ceiling rather than relying solely on OS `ulimit` or
container OOM kills.

## 2. Decision

1. **Two new configuration items, defaulting to `0` (unlimited)**:
   - `max-input-bytes` / `--max-input-bytes <N>` (`uint64_t` or `int64_t`, `>= 0`): maximum raw
     byte count read from any single input source file (primary input, `stdin`, or `%include`
     target) or binary input in `--disasm` mode. `0` disables the check.
   - `max-line-bytes` / `--max-line-bytes <N>` (`uint64_t` or `int64_t`, `>= 0`): maximum byte
     length of a single line (excluding trailing `\r`/`\n`) in text assembly input. `0` disables
     the check.
2. **Precedence and config integration**: follow the existing config contract (CLI >
   `tatum.jsonc` > built-in default `0`). Emit both keys in `--show-config` (JSON) so the
   contract is observable and pinned by Golden tests.
3. **Validation**: invalid values (negative, non-numeric, overflow) report `CL003` and exit with
   code `2`, matching `--max-depth`, `--max-include`, and `--max-rep`.
4. **Boundary semantics (matching existing limits)**: `size == limit` is **allowed**;
   `size > limit` is **rejected** with a source-located diagnostic (`INV-06`) and non-zero exit
   code (`1` for runtime input violation).
5. **Cross-platform determinism (`INV-08`)**: checks operate on raw byte counts (with `\r`/`\n`
   line endings stripped before measuring line length) so Windows, Linux, and macOS agree on
   boundary acceptance/rejection for identical logical inputs.
6. **Check sites**:
   - File size check before allocating the full read buffer (using `fseek`/`ftell` or bounded
     streaming reads when reading `stdin` or unseekable streams).
   - Line length check while scanning lines in the input buffer/reader before lexing/parsing.
   - Applying `max-input-bytes` per-file prevents a single huge file or include from exhausting
     memory; cumulative total bytes across all `%include`s is out of scope for this ADR (see §5
     review trigger).

## 3. Rejected alternatives

1. **Non-zero default hard ceilings (Option B, L3)**: rejected by owner in favor of Option A.
   Non-zero defaults change existing behavior for legitimate large generated sources and require
   an L3 contract exception.
2. **Keep `T-02` permanently uncapped with no CLI option (Option C)**: rejected because CI,
   sandboxed, and untrusted-input callers benefit from an explicit, deterministic abort with a
   clear diagnostic rather than OS OOM termination.
3. **Total cumulative bytes across all `%include` files**: deferred to keep semantics simple and
   predictable (matching per-file / per-`%rep` scope); existing `--max-include` (64) already
   bounds nesting depth.

## 4. Consequences

### Positive

- Zero behavior change for existing users and Goldens unless the new flags/keys are set.
- Callers handling untrusted input can enforce deterministic, diagnosable memory guards directly
  via CLI or `tatum.jsonc`.
- Preserves `INV-05` (C11 stdlib only), `INV-06` (source location on diagnostics), `INV-07`
  (backward-compatible CLI default), and `INV-08` (byte/logical parity across OSes).

### Negative / Risks

- `--show-config` Golden output changes because two new keys are serialized.
- Callers who do **not** pass `--max-input-bytes` / `--max-line-bytes` still rely on external
  limits (`ulimit`/containers) against untrusted inputs; `docs/security-privacy.md` §2 must state
  this honestly.
- Slightly more branching in file/stream reading paths (careful handling of `stdin` and CRLF).

## 5. Review triggers

Re-open this ADR if any of the following occurs:

1. A downstream consumer (e.g., `tatum-playground` or CI runner) requires a **cumulative**
   across-`%include` byte ceiling because per-file limits prove insufficient against fan-out
   includes.
2. Default `0` (unlimited) is later reconsidered in favor of a non-zero default (which would
   require a new L3 ADR).
3. Disassembly or macro-expansion output needs a separate output-byte ceiling.

## 6. Verification plan (upon acceptance)

1. Update all four config touchpoints per `AGENTS.md` §3: built-in defaults (`src/config.h` /
   `src/config.c`), merge logic (`CLI > config > default`), `docs/keywords.md` §7, and
   `--show-config` Golden + precedence unit tests.
2. Add TDD red-before-green tests covering:
   - Default `0` leaves large-file / long-line assembly unchanged.
   - `size == limit` allowed and `size == limit + 1` rejected with source location (`INV-06`)
     for both `--max-input-bytes` (regular file, `stdin`, `%include`, `--disasm`) and
     `--max-line-bytes` (LF and CRLF).
   - Invalid values (negative, non-numeric) return `CL003` with exit code `2`.
3. Update `docs/security-privacy.md` §2/§3 and `docs/plan/p30-toolchain-maturity-plan.md` §6.
4. Run `python tools/format.py`, `python tools/build.py -c both --test`, and
   `python tools/verify.py --gates-only`.
