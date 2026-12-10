; 批次 3：组（GRPDEF / DGROUP）夹具（ADR-0223 D9）。
; 用 `--syntax nasm -f omf` 汇编；.data 非首个节，组内偏移以组为 frame。
bits 16

section .text
global start
extern gmsg
start:
    mov ax, dgroup
    mov ds, ax
    mov dx, local_buf
    mov ax, seg local_buf
    mov dx, gmsg
    mov ax, seg gmsg
    mov ax, 0x4C00
    int 0x21
    retf

section .data
local_tbl: dw 0x1234

section .bss
local_buf: resw 2

group dgroup .data .bss
