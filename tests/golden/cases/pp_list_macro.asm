%define N 3
%macro m 1
    db %1
%endmacro
m N
%rep 2
    db 1
%endrep
%include "pp_list_inc.asm"
    db 2
