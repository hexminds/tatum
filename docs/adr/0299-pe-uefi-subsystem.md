---
title: "PE UEFI subsystem values for tatum-link --subsystem (L2)"
adr_id: ADR-0299
version: 0.1
status: Accepted
owner: funnyddq
last_reviewed: 2026-12-30
source_of_truth: false
---

# ADR-0299 PE UEFI subsystem values for `tatum-link --subsystem` (L2)

- **Status**: Accepted (2026-12-30; owner approved via AskUserQuestion "批准并落地")
- **Date**: 2026-12-30
- **Scope**: Extend the `tatum-link --subsystem` name set in `src/link/link_main.c` with the
  three PE UEFI subsystem values (`efi_application`, `efi_boot_service_driver`,
  `efi_runtime_driver`), and update the `--help` text and linker manual tables. No change to
  the PE writer, import resolution, relocation policy, default subsystem, image base or any
  diagnostic code.
- **Related**: `matum` handoff `MATUM-NP07-pe-uefi-subsystem` (matum `ADR-0031` / NP-07),
  `ADR-0219` (linker introduction, PE32+/PE32 output), `ADR-0280` (PE `--reloc` and
  RELOCS_STRIPPED policy), `docs/reference/tatum-link.md` §1/§3.3, `TC-499`, INV-01, INV-07.

## 1. Context and problem

`matum` (`ADR-0031`, NP-07: `--target=uefi`) needs `tatum-link` to link AMD64 COFF objects
into a zero-host-dependency PE32+ `.efi` image: entry `EfiMain`, `Subsystem = 10`
(`IMAGE_SUBSYSTEM_EFI_APPLICATION`). Today `--subsystem` accepts only `console` (`3`) and
`windows` (`2`); `--subsystem efi_application` reports `LK009: unknown subsystem
'efi_application'` and exits 2 (`src/link/link_main.c:573-582`).

The Microsoft PE Format specification, Optional Header "Windows-Specific Fields", defines the
EFI subsystem values: `10 = IMAGE_SUBSYSTEM_EFI_APPLICATION`, `11 =
IMAGE_SUBSYSTEM_EFI_BOOT_SERVICE_DRIVER`, `12 = IMAGE_SUBSYSTEM_EFI_RUNTIME_DRIVER`. UEFI
Specification §4.1 ("UEFI Images") requires x64 UEFI images to be PE32+ with one of these
subsystem values. The value is written verbatim to the 16-bit `Subsystem` field of the
optional header, which is already parameterized in `link_pe_build`
(`src/link/link_pe.c:575` for PE32, `:593` for PE32+).

The rest of the requested UEFI image shape already exists in the linker and needs only to be
confirmed, not changed: a PE link with no `-l` writes no `.idata`, no import or IAT data
directory entries and no host DLL dependency; `-e <symbol>` writes the entry RVA; `--reloc`
(ADR-0280 D2) emits a `.reloc` table from `ADDR64`/`ADDR32` relocations (`DIR64`/`HIGHLOW`)
and clears `IMAGE_FILE_RELOCS_STRIPPED`, while a link without `--reloc` keeps
RELOCS_STRIPPED set as for any other PE output.

## 2. Decision

### D1 — Accept `efi_application`, `efi_boot_service_driver`, `efi_runtime_driver`

`--subsystem` accepts five names: `console` → 3 (default), `windows` → 2,
`efi_application` → 10, `efi_boot_service_driver` → 11, `efi_runtime_driver` → 12. Any
other argument keeps the current `LK009` "unknown subsystem" error with exit code 2. The
mapping lives in one static table in `src/link/link_main.c`; `link_pe_build` is unchanged.

The names are accepted for both PE32+ and PE32 output: the `Subsystem` field is
architecture-neutral and 32-bit UEFI images are PE32 with the same subsystem values. No
additional bit-width, input-format or entry-symbol gating is added; the existing PE-only
gates (`LK009` for ELF, Mach-O, OMF 16-bit, `--oformat=binary`, `-T`, KEX) apply unchanged.

### D2 — `--help` and manuals list all five names

`usage()` (`src/link/link_main.c`, `--subsystem` line) and the option tables in
`docs/reference/tatum-link.md`, `docs/keywords.md` §7.4, `docs/guide-user-manual.md` §11.4,
`docs/learn/05-toolchain.md` §5.2, `docs/reference/toolchain-capabilities.md` §5.2 and
`docs/design-linker.md` §4 state the five names. The default stays `console`.

### D3 — Keep `--reloc` orthogonal to the subsystem

