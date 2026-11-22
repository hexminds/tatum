;; warn 档（ADR-0068 D2/D3）下，%assign 折叠出来的 64 位常量与字面量走同一条
;; A 族通道：字段宽度由伪指令定、截断即语义，不区分值来自字面量还是宏折叠。
;; 'abcdefgh' 折成 7523094288207667809 = 0x6867666564636261，四种宽度各取低位：
;;   db -> 61            dw -> 61 62
;;   dd -> 61 62 63 64   dq -> 61 62 63 64 65 66 67 68（满宽，不告警）
;; 默认档同一份源会被 AS023 拒收（由 golden_charconst_truncate_error 复用本用例
;; 钉住），所以注释用 ";;"（丢弃型）：lang 前端没有注释语义。
bits 64
%assign wide 'abcdefgh'
    db wide
    dw wide
    dd wide
    dq wide
