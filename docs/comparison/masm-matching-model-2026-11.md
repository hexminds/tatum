---
title: MASM Instruction Matching Model Review (VS 2026 / 14.51)
doc_id: COMPARE-MASM-MATCHING
version: 0.7
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# MASM's Instruction Matching Model: Binary Forensics and Three-Way Cross-Check

> **This file is a comparative analysis report, not an authoritative source of behavioral fact.** Where it conflicts with [`../design-insn-tables.md`](../design-insn-tables.md), [`../syntax-v0.1.md`](../syntax-v0.1.md), or [`../development-status.md`](../development-status.md), those documents prevail. This document only answers "how does MASM do it, and what is worth copying"; **landing decisions do not belong here** (per ADR-0008, they require a separate ADR and task card).
>
> **The evidence conditions differ from the earlier NASM report in this repo**: MASM has **no public source code**; VS ships only binaries. So this document cites no source and instead follows three reproducible evidence paths: (1) extract the **diagnostic string table** from `ml64.exe` (the error taxonomy is a mirror of the predicate stages); (2) run **behavioral probes** one clause at a time (real assembly, reading the raw COFF `.text` bytes); (3) **three-way cross-check** (MASM / NASM 3.02 / Tatum on the same statement). §8 gives all commands.

## 0. What This Report Answers

Following on from [`nasm-matching-model-2026-11.md`](./nasm-matching-model-2026-11.md) and the ADR-0054 debate: should instruction matching be split into "hard filter → match scoring → encoding decision", and when two templates score the same and equivalence cannot be proven, should the assembler report ambiguity or take the first match. The earlier report showed NASM does **first-match** (scoring is a dead enumeration); this one looks at **what the third player answers**, with three questions in focus:

1. Does MASM have candidate scoring / ambiguity adjudication?
2. How does it handle inherently ambiguous input such as "operand width not written"?
3. Does its error taxonomy have anything borrowable for Tatum's `MATCH_KIND`/`MATCH_WIDTH`?

## 1. Conclusions (Judgment First)

1. **MASM neither scores nor reports ambiguity — it pushes the decision back to the source text.** The corresponding diagnostic is `A2023 instruction operand must have size`: if the width cannot be determined, assembly is refused rather than one candidate being picked. **This is a third way of removing ambiguity**, standing alongside "human line order (Tatum)" and "size intersection + uniqueness (NASM)" from the previous two reports.

2. **The cost and the benefit are both clear**: it only has to decide "is the width determined" (a single boolean), not prove "are two candidates equivalent" (which ADR-0054 estimates at 100-150 lines of silent trial assembly). The cost is **rejecting a large amount of syntax that Tatum / NASM can assemble today** (`call [rax]`, `inc [rax]`, `mov [rax], 1`, `fld [rax]`, `setz [rax]` all error out).

3. **The three players give three different answers for "bare memory"** (§5): `call [rax]` errors in MASM / `FF 10` in NASM / `FF 10` in Tatum; `inc [rax]` errors in MASM / **`FE 00` (byte!) in NASM** / errors in Tatum. **None of them is right or wrong; this is a difference of convention** — so any "byte-for-byte cross-check against an external assembler" baseline must **be split per player** and never mixed.

4. **Equivalent encodings genuinely exist, and each of the three picks its own**: `mov eax, ebx` emits `8B C3` in MASM and `89 D8` in NASM / Tatum (same length, same semantics, opposite direction bit); `mov rax, es` emits `48 8C C0` in MASM and `8C C0` in NASM (the latter is decoded by iced as `mov eax, es`, but when writing a register the result is the same). **These few cells are exactly the `equivalent` category ADR-0054 talks about** — the criterion can only be semantics (the iced code name) or each player's own baseline, **never cross-player bytes**.

5. **What is borrowable is the diagnostic grading, not the matching algorithm.** MASM's 34 `instruction/operand` messages fall into three layers (type gate → size gate → encoding gate, §3), which maps neatly onto the `best_pos`/`feat_full`/`imm_blocked`/`bcst_mismatch` currently crammed into four booleans in Tatum. Upgrading the match result into graded error codes is **pure benefit that leaves the encoding path untouched**.

## 2. Evidence Conditions

