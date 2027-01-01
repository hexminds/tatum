---
card_id: TC-503
title: Fix two TinyCC C11 warnings in link_ehframe.c and lang_obj_macho.c
status: Done
level: L0
zone: green
created: 2026-12-31
updated: 2026-12-31
owner: funnyddq
related_adr: []
related_fr: []
related_inv: [INV-05, INV-08]
source: .ai/inbox/2026-12-31-matum-to-tatum-tinycc-s2-results.md
---

# TC-503 — Fix two TinyCC C11 warnings

## Goal

Process the two `matum` handoff notes (`2026-12-31-matum-to-tatum-tinycc-bootstrap.md` and
`2026-12-31-matum-to-tatum-tinycc-s2-results.md`) by fixing the two genuine TinyCC `0.9.28rc`
warnings reported during the S2 full-chain build (`tatum` + `tatum-link` 109/109 compiled and
linked with `-DTATUM_STATIC_LINK=OFF`).

## Design Plan

1. **Changed files**:
   - `src/link/link_ehframe.c`: add `#include <stdlib.h>` so `free()` has an explicit prototype.
   - `src/lang_obj_macho.c`: cast `body[i]` to `(const char *)` in the ternary expression passed to
     `sbuf_putn()` to match `s->bytes.data` (`char *const`).
2. **Approach**: minimal L0 C11 conformance fixes. Keep `body` typed as `unsigned char **` in
   `src/lang_obj_macho.c` so the PC32 little-endian read/write byte arithmetic stays unsigned.
   Do not modify `CMakeLists.txt` or `TATUM_STATIC_LINK` default in this card (optional item left
   for explicit decision).
3. **Compatibility & impact**: zero behavioral, byte-output, API, or CLI change. No Golden impact.
4. **Rejected alternatives**:
   - Changing `body` from `unsigned char **` to `char **`: rejected because it would require casts
     on the byte reads at lines 336–339 to avoid signed char promotion.
   - Changing `TATUM_STATIC_LINK` default for `TinyCC` in `CMakeLists.txt`: deferred, as it is an
     optional build-configuration change outside the L0 warning fix scope.
5. **Verification**:
   - `python tools/format.py src/link/link_ehframe.c src/lang_obj_macho.c`
   - `python tools/build.py -c both --test` (Debug and Release ctest)
   - `python tools/verify.py --gates-only`
   - Note: TinyCC `0.9.28rc` re-check on Ubuntu/Linux is reported back to `matum` since this host
     is Windows without `tcc`.

## Whitelist

- `src/link/link_ehframe.c`
- `src/lang_obj_macho.c`
- `docs/operations.md`
- `docs/zh-Hans/operations.md`
- `.ai/task-cards/TC-503-tinycc-c11-warnings.md`
- `.ai/sessions/SESSION-20261231-02.md`
- `.ai/STATUS.md` (generated)

## Actual Changes / Deviations

- Applied the two C11 warning fixes and documented `-DTATUM_STATIC_LINK=OFF` for TinyCC builds in
  `docs/operations.md` (v0.69 → 0.70) and its `docs/zh-Hans/operations.md` mirror.
- Did not change the `CMakeLists.txt` default for `TATUM_STATIC_LINK`.
