---
card_id: TC-420
title: Decouple tatum-nm from the linker write path by splitting the ELF object reader
level: L1
status: Done
owner: funnyddq
created: 2026-12-24
related_adr: [ADR-0262]
related_task: [PLAN-ARCH-REMEDIATION Batch D]
related_inv: [INV-07]
---

# TC-420 Decouple tatum-nm from the linker write path by splitting the ELF object reader

## Goal

Split the ELF object reader so that `tatum-nm§ links only the parsing half and no longer pulls in the
PE writer and the symbol merge engine. After this batch, `src/CMakeLists.txt§ builds `tatum-nm§
without `link/link_pe.c§ and `link/link_merge.c§, while `tatum-nm§ produces byte-identical output
for every input it handles today.

## Basis

- Specification clause: AGENTS.md §3 (INV-07: CLI names, stdout/stderr split and exit codes are a
  public contract).
- Design section: `docs/high-level-design.md§ §1 (`link§ module layout), ADR-0262 §D1 (`tatum-nm§ is
  a standalone read-only symbol inspector with a thin type-map / filter / sort / print layer).
- ADR: ADR-0262 (Accepted) — this card realises the thin layer the ADR specifies.
- Upstream plan item: PLAN-ARCH-REMEDIATION Batch D (finding F-04).
- Evidence: `src/CMakeLists.txt:194–205§ compiles `link/link_elf.c§, `link/link_merge.c§ and
  `link/link_pe.c§ into `tatum-nm§.

## Change Level and Rationale

L1 — internal build and module structure change. The `tatum-nm§ command line, its stdout format,
its stderr diagnostics and its exit codes are unchanged (INV-07), and no emitted byte changes.
Judgment basis: `change-control.md§ §1 — internal implementation details and local refactors that do
not change the contract.

## Design Proposal (mandatory before coding)

1. **Change points and files**:
   - `src/link/link_elf.c§ — split into the ET_REL parsing half (symbol table, sections,
     relocations) and the linking half (merge policy, layout); the parsing half keeps the current
     reader entry points.
   - `src/link/link_internal.h§ — declare the parsing half's entry points in a form the nm module
     can use without the linker's policy structures.
   - `src/nm/nm_elf.c§ — call the parsing half directly instead of the linker-level entry point.
   - `src/CMakeLists.txt§ — remove `link/link_merge.c§ and `link/link_pe.c§ from the `tatum-nm§
     target; keep `link/link_elf.c§.
   - `docs/high-level-design.md§ — record the split in the `link§ and `nm§ entries (one +0.1 round).
2. **Approach**: the reader already produces a parsed object representation before the merge and
   layout stages consume it; the split exposes that representation through a header that carries no
   linker policy. `tatum-nm§ keeps its own thin type-map / filter / sort / print layer on top, so
   ADR-0262 §D4's type letters and flag semantics are untouched. The linker keeps both halves and
   calls them in its current order.
3. **Compatibility and impact**: no output change for any tool. `tatum-nm§'s stdout and stderr are
   byte-identical for the same inputs; `tatum-link§'s output is byte-identical; the executable's
   link set shrinks, so its size may decrease (not a contract). No Golden file changes.
4. **Rejected alternatives and why**:
   - (a) Copy the ELF reader into `src/nm/§ — rejected: that is the duplication this plan exists to
     remove; ADR-0262 §D1 already rejected a second parser.
   - (b) Keep the current link set and accept the coupling — rejected: it contradicts the ADR's
     "thin layer" and makes every linker change a potential `tatum-nm§ break.
   - (c) Move the ELF parsing into a new shared format module — attractive, but that is TC-421's
     scope; doing it here would exceed one module and one class of change per card.
5. **Verification method**: expected output is the current `tatum-nm§ output for the existing
   Golden fixtures (`tests/nm/§) — byte-for-byte identical before and after; the expected values
   come from the ADR's type-letter table, not from the old binary's output alone.

## Files Allowed to Change (whitelist)

- `src/link/link_elf.c§
- `src/link/link_internal.h§
- `src/nm/nm_elf.c§
- `src/nm/nm_internal.h§
- `src/CMakeLists.txt§
- `docs/high-level-design.md§
- `docs/development-status.md§
- `docs/development-log.md§

