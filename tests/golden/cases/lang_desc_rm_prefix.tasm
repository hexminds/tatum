// 描述符类指令的操作数宽度前缀（ADR-0011 / TC-008）：sldt/str/smsw 的
// 寄存器目的宽度随 0x66 变化，内存形式的宽度由操作码固定为 r/m16。
// bits 16 段：16 位形式不发 66，32 位形式要发 66
// bits 64 段：16 位形式要发 66，内存形式不发 66
// 期望字节由 NASM 3.02 生成；smsw 两行按 SDM 修正（NASM 漏发 66 / 丢 REX.W），
// 经 iced-x86 1.22.0 按对应位宽反汇编核对
bits 16
    sldt ax
    str ax
    smsw ax
    sldt eax
    str eax
    smsw eax
    lldt ax
    lmsw ax
    sldt word [bx]
bits 64
    sldt ax
    str ax
    smsw ax
    sldt eax
    sldt rax
    smsw rax
    lldt ax
    lmsw ax
    sldt word [rax]
