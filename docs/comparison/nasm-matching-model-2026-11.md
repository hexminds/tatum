---
title: NASM Instruction Matching Model Investigation (2026-11)
doc_id: COMPARE-NASM-MATCHING
version: 0.5
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# NASM's Instruction Matching Model: Source Investigation and the Case for Splitting "Match / Choose"

> **This file is a comparative analysis report, not an authoritative source of behavioral fact.** Where it conflicts with [`../design-insn-tables.md`](../design-insn-tables.md), [`../syntax-v0.1.md`](../syntax-v0.1.md), or [`../development-status.md`](../development-status.md), those documents prevail. This document only answers "how does NASM do it, and what is worth copying"; **landing decisions do not belong here** (per ADR-0008, they require a separate ADR and task card).
>
> **Source provenance**: a local checkout at `~/github/netwide-assembler/nasm`, `HEAD` = `fbdc88565` (`git describe` = `nasm-3.02-50-gfbdc88565`). The two files cited are `asm/assemble.c` (**4169 lines**, sha256 `2e24b69b…f809d2a`) and `x86/insns.dat` (**6005 lines**, sha256 `33428b74…cff3d4`). Line numbers in the text are those of that checkout; they drift after upstream changes, so §7 gives **directly runnable `git` search expressions** — checking by search expression is more reliable than by line number.

## 0. What This Report Answers

Origin: someone proposed splitting instruction matching into three stages — "hard filter → match scoring → encoding decision" — and adding a rule "if two templates score the same and equivalence cannot be proven, report ambiguity". This document uses the source to answer three questions:

| Question | Conclusion lands in |
| --- | --- |
| How does NASM actually pick a template? Is there scoring? | §1, §2 |
| What keeps NASM's "ordering contract" in place? | §3 |
| Does NASM have precedent — or a cautionary tale — for splitting "match correctness" from "encoding preference" into two layers? | §2.5, §6 |

**Out of scope**: per-syntax cross-checking (see [`../syntax-v0.1.md`](../syntax-v0.1.md)), the feature gap list (see [`nasm-gap-analysis-2026-11.md`](./nasm-gap-analysis-2026-11.md)).

## 1. Conclusions (Judgment First)

1. **NASM nominally has scoring, but it is dead code — and it is "deleted the working part, kept the disconnected part".** `MOK_FUZZY1`…`MOK_FUZZY8` appear in `assemble.c` only in the enum definition (lines 56–66), and there is not a single `return MOK_FUZZY*` in the whole file. `git log -S MOK_FUZZY` shows these names were touched by exactly one commit (`c9457d42a`, 2024-08), and that commit deleted the code that **actually worked** (infer a size when one was missing, then retry) and replaced it with a scale that is never assigned (§2.3).
2. **Actual behavior = the first full match in the table wins.** `matches()` returns only `MERR_*` or `MOK_GOOD` (all or nothing); the comparison in `find_match()` (from line 2932) is `if (m > merr)` — **strictly greater**, so an earlier match is never displaced by a tied one, and it `break`s immediately on `MOK_GOOD`.
3. **NASM's real strength is not scoring but "intersecting size constraints + uniqueness test".** After `smsize = msize_mask`, each operand does `smsize &= isize[i]`, and the conclusion requires `is_power2(smsize)`: an empty intersection reports `MERR_OPSIZEMISMATCH`, and a **non-unique** one reports `MERR_OPSIZEMISSING`. That is the true embodiment of "a tie must not quietly take the first match" — except it operates on the **operand size** dimension, not the template dimension.
4. **The ordering contract is maintained by hand through comments, with no generator validation whatsoever.** `insns.dat` states line-order rules in "must"/"must be the last" language in at least six places (lines 22, 286, 340, 1011, 1259, 1577), and **most of them serve the disassembler's table walk**, not encoding.
5. **NASM stuffs encoding decisions into the matching layer and admits it is a hack.** The comment above `jmp_match()` reads `/* This is a real hack. The jcc8 or jmp8 byte code must come
   first. */`; whether rel8 is usable depends on `delta` and `calcsize_speculative()`
   (copying the instruction and suppressing the error stack to trial-compute a length), and on the first pass it "optimistically" `return MOK_GOOD` for unknown symbols. This is the **empirical cost** of "not separating matching from encoding".
