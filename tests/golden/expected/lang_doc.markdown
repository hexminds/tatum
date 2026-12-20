# lang_doc.tasm API

## MAX (`const`, 9:2)

Maximum buffer size.

- Type: int64
- Author: Jane Doe
- Version: 1.0.0
- Since: 2024-01-15
- Todo: Review upper bound.

## cursor (`var`, 18:2)

Current cursor value.

- Type: int64
- License: MIT
- Copyright: 2025 Hexminds
- Bug: Reset on overflow is missing.

## align_up (`expr`, 32:2)

Align a value up to a power-of-two boundary.

- Parameters:
  - `value` (`value`): base value
  - `align` (`value`): power-of-two alignment
- Returns: `int64` - aligned value
- Commit: a1b2c3d
- Tag: v1.2.0
- Branch: main
- Warning: align must be a power of two.
- Example: align_up(5, 8) == 8
- Note: Caller must pass a power of two.

## emit_mov (`macro`, 45:2)

Emit a 32-bit mov.

- Parameters:
  - `dst` (`reg`): destination register
  - `imm` (`imm`): immediate operand
- CI: github-actions
- Repo: github.com/hexminds/tatum
- URL: docs.tatum.dev/lang-doc
- Issue: #42
- PR: #99
- Emits: mov r/m32, imm32

## start (`label`, 56:1)

Entry point.

- Type: address
- Author: Jane Doe
- Workflow: ci.yml
- Job: build-linux
