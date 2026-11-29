// Stage 1 — 512 字节引导扇区，由 BIOS 加载到 0x7C00。
// 用传统 CHS 读（INT 13h AH=02h，BIOS 不支持扩展 AH=42h）逐扇区把
// Stage 2 读到 0x0800:0000，再远跳转。串口 0x3F8 写 'S' 作阶段标记。
bits 16
org 0x7c00

%define STAGE2_SECTORS 32
%define STAGE2_SEG 0x0800
%define SECTORS_PER_TRACK 18
%define HEADS 2

start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    sti

    mov si, msg_load
    call puts16

    mov al, 'S'
    out 0xe9, al

    // CHS 逐扇区读 Stage2，起始 CHS = 0/0/2
    mov ax, STAGE2_SEG
    mov es, ax
    mov byte [chs_cyl], 0
    mov byte [chs_head], 0
    mov byte [chs_sect], 2
    mov word [dest_off], 0
    mov word [remaining], STAGE2_SECTORS

.read_loop:
    cmp word [remaining], 0
    je read_done

    mov ah, 0x02
    mov al, 1
    mov ch, byte [chs_cyl]
    mov cl, byte [chs_sect]
    mov dh, byte [chs_head]
    mov dl, 0x00
    mov bx, word [dest_off]
    int 0x13
    jc disk_error

    // 推进目的偏移 +512
    add word [dest_off], 512
    dec word [remaining]

    // 推进 CHS：sect++
    inc byte [chs_sect]
    cmp byte [chs_sect], SECTORS_PER_TRACK + 1
    jb .next
    mov byte [chs_sect], 1
    inc byte [chs_head]
    cmp byte [chs_head], HEADS
    jb .next
    mov byte [chs_head], 0
    inc byte [chs_cyl]
.next:
    jmp .read_loop

read_done:
    jmp 0x0800:0x0000

disk_error:
    mov si, msg_err
    call puts16
.hang:
    hlt
    jmp .hang

// puts_serial: DS:SI 指向以 0 结尾的字符串，等 THR 就绪后逐字节写 COM1
puts_serial:
    lodsb
    test al, al
    jz .done
    mov dx, 0x3fd
.wait:
    in al, dx
    test al, 0x20
    jz .wait
    mov dx, 0x3f8
    mov al, [si - 1]
    out dx, al
    jmp puts_serial
.done:
    ret

puts16:
    lodsb
    test al, al
    jz .done
    mov ah, 0x0e
    mov bx, 0x0007
    int 0x10
    jmp puts16
.done:
    ret

msg_stage1: db 'S', 0
msg_load: db 'Tatum boot64: loading stage2...', 13, 10, 0
msg_err:  db 'Disk read error', 13, 10, 0

chs_cyl:    db 0
chs_head:   db 0
chs_sect:   db 2
dest_off:   dw 0
remaining:  dw 0

    times 510 - ($ - $$) db 0
    dw 0xaa55