`--reloc` is not turned on implicitly for the EFI subsystem values. A UEFI image linked
without `--reloc` carries `RELOCS_STRIPPED` and absolute addresses fixed at the image base,
identical to other PE output; an image that firmware may load away from its preferred base
must be linked with `--reloc` (and, as for any PE image, preferred base stays
`--image-base`-controlled, default `0x140000000`). `docs/reference/tatum-link.md` §3.3
documents this for the UEFI values.

### D4 — Out of scope

No numeric `--subsystem` argument, no `.efi` output-name inference, no UEFI import mechanism
(`.efi`/`.lib` import libraries for Boot Services), no UEFI-specific default image base or
entry symbol, and no new diagnostic code.

## 3. Alternatives considered and rejected

1. **Add only `efi_application` (10)**: rejected — the PE specification defines the three EFI
   subsystem values as one family; each extra name is one table entry, and adding 11/12 later
   would need another CLI-contract ADR for the same field.
2. **Accept a numeric subsystem value (`--subsystem 10`)**: rejected — the existing option is
   name-based; a bare number silently accepts any value including undefined ones and turns
   typos into valid headers. Numeric values can be added later under a separate ADR.
3. **Imply `--reloc` for EFI subsystems**: rejected — a hidden coupling between subsystem and
   relocation policy makes PE output behave differently per subsystem and surprises callers
   who inspect `Characteristics`; an explicit `--reloc` flag keeps one uniform PE rule
   (ADR-0280 D2) and lets `matum` choose.
4. **Change the default image base or require `--image-base` for EFI output**: rejected —
   UEFI does not mandate a preferred `ImageBase`; the existing default plus `--image-base`
   already covers the use case and avoids a subsystem-dependent CLI contract.
5. **Reject the EFI names for 32-bit PE output**: rejected — the subsystem field is
   architecture-neutral and IA32 UEFI also uses subsystem 10–12; an artificial bit-width
   gate would contradict the PE specification.

## 4. Consequences

### Positive

- `matum` NP-07 can produce PE32+ `.efi` images with `Subsystem = 10` through the existing
  linker pipeline; 11 and 12 are available for drivers without another contract change.
- The linker code change is one name table and one help string; the PE writer, import
  resolution and relocation paths are untouched, so existing PE outputs are byte-identical.
- The zero-import PE32+ path and `--reloc` DIR64 path are locked by a host-independent e2e
  test, not only by manual probing.

### Negative / Risks

- The accepted name set grows to five; a misspelled name still fails with `LK009`, which is
  the intended behavior.
- A UEFI image linked without `--reloc` carries `RELOCS_STRIPPED`; firmware that relocates
  images may reject or misload it. This is documented (D3), not enforced, matching other PE
  output. No UEFI import support exists yet, so images cannot call Boot Services through
  `-l`; `matum` handles that boundary outside this ADR.

## 5. Verification

- New host-independent end-to-end script `tests/link/uefi_e2e.py` (CTest `uefi_e2e`):
  assemble a minimal `win64` COFF object with `EfiMain` (`mov rax, EfiMain; ret`) using
  `tatum -f win64`, link with no `-l` for each EFI subsystem name, and parse the PE headers:
  `Machine == 0x8664`, `Magic == 0x020B`, `Subsystem` 10/11/12, `AddressOfEntryPoint` equal
  to the `.text` RVA, import directory (data directory 1) `RVA = 0` and `Size = 0`, IAT data
  directory (12) `RVA = 0` and `Size = 0`, no `.idata` section, and `Characteristics`
  `0x0023` (RELOCS_STRIPPED set) without `--reloc`.
- `--reloc` case on the same object: `Characteristics` `0x0022`, `.reloc` section present,
  data directory 5 pointing at it, first block page `0x1000` size `0x0C` with one `DIR64`
  entry at offset `0x002`, and the 8-byte immediate equals `image_base + 0x1000`.
- Negatives: an unknown subsystem name (e.g. `efi_unknown`) and `--subsystem efi_application`
  with an ELF64 input both report `LK009` and exit 2; default (no option) stays 3 and
  `windows` stays 2.
- Expected header values come from the Microsoft PE Format specification (Optional Header
  `Subsystem` values, `Characteristics` bits, data directory indices) and hand-computed
  fixture bytes (`tatum -f win64` encoding of `mov rax, imm64` + `ret`), not from copying
  linker output.
- Full `python tools/verify.py --force` (Debug + Release CTest, docs gates).

## 6. Review triggers

- Adding a numeric `--subsystem` argument or other PE subsystem values (e.g. `1` native,
  `13` EFI ROM).
- Automatically enabling `--reloc` or changing the default image base for a subsystem.
- Adding UEFI image import support (reading UEFI import libraries / Boot Services symbols
  via `-l`) or any `.efi`-specific output mode.
