bits 16
org 0x100
cpu 8086

start:
    mov dx, msg
    mov ah, 0x09
    int 0x21
    mov ax, 0x4C00
    int 0x21

msg:
    db "hello, world!", 0x0D, 0x0A, "$"
