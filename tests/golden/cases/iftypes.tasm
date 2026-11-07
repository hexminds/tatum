%define NUM 42
%define EMPTY
%ifnum 42
db 1
%endif
%ifnum NUM
db 2
%endif
%ifnum 4 + 2
db 3
%endif
%ifstr 'x'
db 4
%endif
%iftoken foo
db 5
%endif
%iftoken foo bar
db 6
%endif
%ifempty EMPTY
db 7
%endif
%ifempty foo
db 8
%endif
