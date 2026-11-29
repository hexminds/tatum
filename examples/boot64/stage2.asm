// Stage 2 — 由 Stage 1 读到物理 0x8000 并执行。
// 完成 实模式 → 32 位保护模式 → 64 位长模式 的切换，然后运行 VGA 文本 shell。
// 串口标记（0x3F8）：S=Stage1  2=Stage2  P=保护模式  L=长模式  H=shell 就绪
bits 16
org 0x8000

%define SERIAL_PORT 0x3f8
%define VGA_ADDR 0xb8000

start16:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7c00
    cld

    // BIOS 可能留下图形模式；强制 80x25 文本模式再直接写 0xB8000
    mov ax, 0x0003
    int 0x10

    mov al, '2'
    out 0xe9, al

    lgdt [gdtr]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    jmp 0x08:pm_entry

// GDT：0x08=32 位代码, 0x10=32 位数据, 0x18=64 位代码, 0x20=64 位数据
gdt:
    dq 0x0000000000000000
    dq 0x00cf9a000000ffff
    dq 0x00cf92000000ffff
    dq 0x00af9a000000ffff
    dq 0x00cf92000000ffff
gdt_end:

gdtr:
    dw gdt_end - gdt - 1
    dd gdt

// ---------------------------------------------------------------- 32 位
bits 32
pm_entry:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov esp, 0x90000

    mov al, 'P'
    out 0xe9, al

    // long mode 检测：CPUID 0x80000001 EDX bit 29 (LM)
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb no_long
    mov eax, 0x80000001
    cpuid
    test edx, 0x20000000
    jz no_long

    // 页表：PML4[0]→PDPT[0]→PD，2 MiB 大页恒等映射低 4 MiB
    mov eax, pdpt
    or eax, 7
    mov dword [pml4], eax
    mov eax, pd
    or eax, 7
    mov dword [pdpt], eax
    mov dword [pd], 0x00000083
    mov dword [pd + 8], 0x00200083

    mov eax, pml4
    mov cr3, eax

    // CR4.PAE
    mov eax, cr4
    or eax, 0x20
    mov cr4, eax

    // EFER.LME (MSR 0xC0000080 bit 8)
    mov ecx, 0xc0000080
    rdmsr
    or eax, 0x100
    wrmsr

    // CR0.PG
    mov eax, cr0
    or eax, 0x80000000
    mov cr0, eax

    jmp 0x18:lm_entry

no_long:
    mov al, 0x21
    out 0xe9, al
.hang:
    hlt
    jmp .hang

// ---------------------------------------------------------------- 64 位
bits 64
lm_entry:
    mov ax, 0x20
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov rsp, 0x90000
    cld

    mov al, 'L'
    out 0xe9, al

    call clear_screen
    mov rsi, banner
    call puts

    mov al, 'H'
    out 0xe9, al

shell:
    mov rsi, prompt
    call puts
    xor r12, r12                 // 行长度
.read:
    call getc
    test al, al
    jz .read
    cmp al, 13
    je .enter
    cmp al, 8
    je .back
    cmp r12, 255
    jae .read
    mov [line + r12], al
    inc r12
    call putc
    jmp .read
.back:
    test r12, r12
    jz .read
    dec r12
    mov al, 8
    call putc
    jmp .read
.enter:
    mov al, 13
    call putc
    mov byte [line + r12], 0
    call run_cmd
    jmp shell

// ---------------------------------------------------------------- shell 子程序
// puts: RSI 指向以 0 结尾的字符串
puts:
    lodsb
    test al, al
    jz .ret
    call putc
    jmp puts
.ret:
    ret

// putc: AL = 字符；支持退格(8)与回车(13)
putc:
    cmp al, 8
    je putc_bs
    cmp al, 13
    je putc_nl
    cmp al, 10                   // LF 已由 CR 承担换行，写屏会变成怪符号
    je putc_ret
    test al, al
    jz putc_ret
    movzx rcx, al                    // 先保存字符，地址计算要用 RAX
    movzx rax, byte [vrow]
    shl rax, 6
    movzx rbx, byte [vrow]
    shl rbx, 4
    add rax, rbx
    movzx rbx, byte [vcol]
    add rax, rbx
    shl rax, 1
    mov rdx, VGA_ADDR
    add rdx, rax
    mov byte [rdx], cl
    mov byte [rdx + 1], 0x07
    inc byte [vcol]
    cmp byte [vcol], 80
    jb putc_ret
    jmp putc_nl
putc_bs:
    cmp byte [vcol], 0
    je putc_ret
    dec byte [vcol]
    movzx rax, byte [vrow]
    shl rax, 6
    movzx rbx, byte [vrow]
    shl rbx, 4
    add rax, rbx
    movzx rbx, byte [vcol]
    add rax, rbx
    shl rax, 1
    mov rdx, VGA_ADDR
    add rdx, rax
    mov word [rdx], 0x0720
    jmp putc_ret
putc_nl:
    mov byte [vcol], 0
    inc byte [vrow]
    cmp byte [vrow], 25
    jb putc_ret
    // 上卷一行
    mov rsi, VGA_ADDR + 160
    mov rdi, VGA_ADDR
    mov rcx, 24 * 80
    rep movsw
    mov byte [vrow], 24
    mov rdi, VGA_ADDR + 24 * 80 * 2
    mov rcx, 80
    mov ax, 0x0720
    rep stosw
