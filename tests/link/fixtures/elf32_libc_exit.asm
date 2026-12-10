bits 32

global _start

extern getpid
extern puts

section .rodata
msg: db "hello", 0

section .text
_start:
    call getpid
    mov eax, msg
    push eax
    call puts
    add esp, 4
    mov eax, 1
    mov ebx, 42
    int 0x80
