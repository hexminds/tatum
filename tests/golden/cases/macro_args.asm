%define VAL 7
%macro sum 2
    db %1 + %2
%endmacro
%macro argc 3
    db %0
%endmacro
sum 1 + 2, 3 * VAL
argc a, b, c
