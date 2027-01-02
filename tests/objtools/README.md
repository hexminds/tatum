# `tests/objtools/`

End-to-end checks for the `src/objtools/` executables (`ADR-0314`).

- `objdump_e2e.py` (CTest: `objdump_e2e`, `TC-537` / `ADR-0314` M1): generates
  ELF64/32, PE/COFF objects and a PE32+ image, Mach-O 64/32, OMF 16/32, flat
  binary, and archive fixtures in a temporary directory using `tatum`,
  `tatum-link`, and `tatum-ar` from the same build directory. Verifies every
  D2 action (`-f`, `-h`, `-p`, `-t`, `-T`, `-r`, `-R`, `-s`, `-d`, `-D`, `-j`,
  `--disassemble-section`, `-x`), two-run byte-determinism, disassembly
  parity with `tatum --disasm`, CLI identity contract (`--help`/`--version`),
  and error-path diagnostics (`OD001`–`OD012`).
- `objcopy_e2e.py` (CTest: `objcopy_e2e`, `TC-540`–`TC-543` / `ADR-0314` M2–M5):
  verifies byte-identical ELF64/ELF32, COFF `win64`/`win32`, PE32+ image,
  Mach-O 64/32, and OMF 16/32 round-trips for `tatum`/`tatum-link` outputs,
  ELF/COFF/Mach-O/OMF ↔ flat binary conversion (`-I`/`-O`/`-B`), Motorola
  S-Record (`srec`) and Intel HEX (`ihex`) output with checksum verification,
  section selection/removal (`-j`/`-R`), attribute edits (`--rename-section`,
  `--set-section-flags`, `--set-section-alignment`, `--prefix-sections`),
  payload edits (`--add-section`, `--update-section`, `--dump-section`),
  stripping (`-S`, `-g`, `--strip-unneeded`), symbol-class and renaming ops
  (`-N`, `-K`, `-G`, `-L`, `-W`, `--globalize-symbol`,
  `--strip-unneeded-symbol`, `--redefine-sym`, `--redefine-syms`,
  `--prefix-symbols`, `@file`), address/padding edits (`--change-addresses`,
  `--change-section-address`, `--pad-to`, `--gap-fill`), PE optional header
  options (`--subsystem`, `--image-base`, `--file-alignment`,
  `--section-alignment`, `--set-start`, `--major/minor-*-version`,
  `--dll-characteristics`), CLI identity (`--help`/`--version`/`--info`),
  optional `otool` verification when installed, and error-path diagnostics
  (`OC001`–`OC011`, including archive rejection).

All checks use only the Python 3 standard library (`INV-05`) and run the same
way on Windows, Linux, and macOS (`INV-08`).
