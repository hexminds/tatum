%define NAME 11
%macro NAME 0
    db 22
%endmacro
%macro M 0
    db 44
%endmacro
    db NAME
NAME
%ifdef M
    db 55
%endif
%undef NAME
%undef M
    db NAME
NAME
%ifndef M
    db 66
%endif
M