| Item | Value |
| --- | --- |
| Tool | `ml64.exe`, `Microsoft (R) Macro Assembler (x64) Version 14.51.36260.0` |
| Path | `C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC\14.51.36231\bin\Hostx64\x64\ml64.exe` |
| Size | 752,016 bytes (single file; instruction tables and diagnostic strings are both embedded) |
| Source | **None**. VS 2026 ships binaries only; Microsoft has never published MASM source |
| Reference points | NASM 3.02 (`~/AppData/Local/Programs/NASM/`), Tatum `build/bin/Release` (`--frontend lang -f bin`) |
| Decode adjudication | `iced-x86` (`~/AppData/Local/Programs/Python/Python315`) |

**Running `ml64` under Git Bash requires `MSYS2_ARG_CONV_EXCL='*'`**: MSYS rewrites `/c` as the path `C:/`, so `ml64 /c x.asm` becomes "open file C:/" and fails with `fatal error A1000:cannot open file : C:/`. This trap will cost you half an hour.

## 3. Diagnostic String Table: MASM's Error Taxonomy

The strings inside `ml64.exe` are UTF-16LE (an ASCII scan finds nothing). After extraction, **34** of them relate to `instruction`/`operand`, and they divide cleanly into three semantic groups:

**Group 1 · Type gate** (who may not appear where)

```
byte register cannot be first operand
word register cannot be first operand
special register cannot be first operand
coprocessor register cannot be first operand
operand must be a memory expression
memory operand not allowed in context
immediate operand not allowed
operands must be in same segment
operands have different frames
```

**Group 2 · Size gate** (this layer is the hypothesized "second stage")

```
instruction operand must have size          <- A2023, the main ambiguity exit
instruction operands must be the same size  <- A2022, the two operands contradict each other
invalid operand size for instruction
```

**Group 3 · Encoding gate / gating**

```
invalid instruction operands                <- A2070, everything above passed but they do not combine into one instruction
instruction prefix not allowed
instruction or register not accepted in current CPU mode
instruction form requires 80386/486
instruction does not allow NEAR/FAR indirect addressing
instruction does not allow FAR direct addressing
too many operands to instruction
no operands allowed for this instruction
EGPRs (r16-r31) are not supported for this instruction
```

**Key fact**: across the whole table there is **no** wording like `ambiguous`, `multiple matches`, `best match`, or `score`, nor any disambiguation hint beyond "please specify explicitly with xxx". In other words, in MASM's observable behavior **there is no step of "several candidates are all legal, pick one"** — it demands that the source text state the size clearly, at group two.

> Conversely, the division of labor between `A2022` and `A2023` is telling: **missing information** (size not given) and **contradictory information** (`dword ptr` against a 16-bit `sreg`) get two different diagnostics, which is precisely the trace left by layered adjudication.

## 4. Behavioral Probe (1): When It Refuses

Wrap one statement in `_TEXT SEGMENT`, run `ml64 /c`, and read the COFF `.text` directly (section name is `.text$mn`, **not** `.text`; the listing `/Fl` shows immediates as a single field like `000003E8` and cannot be read byte by byte).

| Statement | MASM 14.51 | Note |
| --- | --- | --- |
| `push [rax]` | `FF 30` | The only family with a built-in default width: the mode size |
| `pop [rax]` | `8F 00` | Same as above |
| `call [rax]` | `A2023` | Indirect call gets no default |
| `jmp [rax]` | `A2023` | |
| `inc [rax]` / `neg [rax]` / `not [rax]` / `mul [rax]` | `A2023` | The GPR family never guesses at bare memory |
| `add [rax], 1` / `and [rax], 1` / `test [rax], 1` | `A2070` | An immediate does not supply a width either |
| `mov [rax], 1` | `A2070` | |
| `shl [rax], 1` | `A2023` | Even `1` does not count as a width source |
| `setz [rax]` | `A2023` | Only one byte form exists, yet explicitness is still required |
| `fld [rax]` / `fstp [rax]` / `fadd [rax]` / `fild [rax]` | `A2023` | x87 does not guess |
| `movq xmm0, [rax]` / `movd xmm0, [rax]` | `A2070` | |
| `vpmovsxbw xmm0, [rax]` / `vmovdqu ymm0, [rax]` | `A2070` | |
| `movsxd rax, [rbx]` | `A2070` | Requires `dword ptr` |
| `push dword ptr [rax]` | `A2070` | 64-bit mode has no 32-bit push |

