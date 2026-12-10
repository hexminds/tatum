bits 64

global _start

extern getpid
extern puts

section .rodata
msg: db "hello", 0

section .text
_start:
    call getpid
    mov eax, 60
    mov edi, 42
    syscall
    lea rdi, [rel msg]
    call puts
