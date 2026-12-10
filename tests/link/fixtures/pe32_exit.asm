bits 32

global start
extern ExitProcess

section .data
value: dd 42

section .text
start:
    push dword [value]
    call ExitProcess
    ret
