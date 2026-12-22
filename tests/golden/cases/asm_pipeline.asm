%define N 3
%macro fill 1
%rep 3
    db %1
%endrep
%endmacro
bits 16
start:
fill N
%include "pp_list_inc.asm"
    mov ax, 0x1234
    jmp start
