---
title: Accept the .nolist modifier and make single-line macro redefinition and %undef of an undefined macro silent
adr_id: ADR-0040
version: 0.4
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-13
source_of_truth: true
---

# ADR-0040 Real-corpus alignment: the `.nolist` modifier and two kinds of surplus warnings

- **Status**: Accepted (the user chose "fix .nolist + warnings" after the real-corpus report on 2026-11-19)
- **Date**: 2026-11-19
- **Scope**: `src/preproc.c` (`handle_macro_def`, `handle_define`, `handle_undef`, and the single-line macro definition sites); the contract doc [`keywords.md`](../keywords.md) §3, §4
- **Related**: the real-corpus report §5 in [`../comparison/libjpeg-turbo-corpus-2026-11.md`](../comparison/libjpeg-turbo-corpus-2026-11.md); TC-041

## 1. Background and problem

End-to-end diffing against libjpeg-turbo's SIMD assembly (91 files / 36,881 lines, one set each for 32/64-bit) shows that **all** 71 independently assemblable files produce no output at all: `jsimdext.inc` has 9 occurrences of `%imacro … 1.nolist`, and Tatum hits `.nolist` right after the parameter count and reports `unexpected token after parameter count`. The whole translation unit therefore emits not a single line, and until that gap is fixed it is impossible to judge whether the rest of the semantics are correct (report §4.1).

The same corpus also exposes two kinds of deviations that **only add noise and do not affect output**, 106 occurrences in total:

| Form | Tatum | NASM 3.02 |
| --- | --- | --- |
| `%undef PIC` (`PIC` was not defined) | `warning: macro 'PIC' is not defined` | silent |
| `%define mmA xmm0` redefinition | `warning: macro 'mmA' redefined` | silent |
| `%define __FILE__ "user"` overriding a predefined macro | `warning: macro '__FILE__' redefined` | silent |

`%undef` on an undefined macro is the standard step of the "make sure it is undefined, then `%ifdef`" idiom, and `%define` redefinition is the usual "swap one alias per register group" technique. Real projects that build with "warnings are errors" get blocked by these two outright, and the noise buries real errors.

## 2. Decision

Change all three together, all in the `preproc` front end, with the single criterion "match NASM 3.02's default behavior":

- **D1 Accept and ignore `.nolist`**. After the parameter count (or `MIN-MAX` range) of `%macro`/`%imacro`/`%rmacro`/`%irmacro`, one `.nolist` token is allowed; it is removed from the token stream at parse time and has no semantics. Position per NASM syntax: immediately after the count/range, before the default list (`%imacro ALIGNX 1-2.nolist 0xFFFF`). Only **one** is accepted; a second `.nolist` still errors with `unexpected token`.
- **D2 Single-line macro redefinition is silent**. Single-line (`MK_*`, not multi-line) macros like `%define`/`%idefine`/`%xdefine`/`%defstr`/ `%strcat`/`%strlen` do not warn when replacing an old definition; the new one takes effect.
- **D3 `%undef` of an undefined macro is silent**. When the target exists in neither namespace, no warning and no error.

What stays the same: **multi-line** macro redefinition still warns (NASM also warns, `-w+pp-macro-redef-multi`), `%unmacro` of a nonexistent multi-line macro still warns, and `%assign`'s silent semantics stay unchanged.

## 3. Alternatives and why they were rejected

| Option | Why rejected |
| --- | --- |
| Ignore any `.xxx` modifier after the parameter count | Typos (`.nolst`) would be silently swallowed, giving up the diagnostic; NASM only recognizes `.nolist` |
| Add the `-w`/`-Werror` switches first and keep the warnings by default | `-w` is an entire unimplemented subsystem (T8); introducing switches just for three warnings would fork "default behavior" long-term, and real projects' default builds would still fail |
| Only strip `.nolist` from the corpus (`patch_nolist.py`) | That is a measurement aid, not a fix: any project using this NASM 3.x form could not get in |
| Keep the warning only for predefined-macro redefinition | NASM is also silent for `%define __FILE__ "user"` (measured); keeping it would contradict the "match NASM" criterion itself |

## 4. Consequences

**Positive**

- The libjpeg-turbo corpus goes from **0/71** to **71/71** byte-identical sections with no corpus edits; the material becomes a repeatable acceptance baseline from here on (`tools/corpus/`).
- Warnings on that corpus drop from 106 to **0**; real errors are no longer buried.
- No new CLI contract, no switches introduced; `-w` stays reserved for T8's unified design.

**Negative**

- A mistyped single-line macro name is now silently overwritten with no hint; it only surfaces at expansion time as `undefined symbol` or a wrong value.
- A misspelled `%undef` is likewise silent. Mitigation: multi-line macros and `%unmacro` still warn; a wrong `%undef` is usually followed immediately by an expansion failure.
- Contrary to the "warn as much as possible" intuition, `keywords.md` must record this as **deliberate NASM alignment**, otherwise later maintainers will treat it as a bug and revert it.

## 5. Review triggers

- When `-w`/`-Werror` (T8) is introduced, revisit the default tier for these three.
- When NASM changes the default warning policy for these three (rerun `tools/corpus/` after a NASM upgrade to observe).
- When a case appears that relies on the "redefinition warning" to catch a real defect.
