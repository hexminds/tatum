---
title: "Access classification in the listing xref (read/write/read-modify-write/address-taken)"
adr_id: ADR-0065
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0065 Access classification in the listing xref (read/write/read-modify-write/address-taken)

- **Status**: Accepted (funnyddq chose "xref distinguishes read/write" in the "next step" card on 2026-11-21, and still explicitly chose "**actually do read/write**" after I offered a three-way choice noting "no access-bit data, high risk of mislabeling"; then chose "`line:column R`" and "four classes R/W/RW/A" in the format card. Yellow zone — changes the `-l` generated-artifact contract and adds a per-mnemonic data table, which per `process/change-control.md` §1 is L2 and needs an ADR + task card)
- **Date**: 2026-11-21
- **Scope**: `src/lang_asm.c` (`asm_eval`/`eval_maybe_symbol`/`eval_write`/ `asm_eval_refs` gain an access parameter, `mem_analyze` gains an access parameter, each evaluation point, xref rendering), `src/lang_insn_tables.h` (`InsnForm.acc`, regenerated), `tools/xref_access.dat` (**new**, per-mnemonic access table), `tools/gen_insn_tables.py` (parsing + enforced coverage), `tests/check_insn_tables.py` (regeneration comparison automatically covers the new data), `tests/unit/test_lang_asm.c`, `tests/golden/expected/lang_listing.lst`, `docs/syntax-v0.1.md` §9.5.1, `docs/03-requirements.md`, `docs/07-traceability.md`
- **Prerequisites**: ADR-0028 (the listing appendix), ADR-0062 (`line:column`), ADR-0063/0064 (source-coordinate mapping and expansion chain)

## 1. Background and problem

`; xref` currently answers only "**where** is this symbol referenced":

```
; xref (2)
symbol            refs
msg               4:13, 5:14, 6:10, 7:15
```

`msg` is written at 6:10 (`mov [msg], bx`) and read at 5:14 (`mov bx, [msg]`), and the listing cannot show it. Tools like `nm`/`objdump` on object files do not give this either, so people reading disassembly have to look up instruction semantics — and the listing's very purpose is "no looking up".

### 1.1 An existing defect found while scouting: the obj format's xref is **incomplete**

The same source file (`msg` read twice, written once, read-modify-written once):

```
; -f bin    → ; xref (2): msg 4:13, 5:14, 6:10, 7:15 / done 8:9
; -f elf64  → ; xref (1): done 10:9                     ← all 4 of msg's are lost
```

Cause: there is only one reference-recording point, the `LANG_EXPR_IDENT` branch of `asm_eval()` (`src/lang_asm.c:726`). In the six obj formats, symbolic operands take the symbol short-circuit in `eval_maybe_symbol()` on the **first pass** (`lang_asm.c:1248`, returning 0 directly) and go through `eval_write()` → `asm_eval_refs()` on the **second pass**; neither path calls `asm_note_ref()`. So under obj formats only branch targets (which go through `asm_eval`) leave references.

This is not part of the feature being built, but it is a **prerequisite**: without fixing it, access classification is blank on all six obj formats, equivalent to only working for `-f bin`.

## 2. Decision

### D1 First complete reference recording for obj formats (a defect fix, independently verifiable)

Add one `asm_note_ref()` in `asm_eval_refs()`'s `LANG_EXPR_IDENT` branch. The dedup key remains `(name, line, column)` (ADR-0034 D1), so repeated hits at the same position across the two passes keep only one entry; the `-f bin` path does not go through `asm_eval_refs`, so existing bin goldens see zero change.

Fix this first, commit it separately, and accept it with the elf64 example in the table above, then touch access classification — otherwise "was classification done or not" cannot be self-evidenced on obj formats via the listing.

### D2 Four access classes, letters `R` / `W` / `RW` / `A`

| Marker | Meaning | Typical |
| --- | --- | --- |
| `R` | reads the memory this operand points to | `mov eax, [msg]`, `cmp [msg], 1`, `push [msg]` |
| `W` | writes that memory, and the instruction does not read it | `mov [msg], eax`, `pop [msg]`, `setz [msg]` |
| `RW` | reads then writes (read-modify-write) | `add [msg], 1`, `inc [msg]`, `xchg [msg], eax` |
| `A` | only takes the address/value, **no memory access** | `lea rax, [msg]`, `mov eax, msg`, `dq msg`, `jmp msg` |

`A` gets its own class because if `lea rax, [msg]` and `mov eax, [msg]` were both labeled `R` in xref, readers would think the former accesses memory too. The four sources `A` covers — `lea`'s memory operand, a symbol in an immediate, data-directive initializers, and branch/call targets — are none of them memory reads or writes.

`W`'s definition deliberately excludes "the instruction also reads it": labeling `add [msg], 1` as `W` would hide "the old value of msg was read here", so it has its own `RW`.

### D3 The classification's data source is the new `tools/xref_access.dat`, with **coverage enforced by the generator**

