---
title: "Headless C11 embedding API Phase 1 for tatum-playground (L2)"
adr_id: ADR-0281
version: 0.2
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-28
source_of_truth: false
---

# ADR-0281 Headless C11 Embedding API Phase 1 for `tatum-playground` (L2)

- **Status**: Accepted (2026-12-28; owner approved via "确认" instruction)
- **Date**: 2026-12-28
- **Scope**: New public header `include/tatum/tatum_embed.h`, new static library target `tatum_embed` (`src/tatum_embed.c`), internal memory-assembly and preprocessor reuse seams, `src/exec.{h,c}` flat-memory sizing and per-step dirty write tracking, native unit tests and their documentation sync.
- **Related**: Cross-repo handoff `.ai/inbox/2026-12-28-tatum-playground-c11-embedding-api.md` (from `tatum-playground`, 2026-12-28; processed into `tatum/.ai/inbox` receipt on triage), task card `TC-475`, ADR-0052, ADR-0056, ADR-0058, ADR-0074, ADR-0095, ADR-0112, ADR-0162, ADR-0217, ADR-0260, ADR-0269, INV-01, INV-05, INV-06, INV-07, INV-08.

## 1. Context and problem

`tatum-playground` (sibling repository, browser workbench and CPU debugger built with Vue 3 + Web Worker + Emscripten `.wasm`) requested a pure C11 headless embedding surface so that `tatum-playground/wasm/` can compile a thin Emscripten glue layer without Node, GUI, or TTY dependencies inside `tatum`. Its ticket splits requests into Phase 1 (required for M1), Phase 2 (encoding anatomy, CPU profile gating/`CPUID`, real-mode segmented addressing/A20, required for M2), and Phase 3 (port/trap/IRQ hardware hooks and cycle counts, required for M3).

The ticket was deferred on 2026-12-28 (`SESSION-20261228-07`, owner decision "暂时不动") and is un-deferred by the owner's 2026-12-28 instruction to process the handoff. Triage of the current tree shows:

1. **Layered libraries already exist** (TC-423 / TC-442): `tatum_util`, `tatum_asm` (assembler, disassembler, `exec.c`), `tatum_preproc` (text preprocessor), and `tatum_pipeline` (`pipeline.c`, `tatum_run_file`/`tatum_run_stream`). None of these four static libraries compiles `main.c`, `cli*.c`, `opts.c`, `config.c`, or `dbg.c` (`src/CMakeLists.txt:7-115,127`). `lineedit*.c` is compiled inside `tatum_util`, which `tatum-dbg` also needs; static-archive member granularity means unreferenced `lineedit*.o` is never pulled into a normal executable or WASM link (only `--whole-archive` would pull it, and we will not use it).
2. **`lang_run_image` (`src/lang_run.c:583`) is not a dialect-capable embedding entry**: it assembles in-memory flat binary with `LangAsmSpans`, but hardcodes default `LangLexOptions` and `LangAsmOptions` (`syntax` fixed to `tatum`), skips the text preprocessor required by `nasm`/`masm`/`asm86` (ADR-0260 D5), ignores `TatumOptions` (`asm_opt` branch relax / opt level / number overflow / compat), and reports diagnostics to the currently bound `Diag` context (stderr when unbound). `pipeline.c:run_pipeline` does preprocess into an `SBuf mid`, but its output stage (`lang_run_text`) writes through `outfile_write_binary` to a file path and discards `LangRunImage`.
3. **Diagnostics already have a non-stderr sink** (`TatumDiagSink` in `include/tatum/tatum.h`, ADR-0056 D3): `level`, `code`, `file`, `line`, `col`, `message`, delivered on the calling thread from a thread-local `Diag` bound per call. `diag.c` applies `Diag`'s `remap` hook (`lang_diag_remap` from ADR-0095) **before** calling the sink, so sink `line` is already in source coordinates.
4. **Spans need two corrections before becoming a public source map**: `collect_spans` (`src/lang_asm.c:955`) sets `sp.line = ir->v[i].line`, which is the intermediate `.pp` line, not the remapped source line (listing maps it via `lang_srcmap_find`, `src/lang_asm_output.c:487-491`). And `LangAsmSpan` carries `addr`/`len`/`bytes` (a per-span heap copy) but no byte index into the flat binary returned by `lang_obj_write_bin`, whose NASM `bin_section_align` branch (`src/lang_obj.c:141-168`) inserts inter-section zero padding for `align=`, so `addr - org` is not a safe byte index.
5. **`ExecCpu` already executes a 16/32/64-bit integer whitelist** (TC-160 / TC-418; stale header comments still say "16-bit only"), but memory is hardwired to 64 KiB: `EXEC_MEM_SIZE = 0x10000u`, `image_start`/`image_len` are `uint16_t`, `exec_load_image` truncates to 64 KiB, `mem_get`/`mem_put`/`fetch_le`/SIB/fetch paths mask addresses with `& 0xFFFF`, and `exec_mem_get`/`exec_mem_set` take `uint16_t addr` (`src/exec.c`). VGA `0xA0000`/`0xB8000` is unreachable. Memory stores all funnel through `mem_put` (the only instruction-time writer to `cpu->mem` besides `exec_load_image` and the host helper `exec_mem_set`).
6. **Charter boundaries**: adding a C library header and static target adds no JIT, GUI, loader, third-party runtime dependency, or Emscripten build dependency to `tatum` (charter §3 items 4–6, INV-05). Emscripten compilation and JS/TS glue remain exclusively in `tatum-playground`. Phase 3's port I/O and trap hooks would change `docs/design-execution-engine.md` §1.2 ("port instructions are always rejected") and are therefore not smuggled into Phase 1.

