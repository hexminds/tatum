# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# -*- coding: utf-8 -*-
"""用户手册示例用例集（由 tools/um/um_check.py 载入）。

命名约定：<章号>.<小节>-<用途>。每条用例的源码必须与手册中的代码块
逐字一致（缩进可差），否则手册里的「预期输出」就不可复现。
"""

# ---------------- 第 2 章：第一个程序 / 语句规则
case("2.1-first", 'db "Hi"\n')

case("2.3-semi-separator", "db 1; db 2; db 3\n")

case("2.3-comments", """// 行注释
db 1   /* 块注释 */ , 2
/* 跨行
   块注释 */ db 3
""")

case("2.3-paren-continue", """dw (1 +
    2)
db 3
""")

case("2.4-literals", """db 0x1F, 0b1010, 0o17, 100
db 'A', '\\n'
dw 0x1234
""")

# ---------------- 第 4 章：定义
case("4.1-const", """#const SIZE = 4
db SIZE
""")

case("4.1-const-expr", """#const W = 2
#const BYTES = (W * 4 + 3) & ~3
db BYTES
""")

case("4.2-expr", """#expr align_up(v: value, a: value) = ((v) + (a) - 1) & ~((a) - 1)
#const PADDED = align_up(5, 4)
#const DOUBLE = align_up(9, 8) * 2
db PADDED, DOUBLE
""")

case("4.2-expr-zeroarg", """#expr two() = 1 + 1
#const T = two()
db T
""")

case("4.2-expr-in-db", """#expr two() = 1 + 1
db two()
""")

case("4.3-macro", """#macro counter(name: ident, init: value) {
    name: db init
}
counter(a, 7)
db a
""")

case("4.3-macro-stmt", """#macro emit(s: stmt) { s }
emit(mov ax, 1)
""", ["--syntax", "tatum"])

case("4.4-default-param", """#macro pad(n: value = 2) {
    resb n
}
pad()
pad(4)
""")

case("4.4-varargs", """#macro bytes(first: value, rest...) {
    db first
    db rest
}
bytes(1, 2, 3, 4)
""")

case("4.5-local", """#macro ret_zero() {
    cmp eax, 0
    #local done
    jne done
    xor eax, eax
done:
}
ret_zero()
ret_zero()
""")

case("4.5-local-asm", """#macro ret_zero() {
    cmp eax, 0
    #local done
    jne done
    xor eax, eax
done:
}
ret_zero()
ret_zero()
""", ["--emit-asm"], "asm")

case("4.5-local-escape", """#macro gen() {
    #local tmp
tmp: nop
}
gen()
jmp tmp
""")

case("4.6-var", """#var n = 0
#while (n < 3) {
    db n
    n = n + 1
}
""")

# ---------------- 第 5 章：控制流
case("5.1-if", """#macro kind(x: value) {
    #if (x == 0) {
        db 0x00
    } #elseif (x < 10) {
        db 0x01
    } #else {
        db 0xFF
    }
}
kind(0)
kind(5)
kind(99)
""")

case("5.2-repeat", """#repeat (3) {
    db 0xAA
}
""")

case("5.2-for-range", """#for (i in 0..8 step 2) {
    db i
}
""")

case("5.2-for-list", """#for (r in [ax, bx, cx]) {
    push r
}
""", ["--syntax", "tatum"])

case("5.3-break", """#for (i in 0..8) {
    #if (i == 3) { #break }
    db i
}
""")

case("5.3-continue", """#for (i in 0..6) {
    #if (i % 2 == 0) { #continue }
    db i
}
""")

case("5.3-return", """#macro first_three() {
    #for (i in 0..10) {
        #if (i == 3) { #return }
        db i
    }
}
first_three()
db 0xEE
""")

case("6-defined", """#const FLAG = 1
#macro emit(x) { db x }
#if (defined(FLAG)) { db 0x11 }
#if (is_macro(emit)) { db 0x22 }
""")

case("6-recursion", """#macro countdown(n: value) {
    #if (n == 0) {
        db 0
    } #else {
        db n
        countdown(n - 1)
    }
}
countdown(3)
""")

case("6-forward", """#macro call_helper() { helper() }
#macro helper() { db 1 }
call_helper()
""")

