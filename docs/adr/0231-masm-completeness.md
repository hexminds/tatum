---
title: "MASM dialect completeness: batch plan and boundaries (L2/L3)"
adr_id: ADR-0231
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-11
source_of_truth: true
---

# ADR-0231 MASM dialect completeness: batch plan and boundaries (L2/L3)

- **Status**: Accepted (2026-12-11 user instruction to "implement MASM completeness per the plan",
  approving this ADR's batch split and boundaries; each batch starts from its own `Confirmed` card).
- **Scope**: the `--syntax masm` preprocessor, syntax and assembly semantics;
  `-f bin` output; later batches touch object output and linking. Other dialects unchanged.
- **Predecessors**: ADR-0217 (the basic MASM compatibility batch), ADR-0218 (`.MODEL tiny|small`
  simplified segments).

## 1. Background

Only two MASM batches have landed so far (TC-306/ADR-0217, TC-307/ADR-0218),
covering the switch, case-insensitivity, processor directives, `PUBLIC`/`EXTRN` declarations,
`ALIGN`/`EVEN`, non-nested `DUP`, `SEG/TYPE/LENGTH/SIZE`, `LABEL`,
`PROC/ENDP` (no parameters), `SEGMENT AT`, numeric `EQU`, `DB–DQ`, and simplified
`.MODEL tiny|small` segments. Macros, conditional assembly and constructs such as
`STRUCT`, `=`/`TEXTEQU`, `PROC` parameters, `INVOKE`, other `.MODEL` variants — all
common in real source — report `AS282`.

Two defects also exist that are **not "out of scope" items**: `.FARDATA?` is silently
treated as `.FARDATA` (ADR-0218 D6 explicitly excluded it, and it writes initialized bytes); `OPTION`/
`EXTERNDEF` fall into the generic instruction path and report `AS067` (a far pointer segment must be a
constant), a diagnostic unrelated to the cause.

## 2. Decision

### D1 Baseline and scope

The baseline is **MASM 6.11's 16-bit (DOS) semantics**, with `-f bin` first; 32-bit
`.MODEL flat` and object output are their own batch (B6), not mixed into syntax batches.

### D2 Batch split

| Batch | Content | Level | Card |
| --- | --- | --- | --- |
| B1 | Diagnostic routing: explicit rejection of `.FARDATA?`, statement-head reserved words such as `OPTION`/`EXTERNDEF`/`INCLUDELIB` routed to `AS282`, dangling manual references | L0/L1 | TC-326 |
| B2 | `name = expr` redefinable numeric equivalence; `@@:`/`@F`/`@B` anonymous labels | L2 | TC-327 |
| B3 | The MASM preprocessor: `MACRO/ENDM`, named parameters with defaults/`:REQ`, `LOCAL`, `&`/`!`, `REPT/REPEAT/IRP/IRPC/WHILE`, the `IF` and `.ERR` families, `INCLUDE/INCLUDELIB`, `EQU <text>`/`TEXTEQU`/`CATSTR/SUBSTR/SIZESTR/INSTR` | L2 | card at start |
| B4 | Types and structures: `STRUCT/STRUC/UNION/RECORD/TYPEDEF/MASK/WIDTH`, `DF/DT/DO/DY/DZ`, floating-point literals, nested `DUP`, `COMM` | L2 | card at start |
| B5 | Procedure model: `PROC` parameters, `LOCAL`, `USES`, `INVOKE`, `PROTO`, calling conventions (`C`/`STDCALL`/`PASCAL`/`SYSCALL`) | L2 | card at start |
| B6 | Segment model and output: `.MODEL compact/medium/large/huge/flat`, `GROUP`/`DGROUP` directives, `.STARTUP/.EXIT/.DOSSEG/.RADIX`, OMF object output and linking for MASM source | L3 | separate ADR at start |

Batches keep the "monotonically growing source set": sources that assemble before B3
still assemble with unchanged bytes after B4.

### D3 Preprocessor direction (B3)

`--syntax masm` currently reuses the NASM preprocessor (`%` prefix, `%macro`/`%1`),
whose macro syntax differs from MASM's. B3 adds a **MASM dialect flag** to `PP` and reuses
the existing token engine (`TokVec`, macro store, condition stack, `%include` file stack), replacing
three points:

1. **Directive recognition**: when the statement head is a bare identifier that hits the MASM
   directive table case-insensitively, take the MASM branch (NASM's `%` prefix branch is unchanged).
2. **Macro definition and parameter substitution**: `name MACRO p1, p2:REQ` records the parameter
   names and substitutes bare identifiers in the body by that table (not `%1`); `&` concatenation,
   `!` escaping and `LOCAL` generate unique names.
3. **Conditional assembly**: `IF/IFE/IFDEF/IFNDEF/IFB/IFNB/IFIDN/IFIDNI/ELSE/
   ELSEIF/ENDIF`, with expressions going through the existing evaluator.

**Do not** reuse NASM's `%macro` implementation under a new name: the parameter models (positional vs
named), default-value syntax, `LOCAL` semantics and `&` concatenation all differ; forcing one on the other makes both hard to maintain.

### D4 Text equivalence (B3)

`EQU <text>` and `TEXTEQU` produce **text macros** (reusing `MacroStore`'s
`MK_LAZY` entries), and `CATSTR/SUBSTR/SIZESTR/INSTR` evaluate as text functions at
preprocess time. `name = expr` does not enter the preprocessor: it is an assembly-time numeric
equivalence (B2), semantically a redefinable `EQU` constant.

### D5 Anonymous labels (B2)

`@@:` is rewritten to a unique name (`@@0001`…) before assembly, and `@F`/`@B` become
the unique name of the "next/previous" `@@` in source order. Rewriting happens on the IR statement
table in one pass, so a forward `@F` needs no extra phase mechanism. `@@` from macro expansion
is handled the same way (B3 expansion runs before this step).

### D6 Object output (B6)

Object output for MASM source needs an OMF-386 writer and a linker acceptance surface, sharing the
record layer with the NASM side of ADR-0224/0225. B6 starts from its own ADR (L3); this ADR only
records that before B6, `--syntax masm` still accepts only `-f bin`.

### D7 Not done

- The whole `OPTION` table (only diagnostic routing; no `CASEMAP`/`DOTNAME` switches).
- `HLL` items (`.WHILE`/`.IF`/`.REPEAT` high-level sugar).
- `PROLOGUE`/`EPILOGUE` user macros and `INVOKE` floating-point/struct arguments.
- Windows API header compatibility (`windows.inc` level).
- Debug information (CodeView for OMF behind `/Zi`).

### D8 Verification

Per batch: write the failing test first (recording command and symptom) → module tests → full
Debug/Release ctest → the five gates. Comparison against MASM uses **hand-derived bytes**
as the authority (the repository does not take MASM as a dependency); `nasm` is only compared on
the NASM dialect path, never as the judge of MASM semantics.

## 3. Rejected options

| Option | Reason |
| --- | --- |
| Rewrite MASM macros into `%macro` syntax and hand them to the NASM preprocessor | The parameter model and `LOCAL`/`&` semantics differ; the conversion layer is a second implementation, and errors point at generated text instead of the source |
| Do B1–B6 in one batch, then commit | Too large to regress with "monotonically growing source set"; review and rollback both costly |
| Have B1 implement `.FARDATA?` as a BSS segment | ADR-0218 D6 explicitly excluded it; silently writing initialized bytes is the defect — reject explicitly first and decide support separately |
| Use a numeric suffix on `@@` (`@@1`) instead of unique names | It collides with user-written `@@1` and collides more in the case-insensitive dialect |
| Also send `=` through the preprocessor | `=` depends on assembly-time symbols (`$`, section offsets) that preprocessing cannot evaluate |

## 4. Consequences and review

- **Positive**: batch boundaries are clear and each batch can be verified and rolled back alone; B1
  removes two misdiagnoses immediately; B2/B3 cover the constructs real MASM source uses most.
- **Negative**: the MASM preprocessor is a second implementation beside the NASM one, increasing the
  maintenance surface; `@@` rewriting adds one IR walk.
- **Review triggers**: a need for `OPTION` semantics, HLL items, advanced `INVOKE` arguments,
  MASM object output, or a baseline other than MASM 6.11 (such as MASM 5.0's
  requirement of `RET` before `ENDP`).