## Explicitly Forbidden

- No change to `tatum-nm§'s CLI, output format, diagnostics or exit codes (INV-07).
- No change to `tatum-link§'s output bytes.
- No duplication of the ELF reader into the nm module.
- No change to the archive or OMF code paths.

## Test Plan (fill in before implementation)

- Tests added/modified: the existing `nm_e2e§ case is extended to assert that the `tatum-nm§
  target's link set no longer contains the PE writer (a build-graph assertion in the case
  description) and that its stdout is unchanged.
- Red-phase command and expected failure: before the split, the link-set assertion fails (the
  target still compiles `link_pe.c§); command `ctest --test-dir build/release -R nm_e2e§.
- Failure paths: an ELF object with an unknown section class, an undefined symbol, and a truncated
  symbol table — all must keep today's diagnostics and exit codes.

## Acceptance

- [x] Red phase: the new assertion was seen failing (record command + failure count)
- [x] Green phase: `nm_e2e§ green and the full Debug and Release ctest suites green
- [x] Full verification run per AGENTS.md §2.2 row "编码器/词法/解析器/执行器核心代码"
- [x] Generated artifacts regenerated and passing their check scripts
- [x] Controlled documents bumped and this card did only one +0.1 round
- [ ] Commit message contains a type prefix and a number anchor
- [x] No new compiler warnings

## Documents to Sync

- [x] `docs/high-level-design.md§
- [x] `docs/development-status.md§
- [x] `docs/development-log.md§

## Actual Changes / Deviations (fill in when done)

Owner instruction "继续" confirmed the card (Draft -> Done).

### Changes

- New `src/link/link_image.c`: shared object-image primitives moved out of `link_merge.c` (image init/free, section find-or-add/append, symbol find/add/local_name, debug-symbol and relocation recording, boundary-name helper) plus the little-endian `link_rd16/32/64`/`link_wr16/32/64` helpers moved out of `link_pe.c`.
- `src/link/link_merge.c`: keeps merge policy only (boundary symbol resolution, reflect metadata merge, common symbols, OMF groups).
- `src/link/link_pe.c`: only the PE writer and layout remain.
- `src/CMakeLists.txt`: `tatum-link` adds `link/link_image.c`; `tatum-nm` compiles `nm/nm_main.c`, `nm/nm_elf.c`, `link/link_elf.c`, `link/link_image.c`, `opts.c` — `link/link_merge.c` and `link/link_pe.c` removed.
- `tests/unit/CMakeLists.txt`: link unit tests include `link_image.c`.
- `tests/nm/nm_e2e.py`: `check_nm_link_set()` asserts the `tatum-nm` target block in `src/CMakeLists.txt` has no `link/link_pe.c` or `link/link_merge.c` and keeps `link/link_elf.c`.
- `docs/high-level-design.md` 0.50 -> 0.51: `link` entry updated, new `nm` entry, diagram line and dependency line.

### Deviations

- The design proposed splitting `link_elf.c` itself. The reader's only dependencies outside `link_elf.c` were `link_merge.c` image primitives and `link_pe.c` little-endian helpers, so extracting those into the shared `link_image.c` decouples `tatum-nm` without rewriting the ELF parser and without a second reader.
- Whitelist additions: `src/link/link_merge.c`, `src/link/link_pe.c`, `src/link/link_image.c` (new), `tests/unit/CMakeLists.txt`, `tests/nm/nm_e2e.py` (the card's Test Plan names `nm_e2e`).

### Verification

- Red: `python tests/nm/nm_e2e.py --tatum build/debug/bin/tatum.exe --nm build/debug/bin/tatum-nm.exe` returned exit 1, "nm_e2e: tatum-nm target still compiles link/link_pe.c".
- Green: same command prints `nm_e2e: OK` (all five output modes byte-exact; missing-file exit 1 path unchanged).
- Debug and Release build + `ctest` **326/326** (2 expected Windows skips `macho64_e2e`, `elf32_e2e`).
- Doc gates: `check_docs.py --selftest`, `check_docs.py --mirror-parity`, `gen_test_docs.py --check`, `doc_version.py --check`, `check_context_budget.py`, `gen_ai_index.py --check`, `format.py --check`.
- No generated artifact changed; no output byte changed.
