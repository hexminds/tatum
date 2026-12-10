; 16 位 OMF 公共符号（ADR-0223 D11 / TC-315）。
; app 声明 common buf 16:2，用 SEG/偏移访问；lib 只提供 other。
bits 16
section .text
global start
extern other
common buf 16:2

start:
    mov ax, seg buf
    mov ds, ax
    mov dx, buf
    call other
    mov ax, 0x4C00
    int 0x21