## 5. Behavioral Probe (2): When It Is Willing to Infer

| Statement | MASM 14.51 | Basis |
| --- | --- | --- |
| `mov [rax], eax` | `89 00` | The source register supplies the width |
| `mov [rax], ax` | `66 89 00` | Same as above |
| `mov [rax], es` | `8C 00` | The intrinsic width of `sreg` |
| `mov [rax], ds` / `mov [rax], fs` | `8C 18` / `8C 20` | Same as above |
| `mov eax, dword ptr [rbx]` / `mov eax, [rbx]` | `8B 03` / `8B 03` | The destination register supplies the width |
| `mov al, [rbx]` | `8A 03` | Same as above |
| `movups xmm0, [rax]` | `0F 10 00` | That mnemonic has only one memory width |
| `vaddps zmm0, zmm1, [rax]` | `62 F1 74 48 58 00` | EVEX three-operand, width is unique |
| `cmpxchg [rax], eax` | `0F B1 00` | The second operand supplies the width |
| `xchg [rax], eax` | `87 00` | Same as above |
| `mov ax, es` / `mov eax, es` / `mov rax, es` | `66 8C C0` / `8C C0` / `48 8C C0` | Source `sreg` + destination width |
| `mov es, ax` / `mov es, eax` / `mov es, rax` | `66 8E C0` / `8E C0` / `48 8E C0` | Destination `sreg`, source width is free |
| `mov es, word ptr [rax]` | `8E 00` | |
| `mov word ptr [rax], es` / `mov [rax], es` | `8C 00` / `8C 00` | See the iced adjudication in §7 |
| `mov dword ptr [rax], es` / `mov qword ptr [rax], es` | `A2022` / `A2022` | Contradicts the 16-bit nature of `sreg` |
| `mov al, es` | `A2070` | An 8-bit destination cannot hold `sreg` |

**Rule induction**: the width may **only** come from "another operand that already has a fixed type" or "the unique memory form of that mnemonic"; `push`/`pop` rely on the mode default; everything else is `A2023`. **"Guess the closest one" does not exist in MASM.**

## 6. Three-Way Cross-Check (MASM / NASM 3.02 / Tatum)

`←` means all three agree byte for byte.

| Case | MASM 14.51 | NASM 3.02 | Tatum |
| --- | --- | --- | --- |
| `push [rax]` | `FF 30` | `FF 30` | `FF 30` ← |
| `pop [rax]` | `8F 00` | `8F 00` | `8F 00` ← |
| `call [rax]` | `A2023` | `FF 10` | `FF 10` |
| `inc [rax]` | `A2023` | **`FE 00`** | `operand size required` |
| `mov [rax], es` | `8C 00` | `8C 00` | `66 8C 00` |
| `mov word [rax], es` | `8C 00` | `8C 00` | `66 8C 00` |
| `mov dword [rax], es` | `A2022` | `invalid operand sizes` | `8C 00` |
| `mov ax, es` | `66 8C C0` | `66 8C C0` | `66 8C C0` ← |
| `mov eax, es` | `8C C0` | `8C C0` | `8C C0` ← |
| `mov rax, es` | `48 8C C0` | `8C C0` | `48 8C C0` |
| `mov es, eax` | `8E C0` | `8E C0` | `8E C0` ← |
| `mov es, rax` | `48 8E C0` | `8E C0` | `8E C0` |
| `add rax, 6` | `48 83 C0 06` | `48 83 C0 06` | `48 83 C0 06` ← |
| `add rax, 1000` | `48 05 E8 03 00 00` | same | same ← |
| `push 1000` | `68 E8 03 00 00` | same | same ← |
| `push 128` | `68 80 00 00 00` | same | same ← |
| `push 0FFFFFFFFh` | `6A FF` | `6A FF` (with warning) | `6A FF` ← |
| `and rax, 255` | `48 25 FF 00 00 00` | same | same ← |
| `and eax, 0FFFFFFFFh` | `83 E0 FF` | same | same ← |
| `imul rax, rbx, 1000` | `48 69 C3 E8 03 00 00` | same | same ← |
| `mov eax, 1` | `B8 01 00 00 00` | same | same ← |
| `test al, 1` | `A8 01` | same | same ← |
| `xchg eax, ecx` | `91` | `91` | `91` ← |
| `mov eax, ebx` | **`8B C3`** | `89 D8` | `89 D8` |
| `movups xmm0, [rax]` | `0F 10 00` | same | same ← |
| `vpmovsxbw xmm0, qword [rax]` | `C4 E2 79 20 00` | same | same ← |
| `vpmovsxbw xmm0, [rax]` | `A2070` | `C4 E2 79 20 00` | `C4 E2 79 20 00` |
| `vaddps zmm0, zmm1, [rax]` | `62 F1 74 48 58 00` | same | same ← |

