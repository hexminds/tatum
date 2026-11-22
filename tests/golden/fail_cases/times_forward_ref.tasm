// 计数在布局期不可求值（ADR-0073 D3）：`later` 在下面才定义，放置这条
// times 时它在符号表里还不存在。报 AS242 并点名符号，而不是 AS012 的
// 「undefined symbol」——问题不是符号不存在，是布局期还不能要它的值，
// 修法是把定义前移或改成常量。
bits 16
times later - $$ db 0
later:
