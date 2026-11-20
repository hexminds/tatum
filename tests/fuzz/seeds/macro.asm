%assign n 3
%macro m 2
    mov eax, %1
    add eax, %2
%endmacro
    m 1, 2
%rep 2
    nop
%endrep
%if n > 1
    inc eax
%endif
