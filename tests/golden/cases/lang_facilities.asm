// 汇编期设施：$、align、res* 与字符串/字符常量
section .data
msg:    db "Hi\n", 0
align 8
table:  resw 2
count:  dq $ - msg

section .text
start:
    align 4
    db $ - start
    resb 3
    db 'A' + 1