Three of them deserve separate mention:

- **`mov eax, ebx`**: MASM picks `8B` (reg ← r/m, destination in ModRM.reg), NASM / Tatum pick `89` (r/m ← reg). Same length, same semantics. **This is the only observable "encoding preference" in MASM**, and its direction matches `xor eax, eax` → `33 C0` and `xchg eax, ecx` → `91`: save a byte when you can, and when you cannot, put reg on the reg side.
- **`inc [rax]`**: NASM emits `FE 00` (`inc byte ptr [rax]`, iced confirms `mem_size=1`) — **NASM's default for bare memory is byte**, the cell where the three differ most.
- **`push 0FFFFFFFFh`**: all three fold it to `6A FF` (treated as -1, taking imm8). The range criterion is "sign-extendable", not "type width", and all three agree.

## 7. The "Equivalent Encodings" of 8C/8E: A Live Sample

This family happens to hit three things at once: the old ADR-0018 debt, ADR-0054's `equivalent` category, and "cross-player byte cross-check is unusable". Adjudicate with iced:

| Bytes | iced code name | Semantics |
| --- | --- | --- |
| `8C 00` | `MOV_R32M16_SREG` | Memory side is a **16-bit** access (`M16`); if the destination is a register it writes 32 bits (zero-extended) |
| `66 8C 00` | `MOV_RM16_SREG` | Memory side 16-bit, register side 16-bit |
| `48 8C C0` | `MOV_R64M16_SREG` | Register side 64-bit |
| `8C C0` | `MOV_R32M16_SREG` | = `mov eax, es` |
| `48 8E C0` / `8E C0` | `MOV_SREG_R64M16` / `_R32M16` | Reads only the low 16 bits of the source; the two are semantically identical |

Conclusion: **`8C 00` and `66 8C 00` both write memory in 2 bytes**; the only difference is "if the destination is a register, write 16 bits or 32 bits". Therefore

- Tatum emitting `66 8C 00` (the `word` form) is **precise**, just one byte longer than MASM/NASM;
- Tatum accepts `mov dword [rax], es` / `mov qword [rax], es` and gives `8C 00` / `48 8C 00`, while MASM/NASM both reject them — **this is not an "unambiguous relaxation", it is misreporting the width**: all three encodings access the memory side as 2 bytes (`memory_size = 2`), and the `dword` / `qword` annotation has no effect. Logged as BUG-023 (2026-11-20);
- At `mov rax, es`, NASM drops `REX.W` (`8C C0`), because for a register destination the zero-extended result is identical; MASM and Tatum both keep it.

**These three cells are exactly three instances of ADR-0054's `equivalent` class**: same semantics, different bytes, each player chooses its own. Conversely: **any approach that "takes MASM as a byte-for-byte baseline" will show false failures on these cells.**

## 8. Model Comparison with NASM / Tatum

