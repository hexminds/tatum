; header comment
%define X 1 ; define with comment
    db X ; trailing comment stays
%dnl this whole line vanishes
    db 2 %dnl rest vanishes
%define Y(a) %1 ; comment in body dropped
    db Y(3)
