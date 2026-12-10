; 批次 2：`SEG` 段基址修正夹具（ADR-0223 D7/D8）。
; 用 `--syntax nasm -f omf` 汇编；本地段与外部符号各产生一条段基址修正。
bits 16

section .text
global start
extern other
start:
    mov ax, seg data_tbl
    mov ds, ax
    mov ax, seg other
    call other
    mov ax, 0x4C00
    int 0x21
    retf

section .data
data_tbl: dw 0x1234
