# Changelog

All notable product changes to **Tatum** are documented in this file.
This project follows [Semantic Versioning](https://semver.org/) (`MAJOR.MINOR.PATCH`) for toolchain releases (distinct from controlled-document revision locks `0.1 -> 0.2`).

## [Unreleased]

### Added
- Tri-repo native governance alignment (`TC-430`, `TC-431`): unified `tools/verify.py`, `tools/notify.py`, `tools/check_commit_msg.py`, `.githooks/commit-msg`, and `tools/` gate script consolidation.
- Toolchain version identity (`ADR-0312` / `TC-532`, copied from `matum` `ADR-0082`): all five user-facing binaries (`tatum`, `tatum-dbg`, `tatum-link`, `tatum-ar`, `tatum-nm`) print `<tool> <X.Y.Z>[+g<rev12>][.dirty]` for `-V`/`--version` and start `--help` with the same identity line; `tools/version.py` (`--header`/`--check`/`--print`) generates the build stamp header and is wired into the docs gates (`version --check`).

### Fixed
- DWARF (ELF/Mach-O) line-table file name follows the `%line` source marker (`BUG-094` / `TC-533`): the CU `DW_AT_name` and the single `file_names` entry use the file carried by the marker governing the first byte-producing `.text` statement (input path when there is no marker), so `readelf --debug-dump=decodedline` and `gdb` resolve the original source file (`matum` `BUG-180`).

## [0.1.0] - 2026-12-26

### Summary
- Initial SemVer baseline for the Tatum assembler, linker (`tatum-link`), archiver, and disassembler toolchain (table-driven x86/x64 encoding, Intel/NASM/MASM dialects, COFF64/ELF64/Mach-O/OMF/bin outputs, and COFF64 long-symbol-name fix `BUG-064`).
