// bits 16 的 push/pop 裸内存：宽度由模式给（FF /6、8F /0，不发射 0x66）
// 期望字节由 NASM 3.02 `[BITS 16]` 生成，并用 iced-x86 1.22.0 反汇编核对
bits 16
    push [bx]
    pop [bx]
    push [0x1234]
    pop [0x1234]
    push [bx+si+4]
    push es:[bx]
    pop ss:[bp]
    push [bp+di]
    pop [di]
    push word [bx]
    pop word [bx]
