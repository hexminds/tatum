%push outer
%ifctx outer
db 1
%endif
%ifnctx OUTER
db 2
%endif
%push inner
%ifctx inner
db 3
%elifctx outer
db 0
%endif
%ifnctx outer
db 4
%endif
%push temp
%repl renamed
%ifctx renamed
db 5
%endif
%pop
%ifctx inner
db 6
%endif
%pop
%pop
%ifnctx outer
db 7
%endif
%push a
%ifctx b
db 0
%elifctx a
db 8
%else
db 0
%endif
%pop
