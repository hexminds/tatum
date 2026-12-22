// 引号与转义语义（ADR-0069）：单/双引号不处理转义，反引号处理 NASM 全集
db "a\nb"
db 'a\nb'
db `a\nb`
db `\a\b\e\f\n\r\t\v`
db `\0\101\x41\x4\400`
db `\u00e9\U0001F600`
db `\\\'\"\`\?`
mov eax, `\n`
mov eax, '\n'