6. **Length optimization is file-level multi-pass, decoupled from template selection.** `-Ox` is defined as "minimize branch offsets and signed immediate bytes, overriding size specification unless the `strict` keyword has been used"; at the single-instruction level there is **no** "trial-assemble all candidates and take the shortest".

In one sentence: what is worth copying is **intersection, uniqueness testing, graded error codes, and decoupling choice from matching**; what is not worth copying is **scoring** — in NASM it is an unverified reserved enum, and copying it would add a scoring layer to this repo with no reference implementation.

## 2. Source Evidence

### 2.1 `matches()`: Returns a Classified Error Code, Not a Score

The definition from line 2996 of `assemble.c` is `static enum match_result matches(...)`, and the return-value enum (lines 24–67) carries ordering semantics:

```c
enum match_result {
    /*
     * Matching errors. These should be sorted so that more specific
     * errors (higher priority) come later in the sequence.
     */
    MERR_INVALOP,
    MERR_OPSIZEINVAL,
    ...
    MERR_WRONGIMM,
    /*
     * Matching successes in decreasing order of fuzziness;
     * the fuzziness factor amounts to the factors (normally
     * operands) fuzzed.
     */
    MOK_FIRST,    /* First successful anything */
    MOK_FUZZY8,
    MOK_FUZZY7,   /* Matching unconditionally OK */
    ...
    MOK_FUZZY1,
    MOK_GOOD
};
```

Each of the two comment groups states one thing: error codes are **more specific later** (usable for diagnostic priority), and success codes **increase from "nothing in particular" to "full match"**. There is one more trace: `/* Matching
unconditionally OK */` hangs on `MOK_FUZZY7`, when semantically it should belong to
`MOK_GOOD` — the scale was abandoned halfway through (§2.3).

### 2.2 `find_match()`: The First `MOK_GOOD` Wins Immediately

```c
    merr = MERR_INVALOP;
    templist = &nasm_instructions[instruction->opcode];
    n = templist->ntemp;
    temp = templist->temp;

    for (i = 0; i < n; i++) {
        m = matches(temp, instruction);
        if (m > merr) {
            best = temp;
            besti = i;
            merr = m;
            if (merr == MOK_GOOD)
                break;
        }
        temp++;
    }

    if (merr >= MOK_FIRST) {
        /* If this was a fuzzy match it is confirmed now */
        merr = MOK_GOOD;
        instruction->itemp = best;
        instruction->itempindex = besti;
    }
```

Three things worth noting:

- The comparison uses `>` (strictly greater), so **a tie does not replace** — the earlier declaration wins;
- The tail **normalizes any result `>= MOK_FIRST` to `MOK_GOOD`** on return, so a fuzzy match's score is lost right there;
- The call sites above (lines 1035, 1307) only test `m >= MOK_GOOD` / `m < MOK_GOOD`, and nothing consumes the score.

### 2.3 `MOK_FUZZY` Is a Dead Enum (Evidence + History)

Searching the whole of `assemble.c` at `fbdc88565` for `MOK_`:

```
56:    MOK_FIRST,                  /* First successful anything */
58:    MOK_FUZZY8,
59:    MOK_FUZZY7,                 /* Matching unconditionally OK */
...
66:    MOK_GOOD
707:        if (m < MOK_GOOD)       <- diagnostic message branch
741:        return MOK_GOOD;        <- jmp_match()
775:    return MOK_GOOD;            <- jmp_match()
1035:        if (m >= MOK_GOOD)      <- emission mainline
1307:        if (m < MOK_GOOD)       <- calcsize
2963:            if (merr == MOK_GOOD)
2969:    if (merr >= MOK_FIRST)
2971:        merr = MOK_GOOD;
3401:    return MOK_GOOD;            <- matches()'s normal exit
```

`MOK_FUZZY1`…`8` appear only in the enum definition at lines 58–65, **with no assignment anywhere**.

Digging back through history (`git log -S MOK_FUZZY -- asm/assemble.c`), only one commit in the whole repo ever touched that name: `c9457d42a` (2024-08-11, H. Peter Anvin, "WIP checkpoint: more matching changes, starting to work on patterns"). That commit **removed capability rather than adding it**:

