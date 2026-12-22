;; 字符常量在数据伪指令里的四条路线必须各自正确：
;;   1) %assign 只存数值（ADR-0051 D1）——'ab' 折成 25185 = 0x6261，按元素
;;      宽度写回即还原字符字节。dw/dd/dq 三档都要过：文本层面是同一个数值，
;;      字节层面是零扩展到元素宽度，三档各自都得对；
;;   2) 64 位满宽：8 个字符正好顶到上限，'abcdefgh' 折成 7523094288207667809
;;      = 0x6867666564636261，只有 dq 装得下——这是「上限 8 字节」的正向
;;      一侧，越过它的 9 字符由 fail_cases/assign_charconst_too_long.asm 钉住；
;;   3) db 'ab' 走字符串路径（ADR-0031 D7，宽度 1 无需填充）；
;;   4) %define 是折叠告警 PP027 指引的字符串宏路线，展开后同样是字符串，
;;      证明那条提示是照着能用的。
;; 窄元素装折叠值按值域拒收（db ch 装 25185 报 AS023，ADR-0031 D2 不静默
;; 截断），由 fail_cases/assign_charconst_db.asm 端到端钉住；要截断语义得走
;; cases/charconst_truncate.asm 的 warn 档（ADR-0068）。这里只写默认档合法写法。
%assign ch 'ab'
    dw ch
    dd ch
    dq ch
%assign full 'abcdefgh'
    dq full
    db 'ab'
%define cs 'ab'
    db cs
