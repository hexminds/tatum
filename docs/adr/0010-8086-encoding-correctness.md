---
title: "Encoding correctness for the 8086 target: capability boundary and the implicit-1 form"
adr_id: ADR-0010
version: 0.6
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0010 Encoding correctness for the 8086 target: capability boundary and the implicit-1 form

- **Status**: Accepted (confirmed by funnyddq on 2026-11-18; implementation order in TC-003/004/005)
- **Date**: 2026-11-18
- **Scope**: `tools/cpus.dat`, `tools/insns.dat`, `src/lang_cpu_tables.h` (generated), `src/lang_insn_tables.h` (generated), `src/lang_asm.c`, `tools/gen_insn_tables.py`, `docs/syntax-v0.1.md`, `docs/design-insn-tables.md`, `docs/requirements.md`
- **Related**: FR-65 (`bits 16` and 8086 support), `docs/plan/roadmap.md` §8 G3, ADR-0001 (three-layer boundary), ADR-0002 (first-match ordering), ADR-0003 (generated artifacts)

## 1. Context and problem

`bits 16` and the base 8086 instruction set (G1, 2026-11-18) have shipped, but **the claim that "bytes produced under `cpu 8086` really execute on an 8086" does not currently hold**, for three reasons:

**(1) 186-only encodings are still emitted under `cpu 8086`.** Measured (this repository's binary):

| Source | Tatum output | Legal on 8086 |
| --- | --- | --- |
| `shl ax, 1` | `C1 E0 01` | No (`C0`/`C1` were added by the 80186) |
| `rol ax, 1` | `C1 C0 01` | No |
| `push 0x10` | `6A 10` | No |
| `imul bx, 3` | `69 DB 03 00` | No |
| `pusha` / `popa` | `60` / `61` | No |
| `insb` / `insw` / `outsb` / `outsw` | `6C` / `6D` / `6E` / `6F` | No |
| `leave` | `C9` | No |

This is not a "the code is a bit shorter" problem: `C0`/`C1`, `60`/`61`, `6C`–`6F`, `C9`, `6A`, `69`, `6B` are undefined encodings on the 8086/8088, and they do not raise an exception — they execute as undefined behaviour (for example, the 8086 aliases `60`–`6F` onto the `70`–`7F` conditional jumps), while `C1` is not a shift at all — **silently emitting code that runs off the rails**.

NASM 3.02 behaves the opposite way under the same conditions (§6 measurement table): `cpu 8086` assembles `shl ax, 1` to `D1 E0`, while `shl ax, 3`, `pusha`, `push 0x10`, `imul bx, 3`, `leave` and `ins*`/`outs*` all produce `error: no instruction for this cpu level`.

**(2) The capability model has no "80186" tier.** `[isa]` in `tools/cpus.dat` has only `i8086`/`i286`/`i386`/…, with no 186 key; the `80186`/`80188` model rows list `i8086` just like `8086`, and `i286` names `i8086` directly as its `parent`. So "the 186 has it, the 8086 does not" **cannot be expressed at the data layer**, leaving only two choices: gate no form at all (the status quo), or misclassify 186 forms as 8086 forms.

**(3) The documents and requirements recorded this backwards.** `docs/syntax-v0.1.md` §9.7 and the gap table in `docs/development-status.md` describe the difference above as "semantically equivalent, only affects code length"; the G1 cross-check entry in `docs/development-log.md` files `shl ax, 1`=`C1 E0 01` and `rol ax, 1`=`C1 C0 01` under "7 cases where Tatum uniformly uses the generic form"; and FR-65 goes further, listing `pusha`/`popa`/`insb`/`insw`/`outsb`/`outsw` as "8086 no-operand instructions". All three are ISA attribution errors: these were added by the 80186, not by the 8086.

**Why this must be handled now**: BIOS-class code (measured against real IBM PC BIOS sources) contains **65 occurrences** of the `SHL/SAL ...,1` spelling. Under the status quo every one of them is assembled to `C1`, rendering the whole ROM non-executable on an 8086/8088 — and `cpu 8086` cannot stop it; the directive merely provides false assurance.

## 2. Decision

**(1) Add the `i80186` tier to the capability model.** Append to the **end** of `[isa]` in `tools/cpus.dat` (bit order is declaration order; append only):

```text
i80186        80186       i8086       base    16
```

Sync two other data points: `i286`'s `parent` moves from `i8086` to `i80186` (the 286 is 186-compatible); the isa leaf of the `80186`/`80188` model rows moves from `i8086` to `i80186`. `8086`/`8088` stay on `i8086`. Regenerate `src/lang_cpu_tables.h`.

**(2) Register 186-only forms as `feat = i80186`.** Eight groups, 17 data rows (the group macros expand to 23 forms):

| Group | Data rows |
| --- | --- |
| `pusha`/`popa` | `FIXED.o16.60` / `.61` |
| `insb`/`insw`/`outsb`/`outsw` | `FIXED.6C` / `o16.6D` / `6E` / `o16.6F` |
| `leave` | `FIXED.C9` |
| `push imm` ×3 | `6A/n+ibs`, `B16 68/n+iw`, `B64 68/n+is` |
| `imul` immediate ×3 | `6B/r+ibs`, `69/r+iz` (three-operand), `69/r+iz` of `imul gprW,imm` |
| shift-by-immediate ×2 (template rows) | `C0`/`C1`, whose `$group shift4` expands to 6 forms |
| rotate-by-immediate ×2 (template rows) | `C0`/`C1`, whose `$group rot` expands to 4 forms |

Semantics: **unrestricted when no `cpu` appears** (matching the status quo and NASM's default); under `cpu 8086` these forms report the existing diagnostic `instruction 'pusha' requires 80186, which is not enabled by cpu '8086'`, with no new diagnostic text. `imul gprm8/gprmW` (`F6 /5`, `F7 /5`) and `shl/shr/sar/rol/ror ...,cl` (`D2`/`D3`) are 8086 instructions and are **not gated**.

**(3) Add a ninth GPR immediate suffix `n1`: shift/rotate by an implicit 1.** `D0`/`D1` take one operand (no immediate byte), while the source spells `shl ax, 1` with two, which the existing form model cannot express. Hence the new suffix `n1`, whose semantics are fixed: **the trailing operand must be the constant 1, and it emits no bytes**:

- Data rows (`shl`/`shr`/`sar`/`rol`/`ror` × `gprm8`/`gprmW`, 10 rows in total) are written `GPR.B16.NONE:D0/{p:X}+n1` and `D1/{p:X}+n1`;
- `B16` restriction: effective only under `bits 16`. `bits 64` keeps `C1`, preserving "zero byte change in 64-bit mode";
- Row order: the `n1` value carrier is narrower than the same-signature `ib` row, so `n1` rows must be **declared before the `ib` rows** (ADR-0002, first match); the generator's ordering check switches to rank-table comparison and **does not change the existing `IMM_CODES` values** (otherwise the `imm` field of every row in the generated header shifts, dragging every literal on the `emit` side with it);
- Counts that cannot be proven to be 1 (symbols, other constants): skip the `n1` row and fall back to `C1`, with stable two-pass length (same handling as the existing `ibs`); under `cpu 8086` this then reports the capability gap — the diagnostic is less blunt than NASM's `no instruction for this cpu
  level` but points at the correct cause;
- `strict byte/word` on the count skips the `n1` row (`strict` constrains encoding width, and `n1` has no width).

**(4) Correct three documentation statements.** §9.7 and the status table change from "only affects code length" to "`C0`/`C1` belong to the 80186; under 8086 only `D0`/`D1` are available"; FR-65's "8086" attribution for `pusha`/`popa`/`ins*`/`outs*` becomes 80186; roadmap §8 G3's classification changes from "pure optimisation" to "includes correctness (`D0`/`D1` are the only legal 8086 forms)", while `inc ax`/`xchg ax, bx`/`moffs`/accumulator short forms remain pure optimisation.

**(5) Non-goals for this batch (written into §9.7, not left silent):**

- **286/386/586 boundaries**: `movzx`/`movsx`/`cmovcc`/`setcc`/`bt*`/`bswap`/`cpuid`/`rdtsc` and friends remain unconstrained by `cpu`. This batch only makes `cpu 8086` trustworthy at the **186 boundary**; the 386 boundary involves grading hundreds of data rows one by one, which gets its own task group (G6) rather than being stuffed into this batch.
- `moffs` (`A0`–`A3`), accumulator short forms, `inc/dec` short forms, `xchg ax` short form: byte-equivalent, length only, still G3.
- `rcl`/`rcr` and aliases (`sal`/`xlatb`/`repz`/`repnz`): pure data rows, no ADR needed, separate L1 card (**done**: TC-005, 2026-11-18).
- `enter`: an 186 instruction, currently entirely missing, not added by this batch.
- A dedicated diagnostic for `shl ax, 3` under 8086: keep the capability-gap message.

## 3. Alternatives and why they were rejected

| Alternative | Reason for rejection |
| --- | --- |
| Add no 186 key and tag 186 forms as `i286` | Semantically wrong: the 286 is 186-compatible, so `cpu 286` must be able to assemble `pusha`; tagging them `i286` would stop 286 users from assembling 186 instructions and would also erase "the 186 has it" from the model |
| Add a separate `i186` key and keep `i286` on `i8086` | The 286's capability closure would not include the 186, so `cpu 286` could not assemble `pusha` — the opposite of the hardware. Fixing that requires changing `i286`'s parent, which is this proposal |
| Insert `i80186` in the middle of `[isa]` (right after `i8086`) | Violates `cpus.dat`'s hard constraint "extensions may only be appended to the end of `[isa]`: bit order is declaration order", changes every existing capability mask, and breaks the existing `CPU_FEAT_*` macro values |
| Maintain a blacklist of 186 mnemonics inside `lang_asm.c` | Violates INV-03 (instruction behaviour is driven by the data tables); it would also run a second decision path parallel to the existing per-form `cpu` gating, and the two would drift |
| Keep assembling `shl ax, 1` to `C1` and only error on the **`C1` row** under `cpu 8086` | Equivalent to "you cannot shift by 1 on an 8086", condemning a high-frequency spelling; NASM and the SDM both show the 8086 has `D0`/`D1`, so the correct fix is to add the form rather than ban the spelling |
| Reuse `n1` as an "`ibs` variant whose immediate equals 1" that still emits one byte | `D0`/`D1` have no immediate byte; emitting one yields an illegal length such as `D1 E0 01` |
| Renumber `IMM_CODES` once so `n1` sorts before `ib` | Shifts the `imm` field of every row in the generated header, forcing every literal in `emit_gpr_form`/`insn_imm_selectable` to follow; risk far outweighs benefit, while the rank table costs three lines |
| Enable `n1` under `bits 64` too (matching NASM, `shl rax,1`→`48 D1 E0`) | Violates this batch's "zero byte change in 64-bit mode" discipline and would require re-verifying every existing Golden and byte-level baseline; 64-bit short encodings belong to G3 |
| Do the 386 boundary in the same pass | Hundreds of data rows would need per-row ISA grading (most of the `0F` family is 386/586); the review surface far exceeds this batch and is irrelevant to the BIOS target |

## 4. Consequences

**Positive**

- `cpu 8086` becomes a trustworthy assertion at the 186 boundary: BIOS-class code whose capability gaps are not triggered produces output that executes on an 8086.
- `shl ax, 1` matches NASM byte for byte (`D1 E0`), and the 65 occurrences in real BIOS sources stop being assembled to 186 encodings.
- Gating still runs through the existing per-form path (`cpu_has(f->feat)` in `enc_insn_db`); `lang_asm.c` gets only two small `n1` changes (selectability test and the "emit no bytes" branch), in line with INV-03.
- With the 186 tier in the model, the later 286/386 boundaries can be appended along the same chain without touching the structure again.

**Negative and costs**

- Source that **used to assemble** under `cpu 8086` (such as `push 0x10`, `shl ax, 3`) now errors. This is a deliberate behaviour change (L2) and must be spelled out in §9.7 and the status table; source that does not name a `cpu` is unaffected.
- Because `i80186` is appended at the end of `[isa]`, `CPU_FEAT_NAMES`' display order no longer follows hardware chronology (readability only, not decision-making).
- `n1` is the ninth immediate suffix, so the suffix table in `design-insn-tables.md`, the generator comments and the validity rules in `check_insn_tables.py` must be updated in step; each new suffix makes the "immediate suffix + value-range ordering" contract more complex.
- Known residual divergence: `imul bx, 3` still assembles to `69 DB 03 00` while NASM emits `6B DB 03` (Tatum's `imul gprW,imm` registers only the `iz` form). Both are 186 encodings and neither affects 8086 gating, so this batch leaves it alone and records it in the status table.

## 5. Re-review triggers

- A 286/386/586 boundary is needed (G6 starts): `i386`/`i486`/`i586` form-level gating must then be appended after `i80186`, at which point the `[isa]` append strategy is re-reviewed.
- `bits 32` (G4) lands: `n1`'s `B16` restriction must widen to "16/32-bit", and the 32-bit bytes (`shl eax,1`→`D1 E0`) must be re-checked.
- G3 implements the short forms (`moffs`, accumulator, `inc`/`xchg` short forms): they are the same kind of "value-range-sensitive form selection" as `n1` and need a unified ordering contract.
- A second "zero-byte immediate" semantic appears (for example `aam`/`aad`'s implicit 10): that means `n1` should generalise into an "implicit immediate" category rather than a single-value suffix.
- If `cpu`'s default semantics change to "8086 by default": this batch's premise of "no `cpu` means unrestricted" no longer holds, and every Golden must be re-evaluated.

## 6. Evidence

Measured with NASM 3.02 (`nasm -v` → `NASM version 3.02 compiled on Jun 28 2026`), `bits 16`, `-f bin`, verified with `xxd`; `cpu 186` is NASM's model name, `80186` is rejected as `unknown CPU type`:

| Source | `cpu 8086` | `cpu 186` |
| --- | --- | --- |
| `shl ax, 1` | `D1 E0` | `D1 E0` |
| `shl byte [bx], 1` | `D0 27` | `D0 27` |
| `shr word [bx], 1` | `D1 2F` | `D1 2F` |
| `rol byte [bx], 1` | `D0 07` | `D0 07` |
| `shl ax, cl` | `D3 E0` | `D3 E0` |
| `shl ax, 3` | `no instruction for this cpu level` | `C1 E0 03` |
| `pusha` | rejected as above | `60` |
| `insb` | rejected as above | `6C` |
| `leave` | rejected as above | `C9` |
| `push 0x10` | rejected as above | `6A 10` |
| `imul bx, cx, 3` | rejected as above | `6B D9 03` |
| `imul bx, 3` | rejected as above | `6B DB 03` |

Without a `cpu` directive NASM accepts both `shl ax, 3` (`C1 E0 03`) and `pusha` (`60`) — consistent with this project's existing "no `cpu` means no restriction" semantics, which is why this ADR does not change the default behaviour.

Other evidence:

- Existing code: `cpu_has`/`cpu_allows` in `src/lang_asm.c` (`feat == 0` means unrestricted), the per-form `f->feat` check in `enc_insn_db`, the `ibs` value-range test in `insn_imm_selectable` (`n1` extends the same pattern), and the immediate branch of `emit_gpr_form`.
- Data: the "append only" constraint on `[isa]` in `tools/cpus.dat` and the closure checks in `tools/gen_cpu_tables.py` (parent must already be defined, a model's closure must contain the base key, a closure key's `min_bits` must be ≤ the model's `max_bits`) — appending `i80186` (min_bits 16) and pointing `i286.parent` at it satisfies all three.
- Documents: `docs/syntax-v0.1.md` §9.3 (`cpu` and the `[isa]` key table), §9.6 (encoding spec, immediate form selection), §9.7 (gap table); the FR-65 text; the G1 cross-check entry in `docs/development-log.md`; `docs/plan/roadmap.md` §8 G3.
- Measurement material (not tracked; `temp/` is gitignored): `coverage.py` under `temp/bios8086/` (128-item 8086 checklist), `probe2.py` (186 encodings and gating), `nasm/` (NASM cross-check), `bios_mnem2.py` (mnemonic census over real BIOS sources).
- On 2026-11-18 the user chose "do P0 first: 186 gating + `D0`/`D1` + cpu gating, deliver the design and the card first".
