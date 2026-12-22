%macro guarded 1
    db %1
    %if %1 > 0
        %exitmacro
    %endif
    db 999
%endmacro
guarded 1
guarded 0
%macro inner 0
    %exitmacro
    db inner_dead
%endmacro
%macro outer 0
    inner
    db outer_alive
%endmacro
outer
%macro once 0
    %rep 5
        db %?, 1
        %exitmacro
    %endrep
    db 0
%endmacro
once
