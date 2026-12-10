bits 16

section .text
global other
other:
    retf

section .data
global msg
msg: dw 0x5678
