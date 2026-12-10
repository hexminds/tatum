bits 32

global _start

extern _exit

section .text
_start:
    push 42
    call _exit
