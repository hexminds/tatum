; header
%define X 1
db X
db 2
%macro m 1
    db %1
%endmacro
m 3
db 4
%macro m2 0
    db 5
%endmacro
%macro outer 0
    m2
    db 6
%endmacro
outer
