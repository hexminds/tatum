; 批次 6：唯一组 + 公共符号夹具（ADR-0223 D12）。
; 用 `--syntax nasm -f omf` 汇编；链接器把 .common 并入 dgroup，
; 因此 `mov ax, dgroup` 之后可直接用 16 位偏移访问公共变量。
bits 16

section .text
global start
common buf 16:2
start:
    mov ax, dgroup
    mov ds, ax
    mov dx, buf
    mov ax, seg buf
    mov ax, 0x4C00
    int 0x21

section .data
local_tbl: dw 0x1234

section .bss
local_buf: resw 2

group dgroup .data .bss