## 2. Decision

### D1 — Phase 1 only; Phases 2 and 3 deferred to separate ADRs

This ADR defines **Phase 1 only**: in-memory assembly with options, spans and structured diagnostics; disassembly wrapper; `ExecCpu` configurable flat memory and per-step dirty memory write tracking; and the `tatum_embed` CMake static library target.

- **Phase 2** (encoding anatomy byte spans from disassembler internals, `CpuDef`/`CpuFeat` execution gating with `#UD`/`EXEC_ERR_UD` and realistic `CPUID`, authentic `seg << 4` segmented translation with A20 gate) requires its own L2 ADR and task card(s). In particular, `#UD` exception delivery interacts with real-mode IVT and Phase 3's trap/IRQ model.
- **Phase 3** (`on_port_in`/`on_port_out`, `INT n`/`SYSCALL` host traps, `exec_inject_irq` honoring `IF`/waking `HLT`/pushing flags-CS-IP via IVT, `cycle_count`/`insn_count`) requires its own L2 ADR (and L3 review if any charter §3 boundary is touched), explicitly revisiting `docs/design-execution-engine.md` §1.2 I/O and interrupt non-goals and defining deterministic callback reentrancy rules.

### D2 — CMake target and self-contained public header

- Add `add_library(tatum_embed STATIC tatum_embed.c)` in `src/CMakeLists.txt`, with `target_link_libraries(tatum_embed PUBLIC tatum_pipeline)` and `target_include_directories(tatum_embed PUBLIC ${PROJECT_SOURCE_DIR}/include)`. Consumers linking the CMake target `tatum_embed` link only it; `tatum_playground` may also list the static archives in dependency order (`libtatum_embed`, `libtatum_pipeline`, `libtatum_preproc`, `libtatum_asm`, `libtatum_util`).
- The target's transitive source closure contains **no** `main.c`, `cli*.c`, `opts.c`, `config.c`, or `dbg.c`. `lineedit*.c` stays in `tatum_util` (so `tatum-dbg` is unaffected) and is not referenced by `tatum_embed` or the assembler path; no `--whole-archive` is used.
- Public header path is **`include/tatum/tatum_embed.h`** (alongside `include/tatum/tatum.h`), included as `<tatum/tatum_embed.h>`. It includes only `<tatum/tatum.h>` (for `TATUM_SYNTAX_*`, `TATUM_DIAG_*`, and `TATUM_DEFAULT_MAX_ERRORS`) and C11 `<stdbool.h>`, `<stddef.h>`, `<stdint.h>`, with `extern "C"` guards. It never includes `src/` headers (`strutil.h`, `lang_asm.h`, `exec.h`, `theme.h`) or exposes `SBuf`.
- Public options structs carry `size_t struct_size` as their first field plus an initializer function setting `sizeof`, following ADR-0269's forward-compatible pattern. Every public function checks `struct_size == 0` (accept as current zero-initialized struct) or `<= sizeof(current struct)` (zero-fill unread trailing fields) and rejects `struct_size > sizeof(current struct)` cleanly.

### D3 — In-memory assembly API

Public types and functions in `<tatum/tatum_embed.h>`:

```c
typedef struct {
    size_t struct_size;
    int bits;                /* 0 = default 16; otherwise 16, 32, or 64 */
    uint64_t org;            /* origin address; 0 valid */
    int syntax;              /* TATUM_SYNTAX_TATUM (0), NASM (1), ASM86 (2), MASM (3) */
    const char *cpu_profile; /* NULL or "all" = unrestricted; else cpu_lookup/cpu_isa_lookup name */
    int max_diags;           /* 0 = TATUM_DEFAULT_MAX_ERRORS (20); <0 = unlimited */
    const char *input_name;  /* diagnostic file name; NULL or "" -> "<embed>" */
} TatumEmbedAsmOptions;

typedef struct {
    int line;           /* 1-based line in caller's original source */
    uint64_t addr;      /* statement address (same formula as LangAsmSpan.addr) */
    uint32_t len;       /* emitted byte count (0 for non-emitting user statements) */
    size_t byte_offset; /* byte index into TatumEmbedAsmResult.bytes (0 when len == 0) */
} TatumEmbedSpan;

typedef struct {
    int level;           /* TATUM_DIAG_ERROR / TATUM_DIAG_WARNING / TATUM_DIAG_NOTE */
    char code[8];        /* NUL-terminated stable code (codes are <= 5 chars + NUL) */
    char *file;          /* owned by result; never NULL (defaults to "<embed>") */
    int line;            /* 1-based original source line; 0 for preamble/unknown positions */
    int col;             /* column; 0 = unknown (existing TatumDiagSink convention) */
    char *message;       /* owned by result; NUL-terminated, no trailing newline */
} TatumEmbedDiag;

typedef struct {
    uint8_t *bytes;          /* owned; NULL when empty or failed */
    size_t n_bytes;
    TatumEmbedSpan *spans;   /* owned; non-preamble user statements */
    size_t n_spans;
    TatumEmbedDiag *diags;   /* owned; up to max_diags entries */
    size_t n_diags;          /* entries stored in diags[] */
    size_t n_diags_total;    /* total diagnostics reported, including capped-over ones */
} TatumEmbedAsmResult;

void tatum_embed_asm_options_init(TatumEmbedAsmOptions *opt);
int  tatum_embed_assemble(const char *src, const TatumEmbedAsmOptions *opt,
                          TatumEmbedAsmResult *out);
void tatum_embed_asm_result_free(TatumEmbedAsmResult *out);
```

Rules:

1. **Return contract**: `0` = assembly succeeded with zero error diagnostics (warnings/notes may still be present); `1` = assembly failed (or reached `max_diags` truncation without success), with details in `out->diags`; `-1` = invalid C API arguments (`out == NULL`, `src == NULL`, `struct_size` too new, `syntax` outside `TATUM..MASM`, `bits` not in `{0,16,32,64}`, or `cpu_profile` neither `NULL`/`"all"` nor found by `cpu_lookup`/`cpu_isa_lookup`). On `-1` (and when `out != NULL`), `*out` is left zero-initialized and no diagnostic is emitted or printed to stderr. `tatum_embed_asm_result_free` is safe on a zero-initialized struct and idempotent.
2. **Pre-validated, injection-safe preamble**: build a preamble of `K` lines (`K = 2`, or `3` when `cpu_profile` is active): `bits <bits>\n` and `org 0x<hex>\n` (plus `cpu <canonical_name>\n` using `d->name` from the pre-validated lookup). Pre-validating `cpu_profile` against `cpu_lookup`/`cpu_isa_lookup` and formatting only its canonical `d->name` guarantees the preamble is pure ASCII with **no caller-controlled newlines or source injection** and no line-number drift. `bits` `0` normalizes to `16`. Prepending before preprocessing means `%line` markers in all four dialects encode source line numbers **including the `K` preamble lines**.
3. **Dialect pipeline in memory (no `FILE*` input, no temp files, no file output, no stderr)**:
   - Extract `preproc_run_mem_into(const char *src_text, const char *input_name, SBuf *sink_mem, const TatumOptions *opt, int pass, TatumPragmas *pragmas)` in `src/preproc.c` (declared in `src/preproc_internal.h`). Factor the shared `PP` option setup and tail bookkeeping out of `preproc_run_stream_into`, and feed the input through `src_init_lines` (splitting `src_text` into a temporary NUL-terminated line array with `\r\n`/`\n` handling matching `read_logical_line_line`) into a `Src`-driven body sharing `pp_do_stream`'s context save/restore and `exec_source(pp, &src, false, 0)` call. `sink_mem` is the only output (`emit_dependencies = 0`, `list_file = NULL`).
   - Extract an internal memory-output variant of `lang_run_text`'s core in `src/lang_run.c` (declared in `src/lang_run.h`, e.g. `lang_run_image_opts(name, text, opt, pragmas, img)`), reusing the exact `lopt` dialect flags (`src/lang_run.c:249-252`), `aopt` dialect/`asm_opt` flags (`src/lang_run.c:396-420`), `LANG_FMT_BIN` output, `LangSrcMap` construction, `lang_obj_write_bin` into `img->bytes` (`SBuf`), and `LangAsmSpans` collection. `lang_run_text` and `lang_run_image` keep their public signatures and existing behavior by delegating to (or leaving untouched beside) the shared core — `lang_run_text` CLI file output and existing Goldens must stay byte-identical. The embed path never calls `outfile_write_binary`/`outfile_write_text`/`fopen`.
   - For `syntax == TATUM_SYNTAX_TATUM`, run `lang_run_image_opts` on the preamble+`src`. For `nasm`/`asm86`/`masm`, run `preproc_run_mem_into` first (with `pp_opt.mode = TATUM_MODE_PREPROCESS`, `emit_line_markers = 1`, matching `pipeline.c:run_pipeline`) and pass `mid` plus collected `TatumPragmas` to `lang_run_image_opts` with `ln_opt.mode = TATUM_MODE_ASSEMBLE`. Free `pragmas.deps` like `pipeline.c:82-85`.
   - Bind a fresh stack `Diag` via `diag_init(&d, embed_diag_sink, &ctx)` with `d.max_errors = 0` (unlimited at the `Diag` layer so `n_diags_total` is exact) and `diag_bind(&d)`/`diag_unbind(prev)` around the call. The sink stores deep-copied `code`/`file`/`message` strings owned by `out` up to `max_diags` (`0` → `TATUM_DEFAULT_MAX_ERRORS`), incrementing `n_diags_total` on every delivered diagnostic. Suppression/warning settings use default `TatumOptions` (embed options expose no suppression in Phase 1). The sink never falls back to stderr because `d.sink` is non-NULL.