The key is `(mnemonic, operand count)`, and the value is one letter per operand:

```
# mnemonic[:operand count]   one letter per operand: r read, w write, x read-modify-write, a address-taken, - not applicable
add          x r
cmp          r r
mov          w r
lea          w a
push         r
imul:1       r
imul:2       x r
imul:3       w r r
```

- A letter describes **only the access when that operand is a memory operand**; when that position **cannot access memory in any form of the same `(mnemonic,
  operand count)`**, write `-` (immediate positions are like this).
  At runtime immediates are always recorded as `A` (D4) without consulting the table.
- Why by `(mnemonic, operand count)` and not per form: `insns.dat`'s **operand order is the source order (destination first)**, and the access class depends only on "is this position a destination or a source, and does the destination read", independent of width/prefix. Measured, the whole table's 2462 forms correspond to only **1244 `(mnemonic, operand count)` combinations**, of which only **33** mnemonics have different operand counts across forms (`imul`, `fadd`, `retn`, `extrq`…) — those 33 are written with `mnemonic:count`, the rest with a bare mnemonic on one line.
- **Only combinations with "at least one operand that can access memory" are registered**: of the 1244 combinations, another 307 are all immediates and pure registers (`nop`, `rdtsc`, `faddp st, st` and the like), whose symbolic references can only come from immediates and are handled by D4's "immediates are always `A`", so they need not appear in the table. At landing the table is **937 lines**.
- **The generator enforces coverage**: when `gen_insn_tables.py` finds any `(mnemonic, operand count)` from `insns.dat` missing from the table, a letter count not equal to the operand count, or a `-` at a position where "at least one form can access memory", it **errors out directly** and emits no table. Thus "added an instruction and forgot to classify it" becomes a build failure instead of a silent `W`. `tests/check_insn_tables.py` (the existing gate: regenerate + compare) also catches "changed the table and forgot to regenerate".

### D4 Access class travels **as a parameter** through the evaluation chain, not via global state

`asm_eval` / `asm_eval_refs` / `eval_write` / `eval_maybe_symbol` / `mem_analyze` each gain a `RefAccess` parameter, and `asm_note_ref` takes the class from the parameter. Reason: these functions have about 15 call sites, and **a parameter lets the compiler name them one by one**; a field like `a->ref_access` would "miss one assignment and silently inherit the previous class" — exactly the pit this project has repeatedly fallen into (`nops` relying on call-site discipline, `def_of_form` cache invalidation).

The class at each call site is decided by its location; four classes are fixed regardless of instruction:

| Evaluation point | Class |
| --- | --- |
| displacement of a memory operand (7 `mem_analyze` sites) | table lookup: this operand index in `form.acc` |
| instruction immediate (`imm_idx`/`port.imm`/`frame.imm`…) | `A` |
| branch/call target (`BranchRec`) | `A` |
| far pointer's offset/segment | `A` |
| data-directive initializer (`db`/`dw`/…/`dq`, `float`/`double`) | `A` |
| symbols in `times`/`org`/`align`/`%rep` counts | `A` |
| `lea`'s memory operand | table gives `a` |

`InsnForm` gains `unsigned short acc` (4 operands × 3 bits: 0=not applicable, 1=`R`, 2=`W`, 3=`RW`, 4=`A`), filled by the generator. There is only one place that decodes an operand index to a position (`form_op_access()`), and forms with `>4` operands do not exist (`ops[4]` is the established upper bound).

### D5 Display: `line:column R` (space + letter)

```
; xref (2)
symbol            refs
msg               4:13 A, 5:14 R, 6:10 W, 7:15 RW
done              8:9 A
```

