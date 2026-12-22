%substr P1 "abcdef", 2
%substr P2 "abcdef", 2, 3
%substr P3 "abcdef", -2
%substr P4 "abcdef", -3, 2
%substr P5 "abcdef", 1, 99
%substr P6 "abcdef", 6, 0
%substr P7 "abcdef", 2, -2
%substr P8 "abcdef" 2,3
%substr P9 "abcdef", 9
    db P1
    db P2
    db P3
    db P4
    db P5
    db P6
    db P7
    db P8
    db P9
