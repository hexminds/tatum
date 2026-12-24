bits 64

global exported_func
global exported_data
global exported_bss
global exported_ro
extern unresolved

section .text
exported_func:
    ret
hidden_helper:
    ret

section .data
exported_data:
    dq 0x1234
local_data:
    dq 0

section .rodata
exported_ro:
    db "R", 0
ro_const:
    db "k", 0

section .bss
exported_bss:
    resb 8
bss_buf:
    resb 16
