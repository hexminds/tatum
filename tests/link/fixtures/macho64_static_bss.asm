bits 64

global _start

section .text
_start:
    mov eax, 0x2000001
    mov edi, 42
    syscall

section .bss
buf: resb 100
