bits 64
section .text
start:
    mov rax, rbx
    add rax, 1
    mov qword [rsp+8], rax
    mov dword [rax+rcx*4-16], 0x11223344
    jmp .done
.done:
    ret
