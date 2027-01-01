---
title: "Adding Instructions: Development Guide"
doc_id: GUIDE-INSN
version: 0.33
status: Accepted
owner: funnyddq
last_reviewed: 2027-01-01
category: guide
source_of_truth: false
---

# Adding Instructions: Development Guide

> **Nature**: an operations manual, not a substitute for mandatory rules. If it conflicts with [`AGENTS.md`](../AGENTS.md), [`AGENTS.md`](../AGENTS.md) wins.
>
> **Scope**: adding or modifying x86 instruction forms in `tools/insns.dat`, including pure data rows, new operand type words and new encoding kinds. It also applies to related changes in the register tables and capability keys.
>
> **Related documents**: [`docs/design-insn-tables.md`](design-insn-tables.md) (three-layer boundary and batch records), [`docs/testing.md`](testing.md) (test strategy), [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9 (user-visible behavior), [`docs/development-status.md`](development-status.md) (current numbers and open items).

## Readers and reading paths

| Reader | Suggested sections | Notes |
| --- | --- | --- |
| Developer | §4, §5, §6, §7 | Follow §4 and check off §7 item by item |
| Tester | §4.3, §4.6, §5.3, §7 | Focus on expected-byte provenance and the test matrix |
| AI Agent | §2, §3, §4, §5, §6, §7, §8 | Mandatory constraints still come from [`AGENTS.md`](../AGENTS.md) |
| Encoding lookup only | §5, §6 | Data-row fields, tuple conversion and common traps |

Only sections with a clear reader distinction are marked `[Human]` or `[Agent]`; unmarked sections apply to both. The project-level "role → document" index is in [`index.md`](index.md) §1 under "Quick lookup by role"; this table covers only the add-instruction flow.

## 1. Purpose and scope

This guide answers one question: **given a new instruction (or instruction family), in what order, with which commands, and checking which points can it be added correctly and verifiably to this project?**

It describes the operating flow only. Language behavior is governed by [`docs/syntax-v0.1.md`](syntax-v0.1.md), mandatory testing requirements by [`testing.md`](testing.md) §1.1, and the encoding data format by the header comments in `tools/insns.dat`.

## 2. General strategy

1. **Facts first**: encoding, feature requirements and tuples always come from local NASM assembly results, NASM source data and iced-x86 decoding, never from memory.
2. **Classify first**: if data alone suffices, change data only; touch the generator and C code only when a new type word or encoding kind is truly required.
3. **Tests first**: write the NASM-generated expected bytes as a test, confirm RED, then change the data rows.
4. **Advance in small batches**: split a family into verifiable sub-batches and run the relevant tests before full regression for each one.
5. **Synchronize on finish**: regenerate artifacts, update the specification / design / status / log, measure numbers and include verification results in the commit message.

## 3. Prerequisites and baseline

- Have read [`.ai/STATUS.md`](../.ai/STATUS.md) (auto board) and the latest handoff; read [`docs/development-status.md`](development-status.md) on demand (milestone snapshot); know the current task group in the plan.
- `git status` is clean; if uncommitted changes exist, establish ownership first and never overwrite them.
- Build Debug and run the full ctest using the commands in status; do not begin unless everything is green.
- Confirm the instruction is not already in a "completed batch"; status, log and git history are authoritative.

## 4. Operating steps

### 4.1 Establish the encoding facts

Three independent sources, all required:

1. **NASM source data** (static reference): `~/github/netwide-assembler/nasm/x86/insns.dat`
2. **Local NASM assembly** (dynamic fact): `~/AppData/Local/Programs/NASM/nasm.exe`
3. **iced-x86 decoding** (third-party cross-check): Python package `iced-x86` (currently 1.22.0; the module has no `__version__` attribute, use `pip show iced-x86`).

Facts to record:

| Field | Example | Notes |
| --- | --- | --- |
| Mnemonic | `vpaddb` | Whether VEX/legacy forms already exist |
| Operand list | `vzx,vzx,vzx/mvzx` | Which operands are equal-width and which is memory |
| map/opcode | `0F:FC`, `0F38:38`, `0F3A:19` | Mind 0F38/0F3A |
| pp | `NP`/`66`/`F3`/`F2` | pd is usually 66, ps usually NP |
| W | W0/W1 | The `W` flag means W=1 only |
| NDS/NDD | `EVEX.NDS`/`EVEX.NDD` | NDS = operand 2 goes into vvvv; NDD = operand 1 goes into vvvv |
| L | `L0`/`L1`/`L2`/`LIG` | Forced when operand width cannot be uniquely determined; `LIG` for scalar forms (LL ignored, no VL gating) |
| BC | `BC2`/`BC4`/`BC8`/`BC16` | Uses the N of `{1toN}` as a match condition (required when same-signature rows differ only by broadcast count) |
| Modifiers | `/r`, `/s`, `+ib`, `+ib2`, `NM` | `/s` is the store form with the destination in ModRM.rm; `+ib2` means two consecutive trailing imm8 bytes |
| Tuple | `TFV` or `T4/T8/T16/T32/T64` | NASM's fv/hv/t1s/t2 are tuple types, not scale values |
| Feature key | `avx512bw`, `avx512dq` | Checked per form, not per mnemonic |

Minimal probe commands:

```sh
printf 'bits 64\nvpaddb zmm1, zmm2, zmm3\n' > temp/probe.asm
"$HOME/AppData/Local/Programs/NASM/nasm.exe" \
    -f bin -o temp/probe.bin temp/probe.asm
python -c "print(open('temp/probe.bin','rb').read().hex())"
```

NASM probe sources do not need a `cpu` directive; Tatum test sources need a
`cpu <feature>` line.

### 4.2 Determine the change level

| Situation | Where to change |
| --- | --- |
| Existing type words and encoding kind suffice | `tools/insns.dat` only (① pure data) |
| A new operand type word is needed | `TYPE_WORDS` in `tools/gen_insn_tables.py` (②) |
| A new encoding kind/prefix emission is needed | Generator plus `emit_*` in `src/lang_asm.c` (③) |
| A new register class | `tools/regs.dat` |
| A new feature key | `tools/cpus.dat` |

If you can stop at ①, do not move to ②/③. When entering ②/③, check all call
sites and record boundary changes in
[`docs/design-insn-tables.md`](design-insn-tables.md).

### 4.3 Write tests (RED)

Expected bytes must come from NASM as an independent source; never use Tatum's
own output as the expectation.

```c
{
    const unsigned char w[] = {0x62, 0xF1, 0x6D, 0x48, 0xFC, 0xCB};
    asm_ok("cpu avx512bw\nvpaddb zmm1, zmm2, zmm3\n", w, sizeof w);
}
asm_fail("cpu avx512f\nvpaddb zmm1, zmm2, zmm3\n");  /* feature gating */
```

Positive cases must cover at least:

- Each new form once;
- xmm/ymm/zmm widths (EVEX on xmm/ymm needs a decorator to force selection);
- disp8 boundaries: `+N`, `+N-1`, `-N`, `-N-1`;
- mask `{k}` and zeroing `{z}`;
- broadcast `{1toN}` where applicable;
- register and memory sources.

Negative cases must cover at least:

- `cpu` without the required feature;
- width mismatch, wrong operand count/kind;
- decorator in the wrong position, `{z}` without a mask, k destination with
  `{z}`, memory destination with `{z}`;
- broadcast N not matching vector width, broadcast word without decorator.

Build and run the relevant tests and confirm RED:

```sh
"$CMAKE" --build --preset debug
"$CTEST" --test-dir build/debug -R lang_asm --output-on-failure
```

### 4.4 Add data rows

Hard rules:

- All forms of one mnemonic must be **contiguous**;
- **Non-EVEX forms first, EVEX after** (VEX wins without a decorator);
- Same signature with different kinds (VEX/EVEX) may coexist, still ordered as
  above;
- A new mnemonic may go in a new section at the end of the file, with the
  encoding facts and their source written down.

Example:

```text
vpaddb      vzx,vzx,vzx/mvzx EVEX.NDS.66.0F:FC/r.TFV avx512bw
vpsllw      vzx,vzx,imm8 EVEX.NDD.66.0F:71/6+ib avx512bw
extrq       xmm,imm8,imm8  SSE.66.0F:78/0+ib2  sse4a
paddb       mm,mm/m64       SSE.NP.0F:FC/r       mmx
movd        r32/m32,mm      SSE.NP.0F:7E/s       mmx
vextractf64x2 xmm/m128,zmm,imm8 EVEX.L2.W.66.0F3A:19/s+ib.T16 avx512dq
```

### 4.5 Regenerate and check

```sh
python tools/gen_insn_tables.py
python tests/check_insn_tables.py
```

**Never hand-edit** `src/lang_insn_tables.h`. If the check fails, change
`insns.dat` or the generator and regenerate; no bypasses.

### 4.6 GREEN and full regression

```sh
"$CTEST" --test-dir build/debug -R lang_asm --output-on-failure
"$CTEST" --test-dir build/debug --output-on-failure
"$CMAKE" --build --preset release
"$CTEST" --test-dir build/release --output-on-failure
```

Whenever a data row or test changes, run both Debug and Release; running only
the relevant test is not enough. Running the unit-test binary directly shows
the total check count:

```sh
./build/tests/unit/Debug/test_lang_asm.exe
```

### 4.7 Documents and numbers

- [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9.5 instruction coverage, §9.6 known
  gaps;
- [`docs/design-insn-tables.md`](design-insn-tables.md) §5: append this batch's
  implementation record;
- [`docs/development-status.md`](development-status.md): rewrite as a whole on a milestone transition (daily tasks only regenerate `.ai/STATUS.md`);
- [`tracking/development-log.md`](../tracking/development-log.md): append this batch's entry;
- When adding a CTest case: update `tests/test-cases.cmake`, regenerate
  [`docs/test-cases.md`](test-cases.md) and run
  `python tests/gen_test_docs.py --check`;
- Run numbers are maintained only in
  [`docs/development-status.md`](development-status.md) and must be measured by
  commands, never filled in from memory.

### 4.8 Commit [Agent]

Commit only with authorization under [`AGENTS.md`](../AGENTS.md) §9; the project
plan requires "one independent commit per batch". The commit message must name
the batch, the form/test numbers and the cross-check method (NASM and iced-x86
versions).

## 5. Encoding fact quick reference

### 5.1 Data-row fields

| Field | Notes |
| --- | --- |
| Mnemonic | Matching follows declaration order; the first fully matching form wins |
| Operand list | `void` or comma-separated type words, at most 4 |
| Encoding spec | `VEX.`/`EVEX.`/`SSE.`/`FIXED.`/`X87.`/`GPR.`/`BR.` |
| Required feature | A key from `tools/cpus.dat`, or `-` |

Common EVEX combinations:

- `EVEX.NDS.<pp>.<map>:<opc>/r.TFV`: three operands, operand 2 goes into vvvv;
- `EVEX.NDD.<pp>.<map>:<opc>/N+ib`: immediate shift/rotate, destination goes
  into vvvv;
- `EVEX.L0/L1/L2`: force LL when operand width cannot be uniquely determined;
  `EVEX.LIG`: scalar form where LL is ignored by hardware, encoded as 0 and not
  gated by `avx512vl`; `EVEX.BC<N>`: this form matches only `{1toN}` (only rows
  with the same N are reachable);
- `EVEX.NM`: this form accepts no decorators;
- `/s`: store form with destination in ModRM.rm and source in ModRM.reg;
- `.T4/.T8/.T16...`: fixed disp8 scale; `.TFV`: scale follows form width.

### 5.2 Tuple conversion (NASM → Tatum)

| NASM annotation | Meaning | Tatum spelling |
| --- | --- | --- |
| `fv` | full vector | `TFV` |
| `hv` | half vector | `T8`/`T16`/`T32` per L row |
| `t1s` | one scalar element | `T4` (dword) or `T8` (qword) |
| `t2` (extract/insert f64x2) | 128-bit tuple | `T16` |
| QV/HV/OV | fixed output width | Corresponding literal `Tn` per row |

Note: `T2` in Tatum means "scale 2", not "128-bit tuple"; never treat a NASM
tuple type name directly as a scale value.

### 5.3 Test matrix

| Dimension | Required cases |
| --- | --- |
| Happy path | At least one positive case per new form |
| Width | xmm/ymm/zmm; xmm/ymm EVEX needs a decorator |
| disp8 | `+N`, `+N-1`, `-N`, `-N-1` |
| Decorators | `{k}`, `{k}{z}`, `{1toN}`, rounding/SAE where applicable |
| Error paths | Feature gating, width/kind, operand count, decorator position, broadcast N |
| Regression | Existing VEX/legacy forms still hit in the original order |

## 6. Common traps (measured in B2)

1. **VEX first**: without a decorator on xmm/ymm, both NASM and Tatum prefer
   VEX; to test EVEX, add a decorator such as `{k}`.
2. **Feature ownership is counter-intuitive**: EVEX `vandps/pd`,
   `vandnps/pd`, `vorps/pd`, `vxorps/pd` belong to avx512dq, not avx512f.
3. **Element width decides the feature**: `vpunpckl/h dq/qdq` handles
   dword/qword and belongs to avx512f; only bw/wd belongs to avx512bw.
4. **Tuple-name confusion**: NASM `t2` for extract/insert f64x2 is 16 bytes and
   is written `.T16` in Tatum; `.T2` means scale 2.
5. **k-destination rules**: a k destination forbids `{z}`; a memory destination
   forbids `{z}`; the mask on a store form hangs off ModRM.rm as the
   destination.
6. **Broadcast validation**: `N × element bytes` must equal the form's vector
   width; with no vector operand the width cannot be inferred, so do not force
   a broadcast row.
7. **Half-width destination ambiguity**: when a fixed xmm destination cannot
   distinguish L0/L1 memory widths, do not fake it with multiple rows; extend
   the form model first.
8. **Form contiguity**: one mnemonic's forms must be contiguous with VEX first
   and EVEX after, or generation/matching breaks.
9. **Check features per form**: a mnemonic can mix VEX/EVEX and other forms;
   feature requirements are per form, not per mnemonic.
10. **VL gating**: a `vzx` EVEX row covers xmm/ymm/zmm, but xmm/ymm additionally
    need `avx512vl` in hardware — this cannot be expressed by a row-level
    `feat` and is checked centrally in `enc_insn_db`. Scalar forms
    (`EVEX.NDS.LIG...`) are the exception and belong only to `avx512f`; a new
    scalar EVEX row must use `LIG`, not `L0`, or it will be wrongly gated by VL.
11. **Broadcast count must enter matching**: narrowing conversions and
    `vfpclass` at the same destination width span two LLs, and the L0/L1 rows
    of `xmm,m64bcst` have identical signatures. Add `BC<N>` to every such row
    or the later row is unreachable (matching takes the first type match in row
    order). Verify the negative case too: `{1to4}` with an L2 destination must
    produce a clean error, never wrong bytes.
12. **Do not miss broadcast rows**: dword/qword pack/unpack families such as
    `vpackssdw`/`vpackusdw` and `vpunpckl/h dq/qdq` also have broadcast forms;
    writing only TFV rows leaves an unreachability gap.
13. **Four counter-intuitive points about VSIB (gather/scatter)**:
    - The EVEX version has only **two** operands, with the mask on the
      destination (gather) or memory destination (scatter), and no AVX2-style
      third vector operand.
    - Index bit4 goes through `EVEX.V'` (P2 bit3), not P1 bit2 — P1 bit2 is a
      fixed bit always set to 1.
    - The N of disp8×N is the **data element** byte count (`vgatherdpd` is 8
      even though its index is dword), independent of the index element width.
    - The index register may be number 4 (`[rax+xmm4]`); "rsp/r12 cannot be an
      index" constrains GPRs only. Use type words `vsibx`/`vsiby`/`vsibz`
      (index width xmm/ymm/zmm); register width combinations must be registered
      one by one from the SDM tables, never inferred from the mnemonic name
      (`dpd/dq` indices match the destination width, `qps/qd` indices are one
      step wider).
14. **Rounding permissions are two classes, ER and SAE, and are not
    interchangeable**: `ER` accepts `{rn,rd,ru,rz}-sae`, `SAE` only bare
    `{sae}`. `vaddps/vdivps/vsqrtps/vscalefps/vcvtps2dq` are ER,
    `vmaxps/vminps/vgetexpps/vcvttps2dq/vcvtps2pd` are SAE, and
    `vrangess/sd`/`vrcp14`/`vfpclass` accept neither. Do not mark by family
    similarity; measure every family with NASM (a probe script such as
    `probe_er.py`) before setting the flag. Put the flag in the encoding flags
    (`EVEX.NDS.NP.ER.0F:58/r.TFV`); after the tuple (`.TFV.ER`) it is rejected
    as unknown.
15. **Packed-form rounding is 512-bit only**: the LL bits are occupied by the
    rounding mode, leaving no room for 128/256 (NASM reports "unsupported mode
    decorator"), and the source must be a register because EVEX.b is already
    used by rounding and cannot also broadcast. Both are checked at encoding
    time; the data row only needs `ER`/`SAE`, do not split rows for narrower
    widths.
16. **A misplaced decorator is not "silently ignored"**: rounding is allowed
    only on the destination operand and broadcast only on a memory operand in
    ModRM.rm. Historically a misplaced decorator was silently dropped (emitting
    bytes without it); now it reports an error. New tests must cover this or
    regressions go unnoticed.
17. **Never copy a VEX row into an EVEX row**: three measured differences:
    - The EVEX form of `vmovq xmm, xmm` is **W1** (`62 e1 fe 08 7e c2`), while
      the VEX form ignores W and NASM emits W0 (`c5 fa 7e ca`). Same mnemonic
      and operand shape, different W bit — do not copy from the VEX row.
    - The EVEX forms of `vmovaps/ups/apd/upd` have **no broadcast**
      ("broadcast not permitted on this operand"), so do not add `m32bcst`
      rows.
    - The EVEX forms of `vmovd`/`vmovq`/`vmovnt*` accept **no decorators** and
      must be marked `NM`; otherwise masked spellings rejected by NASM are
      accepted.
18. **Ask one by one which VEX-only mnemonics need EVEX**: `temp/gs/vex_only.py`
    feeds a 512-bit operand template to NASM and checks whether the first byte
    is `0x62`. There are three outcomes — EVEX exists (add it), does not exist
    (keep as is, e.g. `vaddsubps`, `vhaddps`, `vpsign*`), or the mnemonic changes
    (`vmovdqa`→`vmovdqa32`, `vpand`→`vpandd/q`, `vmaskmov`→masked moves). The
    latter two must not be added under the original name.
19. **"Same family consistency" is the most tempting wrong inference**: the
    EVEX form of `vpsadbw` has **no mask** (the SDM instruction line reads
    `VPSADBW zmm1, zmm2, zmm3/m512`, without `{k1}{z}`), while the related
    `vpmullw`/`vpmaddwd` do. Inferring by family and omitting `NM` emits bytes
    with `EVEX.aaa≠0` that hardware rejects — and NASM refuses, so only
    cross-checking catches it. **There is only one criterion: whether the SDM
    instruction line has `{k1}{z}` after the destination operand.**
20. **A form without broadcast requires a full-width memory operand**: BW-class
    forms (`vpabsb/w`, `vpmaddwd`, `vpmullw/hw/huw`, `vpsadbw`) register only
    `m512`/`m512bcst` EVEX rows; `dword [rax+64]` reports
    `operand size mismatch`. Such mnemonics cannot rely on "saving bytes" to
    leave room for a width prefix.
21. **"broadcast not permitted" may mean the wrong operand count**: probing
    `vshufps zmm1, zmm2, dword [rax]{1to16}` (missing the final imm8) yields
    that error; with imm8 added the same broadcast is legal. Broadcast presence
    must be probed with the **real operand count**, or the whole family is
    misjudged as having no broadcast.
22. **Whole-vector byte shifts have no mask**: the EVEX forms of
    `vpslldq`/`vpsrldq` are `NDD.NM` (no `{k1}{z}` in the SDM instruction line).
    Omitting `NDD` is subtler — the destination loses vvvv and bytes become
    `62 f1 7d ..` where NASM has `62 f1 75 ..`.
23. **A broadcast row in NDD shape has three operands**: `vzx,m32bcst,imm8`.
    Writing `vzx,vzx,m32bcst,imm8` does not error; it is silently skipped for
    operand-count mismatch and appears as "NASM accepts, we reject". The NDS
    shapes (`vshufps`/`vpternlogd`/`valignd`) are the four-operand
    `vzx,vzx,m32bcst,imm8`.
24. **A wrong tuple shifts all disp8 compression by one step**: `dword`
    broadcast uses `T4` (`[rax+64]{1to16}` → `10`), `qword` broadcast uses `T8`
    plus W (`[rax+64]{1to8}` → `08`). With the wrong tuple the byte count
    differs while the instruction "looks right"; only byte-by-byte
    cross-checking exposes it.
25. **When the source is narrower than the destination, the tuple follows the
    source element width**: `vpmovsxbw`/`vpmovsxwd`/`vpmovsxdq` use `T8/T16/T32`,
    while `vpmovsxbd`/`vpmovsxwq` use `T4/T8/T16` and `vpmovsxbq` uses
    `T2/T4/T8`. The same `[rax+64]` therefore lands at three different disp8
    values `02`/`04`/`08`. Using the destination width gets all of them wrong,
    and superficial similarity such as "bw and wd destinations are both 512
    bits" suggests a false equal scale.
26. **Half-width source forms are not inferred**: `vpmovsxbw zmm1, ymm2` is
    legal but `vpmovsxbw zmm1, zmm2` is rejected because the form table matches
    literal register widths. All three source widths must be written row by row
    (bw/wd/dq families use xmm/xmm/ymm, bd/bq/wq families use xmm/xmm/xmm);
    do not expect a "half of destination" rule to compute it for the generator.
27. **ISA ownership must also be checked per instruction in the SDM**: of the
    twelve `vpmovsx`/`vpmovzx` mnemonics only `VPMOVSXBW`/`VPMOVZXBW` need
    `avx512bw`; the seemingly "wider" `VPMOVSXWD`/`VPMOVSXDQ` need only
    `avx512f`. The usable criterion is **destination element granularity**:
    producing word elements requires BW's word-element support. Family
    inference fails in both directions here (marking F as BW and leaving BW as
    F).
28. **"No mask" does not mean "no decorators at all"**: `vcomiss`/`vucomiss`/
    `vcomisd`/`vucomisd` write EFLAGS and therefore have no mask, but AVX-512
    added `{sae}`. The old `NM` flag merged mask and rounding into one switch
    and could not express this combination, so `NM` is split into "mask and
    broadcast forbidden only" with rounding left to `ER`/`SAE`. The criterion
    remains the SDM instruction line: no `{k1}{z}` after the destination means
    `NM`, `{sae}` means `SAE`, and both may coexist.
29. **Gating assertions can name a feature directly**: the `cpu` directive goes
    through `cpu_isa_lookup`, accepts names such as `avx512f`/`avx512bw`, and
    masks are cumulative (`avx512bw` includes `avx512f`). So the "F without BW"
    probe is `cpu avx512f`, and `cpu avx512bw` verifies the cumulative relation.
    This is more precise than trying specific CPU models — the model table has
    no processor with F but no BW.
30. **Rounding permission cannot be inferred by family either; ask whether this
    step may lose precision**: of the eight `vcvt*` mnemonics,
    `vcvtss2sd` (precision preserved) and `vcvttss2si`/`vcvttsd2si` (pure
    truncation) accept only bare `{sae}`; `vcvtsd2ss`, `vcvtss2si`,
    `vcvtsd2si`, `vcvtsi2ss`, `vcvtsi2sd` accept only `{rn,rd,ru,rz}-sae`.
    Within one prefix family SAE and ER each take half, and errors are
    bidirectional (writing SAE as ER or ER as SAE silently emits different
    bytes). Criterion: result precision may drop or needs a rounding-direction
    choice → ER; only suppressing exceptions with a unique rounding mode → SAE.
31. **Cross-check cases must write all operands and memory sizes**: NASM
    accepts the NDS two-operand shorthand (`vcvtss2sd xmm1, xmm2`, destination
    doubling as the vvvv source) and lets `[rax]` pick the smaller width when
    both m32/m64 forms exist; Tatum requires both to be explicit (all three
    operands and a `dword`/`qword` marker). Such differences appear as "NASM
    passes, Tatum rejects" and are easily mistaken for implementation bugs —
    first check for a shorthand or omitted size modifier.

32. **A standalone decorator group is not limited to the last segment**: with
    immediates, NASM writes `{sae}` **before** imm8 (`vcmpps k1, zmm2, zmm3,
    {sae}, 0`). If the parser only treats the "last segment" as a standalone
    decorator group, it reports `too many operands` for the fifth operand —
    again "NASM passes, Tatum rejects". Find the first segment starting with
    `{` in order, remove it and shift the remaining operands forward, while
    guarding against two standalone groups at once. Tests should cover all
    three positions (before imm8, trailing standalone, attached to destination)
    with identical bytes.
33. **VEX and EVEX forms of one mnemonic may be distinguished by destination
    register class**: for `vcmpps` the VEX destination is xmm/ymm and the EVEX
    destination is the mask register `k`, so both forms coexist unambiguously
    and need no matching constraint like `BC<N>`. Only when both destinations
    have the same type (as with narrowing-conversion broadcast rows) must
    `BC<N>` specify the broadcast count.
34. **For predicate/mask instructions first confirm "where the result goes"**:
    the EVEX results of `vcmpps/pd` and `vcmpss/sd` go into a mask register, and
    `{k2}` is a **merging mask**, so `{z}` must be rejected; the predicate is
    still `imm8`, not an opcode extension. Guessing from the "new shape" that
    the predicate became an opcode extension writes the wrong encoding table —
    that change belongs to `VPCMP*`. In the SDM `{sae}` competes with broadcast
    for the same EVEX.b, so forms with `{sae}` always require a register source
    and broadcast rows need no separate criterion.

35. **Feature gating for mixed VEX/EVEX mnemonics must be per form**: the VEX
    rows of FMA need `fma` and the EVEX rows only `avx512f`, whose capability
    closure parent is `avx2` and **does not include `fma`**. Both places have
    been wrong before: `dispatch_insn` used the first form's `feat` as a
    mnemonic-level pre-check (blocking all other forms of the mnemonic), and
    `enc_insn_db` used `if (!cpu_has(...)) return false;` in its form loop
    (ending the match chain at the first VEX row). The correct behavior is to
    record the gap, keep trying, and only report the earliest gap after all
    forms fail. **Verification technique**: test each family under `fma`,
    `avx512f` and `avx512vl` separately; testing only `skylake-avx512` (a
    superset containing all three) completely hides this class of defect.
36. **Expected feature-gating results depend on "which form passes", not "which
    form is widest"**: under `cpu avx512f`, rejecting
    `vfmadd132ps xmm1, xmm2, xmm3` is **correct** — the VEX form needs `fma`
    (not in the closure) and the EVEX form needs `avx512vl`, so neither path
    works. The same mnemonic may select different forms under `cpu fma` and
    `cpu avx512f` (VEX `c4 ..` versus EVEX `62 ..`), so the expected bytes for
    one assembly string are **not unique** in unit tests; take bytes per cpu and
    never use one fixed array.
37. **Use `$group` for isomorphic families, but arithmetic substitution is
    single-step**: FMA's 156 forms compress into 62 rows (12 `$group`
    declarations plus 30 template rows). `{p}` supports single-step
    substitutions such as `{p+8}`/`{p//8}`, enough for the opcode offsets of
    the 132/213/231 orders and the ps/pd `W` difference; but **ss/sd are
    ps/pd opcode +1** and `addsub`/`subadd` have no scalar form, so each needs
    its own group. The generator's first pass reused the ps opcode for the
    scalar group and cross-checking found 30 DIFF entries — **do not infer
    "same shape, same opcode"; verify each with NASM**.
38. **For store-form (`/s`) rounding/SAE, decorator placement and value bits are
    different** (measured in D2, defect fixed, recorded as BUG-010): the
    destination of `vcvtps2ph` is in ModRM.rm and the converted source in
    ModRM.reg, while NASM accepts `{sae}` only as a standalone group before
    imm8; the parser removes it and places it at the destination (ops[0]). If
    encoding looks only at `ops[reg_idx]`, it **silently drops EVEX.b**
    (`62 f3 7d 48` where `62 f3 7d 18` is required). Placement validation and
    value extraction now both follow the "rounded data operand" (reg bit
    first, otherwise destination bit), and the register-source criterion uses
    the real data operand too. **When adding such instructions, run both the
    register-destination and memory-destination spellings of "store + rounding"**;
    testing only the register destination misses half the cases.
39. **This implementation has no `oword`/`yword`/`zword` size prefixes**: write
    128/256-bit memory operands as `[rax]` with width decided by the matched
    form; `oword [rax]` is treated as "expression followed by `[`" and reports
    `unexpected token '[' after expression`. Note for tests and cross-check
    scripts: NASM may use `oword`/`yword`, but the **same text must be fed to
    both sides**, so only `[rax]` works. Consequently a "memory width mismatch"
    negative case cannot be built with a prefix — construct it with a 64-bit
    prefix (`qword`) or source/destination register widths.
40. **F16C `hvm` tuples follow the narrower side, not the vector width**:
    `vcvtph2ps` uses the **source** width (T8/T16/T32) and `vcvtps2ph` uses the
    **destination** width (also T8/T16/T32). Thus `[rax+8]` and `[rax+16]` fall
    into the same disp8 (`01`) at different widths. The criterion is "element
    count of the narrower side × element byte count", independent of mnemonic
    direction, and can only be verified by back-solving NASM disp8 values.
41. **One feature key may require two branches at once** (a mechanism added in
    D3). Two data-side spellings: a comma in `cpus.dat`'s `parent` column
    (`vaes` = `avx,aes`, generator computes the DAG closure), and `a+b` in
    `insns.dat`'s `feat` column (`vaes+avx512f`, generator emits a bitwise OR
    and `cpu_has`'s `(mask & feat) == feat` gives AND semantics). **Do not invent
    a new key for combinations**: `vaes512` and similar would create a phantom
    user-visible cpu name.
42. **Not every new mnemonic has all widths**: VAES `vaesimc`/
    `vaeskeygenassist` have only VEX.128 (vvvv reserved, no 256/EVEX); check
    variant names in iced-x86's `Code` table (`VEX_VAESIMC_XMM_*`) before adding
    rows instead of inferring "all family members have three widths".
43. **An EVEX prefix does not mean decorators are allowed**: VAES EVEX forms
    occupy a four-byte prefix but support no `{k}{z}`/broadcast/SAE at all (no
    `{k1}{z}` in the SDM operand table, rejected by both NASM and iced), so
    data rows must be marked `NM`; omitting it lets `{k1}` be silently accepted
    and produces an illegal encoding. The criterion is **whether the SDM operand
    table has `{k1}{z}`**, not "whether there is an EVEX prefix". Likewise the
    Intel model-table gating must not be copied from NASM data (NASM marks
    VEX.128 VAES as needing only AVX).

44. **A new role must define both "who enters vvvv" and "which bit rm takes"**:
    BMI2 `bzhi`/`sarx`/`shlx`/`shrx` are `dest, rm_src, vvvv_src`, with vvvv from
    operand 3 and rm from operand 2. Changing only vvvv to `ops[2]` while rm
    still takes "the last non-immediate" emits `bzhi eax, ebx, ecx` as
    `c4 e2 78 f5 c1` (vvvv reserved, rm=ecx) — no error, completely wrong
    semantics. The `NDS3` role was added for this, with "exactly three operands,
    no `/s` or `+ib`" written into generator validation. Two more notes: the
    `*` marker in NASM data is the bit that "enters vvvv" (`MULX` is marked
    `vex.ndd` but its `*` is on operand 2, so the Tatum counterpart is `NDS`;
    writing `NDD` pushes dest1 into vvvv), and the new role must enter the
    `FLAGS` allowlist or the generator reports `unknown encoding flag`.

45. **The count of trailing immediates is declared by `+ib`/`+ib2`; `ib` is a
    count, not a boolean**: SSE4a `extrq`/`insertq` have two consecutive imm8
    bytes after ModRM, so `InsnForm.ib` changed from boolean to count (0/1/2),
    emission goes through the `emit_trailing_imm8` loop in operand order, and
    the index of "last non-imm8 operand" is always `nops-1-ib`. Two easy misses:
    ① the generator's **output template** originally wrote
    `1 if f.ib else 0`, which compresses 2 to 1 — data looks right but only one
    immediate is emitted and the error says "assembly failed"; ②
    `insn_imm_selectable` must check `strict` width for every trailing imm8;
    checking only the last one lets `strict dword 5, 6` pass. Order has semantics
    too: the two bytes must be emitted in written order — reversing them is
    silent but wrong.
46. **One mnemonic's forms must be contiguous; new-batch rows for the same
    mnemonic must be inserted, not appended**: MMX and xmm share 55 mnemonics
    (`movd`/`movq`/`paddb`/…). Appending a whole new batch at the end of
    `insns.dat` makes the generator report
    `forms of 'movd' must be consecutive`. Insert each MMX row after the
    **last existing row of that mnemonic** (a script inserts once per
    "mnemonic → last row index"), leaving only batch-unique mnemonics in the
    final section. Do not move existing xmm rows for convenience — changing form
    order affects matching priority and diagnostic text.
47. **A width-0 encoding field is not only mask registers**: `mm0`–`mm7` and
    `k0`–`k7` are both "width 0 / codes 0..7", while previously `width == 0`
    identified k in three places (the `kreg_rm` checks for VEX/EVEX,
    `OPK_KREG` matching, and the EVEX destination `{z}` check). When adding the
    mm class, add an `mmx` flag to `RegDef` and `!mmx` in all three places, or
    `kmovb k1, mm0` silently encodes as `kmovb k1, k0` — another "looks right,
    semantics wrong" byte. Likewise, ask of any new width-0 register class "who
    might mistake it for a mask register?"
48. **Bit width is an encoding-time state, not a data-row attribute**: `bits 16`
    makes "default operand 16-bit, no `0x66` for 16-bit operands" true, so every
    `FIXED` row with a prefix baked into the byte string flips — `cbw`'s
    `66 98` must become `98` in 16-bit mode. For "is this form a 16-bit operand?"
    use `FIXED.o16.*` / `FIXED.o32.*` declarations rather than hard-coding 64-bit
    bytes. Likewise forms whose immediate length changes with bit width
    (`push imm` is `68 iw` at 16 and `68 id` at 64) must split into
    `GPR.B16.*` and `GPR.B64.*` rows — one row for both modes is wrong in one.
    Conversely, "valid everywhere except 64-bit mode" uses `FIXED.n64.*`: the
    seven segment-register `push es`/`pop es`/`push cs` forms are available since
    8086 and removed entirely in 64-bit mode; `m64` cannot express that
    direction (it means "64-bit only") and `B16` would reject legal spellings
    after `bits 32` (ADR-0014).
49. **16-bit addressing with `mod=00,rm=110` is not `[bp]`**: it is a disp16
    absolute address, so `[bp]` must encode as `mod=01` plus `disp8=0`
    (`8B 46 00`). **Only** the single-register `[bp]` has this exception:
    `[bp+si]`/`[bp+di]` with `mod=00` are perfectly legal (`8B 02`/`8B 03`).
    Treating "any bp participation needs a displacement" as a rule adds two
    extra bytes, which NASM cross-checking finds immediately.
50. **A segment register has width 2 but is not a GPR**: beyond sharing width
    and code domain with `ax`, `es`/`cs`/`ss`/`ds` must be distinguished by
    `RegDef.sreg`, with three connected changes: `reg_is_gpr` excludes them
    (otherwise `mov es, ax` is treated as GPR-to-GPR), the `sreg` type word sets
    the shared width `*gw` to 2 (otherwise a form such as `mov ax, es`, where
    neither side provides width, reports `operand size required`), and
    `slice_index_reg`/`slice_has_reg` recognize them (otherwise `[es]` is
    treated as a symbol and reports `undefined symbol 'es'` instead of "illegal
    address register").

## 7. Manual development checklist [Human]

Before adding:

- [ ] Baseline clean and Debug fully green
- [ ] Encoding, W, pp, map, tuple and feature key confirmed via NASM source +
      local NASM + iced
- [ ] Existing forms of the same mnemonic and their order confirmed
- [ ] Change level (①/②/③) determined

While adding:

- [ ] Tests written first and RED confirmed
- [ ] Expected bytes come from NASM, not Tatum
- [ ] Three widths + disp8 boundaries + decorators covered
- [ ] Negative cases cover feature gating, width/kind, operand count, decorator
      position and broadcast N
- [ ] Data rows inserted before other forms of the same mnemonic (no appending)
- [ ] Regenerated and `check_insn_tables.py` passes

After completion:

- [ ] `test_lang_asm` GREEN
- [ ] Full Debug/Release ctest green
- [ ] No new compiler warnings
- [ ] Documents/status/log synchronized
- [ ] Numbers measured
- [ ] `git diff` contains no unrelated changes

## 8. AI collaboration [Agent]

When the user says "add XXX instruction", collaborate in this order:

1. Give the encoding fact table and its evidence (NASM source, local NASM,
   iced decoding);
2. Determine the change level and propose data rows;
3. Generate tests (RED) first; add data rows only after the user confirms;
4. Run GREEN, full regression and document checks;
5. Output a committable diff summary and test report.

When the user develops manually, AI may limit itself to fact checking, test
generation and diff review, without changing code on the user's behalf; after
the user provides a diff or failure log, check it item by item against this
guide.

## 9. References

- [`AGENTS.md`](../AGENTS.md) §2–§3 (pre-task requirements and hard
  constraints), §9 (commit)
- [`docs/design-insn-tables.md`](design-insn-tables.md) §2 (three-layer
  boundary), §5 (batch records)
- [`docs/testing.md`](testing.md) §7 (new test requirements)
- [`docs/syntax-v0.1.md`](syntax-v0.1.md) §9.5/§9.6 (instruction coverage and
  known gaps)
