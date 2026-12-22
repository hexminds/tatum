%define eax 1
    db eax, %% eax
    mov %ebx, ecx
%define pct(x) %1 %% 2
    db pct(10)
    db 100 %% 100