- It deleted `MOK_JUMP` (original comment `/* Matching OK but needs jmp_match() */`);
- It deleted a whole block of fuzzy fallback that **really worked** — original text `/* No match, but see if we can get a fuzzy operand size match... */`: when a size was missing, it required each non-register operand to have "exactly one remaining size bit" (`if ((xsizeflags[i] & (xsizeflags[i]-1))) goto done; /* No luck */`), wrote the inferred size back to the operand, and **ran the match again**;
- It replaced that with an increasing scale of `MOK_FIRST` + `MOK_FUZZY8…1`, which was then never assigned.

So the accurate statement is not "NASM's scoring is not yet implemented" but: **NASM once had a fuzzy match based on "push the size constraints a little, then retry"; the 2024-08 refactor deleted it, and the scale enum left behind is not connected to any producer.** That deleted logic was not scoring either — it was constraint inference, the same idea as the intersection in §2.4.

### 2.4 The "Uniqueness Test" Does Exist, but on the Size Dimension

Inside `matches()`, size is not first-come-first-served; all constraints are collected and intersected (lines 3239–3253):

```c
    smsize = msize_mask;
    sm_missing = false;
    if (smmask) {
        unsigned int nosizemask = 0;
        for (i = 0; i < oprs; i++) {
            const unsigned int bit = 1U << i;
            if (isize[i]) {
                if (smmask & bit)
                    smsize &= isize[i];
            } else if (tsize[i] && !is_class(REGISTER, itype[i])) {
                nosizemask |= bit;
            }
        }
        sm_missing = !(smmask & ~nosizemask);
    }
```

And the concluding test (lines 3336–3341):

```c
    if (smmask) {
        if (!smsize)
            return MERR_OPSIZEMISMATCH;
        else if (!is_power2(smsize) || (if_sx && sm_missing))
            return MERR_OPSIZEMISSING;
    }
```

`is_power2` here means "exactly **one** size bit remains": an empty intersection → size conflict; **more than one satisfiable value in the intersection → report "size not specified" and refuse to choose on its own**. This is the executable version of "a tie must not quietly take the first match", and it depends on no subjective score — only on the cardinality of the intersection of the accept sets.

### 2.5 Cautionary Tale: Relaxation Stuffed into the Matching Layer

`jmp_match()` (from line 713; the comment sits right above the function) — original text and implementation:

```c
/* This is a real hack. The jcc8 or jmp8 byte code must come first. */
static enum match_result
jmp_match(const insn *ins, const struct itemplate *temp)
{
    ...
    if (op0->opflags & OPFLAG_UNKNOWN) {
        /* Be optimistic in pass 1 */
        return MOK_GOOD;
    }
    ...
    delta = op0->offset - ins->loc.offset;
    if (delta < -128 + 2 || delta > 127 + 15) {
        /* This cannot be a byte-sized jump */
        return MERR_INVALOP;
    } else if (delta >= -128 + 15 && delta <= 127 + 2) {
        /* It is guaranteed to be a valid byte-sized jump, no need to test */
    } else {
        /* Borderline: need to do this the hard way... */
        int64_t isize = calcsize_speculative(ins, temp);
        if (isize < 0)
            return MERR_INVALOP;
        delta -= isize;
        if ((int8_t)delta != delta)
            return MERR_INVALOP;
    }
    return MOK_GOOD;
}
```

Its name puts it in the same family as `matches()`, but what it does is **layout-dependent encoding decision**: it must know the instruction's own length, trial-compute, and lie to unknown symbols on the first pass (returning optimistically). The costs cascade: `calcsize_speculative()` must copy the instruction and suppress the error stack; `-O0` must block this path with `OPTIM_NO_JMP_RELAX`; and line order gets pinned by comment to "jcc8 must come first".

This is the concrete case of what happens once "matching" and "choosing" are mixed into one layer: every downstream mechanism has to make way for it.

## 3. Data-Layer Evidence: The Ordering Contract Rests on Comments

The line-order rules inside `x86/insns.dat` (verbatim excerpts):

