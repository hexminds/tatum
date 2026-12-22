// bits 16 远指针：<seg>:<off> 远跳转、远间接跳转与远指针装载（ADR-0009 §2）
bits 16
    jmp 0x1234:0x5678
    call 0x1234:0x5678
    jmp far [bx]
    call far [bx]
    jmp far es:[bx+si+8]
    les ax, [bx]
    lds si, [bp+4]
    les dx, es:[di+0x10]
