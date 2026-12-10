bits 32

global _start

section .data
value: dd 42

section .text
_start:
    push dword [value]
    pop ebx
    call work
    mov eax, 1
    int 0x80

work:
    ret
