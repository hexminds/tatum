# lang_doc.tasm API

## MAX (`const`, 5:2)

Maximum buffer size.

- Type: int64

## cursor (`var`, 11:2)

Current cursor value.

- Type: int64

## align_up (`expr`, 20:2)

Align a value up to a power-of-two boundary.

- Parameters:
  - `value` (`value`): base value
  - `align` (`value`): power-of-two alignment
- Returns: `int64` - aligned value
- Note: Caller must pass a power of two.

## emit_mov (`macro`, 28:2)

Emit a 32-bit mov.

- Parameters:
  - `dst` (`reg`): destination register
  - `imm` (`imm`): immediate operand
- Emits: mov r/m32, imm32

## start (`label`, 36:1)

Entry point.

- Type: address
