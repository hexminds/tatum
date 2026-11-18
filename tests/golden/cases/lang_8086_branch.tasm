// 8086 的长条件分支展开（ADR-0012 D3 / TC-010）。
// cpu 8086 没有 386 的 `0F 8x`（Jcc rel16），目标超出 rel8 时改发
// 「取反的短跳 + jmp rel16」5 字节，与 NASM 3.02 同形：
//   je  far_l -> 75 03 E9 <rel16>   （取反成 jne 跳过 jmp）
//   jne far_l -> 74 03 E9 <rel16>
// jmp 的 rel16 是 8086 原生编码（E9），不展开；rel8 内仍是短分支。
// 期望字节与 NASM 3.02（bits 16 / cpu 8086）逐字节一致，并用 iced-x86
// 1.22.0 按 16 位反汇编核对「取反条件 + jmp 目标」两段语义。
bits 16
cpu 8086
org 0x7C00

start:
        je   far_l
        jne  far_l
        jmp  far_l
        resb 200
far_l:
        jmp  start
        je   short_l
        nop
short_l:
        nop
