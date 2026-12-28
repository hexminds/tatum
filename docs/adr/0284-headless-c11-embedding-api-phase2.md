---
title: "Headless C11 embedding API Phase 2: encoding anatomy, CPU profile gating/CPUID, segmented real mode (L2)"
adr_id: ADR-0284
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-29
source_of_truth: false
---

# ADR-0284 Headless C11 Embedding API Phase 2: Encoding Anatomy, CPU Profile Gating/CPUID, Segmented Real Mode (L2)

- **Status**: Accepted (2026-12-29; owner approved via "接受并确认（先提交草稿）")
- **Date**: 2026-12-29
- **Scope**: Public additions to `include/tatum/tatum_embed.h` (encoding-anatomy span API, CPU config
  `cpu_profile`/`segmented`/`a20_enabled`, A20 accessors, `TATUM_EMBED_EXEC_UD`); disassembler
  internal byte-span recording (`src/lang_disasm*`); execution engine CPU-profile gating,
  `CPUID`, real-mode `seg << 4` translation and A20 (`src/exec.{h,c}`); generated `CpuDef.vendor`
  from `tools/cpus.dat`; unit tests and document sync.
- **Related**: `ADR-0281` (Phase 1; this ADR covers its deferred Phase 2 only), `ADR-0053`,
  `ADR-0058`, `ADR-0112`, `ADR-0269`, `TC-475`, `TC-477`, INV-01, INV-02, INV-05, INV-06, INV-07,
  INV-08.

## 1. Context and problem

`ADR-0281` D1 defines the headless C11 embedding API in three phases. Phase 1 (`TC-475`, `tatum_embed`
target) landed in-memory assembly, one-instruction disassembly, and a flat-memory `ExecCpu` wrapper.
`tatum-playground`'s M2 (interactive CPU debugger) needs the three Phase 2 capabilities that Phase 1
deliberately deferred:

1. **Encoding anatomy**: the disassembler renders text and byte length, but callers cannot highlight
   which bytes are the legacy prefixes, REX/REX2/VEX/EVEX/XOP prefix, opcode map, ModRM, SIB,
   displacement, or immediate. The internal `Ctx` already walks these fields in a fixed order
   (`src/lang_disasm_decode.c`, `src/lang_disasm_render.c`) but records no byte offsets.
2. **CPU profile gating and realistic `CPUID`**: `ExecCpu` currently executes its integer whitelist
   unconditionally (16/32/64-bit modes) and has no `CPUID` instruction. The playground's dual-stage
   ISA gating (same 115 `CpuFeat` keys as assembly time) requires an execution-time profile gate
   raising `#UD` on unsupported opcodes and a deterministic `CPUID` whose vendor and feature bits
   come from the selected profile.
3. **Segmented real mode and A20**: Phase 1 keeps the flat model (segments stored, not used). Real-mode
   programs that set `DS`/`ES`/`SS`/`CS` differently (e.g., `ES = 0xB800` VGA text memory, `[bp+…]`
   stack locals via `SS`) and addresses above 1 MiB need `seg << 4` translation plus a controllable
   A20 gate. Phase 1's default `mem_size = 0x110000` already covers the 21-bit real-mode range
   (`0x10FFEF`).

Current tree facts that constrain the design (2026-12-29, after `TC-466` / `6609317d`):

- `lang_disasm_one` (`src/lang_disasm.c:100`) decodes through trial `Ctx` copies (`scan_prefixes`,
  `parse_vex/xop/evex/rex2`, `decode_modrm`, immediate reads via `rd_le`/`rd8`); only the winning
  `trial.i` (length) and text survive. `Ctx` (`src/lang_disasm_internal.h:80`) has prefix flags,
  `map`/`opc`, ModRM fields, and displacement, but no byte offsets.
- `exec.c` decodes its whitelist independently of the disassembler (`docs/design-execution-engine.md`
  §5); `exec_step_core` (`src/exec.c:492`) handles 16/32/64-bit integer forms, has no `0F A2` arm,
  rejects all prefixes in 16-bit mode, and `mem_get`/`mem_put`/`fetch_le`/`decode_modrm` use flat
  offsets with bounds checked against `mem_size` (`EXEC_ERR_MEM_RANGE`).
