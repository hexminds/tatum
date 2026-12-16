---
title: "Lang `#macro` expansion-chain pool and traceback propagation into asm diagnostics, listings, and debug line tables (L2)"
adr_id: ADR-0242
version: 0.1
status: Proposed
owner: funnyddq
last_reviewed: 2026-12-17
category: decision
source_of_truth: true
---

# ADR-0242 Lang `#macro` expansion-chain pool and traceback propagation into asm diagnostics, listings, and debug line tables (L2)

- **Status**: Proposed (awaiting user approval before the P27-M2 task card is created)
- **Date**: 2026-12-17
- **Scope**: `--frontend=lang` only (`src/lang_ir.{h,c}`, `src/lang_exec_internal.h`, `src/lang_exec.c`, `src/lang_exec_macro.c`, `src/lang_asm.c`, `src/lang_asm_output.c`, `src/dwarf.c`, `src/codeview.c`, `src/lang_run.c`, tests). Does not change `--frontend=asm`/`--frontend=preproc` behaviour, `--emit-asm`, CLI options, diagnostic code allocation, or generated object bytes (except `-g` line numbers for `lang` macro-expanded statements).
- **Related**: `docs/plan/roadmap.md` §17 P27-M2, ADR-0063 / ADR-0064 / ADR-0106 (`%line` source positions and expansion chains), ADR-0098 (`PP105` definition-site note), ADR-0095 (single source-position criterion), ADR-0037 / ADR-0038 / ADR-0039 (text pool, slice aliasing, error recovery), ADR-0070 / ADR-0071 (two listing kinds and assemble pipeline), ADR-0099 / ADR-0101 (`-g` DWARF/CodeView line tables), ADR-0241 (`#include` / `#import` file attribution).

## 1. Background and problem

`--frontend=lang` expands `#macro` calls while executing the parsed AST in `lang_exec`. Each call pushes a `CallFrame` (`name`, call `file`/`line`/`col`, `is_expr`) onto `Exec.stack`; the macro body is executed inline and its statements are appended directly to `LangIr` through `exec_raw`. When `lang_exec` returns, `Exec.stack` is freed. `LangIrStmt` retains only `file`, `line`, `col` of the statement inside the macro body (plus an `owned` flag) — no macro identity, call site, definition site, or enclosing chain survives into the assembly stage.

That creates three concrete gaps, all on the same data path:

1. **Assembly-stage diagnostics lose the expansion traceback.** Diagnostics raised during `lang_exec` (e.g. `EX007` inside a macro body) call the trace hook `exec_trace`, which appends `EX015` notes (`in expansion of #macro '<name>'`) at each call frame. Diagnostics raised later by `lang_asm` (e.g. `AS023: value 300 out of range for db` for `#macro emit(v) { db v }` called with `emit(300)`) have no access to `Exec.stack` and report only the macro-body location `m.tasm:2:5` with no call-site or definition-site notes. By contrast:
   - NASM 3.02 for the equivalent `%macro` prints the warning at the invocation line plus `... from macro 'emit' defined here` at the definition line;
   - tatum's own `--frontend=asm` path (preproc emits `%line ... "#at" ... "#def" ...`) already carries a `LangSrcMap` mark whose `defs` produce `PP105` definition notes during assembly, and whose `chain`/`ats` were added by ADR-0106.
