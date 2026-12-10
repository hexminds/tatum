; 批次 3：跨模块组引用提供方（ADR-0223 D9）。
; 与 omf16_group.asm 的同名组合并；gmsg 的组关系经 GRPDEF 传播。
bits 16

section .data
group dgroup .data
global gmsg
gmsg: dw 0x5678
