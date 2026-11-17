// bits 16 近间接 jmp/call（FF /4、FF /2）与 far + word 前缀的等价性（TC-006）
// 期望字节由 NASM 3.02 `[BITS 16]` 生成，并用 iced-x86 1.22.0 反汇编核对
bits 16
    jmp ax
    call ax
    jmp [bx]
    call [bx]
    jmp word [bx]
    jmp [bx+si+4]
    jmp es:[bx]
    call ss:[bp]
    jmp [0x1234]
    jmp far word [bx]
