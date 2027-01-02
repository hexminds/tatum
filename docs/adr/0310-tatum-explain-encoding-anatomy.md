---
title: "tatum --explain: CLI encoding anatomy and CPU gate report for a single instruction (L2)"
adr_id: ADR-0310
version: 0.10
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-03
category: decision
source_of_truth: true
---

# ADR-0310 `tatum --explain` — CLI Encoding Anatomy and CPU Gate Report (L2)

- **Status**: Accepted (2027-01-02; owner approved via "接受并开始实现"; implemented by `TC-527`, `Done`)
- **Date**: 2027-01-02
- **Scope**: `src/explain_cmd.c` (new), `src/explain_cmd.h` (new), `src/cli_args.c`, `src/cli_run.c`, `src/cli_internal.h`, `src/lang_disasm.h`, `src/lang_disasm_decode.c`, `src/diag_codes.def`, `tests/cli/explain_e2e.py` (new), `tests/test-cases.cmake`, `docs/test-cases.md` (generated), `docs/design-disassembler.md`, `docs/operations.md`, `docs/high-level-design.md`, `docs/diagnostics.md` (generated), `docs/technology-selection.md`, `docs/adr/README.md`
- **Related**: `ADR-0284` (embedding API Phase 2: encoding-anatomy span API, `Done` via `TC-477`), `ADR-0285`-class Phase 3 CPU profile work (`TC-478` `Done`), `ADR-0053` D6 (shared disassembly renderer), `ADR-0125` (128-bit `CpuFeat` capability mask), `ADR-0123`/`ADR-0204`/`ADR-0206` (frozen alias audit — not reopened here), `PLAN-BRAINSTORM-FEATURES` §2.2
- **Technical selection sync**: `docs/technology-selection.md` §7.9 (to be written in the same batch the ADR becomes `Accepted`)

## 1. Background and problem

1. The disassembler already computes byte-level encoding anatomy:
   `lang_disasm_one_anatomy()` (`src/lang_disasm.h`) splits one decoded instruction into
   non-overlapping spans — legacy prefix, REX, REX2, VEX, EVEX, XOP, opcode, ModRM, SIB,
   disp, imm — exposed publicly since `ADR-0284` D2 / `TC-477`.
2. CPU capability data is in place: a 128-bit `CpuFeat` mask (`ADR-0125`), 115 ISA keys in
   `tools/cpus.dat`, and CPU-profile gating with `CPUID` semantics delivered by the
   embedding API Phase 3 (`TC-478`).
3. None of this is reachable from the `tatum` CLI. The anatomy spans and the per-form CPU
   gate are library-only (`tatum_embed`); a developer who wants to know *why* an
   instruction encodes to its bytes, or *which* ISA it requires, must write a C program or
   eyeball `--disasm` output.
4. `docs/plan/feature-brainstorm-differentiators.md` §2.2 lists instruction/encoding
   anatomy (`tatum explain`), minimum-CPU audit, and a linter as differentiator candidates.
   The owner selected the §2.2 direction on 2027-01-02. This ADR scopes the first slice:
   anatomy + CPU gate for **one** instruction, from the CLI.

## 2. Decision

### D1 — CLI surface

- Two new options, both taking one required argument, both mutually exclusive with each
  other and with every other output mode (`--disasm`, `--disasm-flat`, `-E`, `--emit-asm`,
  `--dump-tokens`, `--emit-doc`, `--list`, `-M`/`--MD`/`--MF`):
  - `--explain "<text>"` — the argument is inline assembly text for **one** instruction.
    It is assembled in memory through the existing pipeline internals (the same path the
    embedding API uses, `ADR-0281`/`ADR-0284`), with the active `--syntax` dialect
    (default `tatum`). Existing `--define`, `--include`, `--compat` and `--syntax`
    options apply. Exactly one emitting statement must be produced; zero or several, or
    any trailing bytes, are a `CL` diagnostic. The effective bit width — used for the
    `bits:` line and for decoding the assembled bytes — comes from an optional leading
    `bits 16|32|64` line (before any statement), else the dialect's assembler default
    (tatum: 64, per `lang_asm_internal.h`; nasm/masm/asm86: 16, the NASM initial mode).
    A `bits` directive later in the text assembles but is not reflected in the report
    (degenerate case, review trigger). Dialect-specific width directives other than
    `bits` (e.g. MASM `.386`) are a review trigger.
  - `--explain-bytes "<hex>"` — the argument is a hex byte string (tokens separated by
    spaces and/or commas; a leading `0x` on each token is optional; 1–2 hex digits per
    token). Bytes are decoded with `--disasm-bits` (default 16, unchanged). Every byte
    must be consumed by exactly one instruction; leftovers or an undecodable prefix are a
    `CL` diagnostic.
