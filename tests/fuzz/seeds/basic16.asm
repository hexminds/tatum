bits 16
org 0x100
    mov ax, 0x1234
    mov bx, word [0x40]
    cs xlatb
    rep movsb
    jmp short done
done:
    int 0x21
