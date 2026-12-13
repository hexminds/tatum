---
title: The three-layer responsibilities of matching / selection / encoding and how width defaults are evidenced
doc_id: ADR-0054
adr_id: ADR-0054
version: 0.11
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0054 The three-layer responsibilities of matching / selection / encoding and how width defaults are evidenced

- Status: Proposed (proposed 2026-11-20; the same day, per measurements, the "merge arbitration table" was revised into a "width-default witness suite", see §9)
- Scope: `src/lang_disasm.c` (D5), `tests/unit/` (D2's witness suite), `design-insn-tables.md` §3, the `insns.dat` header comment
- Related: ADR-0002 (first match + row order as priority; this ADR **fills** its gap and **leaves** its conclusion unchanged), ADR-0018 (the `8C`/`8E` width family), ADR-0032 D3 (rejects a generic "take the shortest"), ADR-0053 D3 (round-trip criterion), `comparison/nasm-matching-model-2026-11.md` (evidence)
- Upstream requirement: on 2026-11-20 the user asked "can matching scoring be made configurable? can matching correctness and encoding priority be separated?"

## 1. Background

### 1.1 Three pieces of logic crammed into one loop

The candidate loop in `src/lang_asm.c` (around lines 5680–5800) actually carries three responsibilities, but only the first is treated as "matching":

| Aspect | Code location | Nature |
| --- | --- | --- |
| Feasibility filtering | `mode_skip` / decorators / high registers / `match_insn_op` / `insn_imm_selectable` / `bcst` / map-level cpu / `feat` | Pure filtering, already compliant |
| Uniquification | `break` at the first passer | **Table order is priority, implicit** |
| Length preference | inside `emit_*_form` (`83`/`81`, branch relaxation, `strict`, `D64` forcing `REX.W`) | Already decoupled from selection (ADR-0032 D3) |

The problem is not that "the layers are not separated" but that **the basis of the second layer cannot be reviewed**: it is a physical order of 2462 lines, and the intent is written only in comments.

### 1.2 A concrete silent gap: width-free operands

After TC-067, `mov [rax], es` satisfies three rows at once:

```
mov   r16/m16,sreg   GPR.NONE:8C/s    → 66 8C 00
mov   r32/m32,sreg   GPR.NONE:8C/s    → 8C 00
mov   r64/m64,sreg   GPR.NONE:8C/s    → 48 8C 00
```

Bare memory gives no width, and all three rows accept it; **whether `66` is emitted depends entirely on row order**. This is not wrong code (`66 8C 00` is legal), but it belongs to "silently take the first match though equivalence cannot be proven" — move `r16/m16` later and the whole repository's tests may stay green while the behavior changes.

The key point: this kind of shape — "the input does not give a width, and the form chooses for it" — is **rare**. Measured (`bits 64`):

```
push [rax]            = FF 30            bare memory takes the mode-default 8 bytes
pop [rax]             = 8F 00
call [rax]            = FF 10
mov [rax], es         = 66 8C 00         bare memory takes 16-bit (narrow)
vpmovsxbw xmm0, [rax] = C4 E2 79 20 00   takes m64
inc [rax]             = error: operand size required
add [rax], 1          = error: operand size required
mov [rax], 1          = error: operand size required
```

**Bare memory in the GPR family is not "width-free"; it is an error** — it demands an explicit width. True width freedom appears only in a few families (the indirect forms of `push`/`pop`/`call`/`jmp`, `mov sreg`, vector and x87 memory operands, and the `vpmov*` family).

### 1.3 Conclusions of two investigations (evidence in `comparison/nasm-matching-model-2026-11.md`)

- **NASM's "scored matching" is dead code**: `MOK_FUZZY1..8` in `asm/assemble.c` (`fbdc88565`, `nasm-3.02-50`) has only the enum definition and zero assignments; across all history only `c9457d42a` (2024-08) ever touched it, and it **removed** a previously working size-inference fallback. Actual behavior is first match (`if (m > merr)` strict greater-than + `MOK_GOOD` → `break`).
- **What NASM really relies on is size-constraint intersection**: `smsize &= isize[i]` → an empty intersection reports `OPSIZEMISMATCH`, `!is_power2(smsize)` reports `OPSIZEMISSING` (not unique = refuses to pick on its own).
- **The row-order contract is maintained by hand on both sides**: NASM's `x86/insns.dat` writes "specific aliases first" in comments with no generation-time check; this repository's A2 is stronger (hard error for the same signature with the same immediate + narrower-first `IMM_RANK`), but it covers only **the same signature**.
- **Length preference and template selection are also separate in NASM** (`-Ox` is a file-level multi-pass; the rel8 relaxation in `jmp_match()` is self-described as `/* This is a real hack. */`).

### 1.4 Why not simply add a `priority` field

ADR-0002 §3 explicitly rejected this approach, with the reason "it would create two sources of truth; when the ordering and the field disagree, nobody can tell which is right". **That rejection is correct**, and this ADR does not overturn it: any scheme where "a priority number + physical row order" coexist immediately runs into "who has the final say".

## 2. Decision

### D1 Pin down the three layer responsibilities

| Layer | Input | Output | Allowed basis | Forbidden |
| --- | --- | --- | --- | --- |
| L1 match | operands, mode, cpu | feasible form set `S` | feasibility (type/width/range/capability/decorators) | any ordering or preference |
| L2 select | `S` | the unique form `f` | row order (ADR-0002) | numeric scoring, runtime weights, a second priority dataset |
| L3 encode | `f` | bytes and length | length optimization (relaxation, `strict`, immediate fallback) | changing `f` (ADR-0032 D3) |

This table serves as **a criterion**: for any future change that "adds or removes a byte for some instruction", first answer which layer it belongs to, then decide whether an ADR is needed.

### D2 Evidence width defaults with a "witness suite", not a pairwise arbitration table

Not a single character of `insns.dat` changes; row order remains the only truth. Add a group of witness cases that assert the actual bytes of **width-free shapes**:

```c
/* No width given; the form chooses for it. If reordering rows changes these defaults, this must go red. */
CHECK("bits 64\npush [rax]",             "FF 30");
CHECK("bits 64\npop [rax]",              "8F 00");
CHECK("bits 64\ncall [rax]",             "FF 10");
CHECK("bits 64\nmov [rax], es",           "66 8C 00");
CHECK("bits 64\nvpmovsxbw xmm0, [rax]",   "C4 E2 79 20 00");
/* Counterexample: bare memory in the GPR family is an error, not width freedom — stop later readers from mistaking it for a free shape. */
CHECK_ERR("bits 64\ninc [rax]",           "operand size required");
```

Three criteria:

1. **Cover only width-free shapes**; do not try to enumerate every mergeable pair (see D3 for why);
2. **Assert the result** (bytes); there is no need to prove "which two rows are mergeable" — the model can be wrong, bytes cannot;
3. **Counterexamples are witnesses too**: pin down shapes that "should error", otherwise a future relaxation will be treated as a feature.

The coverage list follows the family table in `design-insn-tables.md` §3 (`push`/`pop`/indirect branches/ `mov sreg`/vector and x87 memory/`vpmov*`); add one entry whenever a family is added.

### D3 Explicitly do not build static "mergeability" detection (three measured reasons)

The first draft of this ADR intended to have the generator compute every mergeable pair and force registration of each. It was rejected after a dry-run, on three grounds:

1. **The model is a reimplementation of the matcher; miss one semantic gate and it is wrong twice.** A naive `kind + reg_w + mem_w` model yields **632 pairs / 279 mnemonics** over the 2462 rows; adding `F_NO_BYTE`, `F_MEM_REQ`, `F_FAR` brings it to **379 pairs / 190 mnemonics**.
2. **It both over-reports and under-reports.** The first version treated `inc [rax]`, `add [rax], 1` as width-free (they actually error), inventing a batch of ambiguities out of thin air; the same version missed `push [rax]` (`m16` and `m64` have disjoint `mem_w`, yet both accept bare memory).
3. **The false-positive rate decides whether the table is maintainable.** Most of the 379 pairs are noise (`vaddpd`'s `vx/mvx` alongside `m64bcst` — the bcst row requires `{1toN}`, which bare memory cannot satisfy). To drive it down to single digits, the model would have to reproduce `F_BCST`, shared widths, `F_NOSHARE`, VSIB and far pointers, equivalent to writing `match_insn_op` a second time.

**Criterion**: an approximate model used only at generation time whose false positives must be resolved by hand, one by one, costs more than the risk it guards against.

### D4 If NASM's intersection is ever truly adopted, the prerequisite is a "size spec" column in the data

NASM can do `smsize &= isize[i]` because its templates carry **size specifications**: operand types give a candidate size set, and `O16/O32/O64` plus `SM_*` flags tighten it further. This repository's `mem_w` is only an "expected width" (`0` = shared, `-1` = follows vector width, `-2` = unrestricted), **with no declaration of "which sizes this form allows"**, so intersection has no input.

So if it were ever to be adopted, the first step is not a runtime change but adding an enumerable admissible size set (or an equivalent flag) column to `insns.dat`, and only then discussing uniqueness. That step touches 83 type words and all 2462 rows, the size of an independent ADR, so it is not done this round.

### D5 Runtime knobs may only act as L1 filters

Not a single knob is added this time. The rule is set first: any switch that affects forms must be implemented as **making some forms unselectable** (NASM's `-O0` returning `MERR_INVALOP` is the model), never as an L2 weight; and it must simultaneously let disassembler output recover the chosen form (D6), otherwise the round trip fails.

Rationale: the repository's three invariants all rely on "same input, same output" — `assemble(disasm(x)) == x` (ADR-0053 D3), byte-for-byte comparison with NASM, and consistent two-pass lengths. The corpus regression (`tests/corpus/libjpeg-turbo-simd/`) and round-trip numbers (currently 2701/12) lose comparability once they depend on runtime configuration.

### D6 The disassembler must be self-describing: emit `strict`

Of the 12 remaining items in `design-disassembler.md` §8.1, 7 are "immediate preference": `48 05 …` decodes to `add rax, 0x6`, which reassembles to `48 83 C0 06`. On 2026-11-20 it was measured that all three classes (`add`'s `81 /r`, `push`'s `68`, `imul`'s `69`) **can be restored with `strict`**: `add rax, strict dword 6` = `48 05 06 00 00 00`.

So what is missing is not syntax but that the disassembler does not emit `strict`. Criterion: **when the immediate width this form would choose is narrower than the width actually encoded, emit `strict <size>`**; this criterion must **share the same function** as the preference logic in `emit_gpr_form`, otherwise the two will diverge. The remaining count is expected to go from 12 to 5 (the 4 rip-rel and 1 cpu gating are true boundaries).

### D7 When the width is unique, do not force annotation (the criterion splits in two)

Ambiguity is handled by **whether there are truly multiple solutions**, not by "how each vendor does it":

- **True multiple solutions must error**: `inc [rax]`, `add [rax], 1`, `mov [rax], 1` are all legal as `FE 00` / `FF 00` / `48 FF 00` in long mode, so rejecting them is correct behavior. This is Tatum's status quo, unchanged. Among the three vendors, only NASM silently picks the narrowest one.
- **When the width is unique, do not require explicit annotation**: `call [rax]` / `jmp [rax]` have only `r/m64`, `setz [rax]` has only `m8`, and `fld [rax]` has only one of `m32`/`m80` — requiring the user to write `qword` / `byte` removes no ambiguity, only one way of writing it. MASM's `A2023 instruction operand must have size` is its implementation choice, not a correctness standard; and it is itself inconsistent (MASM accepts `push [rax]`, which is likewise width-determined by mode).

This clause only rejects the "force annotation" stance. **Landed per TC-069** (2026-11-20): a black-box enumeration of all 1204 mnemonics (`mn [rax]` + four width prefixes) yields **34 "unique-width"** ones — 30 `setcc` plus the four x87 control/status words (`fldcw`/ `fnstcw`/`fnstsw`/`fstsw`); the other 29 are **true multiple solutions** (`inc`/`dec`/`neg`/ `not`/`imul`/`mul`/`div`/`idiv` with b/w/d/q, x87 numeric forms d/q, `fi*` w/d) and keep erroring.

The implementation adds a **new type word** (`r8/m8`) rather than changing the semantics of `gprm8`: the latter is shared by the 8 GPR mnemonics with true multiple solutions, and changing it would make `inc [rax]` silently take 8-bit — the same class as BUG-023 (the emitted bytes do not match the semantics the annotation claims, and no error is raised). On the x87 side, the four rows simply change `m16!` to `m16` (the `X87_MEM_TYPES` whitelist admits `m16` in step).

### D8 The disassembler must add `strict` for "preference-reachable" long immediates

Encoding-layer preference (ADR-0025) and decoding-layer round-trip (ADR-0053) collide head-on here: the assembler picks the shortest `83 C0 05` (`ibs`) for `add rax, 5`, while `48 05 05 00 00 00` (`05 id`) is **an equivalent, equally legal encoding**. If the disassembler emits only `add rax, 0x5`, reassembly necessarily falls back to the short form, and `assemble(disasm(x)) == x` breaks.

Verdict: **the text must carry the information "I was originally the long form"**, and the means is Tatum's existing `strict <width>` (`syntax-v0.1.md` §9.6) — its semantics is exactly "match only the immediate form of this width", which expresses precisely this.

Annotation conditions (all three must hold, otherwise the text drowns in noise):

1. immediate byte count > 1;
2. value within `int8` range (the `ibs` in the table are all sign-extended, so out-of-range values cannot be taken);
3. an `ibs` form exists under the same mnemonic and its non-immediate operands **can accept the same register** (`mov eax, 5`'s `C6 /0 ib` accepts only `gprm8`, which does not hold, so it is not annotated).

Condition 3 is computed at generation time and stored in `InsnForm.imm_short` (`tools/gen_insn_tables.py`); at runtime only conditions 1 and 2 are checked — avoiding a traversal of the same-family forms in the disassembler's candidate loop.

**Landed per TC-070** (2026-11-20): full round-trip mismatches went 12 → **5**; of the 7 eliminated, 3 are pure preference (`add`/`push`/`imul`) and 4 are "symbolic immediates" — the symbol name is still lost (the disassembler does not know the name), but the byte width is preserved, so the round trip holds.

## 3. Alternatives and rejection reasons
| Approach | Rejection reason |
| --- | --- |
| Numeric scoring (operand exactness, template specificity…) | No reference implementation (NASM's `MOK_FUZZY*` is never assigned); scores are incomparable across forms, and a single data change may unpredictably switch another mnemonic's form; this repository's `IMM_RANK` works because immediates are monotonic ("narrower = shorter"), which width does not have |
| Add a `priority=` field | ADR-0002 §3 already rejected it: coexisting with row order means two sources of truth |
| A pairwise "merge arbitration table" + forced registration at generation time | Measured 632 / 379 pairs (D3); the false-positive rate makes it unmaintainable, and the model must reproduce every semantic gate of the matcher to be reliable |
| Runtime `smsize` intersection + uniqueness | NASM's premise is a data column of size specifications, which this repository lacks (D4); adding it is the size of an independent ADR |
| Runtime `-O` levels / environment variables | Breaks "same source, same bytes"; corpus regression and NASM comparison lose comparability (D5) |
| Generic "collect candidates, take the shortest" | ADR-0032 D3 already rejected it (emission must distinguish "trial-encode failed" from "genuinely wrong"), not reopened |
| Runtime silent trial-encoding as the selector | Requires a silent emit path; turns "who wins" into a runtime inference, and diagnostics become unreproducible |
| Assign a global rank to operand widths | Counterexamples come in pairs: `push [rax]` takes the wide (mode default), `mov [rax], es` takes the narrow (`66 8C 00`), opposite orientations |
| Keep maintaining row order via comments | The gap cost has already materialized (TC-067's width attribution could only be discovered by reading comments), and it cannot be checked |
| MASM-style "refuse to assemble when the width cannot be determined" (`A2023 instruction operand must have size`) | The cheapest of the three vendors' paths (it only judges "is the width determined", not "are the two candidates equivalent"). But its rejection set mixes two kinds: `inc [rax]` is **truly multi-solution** (`FE 00`/`FF 00`/`48 FF 00`), so rejecting is right; `call [rax]`/`setz [rax]`/`fld [rax]` have a **unique** long-mode width, so forcing annotation removes no ambiguity but merely one way of writing it (MASM itself accepts `push [rax]`, also width-determined by mode). **Borrow only its diagnostic grading, not its rejection stance**. "Prefer wide over narrow" is not an established principle of this repository; retired after the 2026-11-20 review |

## 4. Landing phases

| Step | Content | Blast radius | Risk | Criterion |
| --- | --- | --- | --- | --- |
| S1 | Add `strict` to the disassembler (D6) | `lang_disasm.c` + extract the preference criterion shared with `emit_gpr_form` | Low | Round-trip 2701/12 → **2701/5**; new `test_lang_disasm` cases; golden text synced |
| S2 | Width-default witness suite (D2) | a group of cases in `tests/unit/`; zero change to `insns.dat` | Low | Every witness byte matches the measurement; deliberately reordering the `r16/m16` row must make it go red |
| S3 | Write the stance into the docs | `design-insn-tables.md` §3 family table, `insns.dat` header comment | None | Anyone changing row order sees "run the width-default suite first" |

S1 is independent and its benefit is immediately measurable; S2/S3 are the code and documentation halves of the same discipline and may be combined into one card. In S2's acceptance, the line "deliberate reordering must make it go red" is **negative acceptance** and cannot be skipped — otherwise the suite may not cover the truly sensitive points.

**S4 (runtime intersection, D4) is not in this round**: its prerequisite (a data column of size specifications) is itself an ADR.

## 5. Negative consequences

- **The witness suite is a sample, not a proof.** It covers only the families written into the list; forget to add an entry for a new family and you are back to square one. Mitigation is D2's three criteria + S2's negative acceptance.
- **It does not tell you "why"**, only "the bytes changed". The author still has to judge whether the new default is reasonable — weaker than an arbitration table, but also better than 379 pieces of noise.
- **The dependence on row order is not eliminated**, only its sensitive points are pinned. Eliminating it requires scoring or runtime intersection, both already rejected in §3.
- D6 makes disassembler text longer, and without length optimization `strict` is redundant syntax (the same is true of NASM).
- This ADR does not address "cross-mnemonic" alias selection (`jz`/`je`) or directives.

## 6. Review triggers

- A **second** silent wrong-code incident caused by row order occurs and the witness suite does not cover it → "sampling + comments" is insufficient; go back to §3 and re-evaluate intersection (including the cost of a size-spec column).
- `return MOK_FUZZY` appears upstream (checkable with `grep -n "return MOK_FUZZY" asm/assemble.c`) → the scoring model has been validated, and the rejection reason in §3's first row must be rewritten.
- The width-free families grow beyond > 60 witnesses → sampling is approaching exhaustive; switch to having the generator produce them from the family table automatically (rather than continuing to hand-write).
- "The same source produces different bytes on different machines/configurations" occurs → D5's premise is violated and this ADR is void.

## 7. Acceptance criteria (global, shared by all phases)

- `ctest` **245/245** (Debug + Release);
- golden bytes **zero change**;
- full round-trip does not regress (`2701/5` after S1; the other phases should not change);
- `check_insn_tables.py` reports the two tables consistent, byte-for-byte comparison with NASM 3.02 shows zero differences;
- all five documentation gates green.

## 8. Not done this time

- **L1 diagnostic grading**: upgrading the four booleans in the candidate loop (`mode_skip`/`high_skip`/ `imm_blocked`/`bcst_mismatch`) into NASM `MERR_*`-style classified error codes. Valuable (it directly improves "why can't this instruction be assembled"), but orthogonal to the selection layer; a separate card.

  > **A minimal version was done (2026-11-20, TC-068)**: the candidate loop gained `width_op` — > "memory explicit width conflicts with the form declaration" is reported before "last-operand mismatch", and requires the remaining > operands' **kinds** to all match (`form_matches_kinds_only`), avoiding reporting > `mov dword [bx], cr0` as a width problem. Full classified error codes are still a separate card.
- **Runtime width intersection**: see D4; the prerequisite is a size-spec column.
- **Any `-O` level switch** (see D5).

## 9. Revision history

### 0.7 (2026-11-20, D8 landed: TC-070)

Added D8: the disassembler emits `strict <w>` for long immediates that "can be taken by an imm8 form". This resolves the head-on conflict between encoding-layer preference (ADR-0025) and decoding-layer round-trip (ADR-0053).

- Three criteria: byte count > 1, value in int8, operands of the same-family `ibs` form compatible. The third is computed at generation time into `InsnForm.imm_short`; at runtime only the first two are checked.
- Full round-trip 12 → **5** (`ok` 2712 → **2719**): the 7 eliminated = 3 pure preference (`add`/`push`/`imul`) + 4 symbolic immediates (the symbol name is still lost, but the width is preserved).
- The remaining 5 are all true boundaries: `rip-rel` 4, cpu gating 1.
- `mov eax, 5` and the like are **not** annotated (`C6 /0 ib` accepts only `gprm8`), otherwise disassembler text would drown in `strict` — this boundary is the easiest place to err in this round.

### 0.6 (2026-11-20, D7 landed: TC-069)

D7's "when the width is unique, do not force annotation" moved from a stance to an implementation. 34 unique-width mnemonics were enumerated (30 `setcc` + 4 x87 control/status words), and the 29 true multiple solutions keep erroring.

- **New type word `r8/m8`** (`K_VPATH, reg_w = 1, mem_w = 1`), used only for `setcc`. `gprm8` cannot be changed: it is shared by `inc`/`dec`/`neg`/`not`/`imul`/`mul`/`div`/`idiv`, which each have `gprmW` at 16/32/64, and making it "default 8-bit" would silently assemble `inc [rax]` as `FE 00`.
- **The four x87 rows change `m16!` → `m16`**, and the `X87_MEM_TYPES` whitelist admits `m16` in step. `fnstsw`/`fstsw` previously reported "must be 'ax'" (the `ax` form mismatched first at the same position and stole the diagnostic); after the relaxation it disappears.
- **Zero disassembler changes**: it still emits explicit widths (`sete byte [rax]`), and the round trip is unchanged.

### 0.5 (2026-11-20, the hierarchy of evidence criteria and TC-068)

The user questioned "why use iced as the criterion, it is not authoritative either". After review, **clause 2 of 0.3 was retracted**, and "the hierarchy of criterion sources" was written into this ADR (**decision unchanged, D7 added**):

1. **Clause 2 of 0.3 had two errors**:
   - **Factual error**: `mov eax, ebx`'s `8B C3` is `MOV_R32_RM32` and `89 D8` is `MOV_RM32_R32`, **not** the same iced code. By the original criterion, these two widely accepted equivalent encodings would be judged "not equivalent".
   - **Hierarchy error**: iced is a third-party implementation; the granularity of its `Code` enum is decided by its Decoder dispatch, finer than the manual's form rows; `memory_size` is its annotation field. It can serve as a second opinion, not as authority. It has already contradicted itself once in this repository: the `Code` name for `8C 00` carries 32 while `memory_size` is 2; at the time only the name was read (the correction in ADR-0018 §1.2).
2. **The criterion hierarchy is pinned down** (future evidence-gathering follows this order; if an earlier level can decide, do not look at later ones):
   | Level | Source | Use | Cost |
   | --- | --- | --- | --- |
   | 1 | **Hardware measurement** (fill with `0xFF`, execute, read back; `temp/masm/hwprobe/`) | behavioral facts such as "how many bytes are written" and "is the high bit set" | one scaffold, then seconds per item |
   | 2 | **Manual form tables** (Intel SDM / AMD APM; AMD for 3DNow!) | form rows, operand type declarations (`r/m16`, `r64/m16`) | table lookup |
   | 3 | **Reference implementations** (NASM 3.02 / MASM 14.51) | byte-for-byte comparison baseline | existing scripts |
   | 4 | **Decoders** (iced etc.) | cross-check, machine-readable index | one line of code |
   Levels 3/4 **do not constitute a standard**: the three vendors each choose their own on equivalent encodings (§3 first row), and a decoder's enum granularity is its own business.
3. **The definition of `equivalent` returns to the semantic level**: different form rows / different encodings that leave the architectural state identical after execution. The judgment relies on reasoning "same mnemonic + same operands + same result", then pins the bytes with a golden. `89 D8` vs `8B C3`, `8C C0` vs `48 8C C0` (register destination, both zero-extend) belong here; `8C 00` vs `66 8C 00` do not (their memory semantics are the same, but the bytes differ and Tatum emits only the latter).
4. **The five suggestions in §9 landed one by one**:
   - ① "true multiple solutions must error, unique widths are not force-annotated" → written as **D7**, and landed per **TC-069** (34 unique-width mnemonics relaxed, 29 true multiple solutions still erroring);
   - ①′ "add `strict` to the disassembler to preserve round-trip" → written as **D8**, landed per **TC-070** (preference-reachable long immediates annotated `strict dword`, full round-trip 12 → 5);
   - ② diagnostic grading → **minimal landing**: width conflicts take precedence over last-operand type mismatch (`mov dword [rax], es` previously reported "operand 2 must be a general-purpose register"), see the appended note in §8; full three-tier grading remains a separate card;
   - ③ equivalence criterion → see clauses 1-3 of this item;
   - ④ three cells of the witness suite → landed in `test_lang_asm.c`'s "width-default witness suite" (`mov word [rax], es` / `mov dword [rax], es` negative / `mov eax, ebx`);
   - ⑤ cross-vendor baselines kept separate → keep `nasm_diff` and iced separate; MASM's whitelist starting point is `comparison/masm-matching-model-2026-11.md` §6, with no new code.

Side correction: TC-067 once judged `mov dword [rax], es` / `mov qword [rax], es` as "wider than NASM, acceptable". Per hardware measurement (ADR-0018 §1.4) that was a mis-written form declaration, and TC-068 withdrew `m16` and changed it to an error (BUG-023).

### 0.4 (2026-11-20, archival review)

On archiving the report, wording and evidence were reviewed; three corrections (**decision unchanged**):

1. **"Prefer wide over narrow" retired**. §3's alternatives table previously rejected MASM-style rejection with "contradicts the established stance of 'prefer wide over narrow'" — a full-repo review found that phrase only in three places of this round's own narrative (TC-067 dev log, this ADR, the MASM report), and **no ADR / requirement / process document** ever established it, so it cannot serve as a criterion. The reason was changed to a verifiable split: `inc [rax]` and the like are **truly multi-solution** (`FE 00`/`FF 00`/`48 FF 00`), so rejecting is correct, and Tatum rejects them today; `call [rax]`, `setz [rax]`, `fld [rax]` have a **unique** long-mode width, so forcing annotation removes no ambiguity but merely one way of writing it (MASM itself accepts `push [rax]`).
2. **"Accepting more spellings" is itself not a benefit**: TC-067 let `mov dword [rax], es` / `mov qword [rax], es` through, but the memory side always writes 2 bytes (iced `memory_size = 2`), the annotation has no effect, and BUG-023 was logged. D2's witness suite must therefore assert the **actual written width**, not just the prefix bytes; those two cells should be written as **expected errors** until BUG-023 is fixed.
3. **The evidence scripts were promoted**: the probes cited by the report went into [`tools/probes/`](../../tools/probes/), writing only to `temp/probes/` and not into CTest; the disproven static intersection model is archived as a counterexample (`insn_overlap_dryrun.py`).

### 0.3 (2026-11-20, after MASM evidence)

Added the third vendor's evidence ([`comparison/masm-matching-model-2026-11.md`](../comparison/masm-matching-model-2026-11.md), VS 2026 / `ml64 14.51.36260.0`, no public source, via diagnostic string tables + behavioral probes + three-way comparison). **Conclusion unchanged, but three criteria were made concrete:**

1. **"No scoring" went from two vendors to three**: MASM's 34 `instruction/operand` diagnostics contain no `ambiguous`/`best match`/`score` strings; an undeterminable width is simply `A2023`. The three vendors handle ambiguity with three means (Tatum row order / NASM intersection-and-uniqueness / MASM rejection), **none of them scores** — §3's first-row rejection reason was upgraded from "no reference implementation" to "none of the three has one".
2. **The `equivalent` criterion was changed to "same iced code"** (an order of magnitude cheaper than D2's originally envisioned silent trial-encode): `8C 00` and `66 8C 00` are two different iced codes (`MOV_R32M16_SREG` / `MOV_RM16_SREG`), so they are **not** equivalent, only "same memory semantics"; while `mov eax, ebx`'s `8B C3` and `89 D8` are both `MOV_R32_RM32`, which is true equivalence.
3. **D2's witness suite gained three cells**: `mov word [rax], es`, `mov dword [rax], es`, `mov eax, ebx` — these three cells have different bytes across the three vendors (MASM `8C 00` / NASM `8C 00` / Tatum `66 8C 00`; direction bit `8B C3` vs `89 D8`); if anyone "corrects" Tatum per another vendor's bytes, only the golden can stop it.

**New candidate (merged into S2, no byte change)**: expand `match_insn_op`'s return value from `MATCH_OK / MATCH_KIND / MATCH_WIDTH` into classified error codes (type mismatch / width undeterminable / width conflict / capability gating / immediate out of range), corresponding to MASM's first two diagnostic segments. Pure diagnostic benefit, no change to the encoding path.

### 0.2 (2026-11-20, the day it was proposed)

The first draft (0.1) had D2/D3 as "`tools/insn_collisions.txt` pairwise arbitration table + forced registration at generation time + witness byte comparison". It was rejected after a dry-run implementation and replaced by D2's "width-default witness suite", for the three reasons in D3:

| Version | Model | Result |
| --- | --- | --- |
| 0.1 first model | `kind + reg_w + mem_w` | 632 pairs / 279 mnemonics |
| 0.1 + `F_NO_BYTE`/`F_MEM_REQ`/`F_FAR` | plus a "bare-memory width differs" filter | 379 pairs / 190 mnemonics |
| 0.2 | abandon the static model, switch to the witness suite | about 30 assertions, zero generator changes |

Two measured counterexamples triggered the revision: `inc [rax]` reports `operand size required` (bare memory in the GPR family is not width-free; the first model treated it as free), and `push [rax]` = `FF 30` but the first model could not detect that `m16` and `m64` are mergeable (their `mem_w` are disjoint, yet both accept bare memory).
