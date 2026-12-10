bits 32

section .text
global start
extern ExitProcess

start:
    push dword [msg]
    call ExitProcess
    ret

section .data
msg: dd 1234
