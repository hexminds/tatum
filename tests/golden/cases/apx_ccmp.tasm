bits 64
cpu apx

    ccmpnz {dfv=} rax, rbx
    ccmpnz {dfv=cf} rax, rbx
    ccmpe {dfv=zf} [rbx], rax
    ccmpg {dfv=} r16, r31
    ccmpg 3, rax, rbx
    ccmpg {dfv=} word [rbx], 0x1234
    ctestnz {dfv=} rax, rbx
    ctestz {dfv=} rax, 0x1234
