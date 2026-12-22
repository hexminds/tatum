%macro prologue 1
    db %1
%endmacro
%imacro ipro 1
    db %1
%endmacro
main: prologue 7
next:: prologue 8
tag: IPRO 9
plain: db 3
