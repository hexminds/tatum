// ELF64 端到端：节属性、global/extern、数据/立即数/内存/分支重定位
section .text(exec)
global _start
extern puts

_start:
    mov rax, [puts]
    call puts
    mov rax, _start
    dq _start, puts

section .data(write)
msg: db 0x41

section .bss(nobits)
buf: resb 16
