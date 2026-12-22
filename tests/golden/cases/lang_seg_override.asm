// bits 16 段超越前缀：段寄存器写在方括号外（ADR-0009 §2(1)）
bits 16
    mov ax, es:[bx]
    mov ax, cs:[si]
    mov ax, ss:[bp]
    mov ax, ds:[di]
    mov ax, es:[bx+si+4]
    mov byte es:[bx], 1