| Line | Original text | Serves |
| --- | --- | --- |
| 21 | `; These MUST be first in this file and must maintain the pattern of / Dx by size, RESx by size, INCBIN, and EQU in that order.` | Pseudo-instruction dispatch |
| 286 | `; This is an entry for the disassembler and it must be the last of the JMP entries` | **Disassembler** |
| 340 | `; This is an entry for the disassembler and it must be the last of the CALL entries` | **Disassembler** |
| 1011 | `; CMPPS/CMPSS must come after the specific ops; that way the disassembler will find the / specific ops first and only disassemble illegal ones as cmpps/cmpss.` | **Disassembler** |
| 1577 | `; Specific aliases first, then the generic version, to keep the disassembler happy...` | **Disassembler** |

Two things worth noting:

1. **Most of the line ordering serves the disassembler, not encoding.** NASM's assembly direction is backstopped by the size intersection in §2.4; line order mainly makes the disassembler's table walk (also first-match) hit the more specific mnemonic first.
2. **There is no generator validation at all.** They are all `;` comments: writing them wrong produces no error, only a silent behavior change — a notch weaker than Tatum's A2 validation (hard error on same signature + same immediate code, narrow immediates must come first).

## 4. Item-by-Item Comparison with Tatum's Current State

| Dimension | NASM | Tatum today | Conclusion |
| --- | --- | --- | --- |
| Hard filter | `matches()` returns `MERR_*` classification codes | 8 kinds of boolean filtering in the `lang_asm.c` candidate loop (mode, decorators, high registers, type/width, immediate range, broadcast count, mapping-level cpu, per-form `feat`) | Coverage is sufficient; **diagnostic grading is not as good as NASM** |
| Size constraints | `smsize &= isize[i]` intersection + uniqueness | The two integers `vw`/`gw` **backfill without overwrite** (just changed in TC-067) | Tatum is first-come-first-served, weaker than intersection |
| Priority expression | Pure comments + line order | Line order + `IMM_RANK` (generator enforces narrow-first, same signature only) | **Tatum is a notch stronger** |
| Ambiguity detection | Exists on the size dimension (`is_power2`); absent on the template dimension | Hard error on same signature + same immediate code; **no cross-signature detection** | Both sides have gaps, of different shapes |
| Length preference | File-level `-Ox` multi-pass | Branch relaxation + immediate rank + `strict`; ADR-0032 D3 explicitly rules out general trial-and-take-shortest | Same convention |
| Data validation | None | A2 overlap detection + role conventions + regeneration consistency gate | Tatum is stronger |

**In one sentence**: Tatum's matching layer is already stronger than NASM's on "filtering" and "ordering within a signature"; what is missing is the thing NASM achieves on the **size dimension** — collect the constraints, intersect them, then test uniqueness.

## 5. A Known Real Gap: Cross-Signature Unifiability

The input `mov [rax], es`, after TC-067, satisfies three rows at once:

```
mov   r16/m16,sreg   GPR.NONE:8C/s    → 66 8C 00
mov   r32/m32,sreg   GPR.NONE:8C/s    → 8C 00
mov   r64/m64,sreg   GPR.NONE:8C/s    → 48 8C 00
```

Width attribution rests **entirely on line order** (`r16/m16` first → emits `66`). That convention currently lives in `insns.dat` comments and ADR-0018, and the generator cannot detect it: A2's `sig` is **operand type string equality**, and `r16/m16` and `r32/m32` are not the same string, so it is skipped outright.

Formalizing: two forms (same mnemonic, same operand count) are **unifiable** over the input set if and only if there exists a set of operands that passes `match_insn_op` for both. Unifiable and byte-different is exactly "cannot prove equivalence yet quietly takes the first match". `mov [rax], es` is that case: the memory slot specifies no width, both accept it, and every other slot is identical.

**Note that a textual heuristic cannot substitute for the unifiability test.** This round tried a text-level heuristic of "signature normalization then equality" (replacing the digits in type words with placeholders and comparing), which on this repo's 2074 functional data rows produced 189 "width-family row pairs", of which 22 were "wide first", spanning 18 mnemonics. Examined one by one, the vast majority are **false positives**:

- `vcvtss2si r64,xmm/m32` before `r32,xmm/m32` — the width difference is in the **register slot**, and a real input's register has a determinate size, so the two cannot both match; no ambiguity arises;
- `push m64` before `push m16` — `push [rax]` in long mode **already** means 8 bytes (the mode default width); that is semantics, not preference.

