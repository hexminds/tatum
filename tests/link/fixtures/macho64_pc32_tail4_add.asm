bits 64
global _start

section .data
value: dd 1234

section .text
_start:
    add dword [rel value], 100000
    mov edi, dword [rel value]
    mov eax, 0x2000001
    syscall