2. **`-l` listings of `lang` macro expansions show no chain.** For `%line`-marked input, `render_listing` prints `  ; <- %m (a.asm:12) <- @2/5` after the source column (ADR-0063 / ADR-0064 / ADR-0106 D1). Native `lang` input has no `%line` markers, so `LangSrcMap` is empty and `lang` macro-expanded statements are listed with only the macro-body line and no chain; there is no way to see which call produced the line without re-running a two-stage `--line-markers` pipeline (which does not exist for `lang` `#macro` in the first place).
3. **`-g` line tables attribute macro-expanded code to the macro body.** DWARF `emit_line` and CodeView `f2 LINES` consult `sp->line` (the statement's line inside the macro body) and only override it via `LangSrcMark.src_line`; with no `%line` mark the debugger sees the definition-body line, and if the macro was defined in another file the statement's `line` belongs to the defining file while the line table's single `name` entry is the primary input.
4. **Cross-file macro definitions misattribute `file`.** `call_macro` never switches `ex->file` to the macro definition's file. A statement emitted by a macro defined in file A but called from file B is stored with `file = B` and `line/col` from A's body. The same issue affects exec-stage diagnostics in cross-file/imported macros.

`LangSrcMap` / `LangMacroDefs` / `LangMacroAts` cannot be reused as the primary carrier: they are built from textual `%line` directives produced by `preproc`, and `lang` macro expansion produces no such text. Yet the two must coexist, because `--frontend=lang` accepts input containing literal `%line` markers (ADR-0095 fallback in `lang_exec`), and `--frontend=asm` feeds preprocessed `%line`-bearing text through the same IR/assembler path.

## 2. Decision

Add a **native expansion-chain pool** to `LangIr`: `lang_exec` records one `LangExpNode` per active `#macro` invocation and stamps each emitted `LangIrStmt` with an `exp_id`; `lang_asm` diagnostics, `render_listing`, and the `-g` line-table emitters consume that pool. The existing `%line` `LangSrcMap` remains authoritative whenever a matching mark with macro metadata exists.

### D1 `LangExpNode` / `exp_id` pool on `LangIr` (created by `lang_exec`)

```c
typedef struct {
    const char *name;       /* macro name, interned in LangPool */
    const char *call_file;  /* call-site file (ex->file at call), interned */
    int call_line, call_col;
    const char *def_file;   /* file containing the #macro definition, interned */
    int def_line, def_col;  /* #macro header statement line/col */
    int parent;             /* enclosing node's exp_id; 0 = top level */
} LangExpNode;

typedef struct {
    LangExpNode *v;
    size_t n, cap;
} LangExpPool;
```

- **`exp_id` encoding**: `LangIrStmt.exp_id == 0` means "not from a macro expansion". Non-zero ids identify pool nodes in a 1-based id space (`parent == 0` = top-level). Choosing `0` as the default keeps `memset`/`{0}` initialisation safe for `LangIrStmt`; all existing `lang_ir_push*` functions initialise `exp_id = 0` (the two call sites in `exec_raw` use new `*_exp` variants or an equivalent setter to stamp the active id).
- **Pool ownership**: the node array is owned by `LangIr` and freed in `lang_ir_free`; `lang_ir_init` clears it. All strings are interned in `LangPool` (ADR-0037) and borrowed, so the pool must outlive the `LangIr` exactly as token text and `LangSrcMap` strings do. `LangIr` grows by one pointer/size/cap trio (`exp_pool`).
- **Node creation**: `call_macro` appends one node after `push_frame` succeeds (for both unqualified and `alias::macro(...)` calls) with `parent = ex->exp_cur`, then sets `ex->exp_cur = id`; all exits restore the saved `ex->exp_cur` before `pop_frame`. `#expr` frames are not recorded: expressions never emit IR statements, and exec-time traceback for `#expr` remains the existing `exec_trace` path.
- **Shared nodes**: statements emitted while a macro body executes (including statements emitted by nested control flow `#if`/`#while`/`#repeat`/`#for`) all get the innermost active id; walking `parent` yields inner-to-outer frames. One node per invocation (not per statement) keeps memory proportional to macro invocations rather than expanded lines.
- **Call/definition coordinates**: `call_file`/`call_line`/`call_col` come from the macro call statement (the same values passed to `push_frame`, taken from the caller's `ex->file`). `def_file` is captured when `register_macro` runs (`ex->file` at registration — during `#include`/`#import` execution `ex->file` is the child/imported path, so imported macros point at the imported file). `def_line`/`def_col` are the `#macro` header `LangStmt`'s existing `line`/`col`. `MacroDef` gains `const char *def_file`.
- **Definition-file execution context**: `call_macro` saves `ex->file`, sets it to `m->def_file` for the duration of the body, and restores it on every exit. Statements emitted by the macro body therefore carry the definition file (and `#include` inside the body still switches to the included file and restores back to the definition file). The `CallFrame` has already captured the caller file, so `EX015` call sites stay on the caller.
- **No IR text change**: `lang_ir_render` (`--emit-asm`) output is unchanged; the pool is metadata alongside statements.

### D2 Propagation into `lang_asm` diagnostics (no new diagnostic codes)

- **Active-node binding**: add a thread-local hook in `lang_ir` mirroring the existing `lang_srcmap_set_active` pattern: `lang_exp_set_active(const LangIr *ir, int exp_id)` and `lang_exp_trace()`. `asm_pass` (`src/lang_asm.c`) binds `ir->v[i].exp_id` around each statement dispatch (both passes and all branch-relaxation rounds) and clears it before returning / on early exits; `lang_asm_assemble` leaves it clear on all exits, and `lang_run`'s cleanup clears it alongside `lang_srcmap_set_active(NULL)`.
- **Trace hook**: `lang_run` installs one assembly-stage trace hook (replacing the direct `lang_macro_defs_trace`) that runs the existing `%line` `lang_srdefs_trace()` and then, if no active `LangSrcMark` carries macro metadata (`in_macro`, `chain`, or non-empty `defs`), `lang_exp_trace()`. While emitting these notes the diagnostic remap hook is temporarily detached (same technique as `lang_srdefs_trace`), because pool coordinates are already source coordinates.
- **Notes produced for an active node chain**:
  - call frames, **inner → outer** (matching `exec_trace`): `EX015` note `in expansion of #macro '<name>'` at `call_file:call_line:call_col`;
  - definition sites, **outer → inner** (matching `pp_defs_trace_rev` / `lang_srdefs_trace`): `PP105` note `from macro '<name>' defined here` at `def_file:def_line:0`.
  - The diagnostic's own primary location is unchanged: it still points at the offending statement's location inside the macro body (now with the correct definition file from D1). This keeps exec-stage and asm-stage diagnostics consistent for the same `lang` source and avoids changing existing primary positions.
- **Coverage boundary**: diagnostics emitted while a statement is being processed carry notes — token/operand/encoding/value errors (`AS*`, `SY001`, etc.), nested `times` bodies, and relaxation-round diagnostics. Whole-pass diagnostics emitted after the statement loop with no live statement (e.g. `AS238` non-convergence, `asm_validate_decls` declaration checks, ROM size checks) have no active node and keep their current output. Assembly invoked directly from unit tests without pool nodes is unaffected.

### D3 `-l` listing propagation

In `render_listing` (`src/lang_asm_output.c`), when a statement has no matching `%line` mark and `s->exp_id != 0`, append the expansion chain to the first byte row after the source column using the same placement as the existing `; <- ` suffix:

```
  ; <- #emit (main.tasm:4)
  ; <- #inner (main.tasm:8) <- #outer (main.tasm:3)
```

- Format mirrors ADR-0106 D1: frames are rendered **inner → outer**, each as `#<name> (<call_file>:<call_line>)`; `#` marks a `lang` `#macro` frame (paralleling the `%` prefix for preproc `%macro` frames), and the chain is capped at 8 rendered levels with a trailing ` <- ...` (the pool itself keeps the full chain, used by diagnostics).
- Base row line/file stay the statement's own coordinates (definition file and macro-body line from D1), so the listing shows both where the code is written and where it was invoked. If a matching `LangSrcMark` exists, it remains authoritative for row file/line as today; its chain is used when non-NULL, and only a mark with no chain falls back to the pool chain.
- Symbol-table and cross-reference sections keep using statement coordinates as today (no chain column); references/definitions inside `lang` macro bodies therefore report the macro-body line and a meaningful source column (unlike textual preproc expansion where `src_in_macro` clears the column).

### D4 `-g` line-table propagation

Add a single resolver in `lang_ir` — `int lang_ir_debug_line(const LangIr *ir, size_t stmt_index)` — and route both debug emitters through it (pass the `LangIr` instead of only `&ir.srcmap` to `dwarf_emit_elf` / `dwarf_emit_macho` / `codeview_emit_win`):

1. if a matching `LangSrcMark` has `src_line > 0`, return `mk->src_line` (existing `%line` behaviour, unchanged);
2. else if `s->exp_id != 0`, return the **outermost** node's `call_line` (the original invocation line in user code);
3. else return `s->line`.

Rationale for the outermost call line: DWARF/CodeView line tables map an address to one source line; mapping macro-expanded code to the user's invocation line matches the existing `%line` convention (`src_line` for macro-body markers is the call line) and lets a debugger step to the call the user actually wrote. `LangAsmSpan.line` keeps the raw IR line (so `tatum-dbg` and the spans contract are unchanged); only the `-g` emitters resolve. No new debug sections are introduced (no DWARF `.debug_macro` / CodeView macro records); the object file entry remains the single `name` file as today, so a call site in a non-primary file contributes only its line number.

### D5 Compatibility, precedence, and invariants

- **`%line` precedence**: `LangSrcMap` marks produced by preproc remain authoritative for coordinates, listing chains, and `PP105` notes whenever present with macro metadata; the pool is the native mechanism when no such mark exists (pure `--frontend=lang`). Mixed input uses mark coordinates and avoids duplicate notes; if a mark has no chain, listing falls back to the pool chain.
- **Unchanged surfaces**: `--frontend=asm` / `--frontend=preproc`, `--emit-asm`, `-M`, CLI options/help/`--show-config`, diagnostic codes (reuse `EX015`/`PP105`; no `src/diag_codes.def` or `docs/diagnostics.md` change), and bind/binary artifact bytes without `-g`. With `-g`, only line-table line numbers for `lang` macro-expanded spans change.
- **Exec-stage change**: `ex->file` now points to the macro definition file inside macro bodies, so exec-stage diagnostic file attribution and relative path resolution for `#include`/`#import` inside a macro body use the defining file. This is the intended correction of the cross-file misattribution; existing tests covering macro diagnostics must be checked for the corrected file.
- **Struct/lifetime**: `LangIrStmt` gains `int exp_id`, `LangIr` gains `LangExpPool`, `MacroDef` gains `def_file`; all are private engine structs (public `include/tatum/tatum.h` is untouched). No new allocation lifetime complexity: nodes live with `LangIr`, strings with `LangPool`.

## 3. Alternatives and reasons for rejection

| Option | Reason for rejection |
| --- | --- |
| Keep `Exec.stack` transient and emit traceback notes only during `lang_exec` | `lang_asm` runs after `lang_exec` returns; encoding/value/symbol errors and `-l`/`-g` consumers have no access to the stack, which is exactly the missing half of the traceback |
| Copy a formatted chain string into each `LangIrStmt` | Duplicates text per statement, cannot reconstruct structured call/def coordinates or the outermost call line for `-g`, and bloats IR for loop/macro-heavy sources that emit many statements per invocation |
| Re-run a textual `%line` preprocessing pass between exec and asm | Requires serializing AST/IR back to text and re-lexing, loses token ownership/slice guarantees (ADR-0038) and mixes the two independent front ends; native structured nodes are smaller and exact |
| Derive macro chain from `(file, line)` lookup in a side map | One source line/statement can be instantiated by different call sites and multiple invocations; mapping is ambiguous without a per-statement id |
| Change the primary diagnostic location to the outermost call site (NASM style) | Would diverge from existing `lang` exec-stage diagnostics (body position + `EX015` notes) and discard the body column; addition of notes is strictly more informative |
| Encode call/def stacks in DWARF `.debug_macro` / CodeView macro records | Cross-format and toolchain-heavy (DWARF5 macro sections, new CodeView records), beyond a line-table propagation batch; deferred as a separate decision if needed |
| Force `%line` markers for `lang` macros by generating them from exec | Would create a second textual representation and require `lang_run` to route through marker parsing again; the pool feeds diagnostics/listing/line-table directly with no text round-trip |
| Always concatenate `%line` chain and pool chain in mixed input | Produces contradictory/duplicated chains for the same statement; explicit `%line` precedence is deterministic and preserves existing goldens |

## 4. Consequences

**Positive**

- Assembly-stage errors from `lang` macro expansions report the same call-site `EX015` chain and `PP105` definition notes as exec-stage errors and as NASM/`--frontend=asm`, while keeping the offending body location as the primary diagnostic.
- `-l` listings of native `lang` sources show the `#macro` expansion chain with per-level call files/lines without needing a two-stage `--line-markers` flow.
- `-g` DWARF/CodeView line tables map macro-expanded code to the invocation line in user code, consistently across ELF/Mach-O/CodeView.
- Cross-file and `#import`ed macros attribute generated statements/diagnostics to the defining file, fixing a latent file-attribution mismatch.
- One node per invocation with parent links is compact and structured; all existing `LangIr` consumers that do not care about expansion metadata are unaffected.

**Negative**

- `LangIrStmt` grows by one `int` and `LangIr` gains a pool; one `LangExpNode` is allocated per `#macro` invocation even if the body emits no statements (a macro-heavy project's invocation count adds memory proportional to expansions; M5's expansion-node/statement cap remains the place to bound runaway growth).
- Listing chains cap at 8 rendered levels and diagnostics print the full chain, so deeply nested macro errors produce longer note output; listing/symbol/xref sections do not gain a chain column.
- Only diagnostics emitted while a statement is active get notes; post-pass diagnostics (`asm_validate_decls`, relaxation convergence, ROM checks) do not, and `SY002` previous-definition notes do not carry the previous statement's chain.
- `-g` file tables remain single-entry (`name`), so a macro invocation in a non-primary source file contributes its line number but not its file path; there are no macro info sections in debug output.
- `ex->file` switching inside macro bodies changes exec-stage diagnostic and relative `#include`/`#import` resolution paths for macros defined in included/imported files (behaviour change, intended as a correctness fix).
- Mixed `%line` + `#macro` input prefers `%line` metadata; the pool's chain is only a fallback where the mark has none.

## 5. Review triggers

Re-evaluate this decision when any of the following holds:

- Users or IDE/debugger integration need macro call/def records embedded in `-g` objects (DWARF `.debug_macro` / CodeView macro records), or multi-file debug line tables are implemented.
- Post-pass validation diagnostics for macro-defined declarations become a recurring source of confusion and need per-declaration `exp_id`/file recording in `Asm`.
- The expansion pool's per-invocation memory or listing chain length becomes a reported problem (or M5 expansion limits land) → consider lazy node creation per emitting invocation or a shared chain-node arena.
- Mixed `%line` and native `#macro` inputs become common enough that users need both chains simultaneously rather than `%line` precedence.
- Symbol/xref sections are required to show macro origin; then extend the symbol/xref records with `exp_id` and a chain suffix.

## 6. Basis

- `docs/plan/roadmap.md` §17 P27-M2 row (scope: `LangIrStmt` expansion-chain pool, propagation to `lang_asm` diagnostics, `-l` listings, `-g` line tables alongside `%line` `LangSrcMap`).
- `src/lang_ir.h` / `src/lang_ir.c`: `LangIrStmt`, `LangSrcMap`/`LangSrcMark`, `LangIr`, `lang_ir_push*`, `lang_srcmark_parse`, `lang_srdefs_trace` (`PP105`, remap-detach technique).
- `src/lang_exec_internal.h`, `src/lang_exec_macro.c`: `Exec.stack`/`CallFrame`, `push_frame`/`pop_frame`, `exec_trace` (`EX015`, `EX058`), `register_macro`, `call_macro` (`home_scope`, `ex->file`); `src/lang_exec.c`: `exec_raw` IR pushes, `exec_include`/`exec_import` file switching; `src/lang_exec_expr.c`: `eval_call` `#expr` frames.
- `src/lang_asm.c`: `asm_pass` per-statement `a->file` switch, `collect_spans`, `lang_asm_assemble`; `src/lang_asm_output.c`: `render_listing`, `; <-` chain suffix, `src_line_of`/`src_in_macro`; `src/dwarf.c`: `emit_line`; `src/codeview.c`: `codeview_emit_win` `f2 LINES`; `src/lang_run.c`: `lang_diag_remap`, trace-hook wiring, debug emitter calls; `src/diag.c`: `diag_set_trace`/`diag_set_remap`.
- ADR-0063 / ADR-0064 (`%line` source positions and chain fields), ADR-0098 (`#def`/`PP105`), ADR-0106 (`#at` call sites, listing chain rendering), ADR-0095 (source position criterion), ADR-0241 (`#include`/`#import` file attribution), ADR-0037 / ADR-0038 / ADR-0039 (pool, slice aliasing, recovery).
- Observed behaviour: NASM 3.02 on `%macro emit 1 / db %1 / %endmacro` with `emit 300` reports the warning at the invocation line plus `... from macro 'emit' defined here`; current tatum `--frontend=lang` on `#macro emit(v) { db 300 } / section .text / emit(1)` reports only `AS023` at the macro-body line with no notes, and `-l`/`-g` reflect the macro-body line without a chain, while `--frontend=asm` with `%line` markers yields `PP105` and `; <- %m (file:line)`.