- `CpuDef` (`src/lang_cpu_tables.h:189`) carries `name`, `feat`, `max_bits`; the generator already
  parses `vendor` from `tools/cpus.dat` (`tools/gen_cpu_tables.py:124`) but does not emit it.
  `cpu_lookup`/`cpu_isa_lookup` return canonical definitions; `tatum_embed` already validates
  `cpu_profile` through them (`src/tatum_embed.c:166-172`).
- `tools/insns.dat:2603` declares `cpuid void FIXED.0FA2 i486` — the assembly-time gate for `CPUID`
  is `i486`.
- `ExecResult` ends at `EXEC_ERR_MEM_RANGE = 5`; `TatumEmbedCpuConfig` ends at `initial_sp_set` and
  uses `struct_size` forward compatibility (`ADR-0269`).

This ADR decides the public anatomy surface, the CPU-profile/CPUID semantics, the segmented real-mode
translation model and A20 control, and their compatibility rules.

This ADR was drafted as `Proposed` (`version: 0.1`) with `TC-477` (`Draft`) on 2026-12-29 with no
implementation code, then promoted `Proposed` -> `Accepted` (`version: 0.2`) and `TC-477` confirmed
(`Draft` -> `Confirmed`) by owner instruction on 2026-12-29, before any implementation code.

## 2. Decision

All parts are L2: new public header symbols and struct fields, widened execution result enum,
execution-time gating semantics, and a generated `CpuDef` field. The work is split into three
independently testable slices under one ADR and one card.

### D1 — Three slices; Phase 3 and IVT `#UD` delivery stay out of scope

- **Slice A — encoding anatomy**: byte-span decomposition of one decoded instruction from the
  disassembler's existing decode path.
- **Slice B — CPU profile gating and `CPUID`**: execution-time profile gate (`EXEC_ERR_UD`) and a
  deterministic `CPUID` (leaves 0, 1, 7, `0x80000000`, `0x80000001`).
- **Slice C — segmented real mode and A20**: opt-in 16-bit `seg << 4` translation with default
  segment selection, segment-override prefixes, and an A20 gate.

