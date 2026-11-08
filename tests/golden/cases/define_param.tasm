%define AREA(w,h) (%1) * (%2)
%define MAX(a,b) ((%1) > (%2) ? (%1) : (%2))
%define ARGC(a,b,c) %0
%define SUM2(x) %1 + %1
%define ADD(a,b) a + b
%define NEST(p,q) p * %1
%define QUOTED(x) `x`
    db AREA(3, 4)
    db MAX(1, 2)
    db ARGC(p, q, r)
    db SUM2(AREA(1, 2))
    db AREA(1 + 2, {3, 4})
    db ADD(5, 6)
    db NEST(2, 3)
    db QUOTED(word)
