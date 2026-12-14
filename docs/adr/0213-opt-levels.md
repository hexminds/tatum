---
title: NASM -O0/-O1 encoding levels (three-tier best-form model)
adr_id: ADR-0213
version: 0.3
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-10
source_of_truth: true
---

# ADR-0213 NASM `-O0`/`-O1` encoding levels (three-tier best-form model)

- **Status**: Accepted (2026-12-10, the user approved with "OK, go ahead"; supersedes
  ADR-0091 D2/D5/D6)
- **Date**: 2026-12-10
- **Impact**: `include/tatum/tatum.h` (`TatumOptions`),
  `src/cli_internal.h` / `src/cli_args.c` / `src/cli_run.c` (options and plumbing),
  `src/lang_asm.h` / `src/lang_asm_internal.h` / `src/lang_asm.c` /
  `src/lang_asm_output.c` (policy and branching), `src/lang_asm_encode.c` (immediate choice),
  `src/lang_run.c` (option mapping), `tools/insns.dat` and
  `tools/gen_insn_tables.py` (the `O2` form flag), the generated
  `src/lang_insn_tables.h`, `tests/` and the docs
- **Related**: ADR-0091 (the `-O` CLI surface and the "only -O2" decision),
  ADR-0074 §4.2 (NASM dialect gap table), ADR-0031 / ADR-0032 (`mov r64`'s
  `io`/`idz`/`iz` and sign-extension policy), ADR-0036 (branch relaxation),
  ADR-0094 D2 (macho `subsections_via_symbols`'s single all-near switch),
  ADR-0181 (`push` immediate's existing `0x66` gap)

## 1. Background

`-O0`/`-O1` are rejected as `CL022`: ADR-0091 D2 held that tatum has one optimisation tier
(byte-identical to NASM `-O2`+), while NASM emits other bytes under `-O0`/`-O1`, so silent
acceptance would become a `diff` with no error on the user side. That decision registered
both tiers as gaps in ADR-0074 §4.2 and wrote "reopen on real demand" into ADR-0091 §6.

On 2026-12-10 the user asked for a draft implementation. Re-measuring confirmed that
NASM 3.02's encoding surface has exactly **three** tiers, and their differences reduce to
"imm8 shortening", "`mov r64` immediate form", "`jmp` relaxation" and "`jcc` relaxation", with no general multi-pass optimiser needed.

## 2. Measured facts

### 2.1 Three-tier byte table (NASM 3.02, 2026-12-10)

The TC-127 `temp/opt/*-O0/-O1/-O2/-Ox.bin` level matrix is reused, filled in with this
round's `temp/opt/probe*.py` for 16/64-bit and explicit width declarations. Default is
`bits 32`; anything unmarked is `-f bin`:

| Spelling | `-O0` | `-O1` | `-O2`/`-Ox` |
| --- | --- | --- | --- |
| `add eax, 1` | `05 01 00 00 00` | `83 C0 01` | `83 C0 01` |
| `or eax, 0x7f` | `0D 7F 00 00 00` | `83 C8 7F` | `83 C8 7F` |
| `and eax, -1` | `25 FF FF FF FF` | `83 E0 FF` | `83 E0 FF` |
| `add eax, 127` | `05 7F 00 00 00` | `83 C0 7F` | `83 C0 7F` |
| `add eax, 128` | `05 80 00 00 00` | same | same |
| `push 1` | `68 01 00 00 00` | `6A 01` | `6A 01` |
| `imul eax, eax, 2` | `69 C0 02 00 00 00` | `6B C0 02` | `6B C0 02` |
| `add eax, byte 1` | `83 C0 01` | same | same |
| `add eax, dword 1` | `05 01 00 00 00` | `83 C0 01` | `83 C0 01` |
| `mov rax, 1` (bits 64) | `48 B8 01 …` (10 bytes) | same | `B8 01 00 00 00` |
| `mov r8, 1` (bits 64) | `49 B8 01 …` (10 bytes) | same | `41 B8 01 00 00 00` |
| `mov rax, -1` (bits 64) | `48 B8 FF …` (10 bytes) | same | `48 C7 C0 FF FF FF FF` |
| `mov qword [rax], 1` | `48 C7 00 01 00 00 00` | same | same |
| `jmp l` (forward 0 / backward 1) | `E9 rel32` | same | `EB rel8` |
| `jz l` (forward 0) | `74 00` | `0F 84 00 00 00 00` | `74 00` |
| `jz l` (backward 1) | `74 FD` | `0F 84 F9 FF FF FF` | `74 FD` |
| `jz l` (forward 127 / 128) | `74 7F` / `0F 84 80 00 00 00` | both cases near | same as `-O0` |
| `jmp short l` / `jz near l` | explicit form written as asked | same | same |
| `jmp l` under `bits 16` (forward 0) | `E9 00 00` | same | `EB 00` |
| `jz l` under `bits 16` (forward 0) | `74 00` | `0F 84 00 00` | `74 00` |

**Erratum**: ADR-0091 §2.2 writes `mov rax, 1`'s `-O1` form as `B8 01 00 00 00`.
Re-checking the same NASM 3.02 under both `-f bin` and `-f elf64` gives `48 B8 …`
(10 bytes); `B8` appears only at `-O2`/`-Ox`. This ADR follows the new measurement.

The boundaries of the three tiers are therefore:

- **`-O0`**: no sign-extended imm8 shortening; `mov r64` only takes `movabs` (`B8+io`);
  `jmp` is always near; `jcc` still picks short or near by whether rel8 fits (`74` vs `0F 84`).
- **`-O1`**: imm8 shortening on; `mov r64` still only `movabs`; `jmp` and `jcc` both always near.
- **`-O2`+**: imm8, `mov r64`'s 32-bit immediate form and `jmp`/`jcc` relaxation all on
  (tatum's current behaviour).

`-O1`'s `jcc` is longer than `-O0`'s, so the levels are **not monotonic**; that is a
NASM pass-count detail and must be modelled explicitly, never as "higher means shorter".

### 2.2 Where the non-monotonicity comes from (NASM source switches)

`docs/comparison/nasm-architecture-analysis.md` §3 records NASM's level flags:

| Level | Flags |
| --- | --- |
| `-O0` | `STRICT_INSTR \| STRICT_OSIZE \| STRICT_OPER \| NO_JMP_RELAX` |
| `-O1` | `STRICT_INSTR \| STRICT_OSIZE \| NO_Jcc_RELAX \| DISABLE_FWREF` |
| `-O2`/`-Ox` | every optimisation on |

Mapped to the measurement: `STRICT_OPER` is cleared only at `-O1`, so imm8 shortening begins at `-O1`;
`NO_JMP_RELAX` is on at both `-O0` and `-O1` (`jmp` is always near); `NO_Jcc_RELAX`
is on only at `-O1` (so `jcc` is always near there, the `-O1` quirk); `STRICT_INSTR`/
`STRICT_OSIZE` at both `-O0` and `-O1`: `mov r64` keeps instruction and operand size, staying a
10-byte `movabs`. D2 below models these four items only, with no general optimiser.

### 2.3 Outside the optimisation surface

The following spellings are byte-identical across the three tiers; `-O` does not change
memory addressing, accumulator short forms, shift-by-1 or `xchg`, and neither does this ADR:

- `lea eax, [eax+0]` = `8D 00`; `mov [eax], ecx` = `89 08`;
  `mov [eax+ecx*4], edx` = `89 14 88` (a zero disp8 is dropped or not regardless of level).
- `shl eax, 1` = `D1 E0`; `xchg eax, eax` = `90`; `mov ax, 1` = `66 B8 01 00`;
  `cmp eax, 0x100` = `3D 00 01 00 00`.
- An explicit `byte` width still forces imm8 at `-O0` (`add eax, byte 1` = `83 C0 01`),
  and explicit `short`/`near` are written as asked at every level; `strict` is unchanged.

## 3. Decision

### D1 Accept `-O0`/`-O1` as three levels, orthogonal to the dialect

- `-O0` → level 0, `-O1` → level 1, `-O2`…`-O99`/`-Ox` → level 2 (the default).
- Orthogonal to `--syntax`: both the `tatum` and `nasm` dialects pick encodings from the same level;
  the byte-for-byte acceptance rule applies only under `--syntax=nasm`.
- Repeats take the last value; still a short-only option, no new long option; **not in the
  config file, not in `--show-config`** (keeping ADR-0091 D3).
- `-O2`+ output is byte-identical to running without `-O`; the default behaviour does not change.

### D2 Semantics of the three levels (implementation contract)

| Level | imm8 sign extension (`83`/`6B`/`6A`) | `mov r64` 32-bit immediate | `jmp` (unconditional) | `jcc` (conditional) |
| --- | --- | --- | --- | --- |
| 0 (`-O0`) | off (except explicit `byte`/`strict`) | off (only `movabs`) | always near | short when rel8 fits |
| 1 (`-O1`) | on | off (only `movabs`) | always near | always near |
| 2 (default/`-O2`+) | on | on | short when it fits | short when it fits |

- `call` is near-only and the `loop`/`jcxz` family is short-only; neither follows the level.
- Explicit `short`/`near` (`br_dist`) outrank the level; `strict`/explicit `byte` outrank the
  immediate level.

### D3 Immediate selection: data flags, no mnemonic hard-coding in C

- Add a new `O2` flag in `tools/insns.dat` to the two `mov gpr64,imm` rows:
  `B8/o+idz` (line 2027) and `C7/0+iz` (line 2028). It means "only level 2 joins form
  selection"; the memory-destination row `mov gprmW,imm C7/0+iz` (line 2036) does **not** take it, or
  `mov qword [rax], 1` would have no form left at `-O0`/`-O1`.
- The generator parses `O2` into `InsnForm.opt2` and writes it into the generated
  `src/lang_insn_tables.h`; below level 2, `insn_imm_selectable()` returns
  `IMM_SEL_BLOCKED` for `f->opt2`, falling back to `B8/o+io` (`movabs`) naturally.
- Level 0 adds one general rule: `IMM_IBS` returns `IMM_SEL_BLOCKED` at level 0, but the
  existing `iop->decl_w == 1` (explicit `byte`) and `iop->strict` branches pass first.
  The wide forms are already in the table (`83`→`81`, `6B`→`69`,
  `6A`→`68`, `05`); no new data rows — only the level check (`opt2`) moves.
- The test reads only form attributes and the level, never mnemonic or opcode strings (INV-03).

### D4 Branch selection: reuse existing relaxation, add one "`jmp` always near" branch

- Level 1 (`-O1`): reuse the existing `branch_relax = NONE` path directly — no relaxation
  table is built, `jmp`/`jcc` both emit near; explicit `short` still wins.
- Level 0 (`-O0`): relaxation runs as usual (`jcc` upgraded by `relax_check_branches()`),
  but a plain `jmp` is forced to `mode = 1` (near) in `emit_branch_form()` and does not
  enter `a->branches`; the explicit `short`/`near` test hits first. That gives "`jmp`
  always near" while keeping "short `jcc` when it fits".
- Level 2: the status quo.
- `--branch-relax none` is still the force-all-near switch, effective at every level;
  `auto` cannot cross the level ceiling (it never shrinks `jmp` back at `-O0`/`-O1`).
- macho `subsections_via_symbols`' all-near initial value wins; the `--compat asm86` phase
  slots are untouched by `-O` (level 0's `jmp` rule carries a `!compat_asm86` condition).

### D5 Carrying the option and the API

- `TatumOptions` gains `int opt_level`, zero meaning level 2 (full optimisation, the default),
  1 = `-O0`, 2 = `-O1`. Zero keeps the status quo, so sources stay compatible and no caller migrates.
- Constants live in `include/tatum/tatum.h`: `TATUM_OPT_FULL 0`,
  `TATUM_OPT_NONE 1`, `TATUM_OPT_IMM 2`.
- `CliArgs` gains `int opt_level` (initial 0); `cli_parse_args()` writes it after parsing and
  levels 2 and up normalise to 0; `cli_run()` assigns it to `TatumOptions`.
- `LangAsmOptions` / `Asm` gain the same field; `lang_run.c` maps it;
  `asm_init()` gains a parameter and passes it to both call sites.
- `CL022` keeps a single meaning, "illegal value" (non-numeric, negative, empty, capital `X`);
  `-O0`/`-O1` no longer error. No diagnostic codes added or removed; the "no -O0/-O1" text goes.

### D6 Non-goals

- No `-Ov`, `--info`, pass-count report or multi-pass optimiser; `-Oz` is still rejected.
- The existing `push dword/word <imm>` operand-size prefix (`0x66`) gap is not fixed here
  (ADR-0181 D6, `syntax-v0.1.md` §9.7); `-O0` only changes its immediate width choice and
  the level matrix does not cover that spelling. **Added 2026-12-10: TC-302 / ADR-0214
  closed the assembly side, but the matrix still leaves explicit `push imm` sizes out.**
- The `AS204` stance for near `jcc` on `-O1` + 8086/286 is unchanged (inheriting
  `--branch-relax none`'s strictness; NASM does no CPU gating).
- Disassembly, object-format semantics and `--show-config` are untouched.

## 4. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Keep the `CL022` rejection (ADR-0091 status quo) | Real NASM build scripts write `-O0`/`-O1` and would not build; the user asked explicitly for this |
| Accept `-O0`/`-O1` but keep emitting `-O2` bytes | A silent `diff`, more dangerous than rejecting (ADR-0091 D2 still holds) |
| Implement `-O1` only and keep rejecting `-O0` | The whole difference is already measured, so splitting leaves a second TODO; and `-O0` is the more common debug-time level |
| Clone NASM's general multi-pass optimiser / pass count | Nothing beyond the three tiers differs, so the cost buys no gain; `-Ov` is a separate item |
| Hard-code by `mov`/`0xC7` in the encoder | Violates INV-03 (behaviour is data-driven), and the same optimisations would keep drifting |
| Make `-O` a config key | A config key has to move four places (defaults, merge, docs, goldens); ADR-0091 D3 already said no |

## 5. Consequences

**Positive**

- `-O0`/`-O1` migrate directly; the three tiers can be diffed byte for byte against NASM 3.02.
- The new surface is two data flags and one branch mode, reusing existing relaxation and form selection.
- The default level does not change, so existing goldens and artifacts are untouched.

**Negative**

- `-O0`/`-O1` produce different bytes than before (expected); CLI tests asserting
  "0/1 report `CL022`" have to be rewritten.
- `-O` is orthogonal to the dialect, so the tatum dialect shows the three tiers too; the docs must say so.
- The public `TatumOptions` struct gains a field and the generated tables gain one, so
  they must be regenerated and the check scripts run.
- `-O0`'s short `jcc` versus `-O1`'s always-near is non-monotonic and easy for a newcomer
  to "fix" as a bug, so the ADR, the design and test comments must pin it down.

## 6. Review triggers

- NASM later changes the three boundaries (e.g. `-O1` regains `jcc` relaxation) → rerun the level matrix.
- Real corpus appears where `-O0`/`-O1` differ in memory addressing or another family.
- `-O3`+ has to be distinguished from `-O2`, or `-Ov`/`--info` is needed.
- Once the `push` immediate `0x66` gap is fixed, add `bits 16` `push dword` to the matrix.
  **2026-12-10: fixed (TC-302 / ADR-0214); `tc302-*` covers all three modes.**

## 7. Grounds and verification

- NASM 3.02 (`NASM version 3.02 compiled on Jun 28 2026`) measurement: the
  `temp/opt/*.asm` and `*-O0/-O1/-O2/-Ox.bin` level matrix, plus this round's
  `temp/opt/probe*.py` (16/64-bit, explicit widths, thresholds, `-Ov`).
- Level flags: `docs/comparison/nasm-architecture-analysis.md` §3.
- Existing encoding policy: ADR-0031 / ADR-0032 (`io`/`idz`/`iz`), ADR-0036 (relaxation),
  ADR-0094 D2 (all-near switch).
- Acceptance: TC-301's unit assertions + `nasm_syntax_matrix`'s `-O0`/`-O1` cases
  (same level on both sides, judged `same`) + full Debug/Release CTest + generated-artifact checks and doc gates.
