bits 64
global _start

section .data
value: dd 1234

section .text
_start:
    mov ebx, dword [rel value]
    mov edi, ebx
    mov eax, 0x2000001
    syscall
