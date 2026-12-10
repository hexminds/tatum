bits 64

global start
extern ExitProcess

section .text
start:
    sub rsp, 40
    mov ecx, 42
    call ExitProcess
    add rsp, 40
    ret