- A positional input-file operand combined with either mode is a `CL` diagnostic; these
  modes never read stdin or files.
- No short-option alias. Unique-prefix matching follows the existing long-option rule.

### D2 — Implementation path

- New module `src/explain_cmd.c` (+ `explain_cmd.h`), wired from `cli_run.c` after option
  parsing, following the `disasm_cmd.c` driver pattern (theme, diagnostics, exit-code
  handling identical).
- Text mode assembles in memory and obtains the flat instruction bytes; byte mode parses
  hex directly. Both modes then converge on one path:
  1. Decode via the public disassembler API.
  2. Render one anatomy report from the decode result (`LangDisasmInsn` +
     `LangDisasmAnat`) plus the matched form's CPU requirement.
- The matched form's CPU gate and disp8×N scale are not currently exposed:
  `LangDisasmInsn` carries neither the form index nor a `CpuFeat`. The public API gains
  one entry point `lang_disasm_one_gate()` (same contract as `lang_disasm_one_anatomy()`
  plus a `LangDisasmGate *gate` out-parameter):
  - `gate.gate` is the matched form's ISA requirement — the union of the winning form's
    `InsnForm.feat` and its def's `InsnDef.feat` (the same fields the assembler gates
    with, `lang_asm_encode.c`); zero when the bytes match no form or belong to a
    hand-written family without data rows;
  - `gate.disp8n` is the matched form's disp8×N scale (`InsnForm.tuple`-derived,
    1 when unscaled) so the disp detail can render the effective displacement.
  The decoder internally already resolves form → `INSN_DEFS` def (`form_def`, `TC-090`),
  so the gate is read at the winner-capture point; no decoder matching logic changes.
- Rendering uses the same themed-console utilities as `--disasm` (`lang_disasm_print_row`
  stays untouched; explain renders its own rows). Output goes to stdout; diagnostics to
  stderr; exit code 0 on success, 2 on usage/input diagnostics (existing CLI convention).

### D3 — Output contract (INV-07: stdout layout is a public contract)

The report is plain text, one labelled block, pinned by Golden files at implementation:

```text
text:     vfmadd231ps zmm2{k1}{z}, zmm1, dword [rax+rcx*4+0x40]{1to16}
bits:     64
length:   8 bytes (62 F2 75 D9 B8 54 88 10)
fields:
  evex    @0..3   62 F2 75 D9   P0=F2(R=0 X=0 B=0 R4=0 m=2) P1=75(W=0 v=1 pp=66) P2=D9(z=1 LL=2 b=1 v3=0 k=1)
  opcode  @4      B8            vfmadd231ps, map 0F38, W0
  modrm   @5      54            mod=01 reg=010 rm=100(SIB)
  sib     @6      88            scale=10 index=001 base=000
  disp8   @7      10            0x10 x4 = +0x40
cpu:      AVX-512F, FMA
```

- `text:` echoes the decoder's normalised rendering (`LangDisasmInsn.text`); bytes mode
  omits this line.
- `bits:` shows the effective decode width (text mode: the leading `bits` line or the
  dialect's assembler default — tatum 64, nasm/masm/asm86 16; bytes mode:
  `--disasm-bits`).