The only genuine suspicion is the `vpmovsx*`/`vpmovzx*` family (`xmm/m128` listed before `xmm/m64`, with bare memory `[rax]` accepted by both). So this criterion must rest on the **accept sets of the type words**, not on the operand text — which is also why it cannot be "written in half an hour".

One counter-example along the way, showing why a **global** rank for operand width is impossible: `push [rax]` takes the widest (the mode default), while `mov [rax], es` takes the narrowest (`66 8C 00`). Both are correct, but the direction is opposite — because the former is "operand width follows the mode", while the latter is "the segment selector only has 16 bits of content, so no other basis for a written width exists". **Immediates can be globally ranked (narrow = short, monotone); operand widths cannot.**

## 6. Criteria for Tatum (Recommendations, Not Landed)

### 6.1 Accept the Two-Layer Split, but the Second Layer Is Not a Score

Separating "template matching" from "encoding preference" is correct, and it is **what this repo already does** (`match_*` only tests feasibility, `emit_*_form` emits, `insn_imm_selectable` pushes range checks into the match phase). What actually needs doing is to **draw that line clearly and write it down**:

| Layer | Input | Output | Permitted basis for decisions | Forbidden |
| --- | --- | --- | --- | --- |
| L1 match | Operand list, mode, cpu | Feasible form set `S` + size constraint intersection | Feasibility (type, width, range, capability, decorators) | Any "ordering" or "preference" |
| L2 choose | `S` | A unique form `f`, or an ambiguity diagnostic | Declared priority in data → proof of equivalence | Numeric scores, runtime switches |
| L3 encode | `f` | Bytes and length | Length optimization (relaxation, `strict`, immediate fallback) | Changing `f` (ADR-0032 D3) |

L1 is already compliant (`mode_skip`/`continue` are all pure filtering); L3 is compliant too (ADR-0032 D3 rejected "collect the first K matches, encode each, take the shortest"). **The only thing that needs changing is how L2 is expressed.**

### 6.2 "Configurable" Can Only Mean Data Declarations, Never Runtime Switches

Two kinds of "configurable" must be distinguished:

| Shape | Example | Verdict |
| --- | --- | --- |
| Static: written into data/source | `prio=10` at the end of an `insns.dat` row; a rank table in code | ✅ Diffable, reviewable, gate-checkable, deterministic bytes |
| Dynamic: command line/environment variable | `-Opick-shortest`, `TATUM_STRICT_SIZES=1` | ❌ The same source produces different bytes under different configurations |

The second is a hard constraint, coming from invariants this repo has already established: `assemble(disasm(bytes)) == bytes` (ADR-0053 D3), the byte-for-byte baseline against NASM, and length consistency across two passes. Once encoding choice depends on runtime configuration, "same input, same output" no longer holds, and the corpus regression numbers (`tests/corpus/`) lose comparability.

**Conclusion**: express "encoding preference" as **a column in the data**, not as a runtime knob.

### 6.3 Use "Declared Priority + Unifiability Detection", Not Scoring

Concrete shape (**recommendation only, requires an ADR decision**):

1. Optional `prio=<n>` at the end of an `insns.dat` row, defaulting to 0; the generator validates a total order by `(prio, declaration order)`, and `InsnForm` gains a field. **Low cost** — A3 has already moved to designated initializers, so adding a field cannot silently misalign (compare the `Form()` argument misalignment of 2026-11-10).
2. The generator **freezes the current line order into explicit `prio` values** once and for all; any future reordering must then change `prio`. This step is zero byte change and purely "writing an implicit contract out explicitly".
3. If a new row is **unifiable** with an existing row and declares no `prio`, error at generation time (or follow an `--ambiguity=error` policy). Unifiability detection needs a machine-readable accept set for type words — `TYPE_WORDS` currently has only human-readable descriptions plus `reg_w`/`mem_w`, and **that is the main cost** (estimated 1–2 days, not twenty lines).
4. Proof of equivalence (optional, second step): encode each of the two candidates once and compare bytes — identical means genuinely equivalent (`mov es, eax` and `mov es, rax` are both `8E C0`), different means ambiguity. This needs a silent emission path (`emit_*_form` emits diagnostics and raises `cpu_allows` errors); estimated 100–150 lines.

### 6.4 Landing Order

