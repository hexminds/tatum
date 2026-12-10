bits 64

global _start

section .text
_start:
    mov eax, 60
    mov edi, 42
    syscall
