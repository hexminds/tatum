# Changelog

All notable product changes to **Tatum** are documented in this file.
This project follows [Semantic Versioning](https://semver.org/) (`MAJOR.MINOR.PATCH`) for toolchain releases (distinct from controlled-document revision locks `0.1 -> 0.2`).

## [Unreleased]

### Added
- Tri-repo native governance alignment (`TC-430`, `TC-431`): unified `tools/verify.py`, `tools/notify.py`, `tools/check_commit_msg.py`, `.githooks/commit-msg`, and `tools/` gate script consolidation.
- Toolchain version identity (`ADR-0312` / `TC-532`, copied from `matum` `ADR-0082`): all seven user-facing binaries (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`, `tatum-objdump`, `tatum-objcopy`) print `<tool> <X.Y.Z>[+g<rev12>][.dirty]` for `-V`/`--version` and start `--help` with the same identity line; `tools/version.py` (`--header`/`--check`/`--print`) generates the build stamp header and is wired into the docs gates (`version --check`).
- `tatum-objdump` object inspector (`ADR-0314` M1 / `TC-537`): read-only inspector for ELF32/ELF64, PE/COFF objects and PE images, Mach-O 32/64 thin objects/images, OMF 16/32 modules, flat binaries, and archives supporting `-f`/`-h`/`-p`/`-t`/`-T`/`-r`/`-R`/`-s`/`-d`/`-D`/`-j`/`--disassemble-section`/`-x`/`--bits`/`--base`/`--color`, reusing `tatum_asm`'s shared `insns.dat` decoder, with `OD001`–`OD012` diagnostics and `objdump_e2e`.
- `tatum-objcopy` object rewriter (`ADR-0314` M2–M6 / `TC-540`–`TC-544`): lossless `Tobj` rewriter for ELF32/ELF64, PE/COFF objects and PE images, Mach-O 32/64 thin objects/images, OMF 16/32 modules, flat binaries, and write-only `srec`/`ihex`, with byte-identical same-format round trips, section/strip/symbol/address/padding/PE-header edits, `OC001`–`OC012` diagnostics, install/CPack/version-identity wiring, `objcopy_e2e`, and `docs/reference/tatum-objcopy.md`.

### Fixed
- DWARF (ELF/Mach-O) line-table file name follows the `%line` source marker (`BUG-094` / `TC-533`): the CU `DW_AT_name` and the single `file_names` entry use the file carried by the marker governing the first byte-producing `.text` statement (input path when there is no marker), so `readelf --debug-dump=decodedline` and `gdb` resolve the original source file (`matum` `BUG-180`).

## [0.1.0] - 2026-12-26

### Summary
- Initial SemVer baseline for the Tatum assembler, linker (`tatum-link`), archiver, and disassembler toolchain (table-driven x86/x64 encoding, Intel/NASM/MASM dialects, COFF64/ELF64/Mach-O/OMF/bin outputs, and COFF64 long-symbol-name fix `BUG-064`).
