// 同一份引导扇区，只把 `mov ah, 0x0E`（2 字节）换成 `mov ax, 0x0E01`
//（3 字节）。这是 ADR-0073 的核心收益：产物仍是 512 字节、签名仍在偏移
// 510——填充量跟着代码长度自动变。手算常量（resb 510 - USED）在这里会
// 变成 513 字节，签名落到 511-512，映像不再可引导且编译器不报错。
bits 16
org 0x7C00
start:
    cli
    xor ax, ax
    mov ds, ax
    mov si, msg
    mov ax, 0x0E01
.next:
    lodsb
    test al, al
    jz .hang
    int 0x10
    jmp .next
.hang:
    hlt
    jmp .hang
msg: db 'Hi', 0
    times 510 - ($ - $$) db 0
    dw 0xAA55
