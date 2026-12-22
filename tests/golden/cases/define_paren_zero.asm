%define f() 1
%define g(x) %1 + 1
%define alias f
%xdefine h() 2 * 3
%assign a() 4 + 5
    db f()
    db f ( )
    db f
    db g(2)
    db alias()
    db h()
    db a()
