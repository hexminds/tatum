bits 16

section .text
global start
extern other
extern msg
start:
    mov ax, 0x4C00
    call other
    mov dx, msg
    mov ax, [msg]
    int 0x21
    retf

section .data
local_tbl: dw 0x1234
