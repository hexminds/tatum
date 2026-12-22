%define WIDTH 32
%define HEIGHT 16
%define EMPTY
    db WIDTH
    db HEIGHT + WIDTH
    mov ax, HEIGHT * 2
; 注释原样保留
    db EMPTY 7
unknown %thing stays