4. **Original source line mapping** (applies uniformly after `%line` remap, since preamble lines are included in `%line` coordinates):
   - For diagnostics, the sink receives `line` after `Diag`'s remap hook (`diag.c:276`). Map `line <= K` to `0` (preamble diagnostic, e.g. an `org` range problem caused by an extreme `org`); otherwise map to `line - K`.
   - For spans, `LangAsmSpan.line` is the intermediate line (`ir->v[i].line`). Map through `lang_srcmap_find(&ir.srcmap, sp.line)` using the listing's `src_line_of` rule (`mk ? mk->src_line : sp.line`), then apply the same `line <= K → omit span` / `line - K` rule. Returned spans therefore always have `line >= 1` in caller source coordinates. Map `%line` macro-body span lines the same way `src_line_of` does in listing.
5. **Exact `byte_offset`**: emit flat binary and collect section output offsets in one pass via an internal `lang_obj_write_bin_offsets(const LangObj *obj, SBuf *out, size_t *sec_out_off)` helper in `src/lang_obj.c` (with `lang_obj_write_bin` delegating with `NULL` so its behavior is unchanged). While `obj`, `ir`, and listing records are in scope inside the lang memory core, compute each non-preamble span's `byte_offset = sec_out_off[sp.sec] + r->b_off` (the statement's byte start in `obj->secs[sp.sec].bytes.data`) when `sp.len > 0`, or `0` when `sp.len == 0`. This accounts for NASM `bin_section_align` inter-section zero padding (`align=`) and `nobits` sections, and avoids adding heap-owned pointers to `TatumEmbedSpan`. `TatumEmbedSpan[]` can be produced directly by the embed path or copied out of `img` with a small companion array — in either case `src/lang_asm.h`/`src/lang_asm.c` are only touched if `LangAsmSpan` needs an internal `sec_off` carrier, keeping `lang_asm_spans_free` semantics intact.
6. **Ownership**: all arrays and strings in `TatumEmbedAsmResult` are heap-owned by `out` and freed in one call by `tatum_embed_asm_result_free`. Repo-wide OOM handling (`diag_oom`, exit code 2 / WASM abort) is unchanged. Calls are thread-safe on distinct `out` objects (per-call `Diag` binding is thread-local, matching `diag.h:122`).

### D4 — Disassembly wrapper

```c
#define TATUM_EMBED_DISASM_OK             0
#define TATUM_EMBED_DISASM_UNKNOWN        1
#define TATUM_EMBED_DISASM_TRUNCATED      2
#define TATUM_EMBED_DISASM_PREFIX_ONLY    3
#define TATUM_EMBED_DISASM_UNENCODABLE    4

typedef struct {
    char text[192];
    int len;
    int known;
    int reason;   /* TATUM_EMBED_DISASM_* */
    int rip_rel;
} TatumEmbedInsn;

int tatum_embed_disasm_one(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                           TatumEmbedInsn *out);
```