# ---------------- 第 5 章：汇编语句
case("5.1-labels", """start:  mov eax, 1
.loop:  dec eax
        jnz .loop
again:  ret
""")

case("5.1-multi-label", """a: b: db 0xAA
""")

case("5.2-data", """db 1, 2, 0xFF
db "AB", 0x21
dw 0x1234, 0x5678
dd -1
dq 0x1122334455667788
""")

case("5.2-range", """db 256
""")

case("5.3-float", """float 1.5
double -2.5
float 0x3f800000
""")

case("5.4-resb", """db 0xAA
resb 3
db 0xBB
resw 1
""")

case("5.5-align", """db 1
align 4
db 2
align 8, 0xCC
db 3
""")

case("5.6-org", """bits 16
org 0x7C00
here: jmp here
dw here
""")

case("5.7-section", """org 0x100
section .text
start: db 0xAA
section .data
msg: db "hi"
section .text
      dw msg
""")

case("5.7-section-attrs-elf", """section .text
entry: ret
section .data(write, align=16)
value: dq 0
""", ["-f", "elf64", "-l", "-"], "list")

case("5.7-section-attrs-bin", """section .data(write)
value: dq 0
""")

case("5.8-bits", """bits 16
mov ax, bx
bits 64
mov rax, rbx
""")

case("5.9-cpu-ok", """bits 16
cpu 286
movzx ax, al
""")

case("5.9-cpu-err", """bits 16
cpu 8086
movzx ax, al
""")

case("5.9-cpu-186", """bits 16
cpu 8086
shl ax, 2
""")

case("5.10-global", """global entry
extern puts
section .text
entry: call puts
""", ["-f", "elf64", "-l", "-"], "list")

case("5.10-global-bin", """global entry
entry: ret
""")

case("5.11-forward", """dw later
later: db 1
dw $
""")

# ---------------- 第 6 章：操作数与寻址
case("6.2-mem64", """mov eax, [rbx + 8]
mov eax, [rbx + rcx*4 + 16]
mov eax, [rsp]
mov eax, [0x1000]
""")

case("6.2-mem16", """bits 16
mov ax, [bx+si]
mov ax, [bp+di+4]
mov ax, [bx-1]
mov ax, [0x1234]
""")

case("6.2-mem16-bad", """bits 16
mov ax, [eax]
""")

case("6.3-size-prefix", """mov byte [rax], 1
inc word [rax]
""")

case("6.3-size-missing", """inc [rax]
""")

case("6.4-strict", """add rax, 5
add rax, strict byte 5
add rax, strict dword 5
""")

case("6.5-relax", """jmp near_label
db 0x90, 0x90
near_label:
""")

case("6.5-no-relax", """jmp near_label
db 0x90, 0x90
near_label:
""", ["--branch-relax", "none"])

case("6.6-rep", """rep movsb
lock inc dword [rax]
repe cmpsb
""")

case("6.6-seg-override", """bits 16
mov ax, es:[bx]
mov al, cs:[bx]
""")

case("6.6-seg-word", """bits 16
cs xlatb
ss lodsb
cs movsb
""")

case("6.6-seg-word-err", """bits 16
cs stosb
""")

case("6.7-far", """bits 16
jmp 0x1234:0x5678
call 0x1234:0x5678
jmp far [bx]
call far [bx]
les ax, [bx]
lds ax, [bx]
jmp ax
call ax
jmp [bx]
""")

case("6.8-decorator", """cpu avx512f
vmovdqu32 zmm0{k1}{z}, [rax]
vaddps zmm1, zmm2, dword [rax]{1to16}
vaddss xmm1{rn-sae}, xmm2, xmm3
vaddps zmm1{k1}{z}, zmm2, zmm3
""")

case("6.8-decorator-err", """cpu avx512f
vaddps zmm1, zmm2, dword [rax]{1to8}
""")

case("6.9-gather", """cpu skylake-avx512
vgatherdps zmm1{k1}, [rax+zmm2]
""")

# ---------------- 第 8 章：输出
case("8.3-listing", """bits 16
org 0x7C00
section .text
start: mov ax, 0x1234
       dw start
""", ["-l", "-"], "list")

case("8.4-dump-tokens", """db 1
""", ["--dump-tokens"], "asm")

case("8.4-emit-asm", """#macro m() { db 1 }
m()
db 2
""", ["--emit-asm"], "asm")