| Dimension | Tatum (current) | NASM 3.02 | MASM 14.51 |
| --- | --- | --- | --- |
| Candidate representation | Data table `insns.dat`, by line order | Template chain, by line order | Internal instruction table (not visible) |
| Disambiguation means | **Human line order + comment contract** | Size intersection `smsize &= isize[i]` + `is_power2` uniqueness | **Requires explicit source text** (`A2023`) |
| Multiple candidates tied | Take first match (implicit) | Take first match (`if (m > merr)`) | **No such step** (report an error if undecidable) |
| Width default source | Type word `mem_w` (0 shared / -1 follows L / -2 unrestricted) | The unique size produced by intersecting `isize[]` | Another operand / mnemonic uniqueness / `push`·`pop` mode default |
| Equivalent encoding preference | Undefined (follows NASM) | `89` direction, `8C C0` drops REX.W | `8B` direction, keeps REX.W |
| Diagnostic granularity | 4 booleans → one message | 12 `MERR_*` classification codes | 34 messages in three groups |
| Ambiguity observability | Silent (covered by golden) | Silent (`merr` strictly greater) | **Explicit refusal** |

In one sentence: **all three stay on the "do not let the machine guess" line, but the means cost differently** — Tatum relies on humans guarding line order (cheap but leaky), NASM relies on size intersection (requires data with specifications), MASM relies on refusal (cheapest, at the cost of expressiveness).

## 9. Verdict for Tatum (Status: Partially Landed)

> **2026-11-20 update**: the five recommendations in this section have been dispositioned one by one; where they landed:
>
> | Item | Conclusion | Landing site |
> | --- | --- | --- |
> | 1 Error on true multiplicity / do not force annotation when the width is unique | Adopted | ADR-0054 **D7** |
> | 2 Diagnostic grading | **Minimal version landed** (width conflict first), full version on a separate card | ADR-0054 §8, TC-068 |
> | 3 `equivalent` criterion | **The original "same iced code" has been withdrawn**, replaced by semantic level + manual form table | ADR-0054 §9, item 0.5 |
> | 4 Add three cells to the witness suite | Landed | `test_lang_asm.c` "witness suite for width defaults" |
> | 5 Split cross-player baselines per player | Keep as is (§6 of this document is the starting point for the MASM whitelist) | `nasm_diff.py` unchanged |
>
> The recommendation text below is preserved as written (including the withdrawn wording), to keep the reasoning of that time traceable.

1. **Do not adopt "MASM-style explicit requirement" as the default convention, but the reason must be replaced.** It previously said this "contradicts the existing 'better wide than narrow' convention" — that was a phrase in the TC-067 development log, and **not** a principle established by any ADR / requirement / process document in this repo (a full-repo review on 2026-11-20 found it in only three places, all self-descriptions from that round), so it cannot serve as a criterion. The defensible reason is that this rejection set mixes two different things:
   - `inc [rax]` / `add [rax], 1` / `mov [rax], 1`: **true multiplicity** (`FE 00` / `FF 00` / `48 FF 00` are all legal), so refusing is correct, and Tatum refuses today too — in this cell only NASM quietly picks the narrowest, `FE 00`;
   - `call [rax]` / `jmp [rax]` / `setz [rax]` / `fld [rax]`: in long mode the width is **unique** (`FF /2` is only `r/m64`, `setz` is only `m8`), so requiring explicit annotation removes no ambiguity, only one way of writing; and MASM is inconsistent with itself (`push [rax]` is likewise width-determined by the mode, yet it accepts that).

   So the correct statement of this item is: **adopt "true multiplicity must error", do not adopt "force annotation even when the width is unique"**; the latter is a syntax style, not a correctness matter.
2. **Adopt "diagnostic grading".** Widen the return value of `match_insn_op` from `MATCH_OK / MATCH_KIND / MATCH_WIDTH` into three groups: type mismatch, width undeterminable, width conflict, capability gating, immediate range — corresponding to MASM's first two groups. This is a pure diagnostic benefit that touches no byte (S2 of ADR-0054 §6 can be folded in).
3. ~~**ADR-0054's `equivalent` category now has a ready-made criterion**: **look at the iced code name**... a true `equivalent` should require **the same iced code**.~~

   **Withdrawn (2026-11-20, ADR-0054 0.5)**, for two reasons: (1) `8B C3` for `mov eax, ebx` is `MOV_R32_RM32` and `89 D8` is `MOV_RM32_R32`, **not the same iced code** — under the original criterion this universally acknowledged equivalent pair would be judged non-equivalent; (2) iced is an implementation, not a specification, and its `Code` enum granularity is decided by Decoder dispatch (finer than manual form rows), with `memory_size` being an annotation field. It has also been self-contradictory once in this repo (`8C 00` has a code name containing 32, yet `memory_size` is 2, ADR-0018 §1.2). The current criterion is **semantic level + manual form table**, with the hierarchy in ADR-0054 §9 item 0.5; iced keeps only the "cross-check" slot.