| Step | Content | Risk | Payoff |
| --- | --- | --- | --- |
| (1) | `prio=` field + freezing the status quo | Zero runtime risk (bytes unchanged) | Line-order intent enters the data, becomes diffable |
| (2) | Unifiability detection (accept-set model) + generation-time error | Medium (must build type-word accept sets, may turn up existing violations) | Blocks new hazards like the TC-067 one |
| (3) | Byte probe for equivalence | High (silent emit) | Separates "provably equivalent" from "ambiguous" |

The criterion must be locked down: **zero change in golden bytes + no regression in the full round-trip** (currently `ok=2701 / bad=12`). Otherwise this is changing the encoding rules under the pretext of "preventing hidden errors".

### 6.5 What Is Not Adopted

| Proposal | Reason for rejection |
| --- | --- |
| Numeric scoring (operand exactness, template specificity…) | NASM's `MOK_FUZZY*` is never assigned, and the old logic it replaced was not scoring but size inference (§2.3); **there is no reference implementation**. A score is a subjective quantity, incomparable across forms, and any data change may make other mnemonics switch forms unpredictably |
| Runtime `-O` levels / environment variables | Breaks "same source, same bytes"; corpus regression and the NASM cross-check lose comparability (§6.2) |
| General "collect candidates, take the shortest" | Already rejected by ADR-0032 D3 (emission must distinguish "trial assembly failed" from "genuinely written wrong"); not reopened this round |
| A global rank for operand width (narrow first) | Counter-example at the end of §5: `push [rax]` takes wide, `mov [rax], es` takes narrow — opposite directions |
| Continuing to maintain line order via comments | The cost is already demonstrated (TC-067's width attribution could only be found by reading comments), and the generator cannot validate it |

## 7. Reproduction Method

Query the local checkout (recommended; immune to network and upstream drift):

```bash
cd ~/github/netwide-assembler/nasm
git log -1 --format='%h %ad' --date=short   # should be fbdc88565 2026-xx-xx
wc -l asm/assemble.c x86/insns.dat          # should be 4169 and 6005

# Is scoring landed? (expect 9 lines, all inside the enum definition, none a return)
grep -n "MOK_" asm/assemble.c

# The history of scoring (expect: only commit c9457d42a)
git log --oneline -S "MOK_FUZZY" -- asm/assemble.c

# The deleted old fuzzy fallback (expect: the opsizemissing / xsizeflags block)
git show c9457d42a -- asm/assemble.c | grep -n -B2 -A24 "fuzzy operand size match"

# First-match determination (expect: if (m > merr))
grep -n -A6 "m = matches(temp, instruction)" asm/assemble.c

# Size intersection and uniqueness (expect: smsize &= isize[i] / is_power2(smsize))
grep -n "smsize\|is_power2" asm/assemble.c

# Ordering contract (expect: 6 comments, 4 of which mention disassembler)
grep -n "must come\|must be the last\|first, then\|disassembler" x86/insns.dat
```

When there is no local checkout, fetch from the remote (this machine needs a socks proxy, sharing the transport settings in `.git/config`):

```bash
unset http_proxy https_proxy HTTPS_PROXY
curl -sL --socks5-hostname 127.0.0.1:10808 \
  https://raw.githubusercontent.com/netwide-assembler/nasm/master/asm/assemble.c \
  -o /tmp/assemble.c
```

The semantics of `-O` (`-O0`/`-O1`/`-Ox`/`-Ov` and `strict`) are in section 2.1.24 of the NASM manual, quoted verbatim: "`-Ox`: Multipass optimization. Minimize branch offsets and signed immediate bytes, overriding size specification unless the `strict` keyword has been used".

## 8. Update Rules

- If upstream `assemble.c` ever really enables `MOK_FUZZY*` (`git log -S "return MOK_FUZZY"` shows a new commit), items 1–2 of §1 and the rejection reasons in §6.5 must be rewritten — that would mean the scoring model has actually been connected and validated.
- Only two numbers in this document are "self-measured here": the type-word/line-order dry run (§5) and the data row counts. Form counts and case counts for this repo always take [`../development-status.md`](../development-status.md) as the single source.
- Once an ADR adopts a conclusion, the corresponding item here should be annotated "see ADR-00xx", but the **ADR body must not be copied** — to avoid two copies drifting apart.