- Wraps `lang_disasm_one` (`src/lang_disasm.h`, ADR-0053/0058) directly — no second decoder and no NASM/MASM dual-syntax disassembly (charter §3 non-goal 3 untouched).
- Returns consumed byte count (`> 0`), or `0` when `avail == 0`, `buf == NULL`, `out == NULL`, or `bits` is not `16`/`32`/`64` (stricter than `lang_disasm_one`'s fallback-to-16, so callers never disassemble in an unintended mode silently). Compile-time equality assertions in `src/tatum_embed.c` lock `TATUM_EMBED_DISASM_*` and `text` capacity to `LANG_DISASM_*` and `LangDisasmInsn.text`.

### D5 — Configurable flat memory for `ExecCpu` and public CPU handle

Phase 1 keeps `design-execution-engine.md`'s **flat (unsegmented) address model**: linear address = effective offset, `CS`/`DS`/`ES`/`SS` values are stored but do not translate addresses yet (segmented real-mode translation and A20 belong to Phase 2). 16-bit mode `IP` still wraps to 16 bits after each step (`(uint16_t)ip`).

Internal `src/exec.h` / `src/exec.c` extensions (backward-compatible for `tatum-dbg` and existing tests):

1. `ExecCpu` gains `size_t mem_size`; `image_start` and `image_len` widen from `uint16_t` to `uint64_t`. `EXEC_MEM_SIZE` (`0x10000u`) is retained for legacy callers (`dbg.c`'s `uint8_t mem[EXEC_MEM_SIZE]`).
2. Add `bool exec_init_mem(ExecCpu *cpu, int bits, uint64_t org, uint8_t *mem, size_t mem_size)` (`#include <stdbool.h>` already in `exec.h`). Returns `true` on success and initializes `cpu`; returns `false` (after zeroing `cpu` and setting `mem = NULL` so accidental use fails safely) when `cpu == NULL`, `mem == NULL`, `bits` not in `{16,32,64}`, or `mem_size < EXEC_MEM_SIZE`. `exec_init(cpu, bits, org16, mem)` delegates to `(void)exec_init_mem(cpu, bits, org16, mem, EXEC_MEM_SIZE)`, preserving `tatum-dbg` and existing `test_exec` behavior. Initial `SP` keeps the existing rule (`0xFFFE` / `0xFFFFFFFC` / `0xFFFFFFFFFFFFFFF8`).
3. `exec_load_image` keeps `void` and copies up to `min(len, mem_size - org)` bytes without `& 0xFFFF` wrap and sets `image_start = org`, `image_len = copied`. Public wrapper `tatum_embed_cpu_load_image` (below) pre-checks bounds so public callers never see silent truncation.
4. Remove unconditional `& 0xFFFF` address masking on fetch/data/SIB accesses (`fetch_le`, `decode_modrm` SIB fetch, `mem_get`, `mem_put`, opcode/prefix fetch). `bits == 16` masks the 16-bit `IP` register itself, not the memory index (so a 16-bit mode program with `org = 0x7C00` or wider `mem_size` accesses its true linear addresses while `IP` arithmetic wraps at 64 KiB).
5. **Bounds model**: instruction fetch (`image_ok`) requires bytes inside `[image_start, image_start + image_len)` **and** `< mem_size` (out-of-image fetch returns existing `EXEC_ERR_TRUNCATED`). Data/stack reads and writes (`mem_get`/`mem_put`) require the full width `[addr, addr + w)` inside `[0, mem_size)` — independent of `image_len`, so VGA `0xB8000` and stack RAM outside the loaded image are accessible. Append `EXEC_ERR_MEM_RANGE` (value `5`) to `ExecResult` so existing enum values `0..4` do not move; `exec_result_message` returns `"memory access outside configured flat memory"`.
6. **No partial failed-step state change**: `mem_put` validates the full `w`-byte range before writing the first byte; any range failure sets a step-failure flag so `exec_step_core` exits via `done:` with `EXEC_ERR_MEM_RANGE` and restores all CPU and memory bytes touched in that step (with D6's log, rollback is exact). `exec_step` guarantees IP, registers, flags, and memory are unchanged on any non-`EXEC_OK` result, fulfilling the header's documented contract.
7. Keep `exec_mem_get`/`exec_mem_set` (`uint16_t`) for legacy callers; add wide internal helpers `exec_mem_peek(const ExecCpu*, uint64_t addr, uint8_t *out)` / `exec_mem_poke(ExecCpu*, uint64_t addr, uint8_t value)` (bounds-checked against `mem_size`).

Public opaque CPU API in `<tatum/tatum_embed.h>` (no `ExecCpu` layout leak):

```c
typedef struct TatumEmbedCpu TatumEmbedCpu; /* opaque */

#define TATUM_EMBED_EXEC_OK            0
#define TATUM_EMBED_EXEC_UNSUPPORTED   1
#define TATUM_EMBED_EXEC_TRUNCATED     2
#define TATUM_EMBED_EXEC_BITS          3
#define TATUM_EMBED_EXEC_HALTED        4
#define TATUM_EMBED_EXEC_MEM_RANGE     5

typedef struct {
    size_t struct_size;
    int bits;          /* 0 = 16; else 16/32/64 */
    uint64_t org;      /* initial IP and image load base */
    size_t mem_size;   /* 0 = default 0x110000 (1 MiB + 64 KiB, covers VGA); min 64 KiB */
    uint64_t initial_sp; /* used when initial_sp_set != 0; 0 -> engine default */
    int initial_sp_set;
} TatumEmbedCpuConfig;

typedef void (*TatumEmbedMemWriteFn)(void *user, uint64_t addr,
                                     uint8_t old_byte, uint8_t new_byte);

void tatum_embed_cpu_config_init(TatumEmbedCpuConfig *cfg);
TatumEmbedCpu *tatum_embed_cpu_create(const TatumEmbedCpuConfig *cfg);
void tatum_embed_cpu_free(TatumEmbedCpu *cpu);
int tatum_embed_cpu_reset(TatumEmbedCpu *cpu, uint64_t org); /* keeps mem contents? No: see rules */
int tatum_embed_cpu_load_image(TatumEmbedCpu *cpu, const uint8_t *bytes, size_t len);
int tatum_embed_cpu_step(TatumEmbedCpu *cpu); /* TATUM_EMBED_EXEC_* */
const char *tatum_embed_exec_result_message(int result);

int  tatum_embed_cpu_reg_get(const TatumEmbedCpu *cpu, int reg, int high_byte, uint64_t *out);
int  tatum_embed_cpu_reg_set(TatumEmbedCpu *cpu, int reg, int high_byte, uint64_t value);
int  tatum_embed_cpu_flag_get(const TatumEmbedCpu *cpu, int bit); /* 0/1, -1 on bad arg */
int  tatum_embed_cpu_flag_set(TatumEmbedCpu *cpu, int bit, int value);
int  tatum_embed_cpu_mem_read(const TatumEmbedCpu *cpu, uint64_t addr, uint8_t *dst, size_t len);
int  tatum_embed_cpu_mem_write(TatumEmbedCpu *cpu, uint64_t addr, const uint8_t *src, size_t len);
int  tatum_embed_cpu_halted(const TatumEmbedCpu *cpu); /* 1/0, -1 on NULL */
size_t tatum_embed_cpu_mem_size(const TatumEmbedCpu *cpu);
void tatum_embed_cpu_set_mem_write_cb(TatumEmbedCpu *cpu, TatumEmbedMemWriteFn fn, void *user);
```

Rules:

- `reg` uses public `#define TATUM_EMBED_REG_AX 0` … matching `EXEC_AX..EXEC_R15` (`0..21`: `AX..DI=0..7`, `CS=8..SS=11`, `IP=12`, `FLAGS=13`, `R8..R15=14..21`), with compile-time assertions against `EXEC_*`. Accessors operate directly on `ExecCpu`'s `gpr[]`/`seg[]`/`ip`/`flags` fields inside `src/tatum_embed.c` (where `TatumEmbedCpu` embeds `ExecCpu`) with explicit mode-width semantics: GPR reads mask to `bits` width (`high_byte != 0` on regs `0..3` reads `(gpr >> 8) & 0xFF`); GPR writes replace the whole slot with `value` masked to `bits` width (so 32-bit mode writes zero-extend to 64 bits, matching SDM); `IP` reads/writes use `bits` width (`ip` masked to 16 bits in 16-bit mode); `FLAGS` reads/writes low 16 bits; segment registers are `uint16_t`. Legacy `exec_reg_get`/`exec_reg_set` are left untouched for `tatum-dbg` (they mask GPRs to 16 bits and cast `EXEC_IP` writes to `uint16_t` at `src/exec.c:928,956`, which would be wrong for 32/64-bit embedding callers).
- `tatum_embed_cpu_create` allocates the opaque handle and a zeroed `mem_size`-byte buffer (`mem_size == 0` defaults to `0x110000u` = 1 MiB + 64 KiB, which covers VGA `0xA0000`/`0xB8000` and 16-bit stack). Rejects `bits` outside `{0,16,32,64}` or `mem_size < 0x10000` by returning `NULL` (allocation failure still follows `diag_oom`).
- `tatum_embed_cpu_reset(cpu, org)` re-initializes CPU registers/IP/flags/halted state with `org` (`exec_init_mem`), **clears `halted`**, and leaves the RAM array contents untouched (matching debugger reset semantics); callers reload image bytes explicitly. Returns `0` on success, `-1` on `NULL` handle.
- `tatum_embed_cpu_load_image(cpu, bytes, len)` loads at the configured/current `image_start` (`org`), returning `0` on success and `-1` without modifying memory when `bytes == NULL && len > 0` or `image_start > mem_size` or `len > mem_size - image_start` (strict, never silently truncating). Also resets `image_len` and IP to `image_start` so a fresh test run after load is deterministic.
- Public `TATUM_EMBED_EXEC_*` values have compile-time equality assertions with `EXEC_*`. `tatum_embed_cpu_step` returns `exec_step`'s code verbatim.
- Bulk `mem_read`/`mem_write` are bounds-checked against `mem_size` and all-or-nothing (return `0` on success, `-1` on NULL/out-of-range with destination and memory unchanged). Host `mem_write` and `exec_load_image` do **not** fire the per-step write callback (see D6).

### D6 — Per-step dirty memory write tracking

1. **Single instrumentation point**: all instruction-executed byte stores already go through `mem_put` in `src/exec.c`. Extend `mem_put` so that when `cpu->on_mem_write != NULL` (internal function pointer + `void *on_mem_write_user` fields in `ExecCpu`), it records stores into an embedded per-step array `step_writes[EXEC_STEP_WRITE_CAP]` (`EXEC_STEP_WRITE_CAP = 256`, `uint64_t addr; uint8_t old_byte, new_byte` per slot, `size_t n_step_writes` in `ExecCpu` — fixed inline storage, **zero heap allocation**).
2. **Coalescing within a step**: when a byte address already appears in `step_writes` for the current step, update only its `new_byte` (preserving the pre-step `old_byte`); otherwise append a new slot at the end (first-touch order). Capacity 256 exceeds the maximum store footprint of any current integer-whitelist instruction (at most 8 bytes) by over 30×; if a future instruction ever exceeds `EXEC_STEP_WRITE_CAP`, `mem_put` returns `EXEC_ERR_MEM_RANGE`/internal failure before an unlogged write (checked before mutating) so the log can never drop a write silently.
3. **Commit on `EXEC_OK` only**: `exec_step` clears `n_step_writes = 0` on entry and runs the core. On `EXEC_OK`, if `on_mem_write != NULL`, iterate the log in first-touch order and call `fn(user, addr, old_byte, new_byte)` **only where `old_byte != new_byte`**. Clear `n_step_writes` after delivery. If the host callback calls back into read-only accessors (`reg_get`, `mem_read`, `flag_get`) that is safe; **the host callback must not call `tatum_embed_cpu_step` re-entrantly on the same handle** (documented; guard against re-entrant `step` on the same handle with an `in_step` flag returning `EXEC_ERR_UNSUPPORTED` or ignored — implementation sets a simple `in_step` guard returning `EXEC_ERR_UNSUPPORTED` without state change).
4. **Discard/rollback on failure**: if `exec_step` returns any non-`EXEC_OK` code, restore `cpu->mem[slot.addr] = slot.old_byte` directly (bypassing logging) for all slots, clear `n_step_writes`, and invoke **zero** callbacks. Combined with D5's pre-write bounds checks, failed steps are fully side-effect-free — including to external observers.
5. **Zero overhead when disabled**: when `on_mem_write` is `NULL` (`tatum-dbg` default and playground runs without watchpoints/diff capture), `mem_put` takes a single branch and performs no logging. Only `exec_step` (not `exec_init_mem`, `exec_load_image`, `exec_mem_set`, or `tatum_embed_cpu_mem_write`) emits write events.

### D7 — Compatibility and verification

- Existing `include/tatum/tatum.h` (`TatumOptions`, `tatum_run_*`) is unchanged (ADR-0269 respected). Existing CLI flags, stdout/stderr split, exit codes, `tatum`/`tatum-dbg` output bytes, and instruction encodings are unchanged (INV-07, INV-08). `tatum-dbg` continues to link `tatum_asm` and call legacy `exec_init`/`exec_load_image`.
- New CTest unit executable `test_tatum_embed` (`tests/unit/test_tatum_embed.c`, linked `tatum_embed`) plus extensions to `tests/unit/test_exec.c` (linked `tatum_asm`) cover assembly, disassembly, flat memory, and write tracking; `tests/test-cases.cmake` is updated and `docs/test-cases.md` regenerated via `python tools/gen_test_docs.py` (never hand-edited, INV-02). `src/tatum_embed.c` is added to `src/CMakeLists.txt` and `docs/high-level-design.md` in the same implementation batch (`check_arch_docs.py` gates).
- Tests verify byte identity of emitted `bytes` against `tatum` CLI `-f bin` output (and NASM 3.02 for NASM dialect fixtures via existing comparison helpers or checked-in NASM-verified expected bytes) and verify `spans[i].line`/`addr`/`byte_offset`/`len` against the exact emitted byte offsets, including multi-section NASM `align=` zero-padding cases and `%define`/`%rep` macro-expansion line remapping.

## 3. Alternatives and rejection reasons

| Option | Reason for rejection |
| --- | --- |
| A1. Return `LangRunImage`/`SBuf` and expose `ExecCpu`/`LangAsmSpan` directly from `<tatum/tatum_embed.h>` | Leaks internal `src/` headers (`strutil.h`, `lang_asm.h`, `theme.h`) and internal ownership rules (`bytes` per-span `malloc` copies, `SBuf` layout) into a "stable public header"; Emscripten glue would need `-I../tatum/src` and C struct-layout coupling |
| A2. Implement `tatum_embed_assemble` on top of `tatum_run_stream` with `tmpfile()` or `fmemopen` | `fmemopen` is POSIX, not C11 and not native on Windows/MSVC (INV-08); `tmpfile()` touches host filesystem assumptions; `tatum_run_stream` returns only `int` and writes binary to a path or stdout, never returning flat bytes + spans |
| A3. Call `lang_run_image` after prepending `bits`/`org` and pass `syntax` separately | `lang_run_image` hardcodes default `lopt`/`aopt` and skips text preprocessing — NASM `%define`/`%macro`, MASM/ASM86 constructs and dialect lexer flags would diverge from `tatum --syntax=... -f bin` (violates INV-01) |
| A4. Invoke `on_mem_write` immediately inside `mem_put` per byte store | A later failure in the same instruction (or multi-byte partial failure) would emit callbacks for writes that never took effect; repeated writes to the same byte emit intermediate values and bloat WASM→JS boundary crossings. Commit-time coalesced delivery on `EXEC_OK` only is deterministic and minimal |
| A5. Create a parallel `tatum_core` library compiling all sources with new flags, or remove `lineedit.c` from `tatum_util` | Duplicates compilation of the entire assembler and risks symbol collisions if both libraries link into one binary; removing `lineedit.c` from `tatum_util` breaks `tatum-dbg` (`tatum-dbg` links `tatum_asm` → `tatum_util` and needs `lineedit`). Existing TC-423 layered libraries + one thin `tatum_embed` target already exclude `main`/`cli`/`dbg` |
| A6. Silently wrap data accesses at 64 KiB (keep `& 0xFFFF`) even when `mem_size` is larger | Makes VGA `0xB8000` and wide flat 32/64-bit memory unreachable and contradicts caller-configured `mem_size`; bounds-checked flat `[0, mem_size)` with `EXEC_ERR_MEM_RANGE` is explicit |
| A7. Add new `EMxxx` diagnostic codes for C API argument mistakes | Unnecessary generator/prefix churn (`src/diag_codes.def`, `tests/gen_diag_codes.py` `PREFIXES`, regenerated tables/docs) when C API misuse is cleanly represented by the `-1` return code with zeroed result and assembler errors already carry codes (`AS094` etc. for source-level `cpu`/directive mistakes) |

## 4. Negative consequences

- `ExecCpu` grows by embedded write-log storage (~256 × 24 bytes ≈ 6 KiB per `ExecCpu` instance) plus `mem_size`/log-pointer fields. `ExecCpu` is held by value in `Dbg` (`src/dbg.c:68`) — acceptable on native stacks, and the public `TatumEmbedCpu` hides it behind a heap-allocated opaque handle.
- Internal refactors in `lang_run.c`, `preproc.c`, and `lang_obj.c` touch shared pipeline code paths; even though existing CLI behavior must stay byte-identical, they require full Debug **and** Release CTest runs and careful `TatumPragmas`/`LangPool` lifetime review (ADR-0037 pool-last ordering).
- Phase 1 execution remains flat: 16-bit `CS`/`DS` values do not base memory accesses, and 16-bit `IP` wraps at `0xFFFF`. Playground real-mode demos using `DS != CS` or far addresses above 64 KiB must wait for the Phase 2 ADR (or explicitly flatten segments).
- Structured diagnostics report `col = 0` for codes that carry no column (and macro-body positions per ADR-0095), and `line = 0` only for preamble-level or positionless diagnostics — consumers must render these gracefully rather than assuming `line >= 1`.
- Fixed public `text[192]` and `code[8]` field sizes mirror `LangDisasmInsn` and the diagnostic code contract (`<= 5` chars + NUL); changing `text` capacity later is an ABI-visible change to `TatumEmbedInsn`.

## 5. Review triggers

- Owner rejects Phase 1 scope, target name, header path, or write-callback commit semantics → revise `ADR-0281` (while `Proposed`, bump `version` +0.1 per edit batch) and `TC-475` before any implementation code.
- `tatum-playground` requests encoding anatomy (`lang_disasm_internal.h` fields), CPU profile `#UD` gating/`CPUID`, segmented real-mode addressing/A20 (Phase 2), or port/trap/IRQ/cycle hooks (Phase 3) → open a new L2 ADR and card; do not extend `ADR-0281` in place once it is `Accepted` (ADR README §2).
- A need arises for virtual `%include`/`incbin` file loading inside WASM → separate L2 ADR adding a caller-supplied virtual file-read callback (cf. ADR-0241 §5 trigger); Phase 1 default uses no virtual FS and surfaces existing `IO006`/`PP` diagnostics for external file references.

## 6. Basis and sources

- Cross-repo handoff ticket from `tatum-playground` dated 2026-12-28 (Phases 1–3 and non-blocking delivery note §5).
- `src/CMakeLists.txt:7-115,127` (TC-423/TC-442 layered static libraries and executable-only `main`/`cli` sources).
- `src/lang_run.c:242-565,568-660` (`lang_run_text` options/srcmap/outfile flow and `lang_run_image` dialect/option limitations), `src/pipeline.c:58-88,165-187` (two-stage dialect dispatch and `pragmas` cleanup), `src/lang_asm.c:930-970` (`collect_spans` line source and `bytes` copies), `src/lang_asm_output.c:487-491,781` (listing `src_line_of` rule), `src/lang_obj.c:130-169` (`lang_obj_write_bin` and `bin_section_align` padding).
- `src/diag.h:15-21,101,122`, `src/diag.c:265-290` (sink, remap-before-sink, `max_errors` counting), `include/tatum/tatum.h:123-141,202-231` (`TATUM_DIAG_*`, `TATUM_SYNTAX_*`, `TATUMDiagSink`, `tatum_options_init`).
- `src/exec.h:13-104`, `src/exec.c:21-104,213-360,380-460,800-855`, `docs/design-execution-engine.md` §1–§2, §6.2, `docs/adr/0112-execution-engine-scope.md`, `docs/adr/0052-interactive-assembler-frontend.md` (`dbg.c` preamble/span pattern).
- `AGENTS.md` §1, §3 (INV-01/05/06/07/08), §4, §5, §9; `docs/charter.md` §3 Non-goals; `docs/adr/README.md` §1–§4.