- `fields:` lists every `LangDisasmAnatField` in offset order. The coordinate is `@a..b`
  (inclusive byte offsets) when the span is longer than one byte, `@a` when it is one
  byte. Kind names are `legacy`/`rex`/`rex2`/`vex`/`evex`/`xop`/`opcode`/`modrm`/`sib`/
  `disp`/`imm`. Detail is rendered from the span bytes plus the decode result, using raw
  bit splits rather than resolved register names — the anatomy spans do not carry operand
  context. R/X/B/R4/v/v3 are printed after inversion (the effective register-number
  bits); multi-bit fields (`m`, `LL`, `scale`, `reg`, `rm`, ...) are raw values in
  decimal/binary as shown:
  - `legacy` — the prefix meanings joined by `, ` in byte order: `cs`/`ss`/`ds`/`es`/
    `fs`/`gs` (2E/36/3E/26/64/65), `opsize` (66), `adsize` (67), `lock` (F0),
    `repne` (F2), `rep` (F3);
  - `rex` — `W=R=X=B=` from the byte's low four bits;
  - `rex2` — `W=R=X=B=` from `payload & 0x0F` plus `M0=` from `payload & 0x80` (the
    remaining payload bits are shown in the byte column only);
  - `vex` (C5 two-byte) — `R= v= L= pp=`; (C4 three-byte) — `R= X= B= m= W= v= L= pp=`;
  - `xop` — same layout as the three-byte `vex`;
  - `evex` — `P0=%02X(R= X= B= R4= m=) P1=%02X(W= v= pp=) P2=%02X(z= LL= b= v3= k=)`,
    `pp` rendered as the actual mandatory prefix (`none`/`66`/`F3`/`F2`);
  - `opcode` — the winning form's mnemonic plus, when a VEX/EVEX/XOP prefix is present,
    the map name (`0F`/`0F38`/`0F3A`/`MAP5`/`MAP6`/`MAP7`) and `W0`/`W1`;
  - `modrm` — `mod= reg= rm=` (2-bit and 3-bit binary) with `(SIB)` on rm=100 under
    mod<3 and `(disp32)` on rm=101 under mod=00;
  - `sib` — `scale= index= base=` (binary); `index=100` renders as `(none)`;
  - `disp` — raw byte value plus the effective displacement; disp8 is multiplied by the
    matched form's disp8×N scale (the `disp8n` out-value of `lang_disasm_one_gate`,
    1 when unscaled): `0x10 x4 = +0x40` scaled, `0x40 (+64)` unscaled, disp16/32
    `0x%0*X (%+d)`;
  - `imm` — hex bytes plus `0x%0*X` (width by immediate size).
  Layout per kind is fixed at implementation and Golden-locked.
- `cpu:` lists the matched form's ISA requirement — the union of the winning form's
  `InsnForm.feat` and its def's `InsnDef.feat` (exactly what the encoder gates with) —
  rendered as the `CPU_FEAT_NAMES` display names (e.g. `AVX-512F`, same strings as
  `cpu_feat_name`), ascending by bit, comma-separated; `none` when the gate is zero
  (base instructions and the hand-written families without data rows).

### D4 — Diagnostics (INV-06: every diagnostic carries a source location)

- New `CL` codes, numbers assigned at implementation (next free block after `CL025`),
  documented in `docs/diagnostics.md` the same batch, keeping the 100% call-site gate:
  missing option argument; both `--explain` and `--explain-bytes` given; either combined
  with another output mode; positional file operand present; invalid hex token/odd digit
  count in `--explain-bytes`; trailing bytes after one decoded instruction (bytes mode);
  zero or multiple instructions produced (text mode); bytes match no known instruction
  form (bytes mode).
- Text-mode assembly failures reuse the existing `AS`/`EX` diagnostics unchanged, with the
  pseudo-location `<explain>` (line/column inside the inline text) so INV-06 holds.
- Bytes-mode decode failure is an **error** (strict, unlike fail-soft `--disasm`), because
  explain is interactive and a silent fallback would print a wrong anatomy.

### D5 — Compatibility and impact

- Additive CLI only: no existing option, default output, diagnostic, Golden, or generated
  artifact changes. `--show-config` is unaffected (explain modes are not config items).
- New CTest case `explain_e2e` (Python black box) registered in `tests/test-cases.cmake`;
  `docs/test-cases.md` regenerated (`--check`). Success paths assert exact stdout; failure
  paths assert stderr code + rc per the "CLI 选项/诊断/退出码" row of the verification
  matrix (`AGENTS.md` §2.2).
- Golden files pin the anatomy rendering for at least: 16-bit legacy (no prefixes), 64-bit
  REX, VEX.128, EVEX.512 with `{k1}{z}` + `{1to16}` + SIB + disp8, and one XOP case; plus
  bytes-mode echoes of the same encodings.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Subcommand style (`tatum explain ...`) | The CLI contract (`INV-07`) is option-based today; introducing a subcommand paradigm is a larger L2 shift and interacts with unique-prefix option matching. |
| Render anatomy from encoder internals instead of the decoder | Would duplicate the encode→field mapping in a second place; the decoder is the round-trip criterion (see `DS004`), so anatomy read from the decoder is consistent with what bytes actually mean. |
| New standalone `tatum-explain` executable | Adds a CMake target, install surface and process startup for a mode that shares theme/diag/option plumbing with `tatum`; the five-executable set plus a CLI mode is the cheaper contract. |
| Expose the CPU gate by extending `LangDisasmInsn` with a `CpuFeat` field | Every existing caller would need re-auditing for the new field's initialisation; a separate out-parameter keeps existing call sites and Goldens untouched. |
| Accept file/ stdin input for explain | A file input turns explain into a batch audit tool; that is the §2.2 `tatum audit` slice and needs its own ADR (multi-instruction aggregate reporting, different output contract). |
| Fail-soft decode like `--disasm` | Interactive anatomy with silent fallback would print a wrong or empty report; strict errors match user expectations and keep the output contract total. |

