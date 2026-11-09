db 16 + 0
db 16 + 1
db 16 + 2
mov rax , 1
cmp rax , 0
jne ..@2.done
xor rax , rax
..@2.done :
db 4
db 8
