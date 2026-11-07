%macro inner 1
    db %1
%endmacro
%macro outer 2
%if %1 > 0
inner %2
%endif
%endmacro
outer 1, 7
outer 0, 8