Not in this ADR: state snapshot/restore, port I/O (`on_port_in`/`on_port_out`), `INT n`/`SYSCALL`
traps, `exec_inject_irq`, cycle/instruction counters (Phase 3, separate L2 ADR); `#UD` delivery
through the real-mode IVT (returns `EXEC_ERR_UD` with state unchanged; exception delivery depends
on Phase 3's trap/IRQ model); protected-mode descriptors, selectors, paging, and 32/64-bit segment
bases (FS/GS); port `0x92` A20 control.

### D2 — Encoding anatomy API (Slice A)

Public additions to `<tatum/tatum_embed.h>`:

```c
#define TATUM_EMBED_ANAT_MAX_FIELDS 8
#define TATUM_EMBED_ANAT_LEGACY_PREFIX 1
#define TATUM_EMBED_ANAT_REX 2
#define TATUM_EMBED_ANAT_REX2 3
#define TATUM_EMBED_ANAT_VEX 4
#define TATUM_EMBED_ANAT_EVEX 5
#define TATUM_EMBED_ANAT_XOP 6
#define TATUM_EMBED_ANAT_OPCODE 7
#define TATUM_EMBED_ANAT_MODRM 8
#define TATUM_EMBED_ANAT_SIB 9
#define TATUM_EMBED_ANAT_DISP 10
#define TATUM_EMBED_ANAT_IMM 11

typedef struct {
    int kind;   /* TATUM_EMBED_ANAT_* */
    int offset; /* byte offset from the instruction start */
    int len;    /* byte count (> 0) */
} TatumEmbedAnatField;

typedef struct {
    char text[192];
    int len;
    int known;
    int reason; /* TATUM_EMBED_DISASM_* */
    int rip_rel;
    int n_fields;
    TatumEmbedAnatField fields[TATUM_EMBED_ANAT_MAX_FIELDS];
} TatumEmbedAnatomy;

int tatum_embed_disasm_anatomy(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                               TatumEmbedAnatomy *out);
```

Rules:

1. `tatum_embed_disasm_anatomy` has the same argument/return contract as `tatum_embed_disasm_one`
   (returns consumed bytes `> 0`; returns `0` and leaves `*out` zeroed when `buf`/`out` is NULL,
   `avail == 0`, or `bits` is not 16/32/64). `text`/`len`/`known`/`reason`/`rip_rel` are identical
   to `tatum_embed_disasm_one` for the same input.
2. When `known == 1` and `reason == TATUM_EMBED_DISASM_OK`, `fields[0..n_fields)` are in ascending
   byte order, non-overlapping, each `len > 0`, and partition `[0, len)` exactly (every consumed
   byte belongs to exactly one field). Each kind appears at most once. When `known == 0`
   (`UNKNOWN`/`TRUNCATED`/`PREFIX_ONLY`/`UNENCODABLE`), `n_fields == 0`.
3. Field semantics:
   - `LEGACY_PREFIX` aggregates all contiguous legacy prefix bytes before REX/vector prefix
     (`26/2E/36/3E/64/65/66/67/F0/F2/F3`).
   - Exactly one of `REX`, `REX2`, `VEX`, `EVEX`, `XOP` may appear, covering the whole
     prefix encoding up to (not including) the opcode byte (`D5`+payload for REX2; `C4`/`C5` lead
     and payload for VEX; `62` and three payload bytes for EVEX; `8F` and two payload bytes for XOP).
   - `OPCODE` covers map escape bytes plus the opcode byte (`0F`, `0F 38`, `0F 3A` included; a
     REX2 `M0=1` opcode has no `0F` escape byte).
   - `MODRM`, `SIB`, `DISP` are separate spans; `DISP` covers disp8/disp16/disp32 bytes including
     SIB base=5/disp32 and 16-bit direct `[disp16]`.
   - `IMM` covers all trailing immediate bytes (including `ENTER`'s imm16+imm8, x87/3DNow! suffix
     bytes, and `/is4` imm8) as a single span.
4. Internal implementation: `Ctx` gains a fixed inline anatomy record (`AnatSpan anat[8];
   int n_anat`, zero heap allocation) written only when an anatomy request is active
   (`c->anat != NULL`), so `lang_disasm_one` without anatomy keeps its fast path and output
   byte-identical. Recording points: `scan_prefixes` (legacy prefix region end and REX byte),
   `parse_vex`/`parse_xop`/`parse_evex`/`parse_rex2` (prefix span end), opcode escape reads in
   `lang_disasm_one` (opcode span start/end), `decode_modrm` (ModRM, SIB, displacement boundaries),
   and the winning trial's trailing bytes (`[end of last recorded field, trial.i)` → `IMM`).
   A new internal entry `lang_disasm_one_anatomy(...)` in `src/lang_disasm.h` carries the anatomy
   out; `lang_disasm_one` delegates with `NULL`. No second decoder and no text/render changes.
5. `TATUM_EMBED_ANAT_*` values are locked to internal `LANG_DISASM_ANAT_*` values with
   compile-time equality assertions in `src/tatum_embed.c` (same pattern as `TATUM_EMBED_DISASM_*`).

### D3 — CPU profile on the execution handle and `EXEC_ERR_UD` (Slice B)

Public additions to `<tatum/tatum_embed.h>`:

- `TATUM_EMBED_EXEC_UD 6` (locked to `EXEC_ERR_UD = 6`, appended after `EXEC_ERR_MEM_RANGE = 5`).
- `TatumEmbedCpuConfig` appends three fields after `initial_sp_set` (existing `struct_size`
  compatibility rules apply; older callers' trailing bytes read as zero):
  - `const char *cpu_profile;` — `NULL` or `"all"` = unrestricted; otherwise a CPU/ISA name
    resolved by `cpu_lookup` then `cpu_isa_lookup` (same rule as `TatumEmbedAsmOptions`).
  - `int segmented;` — `0` = flat (default); `1` = 16-bit real-mode translation (D5).
  - `int a20_enabled;` — meaningful when `segmented != 0`; `tatum_embed_cpu_config_init` sets `1`.

Rules:

1. `tatum_embed_cpu_create` returns `NULL` when `cpu_profile` is neither NULL/`"all"` nor found by
   `cpu_lookup`/`cpu_isa_lookup`, when the resolved profile's `max_bits < bits` (e.g., an 8086
   profile with `bits = 32`), when `segmented` is not 0/1, or when `segmented != 0` with
   `bits != 16`. No diagnostic is emitted (C-argument contract, same as Phase 1).
2. `ExecCpu` gains `const CpuDef *profile; bool segmented; bool a20_enabled;`. `exec_init_mem`
   leaves them zero/false; `tatum_embed_cpu_create` sets them after init, and
   `tatum_embed_cpu_reset` re-applies them after re-initialization (config is preserved like the
   write callback). Legacy `exec_init` (`tatum-dbg`) and Phase 1 callers keep `profile = NULL`,
   `segmented = false`, so their behavior is byte-identical.
3. **Gating rule**: every executed whitelist instruction has a required feature set = mode
   baseline (`i8086` for 16-bit, `i386` for 32-bit, `x86-64` for 64-bit) plus instruction-specific
   keys. In the current whitelist the only non-baseline instruction is `CPUID` → `i486` (matching
   `tools/insns.dat:2603`; 8086/286/386 profiles raise `#UD`). If `profile != NULL` and
   `!cpu_feat_contains(profile->feat, required)`, `exec_step` returns `EXEC_ERR_UD` before any
   state change (IP, registers, flags, memory unchanged; zero write callbacks; existing rollback
   path).
4. `exec_result_message(EXEC_ERR_UD)` returns `"undefined instruction for configured CPU profile"`.
5. `CpuDef` (`src/lang_cpu_tables.h`, generated) gains `unsigned char vendor;` with
   `0 = generic`, `1 = intel`, `2 = amd`, emitted by `tools/gen_cpu_tables.py` from the existing
   `vendor` column of `tools/cpus.dat`; ISA-level entries use `0`. `src/lang_cpu_tables.h`/`.c`
   are regenerated by the generator only (INV-02).

### D4 — Deterministic `CPUID` (Slice B)

- `0F A2` (`cpuid`) is added to the execution whitelist: consumes 2 bytes, writes the 32-bit
  `EAX`/`EBX`/`ECX`/`EDX` from input `EAX`/`ECX`, leaves flags unchanged. In 16-bit real mode
  `CPUID` still writes the full 32-bit registers (SDM Vol.2 `CPUID`; available in real-address
  mode on `i486` and later).
- With `profile == NULL` (no profile / `"all"`), every leaf sets `EAX = EBX = ECX = EDX = 0`
  ("no CPU model configured") and no gate applies.
- With a profile, leaves and bit mappings are derived only from `CpuDef.vendor` and `CpuDef.feat`:
  - **Leaf 0**: `EAX` = maximum basic leaf (`7` when the profile has any feature reported by
    leaf 7, else `1`); `EBX`/`EDX`/`ECX` = 12-byte vendor string in little-endian order:
    `intel` → `"GenuineIntel"`, `amd` → `"AuthenticAMD"`, `generic` → `"TatumGeneric"`.
  - **Leaf 1**: `EAX` = signature `(family << 8) | (model << 4) | stepping` synthesized
    deterministically: `x86-64` → family 6, model `0x0F`; `i686` without `x86-64` → family 6,
    model `0x0E`; `i586` → family 5, model 0; `i486` → family 4, model 0; stepping 0; extended
    family/model fields 0 (`i8086`/`i286`/`i386` never reach `CPUID` due to D3).
    `EDX` bits: 0 FPU←`x87`, 8 CX8←`cx8`, 23 MMX←`mmx`, 24 FXSR←`fxsr`, 25 SSE←`sse`,
    26 SSE2←`sse2`. `ECX` bits: 0 SSE3←`sse3`, 1 PCLMUL←`pclmul`, 9 SSSE3←`ssse3`,
    12 FMA←`fma`, 13 CX16←`cx16`, 19 SSE4.1←`sse41`, 20 SSE4.2←`sse42`, 22 MOVBE←`movbe`,
    23 POPCNT←`popcnt`, 25 AES←`aes`, 26 XSAVE←`xsave`, 27 OSXSAVE←`xsave`, 28 AVX←`avx`,
    29 F16C←`f16c`, 30 RDRAND←`rdrand`.
  - **Leaf 7, subleaf 0**: `EBX` bits: 3 BMI1←`bmi1`, 5 AVX2←`avx2`, 8 BMI2←`bmi2`,
    16 AVX512F←`avx512f`, 17 AVX512DQ←`avx512dq`, 18 RDSEED←`rdseed`, 19 ADX←`adx`,
    21 AVX512IFMA←`avx512ifma`, 26 AVX512PF←`avx512pf`, 27 AVX512ER←`avx512er`,
    28 AVX512CD←`avx512cd`, 29 SHA←`sha`, 30 AVX512BW←`avx512bw`, 31 AVX512VL←`avx512vl`.
    `ECX` bits: 1 AVX512VBMI←`avx512vbmi`, 3 PKU←`pku`, 6 AVX512VBMI2←`avx512vbmi2`,
    8 GFNI←`gfni`, 9 VAES←`vaes`, 10 VPCLMULQDQ←`vpclmulqdq`, 11 AVX512VNNI←`avx512vnni`,
    12 AVX512BITALG←`avx512bitalg`, 14 AVX512VPOPCNTDQ←`avx512vpopcntdq`, 22 RDPID←`rdpid`,
    25 CLDEMOTE←`cldemote`, 27 MOVDIR←`movdir`, 29 ENQCMD←`enqcmd`.
    `EDX` bits: 2 AVX5124VNNIW←`avx5124vnniw`, 3 AVX5124FMAPS←`avx5124fmaps`,
    8 AVX512VP2INTERSECT←`avx512vp2intersect`, 18 SERIALIZE←`serialize`, 22 AMX-BF16←`amxbf16`,
    23 AVX512-FP16←`avx512fp16`, 24 AMX-TILE←`amxtile`, 25 AMX-INT8←`amxint8`.
    Subleaves `ECX != 0` return zeros.
  - **Leaf `0x80000000`**: `EAX = 0x80000001`, others 0.
    **Leaf `0x80000001`**: `EDX` bits 11 SYSCALL and 29 LM←`x86-64`, bit 31 3DNow←`amd3dnow`;
    `ECX` bits 5 LZCNT←`abm`, 6 SSE4A←`sse4a`, 11 XOP←`xop`, 16 FMA4←`fma4`, 21 TBM←`tbm`.
  - **Any other leaf** returns zeros in all four registers.
- Feature bits depend only on `CpuFeat` keys (not on vendor); vendor string depends only on
  `CpuDef.vendor`. Keys absent from the mapping above (and leaves not listed) are not reported.

### D5 — Segmented real mode and A20 gate (Slice C)

Public additions to `<tatum/tatum_embed.h>`:

```c
int tatum_embed_cpu_set_a20(TatumEmbedCpu *cpu, int enabled); /* 0 ok / -1 NULL */
int tatum_embed_cpu_a20(const TatumEmbedCpu *cpu);             /* 1/0, -1 NULL */
```

Rules:

1. Translation is active only when `segmented != 0` (16-bit mode only, enforced at create).
   `linear = ((uint32_t)seg << 4) + offset16`; when `a20_enabled == 0`, the result is masked with
   `0xFFFFF` (bit 20 forced to 0, wrap at 1 MiB); when enabled, addresses up to `0x10FFEF`
   (21 bits) are reachable. `a20_enabled` is stored and returned in both modes; it affects
   translation only when `segmented != 0`.
2. Segment selection in segmented mode:
   - instruction fetch and immediate/displacement fetch bytes use `CS` (each fetched byte's linear
     address is computed from the 16-bit-wrapped `IP`, matching 8086 segment wrap);
   - stack accesses (`push`/`pop`/`call`/`ret`) use `SS`;
   - ModRM memory operands default to `DS`, except 16-bit addressing forms whose base is `BP`
     (`[BP+SI]`, `[BP+DI]`, `[BP]`, including `mod=1/2` displacement forms) which default to `SS`;
     direct `[disp16]` (`mod=0`, `rm=6`) defaults to `DS`;
   - a segment-override prefix (`26` ES, `2E` CS, `36` SS, `3E` DS) before the opcode overrides
     the default for that instruction's data accesses; if several overrides appear, the last one
     wins.
3. Segment-override prefixes are recognized only when `segmented != 0` in 16-bit mode. In flat mode
   and in 32/64-bit modes segment prefixes remain `EXEC_ERR_UNSUPPORTED` as in Phase 1 (no
   protected-mode bases exist; 32/64-bit flat behavior is unchanged).
4. Effective offsets wrap at 16 bits as today; translation is applied at every fetch/data/stack
   byte access. Instruction fetch bounds (`image_ok`) compare the translated linear address against
   `[image_start, image_start + image_len)` and `mem_size`; data/stack bounds compare the
   translated linear address against `[0, mem_size)`. Failure codes remain `EXEC_ERR_TRUNCATED` /
   `EXEC_ERR_MEM_RANGE`; failed steps remain side-effect-free.
5. Host memory APIs (`tatum_embed_cpu_mem_read`/`mem_write`, `exec_mem_peek`/`poke`) keep taking
   linear addresses (raw memory view). `tatum_embed_cpu_reset` zeroes segments (existing rule)
   and preserves `profile`/`segmented`/`a20_enabled`. `tatum_embed_cpu_set_a20` takes effect on
   the next step and changes no registers or memory.
6. Flat mode (`segmented == 0`) and 32/64-bit modes remain exactly as Phase 1: segment registers
   are stored but not translated.

### D6 — Compatibility and verification

- Existing `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar`/`tatum-nm` CLIs, stdout/stderr split, exit
  codes, emitted bytes, Goldens, instruction encodings, and `include/tatum/tatum.h`/`TatumOptions`
  stay unchanged (INV-07, INV-08). `tatum-dbg` keeps legacy `exec_init` (no profile, no
  segmentation).
- `include/tatum/tatum_embed.h` only gains new symbols and trailing struct fields; existing Phase 1
  functions keep their signatures and semantics. `TATUM_EMBED_ANAT_*`, `TATUM_EMBED_EXEC_UD`, and
  `LANG_DISASM_ANAT_*`/`EXEC_ERR_UD` are locked by compile-time assertions.
- Generated artifacts: `src/lang_cpu_tables.h`/`.c` regenerated via `tools/gen_cpu_tables.py`
  (`CpuDef.vendor`), `docs/test-cases.md` regenerated via `tests/gen_test_docs.py`. No diagnostic
  codes are added or changed (`src/diag_codes.def` untouched).
- Verification: unit tests in `tests/unit/test_lang_disasm.c` (anatomy spans for legacy/REX/VEX/
  EVEX/XOP/REX2, ModRM/SIB/disp/imm, partition invariants, unknown/truncated/prefix-only →
  `n_fields = 0`), `tests/unit/test_exec.c` (profile gate baseline vs `CPUID`/`EXEC_ERR_UD` with
  state rollback, CPUID leaves/feature bits per profile, segmented `seg << 4` defaults/overrides,
  A20 on/off wrap, flat-mode unchanged), and `tests/unit/test_tatum_embed.c` (public anatomy
  wrapper, config validation and `NULL` returns, `set_a20`/`a20`, CPUID and segmented mode through
  the handle, reset preserving config). Expected values come from SDM Vol.2 (`CPUID` page,
  segment-override and ModRM tables), SDM Vol.1 §3.4.3, `tools/cpus.dat` feature closures,
  `tools/insns.dat` gating keys, and hand derivation; targeted `verify.py --only` then full Debug/
  Release CTest (matrix rows "编码器/词法/解析器/执行器核心代码" and "新增/修改 CTest 用例").

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Build anatomy in `tatum_embed.c` by re-walking bytes after `lang_disasm_one` | Duplicates prefix/ModRM/immediate parsing outside the single decoder, drifts from table-driven decode and round-trip text (INV-01); instrumenting the existing `Ctx` is the single-source approach |
| A2. Extend `TatumEmbedInsn` in place with fields | Changes the Phase 1 struct layout/size for M1 consumers; a new struct + function keeps Phase 1 ABI intact |
| A3. Return anatomy as formatted text/JSON from C | Forces parsing/locale assumptions onto callers; structured spans are directly usable by the playground UI and stay stable |
| A4. Per-bit decomposition (VEX/EVEX bitfield values) in this ADR | Larger surface needing per-prefix bit semantics; byte spans cover the M2 highlighting need and can be extended by a later ADR |
| B1. Gate execution by calling the disassembler's matched `InsnForm.feat` per step | Couples the independent whitelist decoder to disasm candidate selection (`90` nop vs `xchg`, `0F 0F` 3DNow), adds overhead and possible mismatch; tagging the whitelist cases with the same feature keys is direct and testable |
| B2. Per-model CPUID signature table from `tools/cpus.dat` | Needs new verified family/model/stepping columns for 62 models without changing gating; deterministic synthesis from baselines + existing vendor column is sufficient for M2 and upgradeable later |
| B3. Deliver `#UD` through the real-mode IVT | Requires interrupt/trap model, stack/flags push semantics and Phase 3 hooks; Phase 2 returns `EXEC_ERR_UD` with zero state change |
| B4. Put profile on `TatumEmbedAsmOptions` only and not on the CPU handle | Assembly-time `cpu` gating already exists; the playground's dual-stage requirement is execution-time enforcement, so the CPU config must carry the profile |
| C1. Make segmented translation the default for 16-bit | Changes Phase 1 flat behavior for existing callers and `tatum-dbg`-style demos; opt-in `segmented` flag preserves compatibility |
| C2. Support segment overrides in flat/32/64-bit modes too | No protected-mode segment bases exist; accepting prefixes that cannot translate would be misleading and would change Phase 1 rejection behavior |
| C3. Wire A20 through port `0x92` | Port I/O is Phase 3 scope (`design-execution-engine.md` §1.2); an explicit API toggle is deterministic and testable now |

## 4. Negative consequences

- `ExecCpu` grows by a profile pointer and two flags; `CpuDef` gains a `vendor` byte, so all
  consumers rebuild and `lang_cpu_tables` output changes (generated; behavior of existing lookups
  unchanged).
- Anatomy recording adds a small branch and up to 8 span writes per decode; it is skipped unless
  anatomy is requested, but the disassembler decode path is touched and must keep all existing
  disassembly tests byte-identical.
- `CPUID` is synthetic: signatures are derived from feature baselines rather than per-model
  datasheets, extended leaves are limited to `0x80000000`/`0x80000001`, and leaves 7 subleaves
  beyond 0, `0x0D` (XSAVE), `0x1E`/`0x24` (AMX/AVX10) return zeros. Consumers must not treat it
  as hardware identification beyond the documented mapping.
- Segment-prefix acceptance is mode-dependent: the same bytes are `EXEC_ERR_UNSUPPORTED` in flat
  or 32/64-bit mode and executed in segmented 16-bit mode; tests and docs must pin both.
- Real-mode `#UD` does not vector through the IVT; a program that installs an IVT handler will not
  observe it until Phase 3.

## 5. Review triggers

- `tatum-playground` requests state snapshot/restore, port I/O, interrupts/IRQs, `INT`/`SYSCALL`
  traps, or cycle counts (Phase 3) → open a new L2 ADR; do not extend this ADR after `Accepted`.
- A need arises for protected-mode descriptors/selectors, paging, or 32/64-bit segment bases
  (FS/GS) → new L2 ADR.
- Per-model CPUID signature accuracy or additional leaves (0x0D, 0x1E, 0x24, leaf 7 subleaves)
  is required → new ADR extending `tools/cpus.dat` columns and the generator.
- Anatomy needs bit-level prefix bitfield values or operand-level rendering → new ADR.
- `#UD` must be delivered through the real-mode IVT or integrate with trap hooks → Phase 3 ADR.

## 6. Basis and sources

- `ADR-0281` D1 (Phase 2 scope), D2 (struct_size forward compatibility), D5 (flat model, deferred
  segmentation), §5 review triggers.
- `src/lang_disasm.c:100-389` (trial `Ctx`, prefix/opcode/ModRM/immediate consumption),
  `src/lang_disasm_decode.c:264-424,781-900` (`rd8`/`rd_le`, `decode_modrm`, `parse_rex2`,
  `scan_prefixes`), `src/lang_disasm_internal.h:80-142` (`Ctx`), `src/lang_disasm.h:28-49`.
- `src/exec.c:21-182,291-470,492-969` (init/load, `mem_get`/`mem_put`/`fetch_le`, `decode_modrm`,
  whitelist `exec_step_core`), `src/exec.h:57-94` (`ExecResult`, `ExecCpu`),
  `src/tatum_embed.c:308-570` (disasm wrapper, CPU handle, reset/load/step, config normalization).
- `src/lang_cpu_tables.h:73-193` (`CpuFeat`, `CpuDef`), `tools/cpus.dat:179-240` (vendor column),
  `tools/gen_cpu_tables.py:122-134,430-485` (vendor parsing and table emission),
  `tools/insns.dat:2603` (`cpuid ... i486`).
- `docs/design-execution-engine.md` §1-§2.1, §6-§7, §10; `docs/design-disassembler.md`;
  `docs/high-level-design.md` §1; `docs/charter.md` §3; `AGENTS.md` §3 (INV-01/02/05/06/07/08),
  §5 (L2 requires ADR).
