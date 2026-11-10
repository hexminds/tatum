// flat binary 输出：数据伪指令、标签、局部标签、前向引用、org 与 section
org 0x10

section .text
start:
    db 1, 2, 0xFF
    dw .helper
    dd -1
.helper:
    db .helper
    dq fwd

section .data
fwd: dw start
