;; 端到端：字符常量上限是 64 位（8 字节）。'abcdefghi' 是 9 个字符 = 72 位，
;; %assign 折叠时就必须拒收（EX006），不能静默取前 8 个字节。
;; 与 cases/assign_charconst_bytes.asm 的 8 字符满宽互为正负两侧：那边
;; 'abcdefgh' 折成 0x6867666564636261 能装进 dq，这边多一个字符就越界。
;; 报错点在 preproc（%assign 求值），产物阶段根本走不到。
%assign ch 'abcdefghi'
