// IBM PC 引导扇区（ADR-0073 的最小复现场景）：产物必须恰好 512 字节、
// 末两字节 55 AA。填充量由 `times 510-($-$$) db 0` 反算——代码增删多少，
// 它就补多少，签名永远落在偏移 510。产物与 `nasm -f bin` 逐字节一致。
//
// 对照用例 cases/times_mbr_grow.asm 只把 mov ah, 0x0E 换成 3 字节形式，
// 产物仍是 512 字节；手算常量做不到这一点（会变 513、签名跑偏且不报错）。
bits 16
org 0x7C00
start:
    cli
    xor ax, ax
    mov ds, ax
    mov si, msg
    mov ah, 0x0E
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
