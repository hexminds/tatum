bits 16

section .text
global start
start:
    mov ax, 0x4C00
    int 0x21
