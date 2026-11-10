%define cat(a,b) %1 %+ %2
%define PRE 0x
%define suffixed(x) %1 %+ _t
    db cat(12, 34)
    db PRE %+ ff
    db suffixed(myvar)
%define ab 99
    db a %+ b
