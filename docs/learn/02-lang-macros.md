---
title: The native tatum dialect — the # macro language
doc_id: LEARN-LANG-MACROS
version: 0.4
status: Draft
owner: funnyddq
last_reviewed: 2026-12-28
category: guide
source_of_truth: false
---

# 2. The native `tatum` dialect: `#` macros

> Goal: drive the structured `#`-directive macro language that ships inside the assembler (`--syntax=tatum`, the default). This is a *compile-time* language — it runs before bytes are emitted, builds a statement list, and the assembler then turns that list into machine code.

## 2.0 Watching the macro layer

For `tatum`, the equivalent of a preprocessor listing is `--emit-asm`: it dumps the **statement IR** (normalized assembly) instead of assembling. Use it for every example in this module:

```bash
printf 'bits 64\n#const N = 5\ndb N\n' | tatum --no-config --emit-asm -
```

```text
bits 64
db 5
```

Two rules govern how names flow from the macro layer into assembly, and they explain most surprises:

1. **Normal statements only substitute names** — `db N + 1` with `#const N = 5` becomes `db 5 + 1`; the addition is done later by the assembler, not the macro layer.
2. **`#expr` calls do not fire inside assembly operands** — `db twice(3)` is passed down verbatim and the assembler reports `AS013`. Land the result in a `#const` first.

## 2.1 `#const` — evaluated constants

```asm
bits 64
#const N = 5
db N          ; db 5
db N + 1      ; db 5 + 1  (name substitution only)
```

`#const` stores an `int64` value at definition time; it is not assignable. Use `#expr` when you need parameters.

## 2.2 `#expr` — parameterized values

```asm
bits 64
#expr twice(x) = x * 2
#const v = twice(21)   ; land the call in a #const ...
db v                   ; db 42
```

`#expr` has no `{}` body — the body is `= expr`; `{}` is reserved for statement blocks. Calls live only in *macro-layer expressions* (a `#const`/`#var`/`#if` value). Zero-argument calls are written `NAME()`.

The expression language is C-like (precedence `|| && | ^ & == != = <> < <= > >= << >> + - * / %`, left-associative, no ternary/comma). Equality accepts `==`, `!=`, `=`, and `<>`.

## 2.3 `#var` and assignment

`#var` declares a *mutable* binding; mutation is a plain `name = expr` (no `#var` prefix):

```asm
bits 64
#var i = 0
#while (i < 3) {
  db i          ; db 0, db 1, db 2
  i = i + 1
}
```

Do **not** write `#var i = i + 1` inside the loop: `#var` inside a block creates a *new shadowing* binding (each `{}` block is a scope), so the outer `i` never changes and the loop runs forever (until the iteration cap). Each macro expansion frame also owns an independent `#var` instance.

## 2.4 `#macro`, parameters, and `#local`

```asm
bits 64
#macro loop3() {
  #local top
top: nop
  dec rax
  jnz top
}
loop3()
```

`--emit-asm` shows the fresh label name invented by `#local`:

```text
bits 64
..@1.top : nop
dec rax
jnz ..@1.top
```

`#local` is valid only inside a `#macro` body. Macro parameters can declare a shape category (`value`, `tokens`, `stmt`, `ident`, `reg`, `mem`, `imm`); `reg`/`mem`/`imm` are macro-only shape checks, rejected on `#expr` parameters.

## 2.5 Loops: `#for`, `#while`, `#repeat`

```asm
bits 64
#for (i in 0..8)         { db i }   ; 0..7  (left-closed, right-open)
#for (i in 8..0 step -1) { db i }   ; 8..1
#for (i in 0..8 step 2)  { db i }   ; 0,2,4,6
#for (r in [eax, ebx, ecx]) { push r }
#repeat (3) { db 0xCC }
#while (i < 3) { ... }
```

`#for` accepts three sequence forms: a list literal `[a, b, c]`, a range `a..b` (integers, default step `+1`), and a `tokens` parameter (split at top-level commas). `#break` / `#continue` act on the innermost loop; `#return` ends the current macro.

## 2.6 Conditionals and feature probing

```asm
bits 64
#const FEATURE = 1
#if (FEATURE == 1) {
  db 0xAA
} #elseif (FEATURE == 2) {
  db 0xBB
} #else {
  db 0xCC
}
```

Conditions must be parenthesized; write `#elseif`, never `#else if`. There is no `#ifdef`/`#ifndef` — use `defined(name)` and `is_macro(name)`:

```asm
#if (defined(FEATURE)) { db 1 } #else { db 2 }
```

## 2.7 `#assert` and the builtin tiers

`#assert` is the zero-byte gate for layout invariants and for the builtins that only exist once assembly state is present:

```asm
bits 64
#assert (__BITS__ == 64, "must be 64-bit")
```

Under `bits 32` this reports `EX071: assertion failed: must be 64-bit` (assertions are checked at assembly time — `--emit-asm` does not evaluate them).

Builtins come in three tiers:

- **Tier A (expansion-time, no assembler state):** `defined`, `is_macro`, `is_reg`/`is_mem`/`is_imm`, `is_label`, `op_size` (bits), `reg_class`, `reg_id`, `is_mnemonic`, `is_segment_register`, `has_isa`, plus the string constants `__FILE__`, `__LINE__`, `__ARCH__` (`"x86"`), `__ENDIAN__` (`"little"`), `__ABI__`, `__FORMAT__`.
- **Tier B (assembly-time):** `__BITS__`, `__SECTION__`, `__CPU__`, `__ORG__`, `__SECTION_FLAGS__`, `__SECTION_TYPE__`, `__SECTION_BITS__`, `cpu_has`.
- **Tier C (layout-time, `#assert` only):** `sym_kind`, `sym_type`, `sym_bind`, `sym_vis`, `sym_global`, `section_of`, `sym_offset`, `sym_common_size`, `sym_common_align`, `sym_private_extern`, `__SECTION_ALIGN__`, `__SECTION_SIZE__`.

Tier B/C names used at expansion time report `EX069`; a Tier C name or a string value outside `#assert` reports `EX070`.

## 2.8 `#include` and `#import`

`#import "path" as alias` loads another `lang` file as an isolated compile-time module. Given `lib.ttm`:

```asm
#const MASK = 0xFF
#expr double(x) = x * 2
#macro emit_pair(hi, lo) { db hi, lo }
```

```asm
bits 64
#import "lib.ttm" as os
db os::MASK          ; db 255
#const d = os::double(21)
db d                 ; db 42
os::emit_pair(1, 2)  ; db 1 , 2
```

Imported files must be declaration-only (no instructions/labels/state directives); exports are its top-scope `#const`/`#expr`/`#macro` (`#var` stays private); the alias resolves in lexical scope and the macro runs with the defining file's top scope as its parent. `#include` does plain textual inclusion.

## 2.9 Identifier synthesis and compile-time strings

`#ident(...)` and `#sym(...)` build a name at the point where a statement needs
one, and a double-quoted string is a compile-time value:

```asm
#macro dispatch_table(n: value) {
    #for (i in 0 .. n) {
        dq #ident(entry, i)
    }
}

#const MAJOR = 1
#const MINOR = 2
#const BANNER = "tatum v" + str(MAJOR) + "." + str(MINOR)
db BANNER, 0
```

- `#ident(...)` is hygienic (`..@<expansion-number>.<parts>`, the `#local` namespace) and may only be used inside a `#macro` body; `#sym(...)` is the explicit public form (`<parts>`, no prefix) and may also be used at top level.
- Parts are substituted through the current scope and must each be one identifier or one non-negative integer; the first part must be an identifier. Anything else reports `EX073`.
- A double-quoted string is a compile-time string value: `+` concatenates, `==`/`!=` compare byte-wise, and `str()` / `hex()` / `strlen()` / `substr()` operate on it. Mixing it with an integer reports `EX074`.

## 2.10 Experiments

1. Re-run §2.2 but write `db twice(21)` directly and read the `AS013` diagnostic, then fix it with a `#const`.
2. Change the §2.6 example to `#const FEATURE = 2` and confirm the `#elseif` branch wins.
3. Take the §2.3 loop and reintroduce `#var i = i + 1` to see the iteration-cap diagnostic, then fix it.
4. Write a macro that generates a 256-entry jump table using `#for` + `#repeat`, and inspect it with `--emit-asm`.
5. Use `#assert (__SECTION_SIZE__ == 8, "size check")` after emitting 8 bytes and confirm it passes/fails as you change the count.
6. Turn the §2.9 jump table into an exported ISR table with `#sym(isr_, i)` and check the emitted names with `--emit-asm`.

Authoritative detail: [`syntax-v0.1.md`](../syntax-v0.1.md) §3–§9.

Next: [03-preproc-macros.md](03-preproc-macros.md) — the `%`-directive text macro preprocessor.