4. **The witness suite (ADR-0054 D2) needs three more cells**: `mov word [rax], es`, `mov dword [rax], es`, `mov eax, ebx` — the first locks down the ownership of `66`, the latter locks down the direction bit. The reason is that these three cells **differ across all three players**, so once someone "corrects" Tatum toward the MASM/NASM bytes, only golden can stop it.
5. **Cross-player cross-check baselines must be split per player** (the repo already has `nasm_diff.py`). The table in §6 of this document can serve directly as the starting point for a "known-difference whitelist when cross-checking against MASM".

## 10. Two Incidental Findings (Out of Scope This Round)

- **ml64 14.51 already consumes APX**: `add r16, r17` = `D5 58 03 C1`, `push r16` = `D5 10 50` (`D5` is the REX2 prefix). The diagnostic strings also include `EGPRs (r16-r31) are not supported for this instruction` — so it supports the feature on an as-guided basis, but not for every form. Tatum has no APX yet; that is a roadmap topic.
- **Whether MASM accepts bare memory is decided per form**, and inconsistently: `movups xmm0, [rax]` is accepted, `movq xmm0, [rax]` is not; `vaddps zmm0, zmm1, [rax]` is accepted, `vpmovsxbw xmm0, [rax]` is not. This precisely confirms ADR-0054's rejection of the "static intersection model": **even the vendor's own implementation decides form by form by hand, and there is no general rule that can be derived automatically.**

## 11. Reproduction Method

```bash
cd /c/Users/marcv/src/hexminds/tatum

# 1) Diagnostic string table (UTF-16LE; an ASCII scan finds nothing)
python - <<'PY'
import re
p = (r"C:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Tools\MSVC"
     r"\14.51.36231\bin\Hostx64\x64\ml64.exe")
s = re.findall(rb'(?:[\x20-\x7e]\x00){6,}', open(p,'rb').read())
for t in (x.decode('utf-16-le') for x in s):
    if 'operand' in t.lower() or 'instruction' in t.lower(): print(t)
PY
# Expected: 34 entries, no ambiguous / score wording

# 2) Behavioral probes: the scripts have been promoted to tools/probes/ (masm_probe.py covers the
#    inference boundary for bare memory / segment registers / x87·SSE·movq, threeway_insn.py does the
#    three-way cross-check), writing only to temp/probes/. Results in §4/§5/§6; below the manual form.

# 3) Run one by hand (Git Bash must add MSYS2_ARG_CONV_EXCL)
ML="/c/Program Files/Microsoft Visual Studio/18/Enterprise/VC/Tools/MSVC/14.51.36231/bin/Hostx64/x64/ml64.exe"
printf '_TEXT SEGMENT\n    inc [rax]\n_TEXT ENDS\nEND\n' > temp/masm/a.asm
MSYS2_ARG_CONV_EXCL='*' "$ML" /c /nologo /Fotemp/masm/a.obj temp/masm/a.asm
# Expected: error A2023:instruction operand must have size

# 4) Adjudicate the semantics of a given 8C/8E with iced
~/AppData/Local/Programs/Python/Python315/python.exe -c "
import iced_x86
i=iced_x86.Decoder(64, bytes.fromhex('8C00')).decode()
codes={v:k for k,v in vars(iced_x86.Code).items() if isinstance(v,int)}
print(codes[int(i.code)], i, i.memory_size)"
```

## 12. Update Rules

- After the upstream MASM major version changes (14.51 → higher), the 34 entries in §3 and the probe results in §4/§5 must be re-run; a change in diagnostic wording means the predicate layer changed.
- If MASM introduces an explicit ambiguity diagnostic in future (an `ambiguous`-type string appears), item 1 of §1 and the trade-off in §9 must be rewritten.
- The numbers in this document hold only for `14.51.36260.0`; **do not** treat the comparison table in §6 as cross-version fact.
