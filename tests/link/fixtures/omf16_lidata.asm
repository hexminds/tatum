bits 16

section .text
global start
start:
    mov ax, 0x4C00
    int 0x21

section .data
buf:   times 200 db 0xAA
words: times 50 dw 0x1234
mixed: times 3 db 0xAB
