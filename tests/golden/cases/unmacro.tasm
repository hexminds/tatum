%macro foo 0
db 1
%endmacro
%ifmacro foo
db 2
%endif
%define sv 7
%ifmacro sv
db 9
%endif
%unmacro foo
%ifnmacro foo
db 3
%endif
%ifmacro foo
db 9
%endif
%imacro Foo 0
db 5
%endmacro
%ifmacro foo
db 6
%endif
%unmacro FOO
%ifnmacro foo
db 7
%endif
db 4
