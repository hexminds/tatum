---
title: Comparison and Measurement Report Archive Index
doc_id: COMPARE-INDEX
version: 0.19
status: Draft
owner: funnyddq
last_reviewed: 2027-01-02
source_of_truth: false
---

# Comparison and Measurement Report Archive Index

This directory holds **evidence snapshots taken at a point in time**: comparisons with NASM / MASM, cross-checks, gap analyses, and one-off measurements on real corpora. They answer "what was measured then, and why was it judged this way" — they are **not** the authority for current behavior. Behavior follows `syntax-v0.1.md`, `design-*.md`, the code and `tests/`; regression numbers have their single source in `development-status.md`.

Archiving means **paths and conclusions are frozen**: once a report is written it is not rewritten as the implementation evolves (except for errata). When a conclusion lands, it is carried forward by a new ADR / task card / test, and the report remains historical evidence only.

## 1. Archive Index

| File | Topic | One-line conclusion | Landed | Invalidation condition |
| --- | --- | --- | --- | --- |
| [`nasm-comparison.md`](./nasm-comparison.md) | Architecture comparison | Division of labor between design philosophy and module boundaries: Tatum follows the SDM, NASM is only a byte-for-byte cross-check baseline | 2026-11-19 | Section rewritten wholesale on a major architecture change (e.g. switching matching models) |
| [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md) | Gaps and remediation | Measured list of feature / encoding-length / performance gaps, with fix progress | 2026-11-20 | Each row becomes "landed" once its gap is fixed; do not treat this as the current gap list |
| [`libjpeg-turbo-corpus-2026-11.md`](./libjpeg-turbo-corpus-2026-11.md) | Real-corpus acceptance | All 71 libjpeg-turbo SIMD assembly files are **byte-for-byte identical** (71/71) after the `preproc` front end + NASM assembly; the reason the as-is run was 0/71 is that `.nolist` was treated as an instruction | 2026-11-19 | Any byte change under `tests/corpus/libjpeg-turbo-simd/` (`UPSTREAM.md` records `ab2cb1a9` + sha256) |
| [`bios-5150-port-report.md`](./bios-5150-port-report.md) | ROM port verification | The IBM 5150 BIOS 8KB image is semantically equivalent after reassembly through the `lang` front end; incidentally surfaced BUG-016/017/018 | 2026-11-18 | Input material and scripts are not committed; re-running requires your own ROM |
| [`nasm-matching-model-2026-11.md`](./nasm-matching-model-2026-11.md) | NASM matching model | `MOK_FUZZY*` is a **dead enum** (the working size-inference fallback was removed in 2024-08, and the remaining scales were never assigned), so it is effectively first-match; its real strength is size-constraint intersection + uniqueness checking | 2026-11-20 | Upstream gains a `return MOK_FUZZY*` (which would mean scoring was actually implemented and validated) |
| [`masm-matching-model-2026-11.md`](./masm-matching-model-2026-11.md) | MASM matching model | MASM neither scores nor reports ambiguity: when it cannot pin the width it emits `A2023` outright; the iced adjudication of `8C 00`/`66 8C 00` establishes the "equivalent = same iced code" criterion | 2026-11-20 | Diagnostics and probes must be re-run after a major MASM version change (14.51 → **14.52**, measured 2026-12-02); from 14.52 it supports the first APX batch, three-operand ND and automatic EGPR REX2, see [`reference/sources.md`](../reference/sources.md) §3 |
| [`nasm-macro-gap-2026-11.md`](./nasm-macro-gap-2026-11.md) | Macro and preprocessor gaps | 130 probes built from manual chapters 5/6/7: `same` 38, **silent `bytes_diff` 18**, `gap` 73; the gaps converge into four blocks — "preprocessor functions 25 / single-line macro machinery 16 / standard macros and macro packages 22 / multi-line macro parameters 8" — and `struc NAME, base` is flagged as the substantive defect behind TC-109 | 2026-11-23 | Rows should turn `same` as each batch (TC-110…117) lands; re-run the probes when NASM moves to 3.03 |
| [`nasm-architecture-analysis.md`](./nasm-architecture-analysis.md) | NASM source architecture | NASM 3.02's module layering and pipeline (preprocess—parse—multi-pass encode—backend emit); encoding treats data tables as the source of truth and isolates backend differences behind function tables; annotated section by section with what is worth borrowing and what is legacy baggage | 2026-11-21 | Line numbers and function names need re-verification after a major NASM version change |
| [`nasm-syntax-linebreak-evidence-2026-11.md`](./nasm-syntax-linebreak-evidence-2026-11.md) | Line-continuation handling and evidence for remaining NASM compatibility gaps | Continuation works on two layers: the preprocessor layer honors a trailing `\`, the lang lexer layer honors newlines only inside `()`/`[]`, and the default `asm` dual path agrees byte for byte; the two gaps under `--syntax=nasm` plus the list of deliberate deviations; the manual's §3.3 bracketed cross-line example reports `PA002` on the default front end (card not opened) | 2026-11-29 | Update per new ADR / task card once the manual or the lang/preproc layering changes; never treat this as authoritative for current behavior |
| [`instruction-coverage-probe-2026-11.md`](./instruction-coverage-probe-2026-11.md) | 16/32/64 coverage and execution capability probe | All three current criteria green (CTest 283/283, matrix 117/186, corpus 71/71, round-trip 1622 items); adding single-step/registers to `tatum-dbg` hits the Non-goal + ADR-0052 D4 + P17 boundary, with no reusable CPU state available | 2026-11-29 | Update per the new card once ADR-0112 is approved or the criteria expand; never treat this as authoritative for current behavior |
| [`nasm-insn-coverage-audit-2026-11.md`](./nasm-insn-coverage-audit-2026-11.md) | Instruction coverage audit | Using NASM 3.02 manual Appendix F as the candidate universe and fixed-template black-box double assembly, it gives only the candidate list of "NASM accepts but tatum rejects" plus three counts (current snapshot: both sides succeed 1268 / candidates 10 / undetermined 599; the 10 candidates have each been classified by TC-252 as deliberate deviation or out of scope, and the matrix locks them with `gap:`); the literal difference set contains aliases and hand-written-family false positives and is not a gap criterion (ADR-0115 / TC-163) | 2026-11-30 | Re-run `--check` after a NASM version or `TEMPLATE_VERSION` change; candidates that get implemented are carried by new ADR/TC, and never treat this as authoritative for current behavior |
| [`insn-coverage-census-2026-12.md`](./insn-coverage-census-2026-12.md) | Instruction mnemonic census | Taking the 1996 mnemonics in NASM 3.02's `insns.dat` as the universe and cross-checking byte by byte in bits 16/32/64: of the 615 NASM-only mnemonics, **363 cannot be assembled by tatum** (77 silently emit 0 bytes, 286 report `AS121`); gaps classified by AVX-512/VEX/x87/system/vendor | 2026-12-02 | Re-run [`insn_census.py`](../../tools/probes/insn_census.py) after a NASM version, template or tatum instruction-table change; conclusions carried by TC-273…TC-279 |
| [`intelxed-crosscheck-2026-12.md`](./intelxed-crosscheck-2026-12.md) | XED cross-verification reference | Registers the local XED checkout (`v2026.11.29` / `65b44ab`) as a "corroborating" source: 7 items in the APX field-reinterpretation check table, uncovering that map4 does not forbid masking (a real defect — `push2 {k5}` is rejected by NASM but accepted here) and the naming bias where `evexb` is actually ND | 2026-12-02 | Re-verify with the search expressions after a major XED version change or once this project implements the NDS/SCC/NF forms; any conclusion found wrong is carried by a new ADR/TC |
| [`insn-form-gap-audit-2026-12.md`](./insn-form-gap-audit-2026-12.md) | Form-level audit wrap-up | Byte-by-byte audit of 4063 signatures / 11374 variants; the 337 initial candidates were all classified through TC-284…TC-291, and the final run gives same 10784 / reject 86 / diff 20 / nasm_fail 156, with all 86 explained by NASM permissiveness and no real gaps (TC-283/291, ADR-0204/0206) | 2026-12-03 | Re-run `insn_form_census.py --check` after an instruction-table or NASM version change; implementing those 86 requires an ADR first to revise §4.2; this document has status: Accepted and is where the current conclusion lands |
| [`preproc-read-buffer-2026-11.md`](./preproc-read-buffer-2026-11.md) | Read-in strategy benchmark | `--read-buffer` stream mode versus the `fgets` line path differs by −1.2%…+1.1% on a real corpus (within noise), so `N=0` keeps the default; the benefit is capability rather than speed, and dual-mode identity is guarded by `TestReadBuffer` (TC-132 / ADR-0096) | 2026-11-25 | Re-run `tools/bench/preproc_read.py` on another machine or corpus; absolute timings are not a contract, dual-mode identity is |
| [`x86-shift-count-one-encoding.md`](./x86-shift-count-one-encoding.md) | Encoding compatibility note | Encoding note for shift/rotate with "count of 1", plus the `D0`/`D1` recommendation; the landed conclusions are ADR-0010 and ADR-0012 (originally under `compatibility/`, moved in by ADR-0232 D1) | 2026-11-18 | Re-verify after an instruction-table or encoding-selection change; the ADRs are authoritative for the landed conclusions, this document keeps only the explanation |
| [`bochs-qemu-architecture-comparison-2027-01.md`](./bochs-qemu-architecture-comparison-2027-01.md) | Bochs/QEMU architecture comparison | Neither Bochs 3.1 nor QEMU 11.1.5 ships a text x86 assembler; Bochs unifies decoding and Intel/GAS disassembly via X-Macros, QEMU decouples SDM-style `decode-new` from Capstone disassembly, while Tatum stays zero-dependency with one `insns.dat` source driving both assembly and disassembly | 2027-01-02 | Re-verify after a major Bochs/QEMU version upgrade or a Tatum instruction-table architecture change |

## 2. Archive Rules

1. **Register new reports first**: always land them in this directory and add a row to §1 of this file, with `source_of_truth: false`; open a card per ADR-0008 when a conclusion needs to land. The parent map `../index.md` §1.5 registers this directory with the `comparison/*.md` glob rather than copying the table, so `index.md` **need not** be edited again — and because the parent map needs no edit, this file's list must cover every report in this directory.
2. **No half-authoritative copies**: analysis drafts in temporary directories must, once the conclusion is formed, **either be promoted into this directory or deleted**. Two out-of-sync copies are worse than none.
3. **Keep number scopes separate**: the numbers in reports are single measurements and are a different scope from the regression numbers in `development-status.md`; neither may overwrite the other.
4. **Promote evidence scripts**: reproducible probes go in [`../../tools/probes/`](../../tools/probes/) and are written only to `temp/probes/`, never into CTest; any judgment that must hold long term must land in `tests/`.
5. **Errata do not change conclusions**: when a report turns out wrong, fix that report and bump its `version`, and record it in `../../tracking/development-log.md`; do not rewrite the report to look like "it still holds today".

## 3. Evidence Environment for the 2026-11 Batch

| Item | Version / Location |
| --- | --- |
| NASM binary | 3.02, `~/AppData/Local/Programs/NASM/` |
| NASM source | `nasm-3.02-50-gfbdc88565`, `~/github/netwide-assembler/nasm` |
| MASM | `ml64.exe 14.52.37029.0` (VS 2026 Enterprise 18.12.12412.261, toolchain directory `14.52.37025`; no public source) — **registered as S-11** ([`reference/sources.md`](../reference/sources.md) §2), used as structural corroboration and not part of the three criteria |
| Disassembly adjudication | `iced-x86` (Python 3.15) |
| Intel XED | `v2026.11.29` / `65b44ab`, local checkout `~/github/intelxed/xed` (read-only corroboration, Apache-2.0) |
| Tatum | The `master` HEAD at the time each report landed, 2026-11-18…20, see `../../tracking/development-log.md` |

## 4. Where the Conclusions Went

| Report conclusion | Carried by |
| --- | --- |
| "None of the three is a scoring model; ambiguity can be resolved along three routes" | ADR-0054 §2 D2/D3, `design-insn-tables.md` §3 |
| "NASM's strength is size intersection + uniqueness checking" | ADR-0054 §2 D4 (with the explicit reason for not adopting it: this repository has no declaration of "which sizes this form permits") |
| "Equivalent = same iced code" | The 0.3 revision of ADR-0054 §9 |
| libjpeg-turbo 71/71 | The corpus acceptance entry in `development-status.md` |
| BIOS 8KB semantic equivalence + three defects | `tracking/bug-log.md` (BUG-016 / BUG-017 / BUG-018) |
| MASM's diagnostic grading | ADR-0054 landing step S2 |
