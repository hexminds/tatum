---
card_id: TC-364
title: MASM B5 procedure model (PROC params, LOCAL, USES, PROTO, INVOKE)
level: L2
status: Completed
owner: funnyddq
created: 2026-12-15
confirmed: 2026-12-15
completed: 2026-12-15
related_adr: [ADR-0231]
related_inv: [INV-01, INV-06, INV-08]
---

# TC-364 MASM B5 Procedure Model (ADR-0231 B5)

## Goal

Implement the MASM 6.11 procedure model for `--syntax masm` (`-f bin`, 16-bit and 32-bit):

- `name PROC [distance] [langtype] [USES reglist] [, param[:type], ...]`: formal parameter frame-offset binding (`[bp+4]` / `[ebp+8]` etc.), calling conventions (`C`, `STDCALL`, `PASCAL`, `SYSCALL`), `USES` register save/restore, and automatic prologue/epilogue (`push bp`/`mov bp, sp` + `sub sp, local_bytes` and `leave`/`mov sp, bp` + `pop bp` + `ret [n]`).
- `LOCAL var[:type] | var[count][:type], ...`: stack-frame local variable allocation (`[bp-N]` / `[ebp-N]`) inside `PROC`...`ENDP`.
- `name PROTO [distance] [langtype] [, [param]:type, ...]` and `INVOKE target [, arg, ...]` (including `ADDR expr`): prototype registration, argument pushing according to calling convention, stack cleanup for `C`/`SYSCALL`, and `call target`.

## Basis

- `docs/adr/0231-masm-completeness.md` D2 (`B5`): Procedure model (`PROC` parameters, `LOCAL`, `USES`, `INVOKE`, `PROTO`, calling conventions `C`/`STDCALL`/`PASCAL`/`SYSCALL`).
- `docs/adr/0231-masm-completeness.md` D1/D7: MASM 6.11 16/32-bit `-f bin` baseline; `PROLOGUE`/`EPILOGUE` user macros and `INVOKE` floating-point/struct arguments remain out of scope (D7).
- Current state in `src/lang_asm_directive.c`: `PROC` rejects any tokens beyond distance (`AS282`), and `invoke`/`proto`/`local` are rejected by `masm_reject_word` (`AS282`).

## Change Level & Rationale

L2: Changes language-visible behaviour of `--syntax masm` (previously rejected constructs become accepted and emit prologue/epilogue/call-sequence bytes). Covered by Accepted `ADR-0231`; requires `Confirmed` task card before implementation.

## Design Scheme (Required Before Coding)

### 1. Changes and Files

- `src/lang_asm_internal.h`: Add `MasmProcFrame` (calling convention, distance, `USES` regs, params, locals, local byte total, prologue-emitted flag) and `MasmProto` table to `Asm`; declare procedure/proto/invoke helper prototypes.
- `src/lang_asm_masm_proc.c` (new module, added to `CMakeLists.txt`): Implement `PROC` header parsing (`distance`/`langtype`/`USES`/params), `LOCAL` declaration, `PROTO` registration, `INVOKE` codegen (including `ADDR`), and prologue/epilogue byte emission.
- `src/lang_asm_directive.c`: Remove `invoke`/`proto`/`local` from `masm_reject_word`; route `PROC`, `LOCAL`, `ENDP`, `PROTO`, `INVOKE`, and MASM `RET` (when inside an active frame) to the new helpers.
- `src/lang_asm_eval.c` / `src/lang_asm_encode.c`: Resolve active `PROC` parameter and `LOCAL` names as `[bp+disp]` / `[ebp+disp]` memory operands (including `ADDR var` -> `lea` in `INVOKE`).
- `tests/unit/test_lang_asm.c`: Add positive and negative unit tests for `PROC` params, `LOCAL` scalars/arrays, `USES`, `C`/`STDCALL`/`PASCAL`/`SYSCALL`, `PROTO`/`INVOKE`/`ADDR`, and diagnostic errors.
- Docs: Update `docs/syntax-v0.1.md`, `docs/development-status.md`, and `docs/development-log.md`.

### 2. Approach

