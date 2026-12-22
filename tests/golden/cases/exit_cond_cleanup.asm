%rep 3
%if 1
    db rep_alive
%exitrep
%endif
%endrep
%macro stop 0
%rep 2
%if 1
    db macro_alive
%exitmacro
%endif
%endrep
    db macro_dead
%endmacro
stop
db done
