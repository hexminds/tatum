; 硬件事实探针：8C /r 到底写几个字节。
; probe8c_mem_*  目的 [rcx]，C 侧填 0xFF 后读回，看几个字节被改。
; probe8c_reg_*  目的 eax/ax/rax，先置 0xFFFF...FF，看高位是否被零扩展。
_TEXT SEGMENT
PUBLIC probe8c_mem_none
PUBLIC probe8c_mem_66
PUBLIC probe8c_mem_rexw
PUBLIC probe8c_reg_none
PUBLIC probe8c_reg_66
PUBLIC probe8c_reg_rexw

probe8c_mem_none PROC
    db 8Ch, 00h             ; 8C /r  (ModRM 00: reg=ES, rm=[rcx])，无前缀
    ret
probe8c_mem_none ENDP

probe8c_mem_66 PROC
    db 66h, 8Ch, 00h        ; 66 8C /r
    ret
probe8c_mem_66 ENDP

probe8c_mem_rexw PROC
    db 48h, 8Ch, 00h        ; REX.W + 8C /r
    ret
probe8c_mem_rexw ENDP

probe8c_reg_none PROC
    mov rax, -1
    db 8Ch, 0C0h            ; 8C /r  (ModRM C0: reg=ES, rm=eax)
    ret
probe8c_reg_none ENDP

probe8c_reg_66 PROC
    mov rax, -1
    db 66h, 8Ch, 0C0h       ; 66 8C C0 -> ax
    ret
probe8c_reg_66 ENDP

probe8c_reg_rexw PROC
    mov rax, -1
    db 48h, 8Ch, 0C0h       ; REX.W + 8C C0 -> rax
    ret
probe8c_reg_rexw ENDP

_TEXT ENDS
END