## 4. Complete examples (positive and negative)

**Positive — text mode with an EVEX instruction** (see D3 for the exact block).

**Positive — bytes mode round-trip of the same bytes**:

```sh
tatum --disasm-bits 64 --explain-bytes "62 F2 75 48 B8 54 91 40 01"
```

prints the same block minus the `text:` line (bits line shows 64 from `--disasm-bits`).

**Negative — inputs and usages that must fail with a `CL` code and rc 2**:

```text
tatum --explain                                  # missing argument
tatum --explain "mov eax,1" --explain-bytes "b8" # both modes
tatum --explain "mov eax,1" foo.asm              # positional operand present
tatum --explain-bytes "b8 01 zz"                 # invalid hex token
tatum --explain-bytes "b8 01 00 00 00 c3"        # two instructions -> trailing bytes
tatum --explain "mov eax,1 mov ebx,2"            # two instructions in text
tatum --explain-bytes "0f ff"                    # decodes to no known form
```

```text
"explain assembles with --disasm-bits"            # WRONG: text mode follows the assembler
                                                  # bits directive/default; --disasm-bits only
                                                  # applies to --explain-bytes decoding
"explain falls back to '?' rows on garbage"       # WRONG: bytes mode decode failure is an error
"explain changes --disasm output"                 # WRONG: additive option only
```

## 5. Consequences

**Positive**

- The §2.2 differentiator direction starts on top of shipped infrastructure: anatomy
  spans (`ADR-0284`), 128-bit capability mask (`ADR-0125`), and the pipeline. The slice is
  additive, Golden-testable, and keeps every existing contract byte-identical.
- Establishes the report shape that the follow-up slices (`tatum audit` minimum-ISA
  reporting, `--lint`) can extend without re-licensing the CLI surface.

**Negative**

- One new module and one new public disassembler entry point; the decoder gains a small
  accessor without touching matching logic.
- The per-kind field detail lines are a new user-visible surface to Golden-maintain; the
  span set (`LANG_DISASM_ANAT_*`) is already stable, so churn is bounded to detail text.
- Shorter-equivalent-encoding suggestions, linter checks, aggregate ISA audits, and
  machine-readable (JSON) output remain out of scope (review triggers below).

## 6. Verification

- `explain_e2e` (`tests/cli/explain_e2e.py`): text-mode legacy/REX/VEX/EVEX/XOP cases with
  exact stdout; bytes-mode round-trips; `--disasm-bits` interaction (bytes mode only);
  every D4 negative case asserting the new `CL` code on stderr and rc 2; one case proving
  text-mode assembly errors keep their existing `AS` codes with the `<explain>` location;
  one case proving `--disasm` output of the same source is unchanged.
- Red phase: the new e2e fails on missing `--explain` before implementation.
- Full `python tools/verify.py` (9/9 gates, Debug + Release CTest) and
  `python tools/format.py --check`, `python tools/gen_test_docs.py --check`,
  `python tools/doc_version.py --check` at close-out.

## 7. Review triggers

- Revisit when adding `tatum audit` / `--report-isa` (aggregate minimum-CPU reporting),
  `tatum --lint`, shorter-equivalent-encoding suggestions, JSON/machine-readable explain
  output, or file/stdin explain input.
- Revisit if `LANG_DISASM_ANAT_*` kinds change (new prefix classes, APX EVEX tail fields),
  or if `cpus.dat` key naming changes the `cpu:` line format.

## 8. Basis

- Code: `src/lang_disasm.h:51-92` (`LangDisasmAnat`, `lang_disasm_one_anatomy`),
  `src/lang_disasm_internal.h` (decode context: prefix order, VEX/EVEX/XOP/REX2 fields),
  `src/lang_disasm_decode.c` (`form_def`/`def_of_form`, `TC-090`),
  `src/lang_cpu_tables.h` (`CpuFeat` bit API, `ADR-0125`), `src/preproc.c:95` (assembler
  default bits 16), `src/cli_args.c:27-81` (option spec table), `src/disasm_cmd.c`
  (driver pattern), `src/tatum_embed.c` (in-memory assembly reference path, `ADR-0281`).
- Docs: `ADR-0284` D2 (anatomy span API, `TC-477` `Done`), `TC-478` (CPU profile gating,
  `Done`), `ADR-0053` D6 (shared renderer), `docs/plan/feature-brainstorm-differentiators.md`
  §2.2 (candidate source, non-binding).
- Owner selection 2027-01-02: direction "指令表工具化" (brainstorm §2.2) after P30
  completion; this ADR is the first slice of that direction.
