---
title: "x86 Shift and Rotate Instructions: Encoding When the Count Is 1"
doc_id: COMPAT-SHIFT-ONE
version: 0.5
status: Archived
owner: funnyddq
last_reviewed: 2026-12-01
source_of_truth: false
---

# x86 Shift and Rotate Instructions: Encoding When the Count Is 1

## 1. Instruction Semantics versus Machine-Code Encoding

A distinction is needed between **instruction semantics** and **machine-code encoding**.

For example:

``` asm
bits 16
cpu 8086
shl ax, 1
```

has the same core arithmetic semantics as `shl ax, 1` in 32-bit and 64-bit mode: shift `AX` left by 1, the top bit goes into CF, and the low bit is filled with 0.

The difference is the machine-code encoding. The 8086 places special restrictions on the encoding of shift instructions; later x86 processors added an immediate-count encoding.

## 2. Shift Encodings Supported by the 8086

The 8086's shift and rotate instructions have the following encoding forms:

  Opcode       Count source              8086 support
  ------------ ------------------------- ---------------
  `D0 /r`      implicit constant 1, 8-bit operand    supported `D1 /r`      implicit constant 1, 16-bit operand   supported `D2 /r`      `CL`                      supported `D3 /r`      `CL`                      supported `C0 /r ib`   immediate                 not supported `C1 /r ib`   immediate                 not supported

`C0` and `C1` are immediate-count encodings introduced by later processors. So with an 8086 target, a count of 1 must use `D0` or `D1`, never `C0` or `C1`.

## 3. Machine Code for `SHL AX, 1` Compared

### 8086-compatible encoding

``` text
D1 E0
```

-   `D1`: 16-bit operand, shift count implicitly 1.
-   `E0`: ModR/M byte, specifying `SHL AX`.

### Immediate encoding supported by later processors

``` text
C1 E0 01
```

-   `C1`: 16-bit operand, shift count supplied by the following immediate byte.
-   `E0`: ModR/M byte, specifying `SHL AX`.
-   `01`: immediate 1.

Both encodings produce the same result on processors that support them:

  Encoding         Length
  ------------ --------
  `D1 E0`        2 bytes `C1 E0 01`     3 bytes

`D1 E0` is not only 8086-compatible, it is also one byte shorter.

## 4. 32-bit and 64-bit Modes

Modern x86 processors still support the `D0`, `D1` encodings whose count is implicitly 1, and also support the `C0`, `C1` immediate encodings. `D1` is not limited to 8086 mode.

For example:

  Instruction and mode        Machine code example  Note
  ------------------------- --------------- -------------------------------
  `BITS 32`: `shl eax, 1`   `D1 E0`         32-bit operand `BITS 32`: `shl eax, 1`   `C1 E0 01`      another legal encoding `BITS 32`: `shl ax, 1`    `66 D1 E0`      `66` overrides the operand size to 16 bits `BITS 64`: `shl rax, 1`   `48 D1 E0`      `REX.W` selects a 64-bit operand `BITS 64`: `shl rax, 1`   `48 C1 E0 01`   another legal encoding

Note:

-   `66` is the operand-size override prefix.
-   `48` here is the `REX.W` prefix, indicating a 64-bit operand.
-   `D1` and `C1` take the count from different sources, but with a count of 1 the result is the same.
-   On modern processors `D1` is still a legal encoding; it is not 8086-only.

## 5. Historical Differences in `CL` Count Handling

The machine code for `SHL AX, CL` can be identical on the 8086 and on modern processors, but the **rules for handling the count value** differ for historical compatibility reasons.

  Processor                      Shift count handling
  ------------------------------ ---------------------------------
  8086 / 8088                    does not mask `CL` to 5 bits 80286 and later, 16/32-bit operand   the count is masked with `1Fh` 64-bit operand                     the count is masked with `3Fh`

For example:

``` asm
shl ax, cl
```

With `CL = 32`:

-   8086: treated as 32 shifts.
-   80286 and later, 16-bit operand: the effective count is `32 AND 31 = 0`, i.e. no shift at all.

So beyond the encoding form, the actual rule for handling the shift count also differs across processor generations.

## 6. Recommendations for an Assembler Implementation

When implementing a NASM-style assembler, keep the following concepts clearly separate:

1.  **BITS**: determines the default operand size and address size.
2.  **CPU**: determines which instructions and encodings the target processor supports.
3.  **Encoding selection and optimization**: choose a suitable form among the encodings the target processor allows.

For shift and rotate instructions with a count of 1, treat `D0`, `D1` as dedicated encoding forms rather than restricting them to `BITS 16 / CPU 8086`.

> **Tatum's current choice differs from the sentence above, deliberately.** Tatum enables the dedicated count-of-1 form (`n1` suffix, ADR-0010) only in `bits 16`, and keeps `bits 64` bytes completely unchanged (`shl rax, 1` still encodes as `48 C1 E0 01`); the reason is ADR-0012 D1 — "zero change to 64-bit bytes" is a verifiability requirement, and the short form only pays off clearly for 16-bit/8086 targets. This section therefore records "how a general assembler could do it", not "what Tatum should change here"; whether Tatum has a gap is decided by `development-status.md` and ADR-0012.

### Recommended Encodings

  Mode    CPU          Instruction          Machine code
  ------- ------------ -------------------- -----------------------------
  16-bit  8086         `shl ax, 1`          `D1 E0` 16-bit  8086         `shl byte [bx], 1`   `D0 27` 16-bit  8086         `rol ax, 1`          `D1 C0` 16-bit  8086         `shl ax, cl`         `D3 E0` 16-bit  386 and later   `shl ax, 1`          `D1 E0` 32-bit  386 and later   `shl eax, 1`         `D1 E0` 64-bit  x86-64       `shl rax, 1`         `48 D1 E0` or `48 C1 E0 01`

> Note: the 64-bit `shl rax, 1` row gives two legal encodings. If the assembler's encoding policy picks the immediate form it may still emit `48 C1 E0 01`; if it picks the implicit-count-of-1 form it emits the shorter `48 D1 E0`.

### Conclusions

-   `shl ax, 1` has the same core arithmetic semantics on the 8086 and on modern x86.
-   The 8086 does not support the `C0`, `C1` immediate-count encodings, so a count of 1 must use `D0`, `D1`.
-   Modern x86 still supports `D0`, `D1`, and does not require `C0`, `C1` for a count of 1.
-   The assembler should choose based on the target CPU's encoding support, while keeping the encoding-optimization policy separate from the CPU compatibility check.
-   Tatum's landed rule: the dedicated `n1` form applies only in `bits 16` (ADR-0010, ADR-0012 D1), and 64-bit mode is left untouched conservatively.
