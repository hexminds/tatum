---
title: Operand-width semantics of `mov` with segment registers (`8C`/`8E`)
adr_id: ADR-0018
version: 0.7
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0018 Operand-width semantics of `mov` with segment registers (`8C`/`8E`)

- **Status**: Accepted (approved by the user 2026-11-18; the **D1 part** implemented the same day under card TC-018, the added-form part of D3/D4 deferred that day and **fully landed 2026-11-20 under card TC-067**, and the **memory-side width of D3 (`m16`) and the "writes 4 bytes" judgement in §1 were corrected the same day under TC-068**; see "Approved scope" at the end of §2, the two "Addendum" sections, and §1.4)
- **Date**: 2026-11-18
- **Scope**: `tools/insns.dat` (the four `8C`/`8E` data rows), `tools/gen_insn_tables.py` (new type word `r64/m16`), `src/lang_insn_tables.h` (generated), `tests/unit/test_lang_asm.c`, `tests/compare_nasm/nasm_diff.py`, `tests/check_insn_tables.py` (type-word count), `docs/design-insn-tables.md` §5, `docs/syntax-v0.1.md` §9.6, `.ai/bug-log.md` (corrections to the BUG-019 symptom table)
- **Related**: BUG-019 (the defect that triggered this ADR), ADR-0012 D1/D2, ADR-0014 (`FIXED.n64`), ADR-0017 (`fs`/`gs`, in whose verification this defect was found), BUG-015 (the family of NASM 3.02 dropping `REX.W`)

## 1. Context and problem

BUG-019 was recorded during TC-017's verification: under `bits 64`, `mov ax, fs` disagrees with NASM. Re-measuring this time (`bits 64`, against NASM 3.02, with a separate directory per case to avoid stale output files) showed the ledger's original table **needs two corrections, and the defect is wider than recorded**.

### 1.1 Measured facts (`bits 64`)

| Source | Tatum | NASM 3.02 | iced-x86 decoding `8C C0` | Verdict |
| --- | --- | --- | --- | --- |
| `mov ax, es` | `8C C0` | `66 8C C0` | `mov eax, es` | **silently wrong width**: writes 4 bytes instead of 2 |
| `mov ax, fs` | `8C E0` | `66 8C E0` | `mov eax, fs` | as above |
| `mov ax, cs` | `8C C8` | `66 8C C8` | `mov eax, cs` | as above |
| `mov word [rax], es` | `8C 00` | `8C 00` | `mov dword [rax], es` | missing `66` in the annotation; **the write width is still 2 bytes** (§1.4 correction) |
| `mov [rax], es` | `8C 00` | `8C 00` | `mov dword [rax], es` | becomes `66 8C 00` after the fix (see the D1 note) |
| `mov eax, es` | error | `8C C0` | `MOV_rm32_Sreg` | missing form (not silent) |
| `mov rax, es` | error | `8C C0` | `48 8C C0` (`MOV_rm64_Sreg`) | missing form; NASM drops `REX.W` (BUG-015 family) |
| `mov es, ax` | `8E C0` | `8E C0` | — | correct |
| `mov es, eax` | error | `8E C0` | — | missing form (not silent) |
| `mov es, rax` | error | `8E C0` | — | missing form (not silent) |

### 1.2 Two corrections to the ledger's original table