- **Frame & calling conventions**:
  - Default calling convention when omitted: `STDCALL` in 32-bit, `C` in 16-bit (or `NEAR`/`FAR` return address size: 2/4 bytes in 16-bit, 4 bytes in 32-bit).
  - Parameter offset from `bp`/`ebp`: after saved `bp`/`ebp` (2 or 4 bytes) and return address (2/4/8 bytes). `C`/`STDCALL`/`SYSCALL` push arguments right-to-left (first param at lowest positive offset); `PASCAL` pushes left-to-right (last param at lowest positive offset).
  - `LOCAL` variables are allocated downward from `bp`/`ebp` (aligned to word/dword size, negative offsets); `LOCAL` count is finalized in Pass 1 so Pass 2 emits the exact `sub sp, N` / `sub esp, N` in the prologue (right after the first non-`LOCAL` statement or at `PROC` if no `LOCAL` follows; wait: emitting `sub sp, N` lazily at the first instruction/statement after `LOCAL`s avoids needing to know `N` before `LOCAL` lines in Pass 1, and in Pass 2 `N` is already known from Pass 1).
  - `USES reg1 reg2 ...`: pushed after `mov bp, sp` / `mov ebp, esp` (and `sub sp, N`) in left-to-right order, popped in reverse order before `pop bp` / `pop ebp` at `RET` (or `ENDP` if `RET` is omitted? Per MASM 6.11, `RET` inside `PROC` emits epilogue + `ret [imm16]`; `ENDP` closes the frame scope).
  - `C` and `SYSCALL` use `ret` (caller cleans stack); `STDCALL` and `PASCAL` use `ret imm16` (callee pops `param_bytes`).
- **Scope & resolution**: Active `PROC` frame registers param/local names with their `[bp+disp]` / `[ebp+disp]` base+displacement metadata in `Asm->masm_frame`, checked before global symbols while inside `PROC`...`ENDP` so `mov ax, p1` or `mov local1, 5` encodes as `[bp+4]` / `[bp-2]` without polluting the global symbol table.
- **`PROTO` / `INVOKE`**: `PROTO` stores signature (calling convention + param widths). `INVOKE` validates arg count against `PROTO` (or `PROC`), emits `push` (or `lea eax, ...; push eax` for `ADDR`) in the convention's order, emits `call target`, and for `C`/`SYSCALL` emits `add sp, N` / `add esp, N`.

### 3. Compatibility & Impact

- Existing parameterless `PROC` / `ENDP` (both ASM86 and MASM) without `USES`/`LOCAL`/params emits zero prologue/epilogue bytes, preserving 100% byte-for-byte compatibility with all existing tests and `PCBIOS.ASM`.
- `-f bin` remains the only supported output format for `--syntax masm` until B6.

### 4. Rejected Alternatives & Reasons

- **Rewriting `PROC`/`LOCAL`/`INVOKE` into preprocessor text macros**: Rejected because parameter/local offsets depend on assembly-time `bits 16/32`, `NEAR`/`FAR` distance, and `STRUCT`/`TYPEDEF` sizes from B4, which the preprocessor cannot evaluate.
- **Registering `PROC` params/locals in the global symbol table**: Rejected because identically named parameters/locals across different procedures would collide and leak outside `PROC`...`ENDP`.

### 5. Verification

- `test_lang_asm`: Hand-derived byte checks (against MASM 6.11 encoding rules) for:
  - 16-bit & 32-bit `PROC` with `C`, `STDCALL`, `PASCAL`, `SYSCALL` (prologue, param offsets, `RET` cleanup immediate).
  - `LOCAL` scalars, arrays (`arr[4]:WORD`), and `STRUCT` locals.
  - `USES si di` push/pop order around `RET`.
  - `PROTO` + `INVOKE` (constants, registers, memory operands, `ADDR` local/global) + stack cleanup.
  - Error paths: `LOCAL` outside `PROC`, arg count mismatch in `INVOKE`, unsupported `INVOKE` float/struct arg (`AS282`), unclosed `PROC`.
- Full Debug and Release `ctest` + all doc gates.
