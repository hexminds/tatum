%define LONG(a, \
         b) \
    (%1) + (%2)
    db LONG(1, 2)
    db 1 + \
2