1. **"`mov eax, es` → `8E C0` (assembled as a write to the segment register)" was a measurement artefact.** The reproduction reused one output file, so when assembly failed (`rc != 0`) `t.bin` retained the previous case's `8E C0`, which looked like "bytes that write the segment register". Re-tested with a separate directory per case, `mov eax, es` actually **errors** with `operand 2 of 'mov' must be a 16/32/64-bit general register`. The same trap appeared in the 2026-11-18 `--frontend lang` omission incident (copying the source verbatim into the output). **That correction must be written back to the ledger**, or someone will later go looking for a non-existent "silently wrong direction" path.
2. **The missing `66` for `mov word [rax], es` is a new finding**, and NASM 3.02 misses it as well. iced classifies `8C 00` as `MOV_rm32_Sreg` and `66 8C 00` as `MOV_rm16_Sreg` (different `Code` values, 288 vs 287), and that was originally taken to mean "the memory form of `8C` without `66` writes 4 bytes".

   > **Correction (2026-11-20, TC-068, hardware measurement)**: that inference was **wrong**. In the same evidence run iced's `memory_size` was in fact always **2**; the `32` in the `Code` name refers to the register-side width. Only the `Code` name was read back then, mistaking "the name the implementation gave this encoding" for "how many bytes the hardware writes". Measurement (`temp/masm/hwprobe/`, see §1.4): `8C 00`, `66 8C 00` and `48 8C 00` all write only 2 bytes. So the "missing `66`" is an **annotation** problem, not a wrong width; D1 still stands (bytes should describe the operand size themselves), but the reason must become "the annotation agrees with the form declaration" rather than "fixing a silent wrong width".

### 1.3 Root cause

`tools/insns.dat` has only two rows (lines 1644–1645):

```
mov  r16/m16,sreg  GPR.N66.NONE:8C/s  -
mov  sreg,r16/m16  GPR.N66.NONE:8E/r  -
```

`N66` means "emit no `0x66` even when the width is 2". Yet the `0x66` predicate in `emit_gpr_form` is already mode-aware:

```c
if (width == 2 && !f->no66 && a->bits != 16) {
    put8(b, 0x66);
}
```

That is, "no `66` under `bits 16`" is already carried by `a->bits != 16`. For the `8C` direction, `N66` is **redundant suppression**: superfluous under `bits 16` (the guard already covers it) and harmful under `bits 64` (the default operand size is 32, so a width of 2 must emit `66`). The defect lives in this one place where "the same flag means opposite things in two modes".

For the `8E` direction, `N66` is **correct and necessary**: `8E` writes only the low 16 bits of the source into the segment register, the source's **bit width does not change the encoding**, and the correct 64-bit encoding is `8E /r` without `66` (iced gives the same `Code` for `8E E0` and `66 8E E0`, so the shorter one is right; NASM agrees).

### 1.4 Hardware measurement: the memory destination of `8C` always writes 2 bytes (2026-11-20, TC-068)

The "writes 4 bytes" judgement in §1.1/§1.2 came from a third-party decoder's `Code` name, with no measurement. The follow-up measurement was the most direct kind: `ml64` emits the raw bytes, a C driver fills the destination buffer with `0xFF`, and the result is read back after execution (the probe is in `temp/masm/hwprobe/` and does not enter CTest).

| Bytes | Destination | First 8 bytes after execution |
| --- | --- | --- |
| `8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `66 8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `48 8C 00` | `[rcx]` | `2B 00 FF FF FF FF FF FF` |
| `8C C0` | `eax` (RAX pre-filled with all F) | `00 00 00 00 00 00 00 2B` |
| `66 8C C0` | `ax` | `FF FF FF FF FF FF 00 2B` |
| `48 8C C0` | `rax` | `00 00 00 00 00 00 00 2B` |

All three memory-destination rows **write only 2 bytes**; `66` and `REX.W` change only the register-side width. In other words the AMD APM notation `r16/m16` / `r32/m16` / `r64/m16` is the accurate one: the Intel SDM lists only `r/m16` and `REX.W + r/m64`, and AMD supplies the middle 32-bit tier, which is **isomorphic** to the `8E` side (§2 D4). The systemic revision is recorded in ADR-0054 §9 and card TC-068.

**Two data rows share one flag, and that flag's correct value differs between the two rows** — that is the core problem this ADR solves.

## 2. Decision

### D1 Delete `N66` from the `8C` row (mandatory)

```
mov  r16/m16,sreg  GPR.NONE:8C/s  -
```

- `bits 16`: `width == 2` and `a->bits == 16` → no `66`, so `mov ax, es` stays `8C C0` (**zero change**).
- `bits 64`: `width == 2` → emit `66`, so `mov ax, es` becomes `66 8C C0` and `mov word [rax], es` becomes `66 8C 00` (both paths fixed — the register destination and the memory destination share the same row's width derivation, so there is no second place to change).
- This is also what `8C`'s semantics demand: `8C` is "write the segment selector **out** to r/m", and the width written is the operand size; 16/32/64 are three different semantics and must be distinguished.

> **Knock-on change found during implementation (2026-11-18, measured and accepted)**: **bare memory** `mov [rax], es` goes from `8C 00` to `66 8C 00`. Reason: bare memory has no width operand, so the width can only come from the row's declared `m16`; with `N66` present that width was masked, and removing it lets the `66` appear. The new behaviour matches the repository-wide convention — `mov [rax], ax` is likewise `66 89 00` (bare memory takes its width from the operand or the type word, then emits the prefix by mode).
>
> **Correction (2026-11-20, TC-068)**: the closing two sentences, "the old `8C 00` writing 4 bytes was a coincidence" and "to write 32-bit you must wait for D3", both fail — hardware measurement shows `8C 00` writes only 2 bytes (§1.4), and a 32-bit memory write **does not exist**. D1's actual benefit is making the bytes describe "operand size 16" themselves, not correcting the write width.

### D2 Keep `N66` on the `8E` row

The source width of `8E` does not change the encoding, and the correct answer under both `bits 16` and `bits 64` is without `66`. Keep `N66` and **write in the data-row comment that "this flag means different things on the `8C` and `8E` rows; read ADR-0018 before changing it"**, so a later "uniform cleanup" does not delete it along with the rest.

### D3 Add the wide forms of `8C` in `bits 64`

> **Superseded by TC-068 (2026-11-20)**: this section writes the memory form as `r32/m32` / `r64/m64`, which declares "memory writes 4/8 bytes" and contradicts the hardware (§1.4). The current rows are `r32/m16` / `r64/m16`, isomorphic to the `8E` side of D4; `dword` / `qword` memory annotations now error. The original decision text is kept below as a historical record.

```
mov  r32/m32,sreg  GPR.NONE:8C/s  -
mov  r64/m64,sreg  GPR.NONE:8C/s  -
```

`r32/m32` and `r64/m64` are existing type words, so the generator needs no extension. Width 4 emits no prefix (`8C C0` / `8C 00`), and width 8 gets `REX.W` automatically from `build_rex` (`48 8C C0` / `48 8C 00`). Under `bits 16` these two rows reach the existing `%d-bit operand is not available in 16-bit mode` check, which is a more accurate message than today's `operand 2 of 'mov' must be a 16/32/64-bit general register`.

### D4 Add the 32/64-bit source operands of `8E`

```
mov  sreg,r32/m16     GPR.N66.NONE:8E/r  -
mov  sreg,r64/m16     GPR.D64.N66.NONE:8E/r  -
```

- `r32/m16` already exists ("32-bit general register or 16-bit memory") and is exactly the shape `8E` needs: the source is a 32-bit register or 16-bit memory.
- `r64/m16` is a **new type word** (modelled on `r32/m16`: width 8, memory width 2).
- `D64` on `r64/m16`: the 64-bit form of `8E` (`REX.W + 8E /r`, iced `MOV_Sreg_rm64`) is semantically identical to the 16-bit form (both write only the low 16 bits), so take the **shorter** encoding without `REX.W`, matching NASM. `D64`'s purpose is precisely "default to 64-bit, emit no `REX.W`", the same origin as its existing use in `push`/`pop`.

### D5 Criterion: SDM/iced first, do not copy NASM

The memory-destination form of `8C` misses `66` in NASM 3.02 (`mov word [rax], es` → `8C 00`), which conflicts with the SDM's "a 16-bit operand size needs `66`". Following the existing policy (ADR-0012 §5, how BUG-015 was handled):

- Tatum emits `66 8C 00`;
- that case is marked `bytes` in `nasm_diff` (**both assemble, bytes differ**), with a comment recording the NASM defect and the iced-based judgement;
- `iced_check` reads Tatum's output back with iced and the `Code` must be `MOV_rm16_Sreg` (287), recovering the spelling the source used.

### D6 Ledger corrections and recording the "measurement artefact"

Rewrite BUG-019's symptom table in `.ai/bug-log.md` per §1.1/§1.2: delete the "`mov eax, es` assembles to `8E C0`" row and replace it with "errors (the original record was an artefact of reusing the output file)", and add two entries — the missing `66` on `mov word [rax], es` and the missing `REX.W` on `mov rax, es` (on the NASM side). Also state in the "root cause" paragraph that the stale output file is why this defect was misjudged as "silently wrong direction".

### Approved scope (2026-11-18)

The implementation scope the user approved is **D1 + D6** (fix the silent miscompilation + correct the ledger), with **D2 as a companion constraint of D1** (`8E` keeps `N66`, no separate change). **The added-form part of D3/D4 was deferred**:

- Reason: `mov eax, es` / `mov es, rax` currently **error** rather than miscompile silently, so the user-visible consequence is only "that spelling is unsupported"; D1 is a **silent miscompilation** (`mov ax, es` actually writes 4 bytes under `bits 64`), a completely different priority.
- The design and criteria for the deferred part are frozen in §2 D3/D4 of this ADR and in TC-018's "deferred items", so a later card can pick them up directly without re-investigating.

### Addendum: D3/D4 landed (2026-11-20, TC-067)

On 2026-11-20 the user decided to add the deferred added-form part, implemented under card TC-067, **exactly as frozen in §2 D3/D4**, with no re-investigation. Four data rows:

```
mov         r32/m32,sreg      GPR.NONE:8C/s         i386
mov         r64/m64,sreg      GPR.NONE:8C/s         x86-64
mov         sreg,r32/m16      GPR.N66.NONE:8E/r     i386
mov         sreg,r64/m16      GPR.D64.N66.NONE:8E/r x86-64
```

Measured bytes (`bits 64`, cross-checked against NASM 3.02, read back with iced for the `Code`):

| Source | Bytes | iced `Code` | NASM 3.02 |
| --- | --- | --- | --- |
| `mov eax, es` | `8C C0` | 288 `MOV_rm32_Sreg` | agrees |
| `mov rax, es` | `48 8C C0` | 289 `MOV_rm64_Sreg` | `8C C0` (drops `REX.W`, BUG-015 family) |
| `mov dword [rax], es` | `8C 00` | 288 | **rejected** (`invalid operand sizes`) |
| `mov qword [rax], es` | `48 8C 00` | 289 | **rejected** (as above) |
| `mov es, eax` | `8E C0` | 294 | agrees |
| `mov es, rax` | `8E C0` | 294 (`D64` suppresses `REX.W`) | agrees |

The zero-change items were re-checked one by one: the whole `bits 16` family (`8C C0`/`8C 07`/`8E C0`), the 16-bit writes under `bits 64` (`66 8C C0`/`66 8C 00`), the 16-bit sources of `8E` (`mov es, ax` = `8E C0`, `mov es, word [rax]` = `8E 00`), and bare memory `mov [rax], es` still `66 8C 00` (its width belongs to `r16/m16` because that row comes first; the row order must not move).

**Three criteria gaps found during implementation** (not covered by the frozen design; they are knock-on defects on the decoding side):

1. **The shared width on the matching side is "backfill", not "enforce"**. `OPK_SREG` used to say `if (*gw && *gw != 2) return MATCH_WIDTH;`, treating the segment register's inherent 16-bit width as a hard constraint — but the write width of the `8C` direction is actually decided by r/m (`mov dword [rax], es` should be 4, `mov qword [rax], es` should be 8), producing false "width conflict" verdicts. Changed to `if (!*gw) *gw = 2;` (backfill, do not override).
2. **`emit_gpr_form`'s width derivation must look at the r/m-side type word**. When the shared width is 2 from the segment register, the `/s` form must set `width` to the rm side's `reg_w` (4 or 8); otherwise `mov eax, es` is still assembled at width 2 as `66 8C C0`. The criterion is "ModRM.reg is a segment register and the rm-side type word carries its own width", with no mnemonic special-casing.
3. **`0x66` and a 64-bit operand are mutually exclusive**. The `r64/m16` row of `8E` pairs with `D64` and emits no `REX.W`, so `66 8E C0` was briefly decoded as `mov es, rax` while reassembly emitted `8E C0` (`assemble(disasm(x)) != x`). Fixed in two places: add `if (c->has66) return false;` to the `w == 8` branch of `width_ok()`; and in the global scan's second pass add `if (pass == 1 && c.has66 && f->no66) continue;` (matching an `N66` form after stripping the `66` is a false match). `66 8E C0` now degrades to `db 0x66, 0x8E`.

### Addendum: D3's memory-side width corrected (2026-11-20, TC-068)

The D3 that TC-067 landed wrote the memory form as `r32/m32` / `r64/m64`, declaring "memory writes 4/8 bytes". Hardware measurement (§1.4) proves all three prefixes write only 2 bytes, which is exactly the AMD APM notation `r32/m16` / `r64/m16` and isomorphic to the `8E` side of D4. Changed under card TC-068 to:

```
mov         r32/m16,sreg      GPR.NONE:8C/s         i386
mov         r64/m16,sreg      GPR.NONE:8C/s         x86-64
```

- `mov dword [rax], es` / `mov qword [rax], es` go from "accepted, producing `8C 00` / `48 8C 00`" to an **error** (`operand 1 of 'mov' must be a 2-byte memory
  operand (explicit size is 4 bytes)`) — accepting them would leave the annotation unfulfilled (BUG-023);
- the three register-destination cases (`8C C0` / `48 8C C0` / `66 8C C0`) show zero byte change;
- bare memory `mov [rax], es` and explicit `mov word [rax], es` both remain `66 8C 00`;
- decoding side: `8C 00` / `48 8C 00` become encodings Tatum cannot assemble, and disassembly degrades the whole instruction to `db`. The criterion is "`/s` + memory destination + type words whose two widths differ", with no mnemonic special-casing.

This also fills in a criterion TC-066 missed: the `r32/m32` row of `8C` gave `mov [rax], es` a definite 4-byte form under `bits 64`, but **bare memory still belongs to `r16/m16`** (that row comes first), so writing 32-bit requires an explicit `dword` — consistent with the existing convention for `mov [rax], ax`, and not a defect.

> **Correction (2026-11-20, TC-068)**: this passage's premise (that a "4-byte memory write" exists) was overturned by hardware: `8C 00` also writes only 2 bytes (§1.4). The current form is `r32/m16`, a `dword` annotation errors, and the one point that stands is that bare memory still belongs to `r16/m16` (`66 8C 00`).

## 3. What is not done

- **32-bit operands under `bits 16` are not opened up**. `mov eax, es` under `bits 16` + 386 should be `66 8C E0`, but `emit_gpr_form` has a global policy that `bits == 16 && (width == 4 || width == 8)` always errors (the 8086 has no 32-bit registers). Opening it belongs to G1/`bits 32` and is outside this ADR's scope.

  > **Correction (2026-11-20, measured while implementing TC-067)**: this item describes the state before TC-020. After TC-020 (ADR-0020) 32-bit operands under `bits 16` are legal anyway (`mov eax, ebx` = `66 89 D8`), and the "global policy" above no longer exists. So `bits 16` + `mov eax, es` now measures as `66 8C C0` (no error, consistent with the SDM), and only 64-bit is still rejected (`64-bit operand is not available in 16-bit mode`). The rest of this ADR is unaffected.
- **The CS write restriction on `8E` is untouched** (`mov cs, ax` works today and in NASM, the hardware behaviour is #GP, which is existing behaviour unrelated to bit width).
- **`N66`'s syntax and semantics are unchanged**; only its use on the `8C` row changes (D1/D2). Deleting the flag would drag in the generator regex, the `InsnForm.no66` field and the flag whitelist in `check_insn_tables.py`; the benefit does not justify the risk.
- **Adjacent mechanisms such as `mem_w`/`moffs`/segment prefixes are untouched**.

## 4. Impact and verification

| Surface | Criterion |
| --- | --- |
| Unit tests | existing `8C`/`8E` assertions under `bits 16` show **zero change** (`8C C0`/`8C 07`/`8E C0`); `bits 64` gains read-direction assertions (`66 8C C0`/`66 8C C8`/`66 8C D0`/`66 8C D8`/`66 8C E0`/`66 8C E8`, `66 8C 00`/`66 8C 20`/`66 8C 63 01`) plus write-direction invariants (`8E C0`/`8E C8`/`8E 00`/`8E 20`) plus a negative case that `mov eax, es` still errors |
| `nasm_diff_8086` | the existing 303 cases show zero change (all `bits 16`); the script runs only `bits 16` + `cpu 8086` and does not cover this defect |
| `iced_check_8086` | zero change (as above, `bits 16` only) |
| `check_insn_tables.py` | **D1 keeps the counts** (it only deletes a flag: 75 type words, 2213 forms, 1042 mnemonics) — exactly the benefit of "changing only the flag"; D3/D4 **must** change them: four rows plus one type word (82 → 83, forms 2458 → 2462) |
| Documents | one implementation record in `design-insn-tables.md` §5; the `mov` segment-register entry in `syntax-v0.1.md` §9.6 gains the width semantics; ADR-0012 §4 needs no change |

## 5. Alternatives and why they were rejected

| Alternative | Reason for rejection |
| --- | --- |
| Change `N66`'s semantics to "effective only under `bits 16`" | Equivalent to D1 but requires changing the emission code and the documented semantics; risk outweighs benefit, and the `8E` row still needs unconditional suppression |
| Split `8C` into `B16` / `B64` rows by mode | The generator's duplicate-row check only looks at "operand signature + immediate code"; `B16`/`B64`/`D16`/`D64` do not participate in de-duplication, so two rows with the same signature are rejected as duplicates (`push`/`pop` were forced into the heterogeneous `m64+B64` / `m16+D16` spellings this way). And this row's `bits 16` behaviour is already covered by the guard, so **no split is needed at all** |
| Cover every source width of `8E` with one `gprmW` row | `gprmW` would also accept memory of any width (`mov es, dword [rax]`), while NASM accepts only `m16`; narrowing to `r32/m16` + `r64/m16` is closer to the existing policy |
| `mov sreg, r64` accepts registers only, memory stays on `r16/m16` | Creates the asymmetry "`mov es, rax` works but `mov es, qword [rax]` does not", and `r/m` forms are the same operand position in the SDM |
| Follow NASM's memory form for `8C` (emit no `66`) | ~~Conflicts with the SDM and makes `mov word [rax], es` actually write 4 bytes~~ — **the second clause is corrected**: the hardware writes 2 bytes either way (§1.4), so NASM is not wrong. The only remaining reason not to follow it is "consistency with the SDM's operand-size text, and self-describing bytes", a style trade-off (the `66` form stays unchanged after TC-068) |

## 6. Landing order (D1 + D6 only)

1. `tools/insns.dat`: delete `N66` from the `8C` row and comment that "this flag means different things on the `8C` and `8E` rows"; leave the `8E` row alone;
2. regenerate `src/lang_insn_tables.h` (flag bits change; form and type-word counts unchanged);
3. unit tests: zero change under `bits 16` + new read-direction assertions under `bits 64`;
4. ledger corrections (D6) and document sync;
5. four-surface verification (`test_lang_asm` / `nasm_diff` / `iced_check` / ctest), then commit.

If D3/D4 are opened later, continue from step 1's "add four rows"; the generator change is only adding `r64/m16` to `TYPE_WORDS`.

> **Addendum (2026-11-20)**: D3/D4 landed under card TC-067 along the predicted path — four rows added to `insns.dat`, the generator gained only the one type word `r64/m16` (type words 82 → **83**, forms 2458 → **2462**, mnemonics unchanged at 1204). The C-side changes are the three criteria gaps in §2's "Addendum".
