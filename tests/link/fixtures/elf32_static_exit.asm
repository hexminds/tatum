bits 32

global _start

section .rodata
msg: db "x", 0

section .text
_start:
    mov eax, msg
    call work
    mov eax, 1
    mov ebx, 42
    int 0x80

work:
    ret
