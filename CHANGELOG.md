# Changelog

All notable product changes to **Tatum** are documented in this file.
This project follows [Semantic Versioning](https://semver.org/) (`MAJOR.MINOR.PATCH`) for toolchain releases (distinct from controlled-document revision locks `0.1 -> 0.2`).

## [Unreleased]

### Added
- Tri-repo native governance alignment (`TC-430`, `TC-431`): unified `tools/verify.py`, `tools/notify.py`, `tools/check_commit_msg.py`, `.githooks/commit-msg`, and `tools/` gate script consolidation.

## [0.1.0] - 2026-12-26

### Summary
- Initial SemVer baseline for the Tatum assembler, linker (`tatum-link`), archiver, and disassembler toolchain (table-driven x86/x64 encoding, Intel/NASM/MASM dialects, COFF64/ELF64/Mach-O/OMF/bin outputs, and COFF64 long-symbol-name fix `BUG-064`).