putc_ret:
    call update_cursor
    ret

// update_cursor: 把 (vrow,vcol) 写进 VGA CRTC 光标寄存器 0x0E/0x0F
// 端口 0x3D4=索引, 0x3D5=数据；位置 = vrow*80+vcol
update_cursor:
    movzx eax, byte [vrow]
    shl eax, 6
    movzx edx, byte [vrow]
    shl edx, 4
    add eax, edx
    movzx edx, byte [vcol]
    add eax, edx                     // EAX = 线性字符位置
    mov cx, ax                       // CX = 位置(0..1999)，out 用 AL 不改 CX

    mov dx, 0x3d4
    mov al, 0x0f
    out dx, al                       // 索引 0x0F = 光标低 8 位
    mov dx, 0x3d5
    mov al, cl
    out dx, al

    mov dx, 0x3d4
    mov al, 0x0e
    out dx, al                       // 索引 0x0E = 光标高 8 位
    mov dx, 0x3d5
    mov al, ch
    out dx, al
    ret

clear_screen:
    mov rdi, VGA_ADDR
    mov rcx, 80 * 25
    mov ax, 0x0720
    rep stosw
    mov byte [vrow], 0
    mov byte [vcol], 0
    call update_cursor
    ret

// getc: 轮询 PS/2，返回 ASCII（0=无有效键）
getc:
    mov dx, 0x64
.wait:
    in al, dx
    test al, 1
    jz .wait
    mov dx, 0x60
    in al, dx
    test al, 0x80
    jnz .none
    movzx rbx, al
    mov al, [keymap + rbx]
    ret
.none:
    xor al, al
    ret

// strcmp: RSI/以 0 结尾, RDI/以 0 结尾；相等返回 0
strcmp:
.loop:
    lodsb
    scasb
    jne .no
    test al, al
    jnz .loop
    xor rax, rax
    ret
.no:
    mov rax, 1
    ret

run_cmd:
    mov rsi, line
    mov rdi, cmd_help
    call strcmp
    jz do_help
    mov rsi, line
    mov rdi, cmd_clear
    call strcmp
    jz do_clear
    mov rsi, line
    mov rdi, cmd_ver
    call strcmp
    jz do_ver
    mov rsi, line
    mov rdi, cmd_about
    call strcmp
    jz do_about
    mov rsi, line
    mov rdi, cmd_halt
    call strcmp
    jz do_halt
    mov rsi, line
    mov rdi, cmd_reboot
    call strcmp
    jz do_reboot
    // echo <text>
    mov rsi, line
    mov rdi, cmd_echo_pfx
    mov rcx, 5
    repe cmpsb
    jne unknown
    mov rsi, line + 5
    call puts
    mov al, 13
    call putc
    ret
unknown:
    mov rsi, msg_unknown
    call puts
    ret

do_help:
    mov rsi, msg_help
    call puts
    ret
do_clear:
    call clear_screen
    ret
do_ver:
    mov rsi, msg_ver
    call puts
    ret
do_about:
    mov rsi, msg_about
    call puts
    ret
do_halt:
    cli
.hang:
    hlt
    jmp .hang
do_reboot:
    mov al, 0xfe
    out 0x64, al
    jmp do_hang
do_hang:
    hlt
    jmp do_hang

// ---------------------------------------------------------------- 数据
banner:    db 'Tatum boot64 shell (x86-64 long mode)', 13, 10
           db "Type 'help' for commands.", 13, 10, 0
prompt:    db 'tatum> ', 0
msg_help:  db 'Commands:', 13, 10
           db '  help     show this help', 13, 10
           db '  clear    clear screen', 13, 10
           db '  echo ... print text', 13, 10
           db '  ver      version', 13, 10
           db '  about    about this demo', 13, 10
           db '  halt     halt the CPU', 13, 10
           db '  reboot   reboot the machine', 13, 10, 0
msg_ver:   db 'tatum 0.1.0 / boot64 stage2', 13, 10, 0
msg_about: db 'A two-stage x86-64 bootloader assembled by tatum.', 13, 10, 0
msg_unknown: db 'unknown command', 13, 10, 0

cmd_help:     db 'help', 0
cmd_clear:    db 'clear', 0
cmd_ver:      db 'ver', 0
cmd_about:    db 'about', 0
cmd_halt:     db 'halt', 0
cmd_reboot:   db 'reboot', 0
cmd_echo_pfx: db 'echo ', 0

// PS/2 scan code set 1 简化映射（make code → ASCII）
keymap:
    db 0,0,'1','2','3','4','5','6','7','8','9','0','-','=',8,9
    db 'q','w','e','r','t','y','u','i','o','p','[',']',13,0,'a','s'
    db 'd','f','g','h','j','k','l',';',0,0,0,0,'z','x','c','v'
    db 'b','n','m',',','.','/',0,0,0,' ',0,0,0,0,0,0
    times 64 db 0

vrow: db 0
vcol: db 0
line: times 256 db 0

// ---------------------------------------------------------------- 页表（4 KiB 对齐）
align 4096
pml4:
    dq 0
    times 511 dq 0
align 4096
pdpt:
    dq 0
    times 511 dq 0
align 4096
pd:
    dq 0
    dq 0
    times 510 dq 0
