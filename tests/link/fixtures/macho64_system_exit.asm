bits 64

global _start

extern _exit

section .text
_start:
    mov edi, 42
    call _exit