- Positions still go through source-coordinate mapping (ADR-0063/0064 unchanged), and macro bodies are still line-only: `9 R`.
- The dedup key expands to `(line, column, access)`: inside a macro body, `mov [x],1` and `mov eax,[x]` map to **the same call-site line**, and the old key would drop one; with the expanded key both survive, and the sort key adds the access ordinal after `(line, column)`, making output deterministic.
- Dedup at the same `.pp` position (`asm_note_ref`'s open-addressing table) does **not** add access: one token has only one role, and two classes at the same position would be a defect.
- Headers, column widths and appendix section order are all unchanged.

### D6 Not covered

- **Implicit operands**: string instructions' `[rsi]`/`[rdi]`, the stack of `push`/`pop`/`call`, `mul`/`div`'s `rdx:rax` — xref records only **symbols that appear in the source**, and these positions have no symbol to record.
- **Register operands**: they produce no references; the table writes `-`.
- **Access timing/count**: how many times `rep movsb` reads is not expressed, only "read".
- **The x87 stack top's implicit read/write**: `fadd [m]` records only `[m]`'s `R`; `st(0)`'s read-modify-write is not recorded (it has no name).
- **A style switch**: not added (following ADR-0028 D1 / ADR-0060 / ADR-0062 / 0063 / 0064).

## 3. Alternatives and rejection reasons

| Alternative | Rejection reason |
| --- | --- |
| **Copy a table from iced-x86's `OpAccess`** | Not installed on this machine (`ModuleNotFoundError: iced_x86`, `iced_check.py` records SKIP in CTest), and it is **someone else's opinion**: ADR-0018 used iced's `Code` and missed `memory_size` as fact for two years. In the criterion hierarchy (ADR-0054 0.5) decoders rank last |
| **Derive automatically from encoding direction only** (`/r` vs `/s`, `NDS`/`NDD`) | It can determine "which is the destination" but not "does the destination read". `mov r,[m]` and `add r,[m]` have identical `/r`, yet one is `W` and the other `RW`. The part that cannot be derived still needs a semantic table, adding a layer of indirection for nothing |
| **No table; compose `RW` from two records (read then write)** | Evaluation is one-shot, so read-modify-write has no two records to combine; and it cannot compose even a single write of `mov [m],1` |
| **Drop `A`, fold address-taking into `R`** | Conflates `lea rax,[msg]` with `mov eax,[msg]`, which is exactly what this ADR distinguishes (the user chose four classes in the card) |
| **Only two classes "write/not-write"** | `add [m],1` both writes and reads, and labeling it "write" misleads more than no label |
| **Default missing entries to `W`, no coverage gate** | One omission is silently mislabeled and nobody notices — the coverage gate is this table's only correctness guardrail (correctness itself still needs line-by-line review, see §4) |
| **Put access in a separate `; access` summary section** | The same data printed in two places, and answering "who wrote the position on line 5" would require jumping across sections |
| **Write letters per form** (no grouping by `(mnemonic, count)`) | 2462 lines vs 1244; the grouping key (operand order = source order) is guaranteed by `insns.dat`'s existing convention; per-form writing would repeat the same semantics 8 times across widths/prefixes, and one change would need 8 edits |

## 4. Consequences

**Positive**

- The listing can answer "is this symbol read or written" without looking up instruction semantics;
- The obj format's xref is completed from "only branch targets" to full (D1's existing defect paid off);
- A new 937-line **data** table rather than classification logic scattered in code, so each review is a full confirmation of the stance; adding instructions later must also add classification, or the gate goes red.

**Negative**

- **Correctness can only be checked line by line**: the gate guarantees "nothing missing", not "correct". `movaps` is `W`, `punpcklbw` is `RW`, `shufps` is `RW` while `pshufd` is `W` — same-family differences like these are the main source of mislabeling, and §6's unit tests pin down the known hard cases.
- Listing lines get wider (+2 characters per reference), and the xref section is wider with long symbol names + many references; the listing does not wrap (existing trade-off).
- `InsnForm` grows by 2 bytes (about 5 KB for 2462 forms), and the `lang_insn_tables.h` diff rewrites the whole table once.
- The `lang_listing` golden's xref lines must change (one more letter per reference) — the only existing golden this ADR touches.

## 5. Evidence

- `src/lang_asm.c`: `asm_note_ref` (646), `asm_eval` (684), `asm_eval_refs` (815), `eval_write` (1002), `eval_maybe_symbol` (1247), `mem_analyze` (2506, 7 call sites: 3522/3598/3759/3875/3960/4389/4608), xref rendering (from 8054).
- `src/lang_insn_tables.h`: `InsnForm` (field descriptions in the file header), `InsnOpDesc.mem_w` (`0` = memory not allowed; the generator validates `-` against it).
- `tools/insns.dat` + `tools/gen_insn_tables.py`: `parse()` measures **2462 forms / 1204 mnemonics / 1244 `(mnemonic, operand count)` combinations**, with 33 mnemonics having multiple operand counts.
- Measured (`build/bin/Release/tatum.exe`): the two listing outputs in §1.1.

## 6. Validation plan (at landing)

1. **D1 accepted separately**: on the elf64 example in §1.1, all 4 of `msg`'s references are present in `; xref`, and the same source's `-f bin` output is byte-for-byte unchanged;
2. unit test `test_lang_asm.c`: `mov [m],r` gives `W`, `mov r,[m]` gives `R`, `add [m],i` gives `RW`, `cmp [m],i` gives `R`, `push [m]` gives `R`, `lea r,[m]` gives `A`, `jmp m` gives `A`, `xchg`/`bts`/`cmpxchg` give `RW`, `bt` gives `R`, `imul:1` gives `R` and `imul:2` gives `RW`, x87's `fld/fstp/fadd` three cases, SSE's `movaps`(W) / `punpcklbw`(RW) / `pshufd`(W) / `shufps`(RW), AVX's `vaddps`(W);
3. when two different-class references inside a macro body map to the same call-site line, both are kept (`9 R, 9 W`);
4. update the `lang_listing` golden; Debug/Release ctest 262/262 each; all seven gates green (`check_insn_tables` must be able to detect "one entry missing from the table").
