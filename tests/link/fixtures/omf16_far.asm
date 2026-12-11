; ADR-0229：16 位可重定位远调用夹具。
; `call far target` 产生单条 LOC=3（内部目标），`jmp far other`
; 的目标在库模块中（外部目标），链接期由目标 frame 决定选择子。
bits 16

section .text
global start
extern other

start:
    call far target
    jmp far other

section .data
    db 1, 2, 3, 4
target:
    dw 0
