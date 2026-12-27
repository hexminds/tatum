bits 64

global _start

section .data
seed: dq 7

section .bss
buf: resb 5000

section .text
_start:
    mov eax, 0x2000001
    mov edi, 42
    syscall
