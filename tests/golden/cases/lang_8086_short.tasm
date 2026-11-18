// 8086 短编码形式与别名（ADR-0012 / TC-009）：A0–A3（moffs）、90+r
// （xchg ax,r16）、40+r/48+r（inc/dec r16）、累加器立即数 04/05…3C/3D
// 与 A8/A9，以及 retn/loopz/loopnz 三个别名。
// bits 16 段：全部走短编码，字节与 NASM 3.02 逐字节一致。
// bits 64 段：ADR-0025 D1 之后短形式在长模式同样可用（NASM 也选它），
// 故 `xchg ax,bx`/`add al,1`/`test al,0x12` 与 bits 16 段同形；唯一
// 例外是 `inc ax`——`40` 在长模式是 REX 前缀，仍回落 `66 FF C0`。
// 本段锁的是「短形式按模式正确取舍」，不再是「64 位一律不变」。
// 期望字节由 tatum 产出、逐条经 iced-x86 1.22.0 按对应位宽反汇编核对
// （bits 16 段另有 NASM 交叉确认）。
bits 16
    mov al, [0x1234]
    mov ax, [0x1234]
    mov [0x1234], al
    mov [0x1234], ax
    mov ax, es:[0x1234]
    xchg ax, bx
    xchg bx, ax
    xchg ax, ax
    inc ax
    dec si
    add al, 0x12
    add ax, 0x1234
    adc al, 0x12
    adc ax, 0x1234
    sub al, 0x12
    sub ax, 0x1234
    sbb al, 0x12
    sbb ax, 0x1234
    cmp al, 0x12
    cmp ax, 0x1234
    and al, 0x12
    and ax, 0x1234
    or al, 0x12
    or ax, 0x1234
    xor al, 0x12
    xor ax, 0x1234
    test al, 0x12
    test ax, 0x1234
    add ax, 0x12
    mov al, [bx]
    inc word [bx]
    xchg ax, [bx]
    retn
    retn 4
    loopz $
    loopnz $
bits 64
    inc ax
    xchg ax, bx
    add al, 1
    add ax, 0x12
    test al, 0x12
    mov al, [0x1234]
