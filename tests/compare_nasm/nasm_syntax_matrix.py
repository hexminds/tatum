#!/usr/bin/env python
"""NASM 写法逐条对照：同一段源码，``nasm`` 与 ``tatum --syntax=nasm`` 各编
一次，判据是**逐字节相同**（``-f bin``），不是「tatum 有没有报错」。

这是 ``--syntax=nasm`` 的常设约束（ADR-0074 D4/§5.1）：语法接受只是第一步，
编码偏好（``mov eax, ebx`` 取 ``8B C3`` 而非 ``89 D8``）、``align`` 填充、
裸内存默认宽度、重定位加数口径都会造成字节差，只有逐字节比对才守得住。

用法::

    python tests/compare_nasm/nasm_syntax_matrix.py --tatum <path/to/tatum> \
        [--nasm <path/to/nasm>] [--verbose] [--filter SUBSTR]

退出码：0 每条用例的实际类别与 ``EXPECT`` 表登记的一致；1 有用例不符；
77 找不到 NASM（CTest 记为 SKIP）。

用例的期望标签（``EXPECT`` 表，未登记的默认 ``same``）：

============  ========================================================
same          nasm 与 tatum 都必须通过，且产物逐字节相同
nasm_err      两侧都必须拒绝（NASM 自己也不接受这种写法）
gap:<原因>    NASM 通过、tatum 拒绝，原因见标签（ADR-0074 §4.2 的登记项）
diff:<原因>   两侧都通过但字节不同，原因见标签（已登记、尚未修的偏差）
============  ========================================================

``gap`` / ``diff`` 修掉之后**必须**同步改标签：本脚本会在「实际已逐字节相同
但登记为 gap/diff」时报错，这是刻意的防漂移设计（与 ``nasm_diff.py`` 同规矩）。
``diff`` 与 ``gap`` 的差别只在 tatum 是「拒收」还是「照编但字节不同」——
后者更危险，因为它在用户侧静默发生。
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

# 用例：名称 → 源码。覆盖 ADR-0074 D2（词法）与 D3（基础伪指令）的全部条目，
# 外加少数已知未支持项（登记在 EXPECT 的 gap 标签里）。
CASES = [
    ('semicolon-line-comment', '; just a comment\nbits 16\ndb 1\n'),
    ('semicolon-trailing', 'bits 16\ndb 1 ; trailing note\n'),
    ('comment-with-quote', "; don't do this\nbits 16\ndb 1\n"),
    ('comment-with-at', '; mail a@b.c\nbits 16\ndb 1\n'),
    ('slash-comment', 'bits 16 // tatum style\ndb 1\n'),
    ('at-in-ident', 'bits 16\na@b: db 1\n'),
    ('dollar-in-ident', 'bits 16\na$b: db 1\n'),
    ('hash-and-tilde-ident', 'bits 16\na#b: db 1\n'),
    ('dot-local-label', 'bits 16\nstart:\n.loop:\n    jmp .loop\n'),
    ('bare-mem-immediate', 'bits 32\nmov [eax], 1\n'),
    ('bare-mem-reg', 'bits 32\nmov [eax], ebx\n'),
    ('equ-const', 'bits 16\nfoo equ 5\ndb foo\n'),
    ('equ-res', 'bits 16\nfoo equ 0x1234\ndw foo\n'),
    # TC-121 / ADR-0085：incbin 的 skip / count 口径（payload.bin = 00 01 02 03）。
    ('incbin', 'bits 16\nincbin "payload.bin"\n'),
    ('incbin-skip', 'bits 16\nincbin "payload.bin", 1\n'),
    ('incbin-skip-count', 'bits 16\nincbin "payload.bin", 1, 2\n'),
    ('incbin-count-zero', 'bits 16\nincbin "payload.bin", 0, 0\n'),
    ('incbin-skip-eof', 'bits 16\nincbin "payload.bin", 99\n'),
    ('incbin-count-over', 'bits 16\nincbin "payload.bin", 2, 99\n'),
    ('incbin-expr', 'bits 16\nX equ 2\nincbin "payload.bin", X, X+1\n'),
    ('incbin-times', 'bits 16\ntimes 2 incbin "payload.bin", 1, 3\n'),
    ('incbin-missing', 'bits 16\nincbin "missing.bin"\n'),
    ('incbin-no-arg', 'bits 16\nincbin\n'),
    ('incbin-non-string', 'bits 16\nincbin 123\n'),
    ('incbin-second-str', 'bits 16\nincbin "payload.bin", "x"\n'),
    ('incbin-four-args', 'bits 16\nincbin "payload.bin", 1, 2, 3\n'),
    ('dq-float', 'bits 64\ndq 1.5\n'),
    ('dd-float', 'bits 32\ndd 1.5, -2.613125929752753055713286\n'),
    # TC-123 / ADR-0087：db = exp4/mant3（bias 7），dw = exp5/mant10。
    ('db-float', 'bits 16\ndb 1.5, -1.5, 0.5, 1.0, 2.0, 0.1\n'),
    ('db-float-overflow', 'bits 16\ndb 480.0, 1e38, -1e38\n'),
    ('db-float-subnormal', 'bits 16\ndb 0.001, 1e-4, 1e-8\n'),
    ('dw-float', 'bits 16\ndw 1.5, -1.5, 0.1, 3.140625\n'),
    ('dw-float-overflow', 'bits 16\ndw 65504.0, 65520.0, 65521.0, 65536.0, 1e38\n'),
    ('dw-float-subnormal', 'bits 16\ndw 1e-4, 1e-8\n'),
    ('dw-float-tie1', 'bits 16\ndw 1.00341796875\n'),
    ('dw-float-tie2', 'bits 16\ndw 0.500732421875\n'),
    # TC-124 / ADR-0088：上界中点 65520.0 clamp 到 maxfinite(0x7bff)，
    # 65520.5/65521.0 才写 Inf(0x7c00)——tie-even 不得引入上界回归。
    ('dw-float-boundary', 'bits 16\ndw 65519.5, 65520.0, 65520.5, 65521.0\n'),
    ('dw-string', 'bits 16\ndw "hi"\n'),
    ('dd-string', 'bits 32\ndd "hi"\n'),
    ('hex-dollar-prefix', 'bits 16\ndw $1234\n'),
    ('hex-0h-suffix', 'bits 16\ndw 01234h\n'),
    ('hex-0x', 'bits 16\ndw 0x1234\n'),
    ('bin-0b', 'bits 16\ndw 0b1010_1010\n'),
    ('oct-0o', 'bits 16\ndw 0o17\n'),
    ('oct-0q', 'bits 16\ndw 0q17\n'),
    ('bin-0y', 'bits 16\ndw 0y1010\n'),
    ('dec-0t', 'bits 16\ndw 0t99\n'),
    ('underscore-digits', 'bits 16\ndw 1_000\n'),
    ('section-align', 'bits 64\nsection .text align=16\ndb 1\n'),
    ('section-plain', 'bits 64\nsection .text\ndb 1\n'),
    # `-f bin` 多节拼接按 NASM 的节属性对齐（默认 4、零填充）；TC-118 已修。
    # 其余用例分别钉住显式 align、节序、org 基准、空节与 nobits 的口径。
    ('bin-section-align', 'bits 32\nsection .text\ndb 0x11\nsection .data\ndb 0xAA\n'),
    ('bin-section-align1', 'bits 32\nsection .text align=1\ndb 0x11\nsection .data align=1\ndb 0xAA\n'),
    ('bin-section-align-explicit', 'bits 32\nsection .text\ndb 0x11\nsection .data align=16\ndb 0xAA\n'),
    ('bin-section-order', 'bits 32\nsection .data\ndb 0xAA\nsection .text\ndb 0x11\n'),
    ('bin-section-org', 'bits 32\norg 3\nsection .text\ndb 0x11\nsection .data\ndb 0xAA\n'),
    ('bin-section-empty', 'bits 32\nsection .text\ndb 0x11\nsection .empty\nsection .data\ndb 0xAA\n'),
    ('bin-section-bss', 'bits 32\nsection .text\ndb 0x11\nsection .bss\nresb 3\nsection .data\ndb 0xAA\n'),
    ('global-type', 'bits 64\nsection .text\nglobal _start:function\n_start:\n    ret\n'),
    # TC-122 / ADR-0086：-f bin 下无类型 global/extern 被 NASM 接受且无字节。
    ('global-plain', 'bits 16\nglobal foo\nfoo: db 1\n'),
    ('global-multi', 'bits 16\nglobal foo, bar\nfoo: db 1\nbar: db 2\n'),
    ('global-undef', 'bits 16\nglobal foo\ndb 1\n'),
    ('global-empty', 'bits 16\nglobal\ndb 1\n'),
    ('global-extern-plain', 'bits 16\nextern foo\ndb 1\n'),
    ('global-typed-data', 'bits 16\nglobal foo:data\nfoo: db 1\n'),
    ('global-typed-global', 'bits 16\nglobal foo:global\nfoo: db 1\n'),
    ('extern', 'bits 64\nextern puts\nsection .text\n    call puts\n'),
    ('common', 'bits 64\ncommon buf 64:64\n'),
    ('local-label-nasm', 'bits 64\nfoo:\n.local:\n    jmp .local\n'),
    ('macro-one-line', '%define M(x) x*2\nbits 16\ndb M(3)\n'),
    ('multiline-macro', '%macro push2 1\n    push %1\n    push %1\n%endmacro\nbits 16\npush2 ax\n'),
    ('ifdef', '%define A\n%ifdef A\nbits 16\n%else\nbits 32\n%endif\ndb 1\n'),
    ('rep-macro', '%rep 3\ndb 0xAA\n%endrep\n'),
    ('assign', '%assign n 4\ntimes n db 0\n'),
    ('rel-address', 'bits 64\nsection .text\nglobal f\nf:\n    mov rax, [rel f]\n'),
    ('default-rel', 'bits 64\ndefault rel\nsection .text\n    mov rax, [x]\nx:  dq 0\n'),
    ('default-abs', 'bits 64\ndefault rel\ndefault abs\nsection .text\n    mov rax, [x]\nx:  dq 0\n'),
    ('default-multi', 'bits 64\ndefault rel abs\nsection .text\n    mov rax, [x]\nx:  dq 0\n'),
    ('default-explicit-abs', 'bits 64\ndefault rel\nsection .text\n    mov rax, [abs x]\nx:  dq 0\n'),
    ('default-explicit-rel', 'bits 64\ndefault abs\nsection .text\n    mov rax, [rel x]\nx:  dq 0\n'),
    ('default-32', 'bits 32\ndefault rel\nsection .text\n    mov eax, [x]\nx:  dd 0\n'),
    ('default-invalid', 'bits 64\ndefault weird\nsection .text\n    mov rax, [x]\nx:  dq 0\n'),
    ('struc', 'struc point\n    .x resd 1\n    .y resd 1\nendstruc\nbits 32\np: istruc point\n    at point.x, dd 1\n    at point.y, dd 2\niend\n'),
    # struc 成员是绝对偏移：`dd p.a, p.b, p.c, p_size` 几个常量必须与 NASM 同值。
    # 成员只能用 `res*`（NASM 的 struc 在 [ABSOLUTE] 空间里，发字节会报错）。
    ('struc-members', 'struc p\n    .a resd 1\n    .b resw 1\n    .c resb 1\nendstruc\nbits 32\ndd p.a, p.b, p.c, p_size\n'),
    # endstruc 恢复的是「进入时具名的节」，不是「进入时的绝对段」——
    # 在 .data 里定义 struc 而让后面误落 .text 就差一整节。.text 这里写足
    # 4 字节，免得撞上 `-f bin` 的节对齐差（见 bin-section-align 用例）。
    ('struc-in-data', 'bits 32\nsection .text\ndb 0x11,0x12,0x13,0x14\nsection .data\ndb 0xAA\nstruc p\n    .x resd 1\nendstruc\ndd p_size\ndb 0x22\n'),
    # `at .member`（相对当前 istruc 结构名）+ iend 补零到 NAME_size
    ('struc-at-dot', 'struc p\n    .x resd 1\n    .y resd 1\nendstruc\nbits 32\nq: istruc p\n    at .x, dd 1\niend\ndb 0x7F\n'),
    ('struc-resb-tail', 'struc buf\n    .len resd 1\n    .data resb 6\nendstruc\nbits 32\ndd buf_size\n'),
    # 嵌套 struc：NASM 的 endstruc 恢复外层具名节，外层 NAME_size 变成
    # 「节偏移 - 0」、内层之后的 .member 落进真实节且仍归内层名（宏上下文
    # 没有 %pop）。实测 outer_size 随 .text/.data 内容变化，属实现副产物，
    # tatum 直接拒收（AS246）。
    ('struc-nested', 'struc outer\n    .x resd 1\n    struc inner\n        .y resd 1\n    endstruc\nendstruc\nbits 32\ndd outer_size\n'),
    ('struc-db-inside', 'struc s\n    .a resd 1\n    db 1\nendstruc\n'),
    ('struc-with-base', 'struc p 4\n    .x resd 1\nendstruc\n'),
    ('at-outside-istruc', 'struc p\n    .x resd 1\nendstruc\nbits 32\n    at p.x, dd 1\n'),
    ('iend-outside-istruc', 'struc p\n    .x resd 1\nendstruc\nbits 32\niend\n'),
    ('at-unknown-member', 'struc p\n    .x resd 1\nendstruc\nbits 32\nq: istruc p\n    at p.y, dd 1\niend\n'),
    ('resb', 'bits 16\nbuf: resb 16\n'),
    ('align', 'bits 16\ndb 1\nalign 16\ndb 2\n'),
    ('times-dd', 'bits 32\ntimes 4 dd 0\n'),
    ('dup-32bit', 'bits 32\ndd 1, 2, 3\n'),
    ('string-with-backslash', 'bits 16\ndb "a\\nb"\n'),
    ('backtick-escape', 'bits 16\ndb `a\\nb`\n'),
    ('charconst-in-arith', 'bits 16\ndw \'ab\' + 1\n'),
    ('brackets-seg', 'bits 16\nmov ax, [es:di]\n'),
    ('brackets-seg-disp', 'bits 16\nmov ax, [es:di+4]\n'),
    ('brackets-seg-cs', 'bits 16\nmov ax, [cs:bx]\n'),
    ('brackets-seg-32', 'bits 32\nmov eax, [fs:eax]\n'),
    ('brackets-seg-far', 'bits 16\njmp far [es:bx+si+8]\n'),
    ('brackets-seg-les', 'bits 16\nles dx, [es:di+0x10]\n'),
    ('brackets-seg-64-fs', 'bits 64\nmov rax, [fs:rbx]\n'),
    ('brackets-seg-not-first', 'bits 16\nmov ax, [bx+es:di]\n'),
    ('brackets-seg-conflict', 'bits 16\nmov ax, [es:ds:di]\n'),
    ('brackets-seg-outside-conflict', 'bits 16\nmov ax, ds:[es:bx]\n'),
    ('brackets-seg-64-es', 'bits 64\nmov rax, [es:rbx]\n'),
    ('far-jump', 'bits 16\njmp 0x1234:0x5678\n'),
    ('numeric-label', 'bits 16\n.start:\n    jmp .start\n'),
    ('colon-equals', 'bits 16\nfoo := 5\ndb foo\n'),
    # 括号只是分组：`(eax - 1) * 1` 与去括号写法同字节（NASM eval.c）
    ('paren-group', 'bits 32\nmov dl, byte [esi + (eax - 1) * 1]\n'),
    # 被乘过比例的寄存器不作基址（NOTBASE），base/index 互换
    ('scaled-not-base', 'bits 32\nmov dl, byte [eax * 1 + esi]\n'),
    # VEX 可省略的中位操作数（insns.dat 的 `xmmreg*`）
    ('vex-omitted-nds', 'bits 32\nvpalignr xmm0, xmm1, 4\n'),
    # 整型数据伪指令里的浮点字面量按该宽度的浮点格式写位模式
    ('dd-float-bulk', 'bits 32\ntimes 2 dd 1.847759065022573512256366\n'),
    # TC-164 / ADR-0116：SSE 谓词比较别名，与基础指令 + imm8 逐字节相同。
    ('cmp-pred-eqps', 'bits 64\ncmpeqps xmm0, xmm1\n'),
    ('cmp-pred-eqpd', 'bits 64\ncmpeqpd xmm0, xmm1\n'),
    ('cmp-pred-eqss', 'bits 64\ncmpeqss xmm0, xmm1\n'),
    ('cmp-pred-eqsd', 'bits 64\ncmpeqsd xmm0, xmm1\n'),
    ('cmp-pred-ltps', 'bits 64\ncmpltps xmm0, xmm1\n'),
    ('cmp-pred-ltpd', 'bits 64\ncmpltpd xmm0, xmm1\n'),
    ('cmp-pred-ltss', 'bits 64\ncmpltss xmm0, xmm1\n'),
    ('cmp-pred-ltsd', 'bits 64\ncmpltsd xmm0, xmm1\n'),
    ('cmp-pred-leps', 'bits 64\ncmpleps xmm0, xmm1\n'),
    ('cmp-pred-lepd', 'bits 64\ncmplepd xmm0, xmm1\n'),
    ('cmp-pred-less', 'bits 64\ncmpless xmm0, xmm1\n'),
    ('cmp-pred-lesd', 'bits 64\ncmplesd xmm0, xmm1\n'),
    ('cmp-pred-unordps', 'bits 64\ncmpunordps xmm0, xmm1\n'),
    ('cmp-pred-unordpd', 'bits 64\ncmpunordpd xmm0, xmm1\n'),
    ('cmp-pred-unordss', 'bits 64\ncmpunordss xmm0, xmm1\n'),
    ('cmp-pred-unordsd', 'bits 64\ncmpunordsd xmm0, xmm1\n'),
    ('cmp-pred-ordps', 'bits 64\ncmpordps xmm0, xmm1\n'),
    ('cmp-pred-ordpd', 'bits 64\ncmpordpd xmm0, xmm1\n'),
    ('cmp-pred-ordss', 'bits 64\ncmpordss xmm0, xmm1\n'),
    ('cmp-pred-ordsd', 'bits 64\ncmpordsd xmm0, xmm1\n'),
    # TC-165 / ADR-0117：SSE/VEX 近似倒数与倒数平方根（0F 52/53）。
    ('recip-rsqrtps', 'bits 64\nrsqrtps xmm0, xmm1\n'),
    ('recip-rsqrtss', 'bits 64\nrsqrtss xmm0, xmm1\n'),
    ('recip-rcpps', 'bits 64\nrcpps xmm0, xmm1\n'),
    ('recip-rcpss', 'bits 64\nrcpss xmm0, xmm1\n'),
    ('recip-vrsqrtps', 'bits 64\nvrsqrtps ymm0, ymm1\n'),
    ('recip-vrsqrtss', 'bits 64\nvrsqrtss xmm0, xmm1, xmm2\n'),
    ('recip-vrcpps', 'bits 64\nvrcpps ymm0, ymm1\n'),
    ('recip-vrcpss', 'bits 64\nvrcpss xmm0, xmm1, xmm2\n'),

    # TC-166 / ADR-0118：vcmp 谓词别名全族（解析式入口）。
    ('vcmp-ltos-ps', 'bits 64\nvcmplt_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-leos-ps', 'bits 64\nvcmple_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-unordq-ps', 'bits 64\nvcmpunord_qps xmm0, xmm1, xmm2\n'),
    ('vcmp-nequq-ps', 'bits 64\nvcmpneq_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-nltus-ps', 'bits 64\nvcmpnlt_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-nleus-ps', 'bits 64\nvcmpnle_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-ordq-ps', 'bits 64\nvcmpord_qps xmm0, xmm1, xmm2\n'),
    ('vcmp-equq-ps', 'bits 64\nvcmpeq_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-ngeus-ps', 'bits 64\nvcmpnge_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-ngtus-ps', 'bits 64\nvcmpngt_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-falseoq-ps', 'bits 64\nvcmpfalse_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-neqoq-ps', 'bits 64\nvcmpneq_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-geos-ps', 'bits 64\nvcmpge_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-gtos-ps', 'bits 64\nvcmpgt_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-trueuq-ps', 'bits 64\nvcmptrue_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-eqos-ps', 'bits 64\nvcmpeq_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-ltoq-ps', 'bits 64\nvcmplt_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-leoq-ps', 'bits 64\nvcmple_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-unords-ps', 'bits 64\nvcmpunord_sps xmm0, xmm1, xmm2\n'),
    ('vcmp-nequs-ps', 'bits 64\nvcmpneq_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-nltuq-ps', 'bits 64\nvcmpnlt_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-nleuq-ps', 'bits 64\nvcmpnle_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-ords-ps', 'bits 64\nvcmpord_sps xmm0, xmm1, xmm2\n'),
    ('vcmp-equs-ps', 'bits 64\nvcmpeq_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-ngeuq-ps', 'bits 64\nvcmpnge_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-ngtuq-ps', 'bits 64\nvcmpngt_uqps xmm0, xmm1, xmm2\n'),
    ('vcmp-falseos-ps', 'bits 64\nvcmpfalse_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-neqos-ps', 'bits 64\nvcmpneq_osps xmm0, xmm1, xmm2\n'),
    ('vcmp-geoq-ps', 'bits 64\nvcmpge_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-gtoq-ps', 'bits 64\nvcmpgt_oqps xmm0, xmm1, xmm2\n'),
    ('vcmp-trueus-ps', 'bits 64\nvcmptrue_usps xmm0, xmm1, xmm2\n'),
    ('vcmp-eq-pd', 'bits 64\nvcmpeqpd ymm0, ymm1, ymm2\n'),
    ('vcmp-lt-pd', 'bits 64\nvcmpltpd ymm0, ymm1, ymm2\n'),
    ('vcmp-le-pd', 'bits 64\nvcmplepd ymm0, ymm1, ymm2\n'),
    ('vcmp-unord-pd', 'bits 64\nvcmpunordpd ymm0, ymm1, ymm2\n'),
    ('vcmp-neq-pd', 'bits 64\nvcmpneqpd ymm0, ymm1, ymm2\n'),
    ('vcmp-nlt-pd', 'bits 64\nvcmpnltpd ymm0, ymm1, ymm2\n'),
    ('vcmp-nle-pd', 'bits 64\nvcmpnlepd ymm0, ymm1, ymm2\n'),
    ('vcmp-ord-pd', 'bits 64\nvcmpordpd ymm0, ymm1, ymm2\n'),
    ('vcmp-false-pd', 'bits 64\nvcmpfalsepd ymm0, ymm1, ymm2\n'),
    ('vcmp-true-pd', 'bits 64\nvcmptruepd ymm0, ymm1, ymm2\n'),
    ('vcmp-ge-pd', 'bits 64\nvcmpgepd ymm0, ymm1, ymm2\n'),
    ('vcmp-gt-pd', 'bits 64\nvcmpgtpd ymm0, ymm1, ymm2\n'),
    ('vcmp-nge-pd', 'bits 64\nvcmpngepd ymm0, ymm1, ymm2\n'),
    ('vcmp-ngt-pd', 'bits 64\nvcmpngtpd ymm0, ymm1, ymm2\n'),
    ('cmp-neq-ps', 'bits 64\ncmpneqps xmm0, xmm1\n'),
    ('cmp-neq-pd', 'bits 64\ncmpneqpd xmm0, xmm1\n'),
    ('cmp-neq-ss', 'bits 64\ncmpneqss xmm0, xmm1\n'),
    ('cmp-neq-sd', 'bits 64\ncmpneqsd xmm0, xmm1\n'),
    ('cmp-nlt-ps', 'bits 64\ncmpnltps xmm0, xmm1\n'),
    ('cmp-nlt-pd', 'bits 64\ncmpnltpd xmm0, xmm1\n'),
    ('cmp-nlt-ss', 'bits 64\ncmpnltss xmm0, xmm1\n'),
    ('cmp-nlt-sd', 'bits 64\ncmpnltsd xmm0, xmm1\n'),
    ('cmp-nle-ps', 'bits 64\ncmpnleps xmm0, xmm1\n'),
    ('cmp-nle-pd', 'bits 64\ncmpnlepd xmm0, xmm1\n'),
    ('cmp-nle-ss', 'bits 64\ncmpnless xmm0, xmm1\n'),
    ('cmp-nle-sd', 'bits 64\ncmpnlesd xmm0, xmm1\n'),
    ('vcmp-eq-usss-xmm', 'bits 64\nvcmpeq_usss xmm0, xmm1, xmm2\n'),
    ('vcmp-nle-uqsd-mem', 'bits 64\nvcmpnle_uqsd xmm0, xmm1, [rax]\n'),
    # TC-166 / ADR-0118：VEX 的省略中位写法（两操作数 + 隐式 imm8）。
    ('vcmp2-ltos-ps', 'bits 64\nvcmplt_osps xmm0, xmm1\n'),
    ('vcmp2-leos-ps', 'bits 64\nvcmple_osps xmm0, xmm1\n'),
    ('vcmp2-unordq-ps', 'bits 64\nvcmpunord_qps xmm0, xmm1\n'),
    ('vcmp2-nequq-ps', 'bits 64\nvcmpneq_uqps xmm0, xmm1\n'),
    ('vcmp2-nltus-ps', 'bits 64\nvcmpnlt_usps xmm0, xmm1\n'),
    ('vcmp2-nleus-ps', 'bits 64\nvcmpnle_usps xmm0, xmm1\n'),
    ('vcmp2-ordq-ps', 'bits 64\nvcmpord_qps xmm0, xmm1\n'),
    ('vcmp2-equq-ps', 'bits 64\nvcmpeq_uqps xmm0, xmm1\n'),
    ('vcmp2-ngeus-ps', 'bits 64\nvcmpnge_usps xmm0, xmm1\n'),
    ('vcmp2-ngtus-ps', 'bits 64\nvcmpngt_usps xmm0, xmm1\n'),
    ('vcmp2-falseoq-ps', 'bits 64\nvcmpfalse_oqps xmm0, xmm1\n'),
    ('vcmp2-neqoq-ps', 'bits 64\nvcmpneq_oqps xmm0, xmm1\n'),
    ('vcmp2-geos-ps', 'bits 64\nvcmpge_osps xmm0, xmm1\n'),
    ('vcmp2-gtos-ps', 'bits 64\nvcmpgt_osps xmm0, xmm1\n'),
    ('vcmp2-trueuq-ps', 'bits 64\nvcmptrue_uqps xmm0, xmm1\n'),
    ('vcmp2-eqos-ps', 'bits 64\nvcmpeq_osps xmm0, xmm1\n'),
    ('vcmp2-ltoq-ps', 'bits 64\nvcmplt_oqps xmm0, xmm1\n'),
    ('vcmp2-leoq-ps', 'bits 64\nvcmple_oqps xmm0, xmm1\n'),
    ('vcmp2-unords-ps', 'bits 64\nvcmpunord_sps xmm0, xmm1\n'),
    ('vcmp2-nequs-ps', 'bits 64\nvcmpneq_usps xmm0, xmm1\n'),
    ('vcmp2-nltuq-ps', 'bits 64\nvcmpnlt_uqps xmm0, xmm1\n'),
    ('vcmp2-nleuq-ps', 'bits 64\nvcmpnle_uqps xmm0, xmm1\n'),
    ('vcmp2-ords-ps', 'bits 64\nvcmpord_sps xmm0, xmm1\n'),
    ('vcmp2-equs-ps', 'bits 64\nvcmpeq_usps xmm0, xmm1\n'),
    ('vcmp2-ngeuq-ps', 'bits 64\nvcmpnge_uqps xmm0, xmm1\n'),
    ('vcmp2-ngtuq-ps', 'bits 64\nvcmpngt_uqps xmm0, xmm1\n'),
    ('vcmp2-falseos-ps', 'bits 64\nvcmpfalse_osps xmm0, xmm1\n'),
    ('vcmp2-neqos-ps', 'bits 64\nvcmpneq_osps xmm0, xmm1\n'),
    ('vcmp2-geoq-ps', 'bits 64\nvcmpge_oqps xmm0, xmm1\n'),
    ('vcmp2-gtoq-ps', 'bits 64\nvcmpgt_oqps xmm0, xmm1\n'),
    ('vcmp2-trueus-ps', 'bits 64\nvcmptrue_usps xmm0, xmm1\n'),
    ('vcmp2-eq-sd', 'bits 64\nvcmpeqsd xmm0, xmm1\n'),
    ('vcmp2-lt-sd', 'bits 64\nvcmpltsd xmm0, xmm1\n'),
    ('vcmp2-le-sd', 'bits 64\nvcmplesd xmm0, xmm1\n'),
    ('vcmp2-unord-sd', 'bits 64\nvcmpunordsd xmm0, xmm1\n'),
    ('vcmp2-neq-sd', 'bits 64\nvcmpneqsd xmm0, xmm1\n'),
    ('vcmp2-nlt-sd', 'bits 64\nvcmpnltsd xmm0, xmm1\n'),
    ('vcmp2-nle-sd', 'bits 64\nvcmpnlesd xmm0, xmm1\n'),
    ('vcmp2-ord-sd', 'bits 64\nvcmpordsd xmm0, xmm1\n'),
    ('vcmp2-false-sd', 'bits 64\nvcmpfalsesd xmm0, xmm1\n'),
    ('vcmp2-true-sd', 'bits 64\nvcmptruesd xmm0, xmm1\n'),
    ('vcmp2-ge-sd', 'bits 64\nvcmpgesd xmm0, xmm1\n'),
    ('vcmp2-gt-sd', 'bits 64\nvcmpgtsd xmm0, xmm1\n'),
    ('vcmp2-nge-sd', 'bits 64\nvcmpngesd xmm0, xmm1\n'),
    ('vcmp2-ngt-sd', 'bits 64\nvcmpngtsd xmm0, xmm1\n'),

    # TC-167 / ADR-0119：64 位元素宽的打包比较（0F 38 37 的 W0 形态）。
    ('cmpq-pcmpgtq', 'bits 64\npcmpgtq xmm0, xmm1\n'),
    ('cmpq-pcmpgtq-mem', 'bits 64\npcmpgtq xmm0, [ebx]\n'),
    ('cmpq-vpcmpgtq', 'bits 64\nvpcmpgtq xmm0, xmm1, xmm2\n'),
    ('cmpq-vpcmpgtq-ymm-mem', 'bits 64\nvpcmpgtq ymm0, ymm1, [ebx]\n'),

    # TC-169 / ADR-0121：PCLMULQDQ 别名族（源码层注入固定 imm8）。
    # imm8 = 首段 lq/hq → bit0、次段 → bit4，与 SDM 的等价别名一致。
    ('pclmul-lqlq', 'bits 64\npclmullqlqdq xmm0, xmm1\n'),
    ('pclmul-hqlq', 'bits 64\npclmulhqlqdq xmm0, xmm1\n'),
    ('pclmul-lqhq', 'bits 64\npclmullqhqdq xmm0, xmm1\n'),
    ('pclmul-hqhq', 'bits 64\npclmulhqhqdq xmm0, xmm1\n'),
    ('pclmul-hqhq-mem', 'bits 64\npclmulhqhqdq xmm0, [ebx]\n'),
    ('pclmul-v-lqlq', 'bits 64\nvpclmullqlqdq xmm0, xmm1, xmm2\n'),
    ('pclmul-v-ymm', 'bits 64\nvpclmulhqhqdq ymm0, ymm1, ymm2\n'),
    ('pclmul-v-zmm', 'bits 64\nvpclmulhqhqdq zmm0, zmm1, zmm2\n'),
    ('pclmul-v2', 'bits 64\nvpclmulhqhqdq xmm0, xmm1\n'),

    # TC-170 / ADR-0122：x87 控制字 / BCD / 整数比较族，以及 WAIT 前缀序
    # （`9B` 是独立指令，必须排在地址尺寸前缀之前）。
    ('x87-fstcw', 'bits 64\nfstcw word [rax]\n'),
    ('x87-fstcw-67', 'bits 64\nfstcw [eax]\n'),
    ('x87-fstsw-67', 'bits 64\nfstsw word [eax]\n'),
    ('x87-fbld', 'bits 64\nfbld [eax]\n'),
    ('x87-fbstp', 'bits 64\nfbstp [eax]\n'),
    ('x87-ficom-w', 'bits 64\nficom word [eax]\n'),
    ('x87-ficom-d', 'bits 64\nficom dword [eax]\n'),
    ('x87-ficomp-d', 'bits 64\nficomp dword [eax]\n'),

    # TC-171 / ADR-0123：VEX 遗留移动与 MXCSR 状态族（VEX.128）。
    # 后四条是 NASM 的省略中位缩写（展开为「目的兼作中位源」）。
    ('vex-movhlps', 'bits 64\nvmovhlps xmm0, xmm1, xmm2\n'),
    ('vex-movlhps', 'bits 64\nvmovlhps xmm0, xmm1, xmm2\n'),
    ('vex-movhpd-load', 'bits 64\nvmovhpd xmm0, xmm1, [eax]\n'),
    ('vex-movhpd-store', 'bits 64\nvmovhpd [eax], xmm0\n'),
    ('vex-movhps-load', 'bits 64\nvmovhps xmm0, xmm1, [eax]\n'),
    ('vex-movhps-store', 'bits 64\nvmovhps [eax], xmm0\n'),
    ('vex-movlpd-load', 'bits 64\nvmovlpd xmm0, xmm1, [eax]\n'),
    ('vex-movlpd-store', 'bits 64\nvmovlpd [eax], xmm0\n'),
    ('vex-movlps-load', 'bits 64\nvmovlps xmm0, xmm1, [eax]\n'),
    ('vex-movlps-store', 'bits 64\nvmovlps [eax], xmm0\n'),
    ('vex-movntdqa', 'bits 64\nvmovntdqa xmm0, [eax]\n'),
    ('vex-maskmovdqu', 'bits 64\nvmaskmovdqu xmm0, xmm1\n'),
    ('vex-ldmxcsr', 'bits 64\nvldmxcsr [eax]\n'),
    ('vex-stmxcsr', 'bits 64\nvstmxcsr [eax]\n'),
    ('vex-movhlps-2', 'bits 64\nvmovhlps xmm0, xmm1\n'),
    ('vex-movlhps-2', 'bits 64\nvmovlhps xmm0, xmm1\n'),
    ('vex-movhpd-2', 'bits 64\nvmovhpd xmm0, [eax]\n'),
    ('vex-movlps-2', 'bits 64\nvmovlps xmm0, [eax]\n'),

    # TC-172 / ADR-0124：系统新指令小族。rdpid/lkgs 的 32/16 位拼写与
    # 64/32 位拼写字节相同，两种写法都要对拍；movdiri 覆盖 REX.R/W。
    ('sys-rdpid-32', 'bits 64\nrdpid eax\n'),
    ('sys-rdpid-64', 'bits 64\nrdpid rax\n'),
    ('sys-rdpid-r8', 'bits 64\nrdpid r8\n'),
    ('sys-cldemote-67', 'bits 64\ncldemote [eax]\n'),
    ('sys-cldemote', 'bits 64\ncldemote [rax]\n'),
    ('sys-movdiri-d', 'bits 64\nmovdiri [eax], eax\n'),
    ('sys-movdiri-q', 'bits 64\nmovdiri [rax], rax\n'),
    ('sys-movdiri-r8', 'bits 64\nmovdiri [rax], r8\n'),
    ('sys-ptwrite-32', 'bits 64\nptwrite eax\n'),
    ('sys-ptwrite-64', 'bits 64\nptwrite rax\n'),
    ('sys-senduipi', 'bits 64\nsenduipi rax\n'),
    ('sys-senduipi-r8', 'bits 64\nsenduipi r8\n'),
    ('sys-umwait', 'bits 64\numwait eax\n'),
    ('sys-tpause', 'bits 64\ntpause eax\n'),
    ('sys-lkgs-r32', 'bits 64\nlkgs eax\n'),
    ('sys-lkgs-r16', 'bits 64\nlkgs ax\n'),
    ('sys-lkgs-mem', 'bits 64\nlkgs word [rax]\n'),
    ('sys-lkgs-mem-67', 'bits 64\nlkgs [eax]\n'),

    # TC-174 / ADR-0126：操作数即地址的三条指令。地址尺寸决定寄存器宽度：
    # 64 位模式 r32 发 0x67、r64 不发；32/16 位按默认地址尺寸切换。
    # NASM 在 bits 32 拒绝 enqcmd eax, [ebx]（自身缺口），该组合不入矩阵。
    ('sys-umonitor-64', 'bits 64\numonitor rax\n'),
    ('sys-umonitor-32', 'bits 64\numonitor eax\n'),
    ('sys-umonitor-16-32', 'bits 32\numonitor ax\n'),
    ('sys-umonitor-16-16', 'bits 16\numonitor ax\n'),
    ('sys-umonitor-32-16', 'bits 16\numonitor eax\n'),
    ('sys-umonitor-r8', 'bits 64\numonitor r8\n'),
    ('sys-movdir64b-q', 'bits 64\nmovdir64b rax, [rbx]\n'),
    ('sys-movdir64b-d', 'bits 64\nmovdir64b eax, [ebx]\n'),
    ('sys-movdir64b-d32', 'bits 32\nmovdir64b eax, [ebx]\n'),
    ('sys-movdir64b-w16', 'bits 16\nmovdir64b ax, [bx]\n'),
    ('sys-movdir64b-w16-32', 'bits 32\nmovdir64b ax, [bx]\n'),
    ('sys-movdir64b-r8', 'bits 64\nmovdir64b r8, [r8]\n'),
    ('sys-enqcmd-q', 'bits 64\nenqcmd rax, [rbx]\n'),
    ('sys-enqcmd-d', 'bits 64\nenqcmd eax, [ebx]\n'),
    ('sys-enqcmd-w16', 'bits 16\nenqcmd ax, [bx]\n'),
    ('sys-enqcmd-w16-32', 'bits 32\nenqcmd ax, [bx]\n'),
    ('sys-enqcmds-q', 'bits 64\nenqcmds rax, [rbx]\n'),
    ('sys-enqcmds-d', 'bits 64\nenqcmds eax, [ebx]\n'),
    ('sys-enqcmds-r8', 'bits 64\nenqcmds r8, [r8]\n'),

    # TC-185 / ADR-0129：AVX-512 整数补口。覆盖寄存器、disp8×N、广播、
    # 掩码与立即数；判据一律逐字节相同。
    ('avx512-vpandq-z', 'bits 64\nvpandq zmm0, zmm1, zmm2\n'),
    ('avx512-vpandq-mem', 'bits 64\nvpandq zmm0, zmm1, [rax+0x40]\n'),
    ('avx512-vpandq-bcst', 'bits 64\nvpandq zmm0, zmm1, [rax+8]{1to8}\n'),
    ('avx512-vpandnq', 'bits 64\nvpandnq ymm0, ymm1, ymm2\n'),
    ('avx512-vporq', 'bits 64\nvporq xmm0, xmm1, xmm2\n'),
    ('avx512-vpxorq-mask', 'bits 64\nvpxorq zmm0{k3}{z}, zmm1, zmm2\n'),
    ('avx512-vpermw-z', 'bits 64\nvpermw zmm0, zmm1, zmm2\n'),
    ('avx512-vpermw-x-mem', 'bits 64\nvpermw xmm0, xmm1, [rax+0x10]\n'),
    ('avx512-vpcompressb-mem', 'bits 64\nvpcompressb [rax]{k1}, xmm0\n'),
    ('avx512-vpcompressb-d8',
     'bits 64\nvpcompressb [rax+0x10]{k1}, xmm2\n'),
    ('avx512-vpcompressb-reg',
     'bits 64\nvpcompressb xmm0{k1}{z}, xmm1\n'),
    ('avx512-vpcompressw-d8',
     'bits 64\nvpcompressw [rax+0x20]{k1}, xmm2\n'),
    ('avx512-vpexpandb-mem',
     'bits 64\nvpexpandb xmm0{k1}{z}, [rax+0x10]\n'),
    ('avx512-vpexpandw-d8',
     'bits 64\nvpexpandw xmm0{k1}{z}, [rax+0x20]\n'),
    ('avx512-vpopcntb', 'bits 64\nvpopcntb xmm0, xmm1\n'),
    ('avx512-vpopcntw-z', 'bits 64\nvpopcntw zmm0, zmm1\n'),
    ('avx512-vpopcntd-mem',
     'bits 64\nvpopcntd xmm0{k1}{z}, [rax+0x10]\n'),
    ('avx512-vpopcntq', 'bits 64\nvpopcntq zmm0, zmm1\n'),
    ('avx512-vpdpbusd-x', 'bits 64\nvpdpbusd xmm0, xmm1, xmm2\n'),
    ('avx512-vpdpbusd-bcst',
     'bits 64\nvpdpbusd zmm0, zmm1, [rax+4]{1to16}\n'),
    ('avx512-vpdpbusds', 'bits 64\nvpdpbusds zmm0, zmm1, zmm2\n'),
    ('avx512-vpdpwssd', 'bits 64\nvpdpwssd zmm0, zmm1, zmm2\n'),
    ('avx512-vpdpwssds', 'bits 64\nvpdpwssds zmm0, zmm1, zmm2\n'),
    ('avx512-vpshldw-imm', 'bits 64\nvpshldw xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshldd-imm', 'bits 64\nvpshldd xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshldq-imm', 'bits 64\nvpshldq xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshrdw-imm', 'bits 64\nvpshrdw xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshrdd-imm', 'bits 64\nvpshrdd xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshrdq-imm', 'bits 64\nvpshrdq xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vpshldvw', 'bits 64\nvpshldvw xmm0, xmm1, xmm2\n'),
    ('avx512-vpshldvd-mem',
     'bits 64\nvpshldvd zmm0, zmm1, [rax+0x40]\n'),
    ('avx512-vpshldvq', 'bits 64\nvpshldvq xmm0, xmm1, xmm2\n'),
    ('avx512-vpshrdvw', 'bits 64\nvpshrdvw xmm0, xmm1, xmm2\n'),
    ('avx512-vpshrdvd', 'bits 64\nvpshrdvd xmm0, xmm1, xmm2\n'),
    ('avx512-vpshrdvq', 'bits 64\nvpshrdvq xmm0, xmm1, xmm2\n'),
    # TC-186 / ADR-0130：AVX-512 浮点补口（插入/抽取通道、修约、标量）。
    ('avx512-vinsertf32x4', 'bits 64\nvinsertf32x4 zmm0, zmm1, xmm2, 1\n'),
    ('avx512-vinsertf32x4-mem',
     'bits 64\nvinsertf32x4 zmm0, zmm1, [rax+0x10], 1\n'),
    ('avx512-vinsertf32x4-mask',
     'bits 64\nvinsertf32x4 zmm0{k3}{z}, zmm1, xmm2, 1\n'),
    ('avx512-vinsertf32x4-short', 'bits 64\nvinsertf32x4 zmm0, xmm1, 1\n'),
    ('avx512-vinsertf32x8',
     'bits 64\nvinsertf32x8 zmm0, zmm1, ymm2, 2\n'),
    ('avx512-vinsertf32x8-mem',
     'bits 64\nvinsertf32x8 zmm0, zmm1, [rax+0x20], 2\n'),
    ('avx512-vinsertf64x4',
     'bits 64\nvinsertf64x4 zmm0, zmm1, ymm2, 2\n'),
    ('avx512-vinserti32x4-mem',
     'bits 64\nvinserti32x4 zmm0, zmm1, [rax+0x10], 3\n'),
    ('avx512-vinserti32x8',
     'bits 64\nvinserti32x8 zmm0, zmm1, ymm2, 3\n'),
    ('avx512-vinserti64x2-l1',
     'bits 64\nvinserti64x2 ymm0, ymm1, xmm2, 1\n'),
    ('avx512-vinserti64x2-mem',
     'bits 64\nvinserti64x2 zmm0, zmm1, [rax+0x10], 1\n'),
    ('avx512-vinserti64x4',
     'bits 64\nvinserti64x4 zmm0, zmm1, ymm2, 1\n'),
    ('avx512-vextractf32x4',
     'bits 64\nvextractf32x4 xmm0, zmm1, 1\n'),
    ('avx512-vextractf32x4-mem',
     'bits 64\nvextractf32x4 [rax+0x10], zmm1, 1\n'),
    ('avx512-vextractf32x8',
     'bits 64\nvextractf32x8 ymm0, zmm1, 1\n'),
    ('avx512-vextractf32x8-mem',
     'bits 64\nvextractf32x8 [rax+0x20], zmm1, 1\n'),
    ('avx512-vextractf64x4',
     'bits 64\nvextractf64x4 ymm0, zmm1, 1\n'),
    ('avx512-vextracti32x4-mem',
     'bits 64\nvextracti32x4 [rax+0x10], zmm1, 1\n'),
    ('avx512-vextracti32x8',
     'bits 64\nvextracti32x8 ymm0, zmm1, 1\n'),
    ('avx512-vextracti64x2-l1',
     'bits 64\nvextracti64x2 xmm0, ymm1, 1\n'),
    ('avx512-vextracti64x2-mem',
     'bits 64\nvextracti64x2 [rax+0x10], zmm1, 1\n'),
    ('avx512-vextracti64x4',
     'bits 64\nvextracti64x4 ymm0, zmm1, 1\n'),
    ('avx512-vfixupimmps',
     'bits 64\nvfixupimmps zmm0, zmm1, zmm2, 3\n'),
    ('avx512-vfixupimmps-mem',
     'bits 64\nvfixupimmps zmm0, zmm1, [rax+0x40], 3\n'),
    ('avx512-vfixupimmps-bcst',
     'bits 64\nvfixupimmps zmm0, zmm1, [rax+0x40]{1to16}, 3\n'),
    ('avx512-vfixupimmpd-bcst',
     'bits 64\nvfixupimmpd zmm0, zmm1, [rax+0x40]{1to8}, 3\n'),
    ('avx512-vrcp14ss-mem',
     'bits 64\nvrcp14ss xmm0, xmm1, [rax+4]\n'),
    ('avx512-vrcp14sd-mem',
     'bits 64\nvrcp14sd xmm0, xmm1, [rax+8]\n'),
    ('avx512-vrsqrt14ss',
     'bits 64\nvrsqrt14ss xmm0, xmm1, xmm2\n'),
    ('avx512-vrsqrt14sd-mem',
     'bits 64\nvrsqrt14sd xmm0, xmm1, [rax+8]\n'),
    ('avx512-vfixupimmps-high',
     'bits 64\nvfixupimmps zmm16, zmm17, zmm18, 3\n'),
    # TC-187 / ADR-0131：AVX-512 标量浮点补口 + BUG-037 元组回归。
    ('avx512-vfixupimmss', 'bits 64\nvfixupimmss xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vfixupimmss-mem',
     'bits 64\nvfixupimmss xmm0, xmm1, [rax+4], 3\n'),
    ('avx512-vfixupimmss-mem-disp',
     'bits 64\nvfixupimmss xmm0, xmm1, [rax+0x40], 3\n'),
    ('avx512-vfixupimmss-mask',
     'bits 64\nvfixupimmss xmm0{k3}{z}, xmm1, xmm2, 3\n'),
    ('avx512-vfixupimmss-short',
     'bits 64\nvfixupimmss xmm0, [rax+4], 3\n'),
    ('avx512-vfixupimmsd-mem',
     'bits 64\nvfixupimmsd xmm0, xmm1, [rax+8], 3\n'),
    ('avx512-vfixupimmsd-mem-disp',
     'bits 64\nvfixupimmsd xmm0, xmm1, [rax+0x40], 3\n'),
    ('avx512-vfpclassss', 'bits 64\nvfpclassss k1, xmm2, 3\n'),
    ('avx512-vfpclassss-mem', 'bits 64\nvfpclassss k1, [rax+4], 3\n'),
    ('avx512-vfpclassss-mem-disp',
     'bits 64\nvfpclassss k1, [rax+0x40], 3\n'),
    ('avx512-vfpclasssd', 'bits 64\nvfpclasssd k1, xmm2, 3\n'),
    ('avx512-vfpclasssd-mem-disp',
     'bits 64\nvfpclasssd k1, [rax+0x40], 3\n'),
    ('avx512-vgetmantss', 'bits 64\nvgetmantss xmm0, xmm1, xmm2, 3\n'),
    ('avx512-vgetmantss-mem',
     'bits 64\nvgetmantss xmm0, xmm1, [rax+4], 3\n'),
    ('avx512-vgetmantss-mem-disp',
     'bits 64\nvgetmantss xmm0, xmm1, [rax+0x40], 3\n'),
    ('avx512-vgetmantsd-mem',
     'bits 64\nvgetmantsd xmm0, xmm1, [rax+8], 3\n'),
    ('avx512-vgetmantsd-mem-disp',
     'bits 64\nvgetmantsd xmm0, xmm1, [rax+0x40], 3\n'),
    ('avx512-vfixupimmss-high',
     'bits 64\nvfixupimmss xmm16, xmm17, xmm18, 3\n'),
    ('avx512-vfpclassss-high', 'bits 64\nvfpclassss k1, xmm18, 3\n'),
    ('avx512-vrcp28sd-t8', 'bits 64\nvrcp28sd xmm0, xmm1, [rax+8]\n'),
    ('avx512-vrcp28sd-t8-disp',
     'bits 64\nvrcp28sd xmm0, xmm1, [rax+0x40]\n'),
    ('avx512-vrsqrt28sd-t8', 'bits 64\nvrsqrt28sd xmm0, xmm1, [rax+8]\n'),
    ('avx512-vrsqrt28sd-t8-disp',
     'bits 64\nvrsqrt28sd xmm0, xmm1, [rax+0x40]\n'),
    # TC-188 / ADR-0132：VEX 修约与 EVEX 无符号转换。装饰符写法不入矩阵
    # （NASM 3.02 漏登记这两族的 {er}/{sae}，见 BUG-038）。
    ('avx-vroundss', 'bits 64\nvroundss xmm0, xmm1, xmm2, 3\n'),
    ('avx-vroundss-mem', 'bits 64\nvroundss xmm0, xmm1, [rax+4], 3\n'),
    ('avx-vroundss-mem-disp',
     'bits 64\nvroundss xmm0, xmm1, [rax+0x40], 3\n'),
    ('avx-vroundsd', 'bits 64\nvroundsd xmm0, xmm1, xmm2, 3\n'),
    ('avx-vroundsd-mem', 'bits 64\nvroundsd xmm0, xmm1, [rax+8], 3\n'),
    ('avx-vroundps-xmm', 'bits 64\nvroundps xmm0, xmm1, 3\n'),
    ('avx-vroundps-ymm', 'bits 64\nvroundps ymm0, ymm1, 3\n'),
    ('avx-vroundps-mem', 'bits 64\nvroundps ymm0, [rax], 3\n'),
    ('avx-vroundpd-xmm', 'bits 64\nvroundpd xmm0, xmm1, 3\n'),
    ('avx-vroundpd-ymm', 'bits 64\nvroundpd ymm0, ymm1, 3\n'),
    ('avx-vroundss-high', 'bits 64\nvroundss xmm15, xmm14, xmm13, 7\n'),
    ('avx512-vcvtss2usi', 'bits 64\nvcvtss2usi eax, xmm0\n'),
    ('avx512-vcvtss2usi-r64', 'bits 64\nvcvtss2usi rax, xmm0\n'),
    ('avx512-vcvtss2usi-mem', 'bits 64\nvcvtss2usi eax, [rax+4]\n'),
    ('avx512-vcvtss2usi-mem-disp',
     'bits 64\nvcvtss2usi eax, [rax+0x40]\n'),
    ('avx512-vcvtsd2usi', 'bits 64\nvcvtsd2usi eax, xmm0\n'),
    ('avx512-vcvtsd2usi-r64', 'bits 64\nvcvtsd2usi rax, xmm0\n'),
    ('avx512-vcvtsd2usi-mem', 'bits 64\nvcvtsd2usi eax, [rax+8]\n'),
    ('avx512-vcvtsd2usi-mem-disp',
     'bits 64\nvcvtsd2usi eax, [rax+0x40]\n'),
    ('avx512-vcvttss2usi', 'bits 64\nvcvttss2usi eax, xmm0\n'),
    ('avx512-vcvttss2usi-r64', 'bits 64\nvcvttss2usi rax, xmm0\n'),
    ('avx512-vcvttsd2usi', 'bits 64\nvcvttsd2usi eax, xmm0\n'),
    ('avx512-vcvttsd2usi-r64', 'bits 64\nvcvttsd2usi rax, xmm0\n'),
    ('avx512-vcvtsd2usi-high', 'bits 64\nvcvtsd2usi eax, xmm16\n'),
    ('avx512-vcvttss2usi-high', 'bits 64\nvcvttss2usi rax, xmm31\n'),
    # TC-189 / ADR-0133：EVEX map 5/6 与 AVX10 FP16/BF16 基础算术。
    # 非零位移只列两条 diff（NASM 3.02 把 FP16 标量/16 位广播按 4 字节
    # 元组算 disp8，见 BUG-039），其余用无位移或寄存器形式。
    ('avx10-vaddph-zmm', 'bits 64\nvaddph zmm0, zmm1, zmm2\n'),
    ('avx10-vaddph-ymm', 'bits 64\nvaddph ymm0, ymm1, ymm2\n'),
    ('avx10-vaddph-xmm', 'bits 64\nvaddph xmm0, xmm1, xmm2\n'),
    ('avx10-vaddph-high', 'bits 64\nvaddph zmm16, zmm17, zmm18\n'),
    ('avx10-vaddph-bcst', 'bits 64\nvaddph zmm0, zmm1, [rax]{1to32}\n'),
    ('avx10-vaddph-mask-bcst',
     'bits 64\nvaddph zmm0{k1}{z}, zmm1, [rax]{1to32}\n'),
    ('avx10-vsubph-zmm', 'bits 64\nvsubph zmm0, zmm1, zmm2\n'),
    ('avx10-vmulph-bcst', 'bits 64\nvmulph zmm0, zmm1, [rax]{1to32}\n'),
    ('avx10-vdivph-zmm', 'bits 64\nvdivph zmm0, zmm1, zmm2\n'),
    ('avx10-vmaxph-zmm', 'bits 64\nvmaxph zmm0, zmm1, zmm2\n'),
    ('avx10-vmaxph-sae', 'bits 64\nvmaxph zmm0, zmm1, zmm2, {sae}\n'),
    ('avx10-vminph-ymm', 'bits 64\nvminph ymm0, ymm1, ymm2\n'),
    ('avx10-vsqrtph-zmm', 'bits 64\nvsqrtph zmm0, zmm1\n'),
    ('avx10-vsqrtph-bcst', 'bits 64\nvsqrtph zmm0, [rax]{1to32}\n'),
    ('avx10-vaddsh', 'bits 64\nvaddsh xmm0, xmm1, xmm2\n'),
    ('avx10-vaddsh-mem', 'bits 64\nvaddsh xmm0, xmm1, word [rax]\n'),
    ('avx10-vaddsh-high', 'bits 64\nvaddsh xmm16, xmm17, xmm18\n'),
    ('avx10-vaddsh-er',
     'bits 64\nvaddsh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vsubsh', 'bits 64\nvsubsh xmm0, xmm1, xmm2\n'),
    ('avx10-vmulsh-mem', 'bits 64\nvmulsh xmm0, xmm1, word [rax]\n'),
    ('avx10-vdivsh', 'bits 64\nvdivsh xmm0, xmm1, xmm2\n'),
    ('avx10-vmaxsh-sae', 'bits 64\nvmaxsh xmm0, xmm1, xmm2, {sae}\n'),
    ('avx10-vminsh', 'bits 64\nvminsh xmm0, xmm1, xmm2\n'),
    ('avx10-vsqrtsh', 'bits 64\nvsqrtsh xmm0, xmm1, xmm2\n'),
    ('avx10-vsqrtsh-mem', 'bits 64\nvsqrtsh xmm0, xmm1, word [rax]\n'),
    ('avx10-vdpbf16ps-zmm', 'bits 64\nvdpbf16ps zmm0, zmm1, zmm2\n'),
    ('avx10-vdpbf16ps-bcst',
     'bits 64\nvdpbf16ps zmm0, zmm1, [rax]{1to16}\n'),
    ('avx10-vdpbf16ps-ymm', 'bits 64\nvdpbf16ps ymm0, ymm1, ymm2\n'),
    ('avx10-vdpbf16ps-xmm', 'bits 64\nvdpbf16ps xmm0, xmm1, xmm2\n'),
    ('avx10-vdpbf16ps-high', 'bits 64\nvdpbf16ps zmm16, zmm17, zmm18\n'),
    ('avx10-vaddph-bcst-disp2',
     'bits 64\nvaddph zmm0, zmm1, [rax+2]{1to32}\n'),
    ('avx10-vmaxsh-disp4', 'bits 64\nvmaxsh xmm0, xmm1, word [rax+4]\n'),
    # TC-190 / ADR-0134：AVX512-FP16 向量转换（22 助记符）。
    # 10 条 NASM 3.02 缺口（5 条 128 位 m16bcst 广播、vcvtuqq2ph
    # 全部广播、vcvtudq2ph/vcvtuqq2ph 的 512 位 ER）不入矩阵，
    # 由单测按 iced 字节覆盖，见 BUG-041。
    ('avx10-vcvtph2psx-zmm', 'bits 64\nvcvtph2psx zmm0, ymm1, {sae}\n'),
    ('avx10-vcvtph2psx-l0', 'bits 64\nvcvtph2psx xmm0, xmm1\n'),
    ('avx10-vcvtph2psx-l1', 'bits 64\nvcvtph2psx ymm0, xmm1\n'),
    ('avx10-vcvtph2psx-zmm-bcst', 'bits 64\nvcvtph2psx zmm0, word [rax]{1to16}\n'),
    ('avx10-vcvtph2dq-zmm', 'bits 64\nvcvtph2dq zmm0, ymm1, {rn-sae}\n'),
    ('avx10-vcvtph2dq-l0', 'bits 64\nvcvtph2dq xmm0, xmm1\n'),
    ('avx10-vcvtph2dq-l1', 'bits 64\nvcvtph2dq ymm0, xmm1\n'),
    ('avx10-vcvtph2dq-zmm-bcst', 'bits 64\nvcvtph2dq zmm0, word [rax]{1to16}\n'),
    ('avx10-vcvtph2udq-zmm', 'bits 64\nvcvtph2udq zmm0, ymm1, {rn-sae}\n'),
    ('avx10-vcvtph2udq-l0', 'bits 64\nvcvtph2udq xmm0, xmm1\n'),
    ('avx10-vcvtph2udq-l1', 'bits 64\nvcvtph2udq ymm0, xmm1\n'),
    ('avx10-vcvtph2udq-zmm-bcst', 'bits 64\nvcvtph2udq zmm0, word [rax]{1to16}\n'),
    ('avx10-vcvttph2dq-zmm', 'bits 64\nvcvttph2dq zmm0, ymm1, {sae}\n'),
    ('avx10-vcvttph2dq-l0', 'bits 64\nvcvttph2dq xmm0, xmm1\n'),
    ('avx10-vcvttph2dq-l1', 'bits 64\nvcvttph2dq ymm0, xmm1\n'),
    ('avx10-vcvttph2dq-zmm-bcst', 'bits 64\nvcvttph2dq zmm0, word [rax]{1to16}\n'),
    ('avx10-vcvttph2udq-zmm', 'bits 64\nvcvttph2udq zmm0, ymm1, {sae}\n'),
    ('avx10-vcvttph2udq-l0', 'bits 64\nvcvttph2udq xmm0, xmm1\n'),
    ('avx10-vcvttph2udq-l1', 'bits 64\nvcvttph2udq ymm0, xmm1\n'),
    ('avx10-vcvttph2udq-zmm-bcst', 'bits 64\nvcvttph2udq zmm0, word [rax]{1to16}\n'),
    ('avx10-vcvtph2pd-zmm', 'bits 64\nvcvtph2pd zmm0, xmm1, {sae}\n'),
    ('avx10-vcvtph2pd-l0', 'bits 64\nvcvtph2pd xmm0, xmm1\n'),
    ('avx10-vcvtph2pd-l1', 'bits 64\nvcvtph2pd ymm0, xmm1\n'),
    ('avx10-vcvtph2pd-zmm-bcst', 'bits 64\nvcvtph2pd zmm0, word [rax]{1to8}\n'),
    ('avx10-vcvtph2qq-zmm', 'bits 64\nvcvtph2qq zmm0, xmm1, {rn-sae}\n'),
    ('avx10-vcvtph2qq-l0', 'bits 64\nvcvtph2qq xmm0, xmm1\n'),
    ('avx10-vcvtph2qq-l1', 'bits 64\nvcvtph2qq ymm0, xmm1\n'),
    ('avx10-vcvtph2qq-zmm-bcst', 'bits 64\nvcvtph2qq zmm0, word [rax]{1to8}\n'),
    ('avx10-vcvtph2uqq-zmm', 'bits 64\nvcvtph2uqq zmm0, xmm1, {rn-sae}\n'),
    ('avx10-vcvtph2uqq-l0', 'bits 64\nvcvtph2uqq xmm0, xmm1\n'),
    ('avx10-vcvtph2uqq-l1', 'bits 64\nvcvtph2uqq ymm0, xmm1\n'),
    ('avx10-vcvtph2uqq-zmm-bcst', 'bits 64\nvcvtph2uqq zmm0, word [rax]{1to8}\n'),
    ('avx10-vcvttph2qq-zmm', 'bits 64\nvcvttph2qq zmm0, xmm1, {sae}\n'),
    ('avx10-vcvttph2qq-l0', 'bits 64\nvcvttph2qq xmm0, xmm1\n'),
    ('avx10-vcvttph2qq-l1', 'bits 64\nvcvttph2qq ymm0, xmm1\n'),
    ('avx10-vcvttph2qq-zmm-bcst', 'bits 64\nvcvttph2qq zmm0, word [rax]{1to8}\n'),
    ('avx10-vcvttph2uqq-zmm', 'bits 64\nvcvttph2uqq zmm0, xmm1, {sae}\n'),
    ('avx10-vcvttph2uqq-l0', 'bits 64\nvcvttph2uqq xmm0, xmm1\n'),
    ('avx10-vcvttph2uqq-l1', 'bits 64\nvcvttph2uqq ymm0, xmm1\n'),
    ('avx10-vcvttph2uqq-zmm-bcst', 'bits 64\nvcvttph2uqq zmm0, word [rax]{1to8}\n'),
    ('avx10-vcvtph2w-zmm', 'bits 64\nvcvtph2w zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtph2w-l0', 'bits 64\nvcvtph2w xmm0, xmm1\n'),
    ('avx10-vcvtph2w-l1', 'bits 64\nvcvtph2w ymm0, ymm1\n'),
    ('avx10-vcvtph2w-zmm-bcst', 'bits 64\nvcvtph2w zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvtph2uw-zmm', 'bits 64\nvcvtph2uw zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtph2uw-l0', 'bits 64\nvcvtph2uw xmm0, xmm1\n'),
    ('avx10-vcvtph2uw-l1', 'bits 64\nvcvtph2uw ymm0, ymm1\n'),
    ('avx10-vcvtph2uw-zmm-bcst', 'bits 64\nvcvtph2uw zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvtw2ph-zmm', 'bits 64\nvcvtw2ph zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtw2ph-l0', 'bits 64\nvcvtw2ph xmm0, xmm1\n'),
    ('avx10-vcvtw2ph-l1', 'bits 64\nvcvtw2ph ymm0, ymm1\n'),
    ('avx10-vcvtw2ph-zmm-bcst', 'bits 64\nvcvtw2ph zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvtuw2ph-zmm', 'bits 64\nvcvtuw2ph zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtuw2ph-l0', 'bits 64\nvcvtuw2ph xmm0, xmm1\n'),
    ('avx10-vcvtuw2ph-l1', 'bits 64\nvcvtuw2ph ymm0, ymm1\n'),
    ('avx10-vcvtuw2ph-zmm-bcst', 'bits 64\nvcvtuw2ph zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvttph2w-zmm', 'bits 64\nvcvttph2w zmm0, zmm1, {sae}\n'),
    ('avx10-vcvttph2w-l0', 'bits 64\nvcvttph2w xmm0, xmm1\n'),
    ('avx10-vcvttph2w-l1', 'bits 64\nvcvttph2w ymm0, ymm1\n'),
    ('avx10-vcvttph2w-zmm-bcst', 'bits 64\nvcvttph2w zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvttph2uw-zmm', 'bits 64\nvcvttph2uw zmm0, zmm1, {sae}\n'),
    ('avx10-vcvttph2uw-l0', 'bits 64\nvcvttph2uw xmm0, xmm1\n'),
    ('avx10-vcvttph2uw-l1', 'bits 64\nvcvttph2uw ymm0, ymm1\n'),
    ('avx10-vcvttph2uw-zmm-bcst', 'bits 64\nvcvttph2uw zmm0, word [rax]{1to32}\n'),
    ('avx10-vcvtps2phx-zmm', 'bits 64\nvcvtps2phx ymm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtps2phx-l0', 'bits 64\nvcvtps2phx xmm0, xmm1\n'),
    ('avx10-vcvtps2phx-l1', 'bits 64\nvcvtps2phx xmm0, ymm1\n'),
    ('avx10-vcvtps2phx-zmm-bcst', 'bits 64\nvcvtps2phx ymm0, dword [rax]{1to16}\n'),
    ('avx10-vcvtdq2ph-zmm', 'bits 64\nvcvtdq2ph ymm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtdq2ph-l0', 'bits 64\nvcvtdq2ph xmm0, xmm1\n'),
    ('avx10-vcvtdq2ph-l1', 'bits 64\nvcvtdq2ph xmm0, ymm1\n'),
    ('avx10-vcvtdq2ph-zmm-bcst', 'bits 64\nvcvtdq2ph ymm0, dword [rax]{1to16}\n'),
    ('avx10-vcvtudq2ph-l0', 'bits 64\nvcvtudq2ph xmm0, xmm1\n'),
    ('avx10-vcvtudq2ph-l1', 'bits 64\nvcvtudq2ph xmm0, ymm1\n'),
    ('avx10-vcvtudq2ph-zmm-bcst', 'bits 64\nvcvtudq2ph ymm0, dword [rax]{1to16}\n'),
    ('avx10-vcvtpd2ph-zmm', 'bits 64\nvcvtpd2ph xmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtpd2ph-l0', 'bits 64\nvcvtpd2ph xmm0, xmm1\n'),
    ('avx10-vcvtpd2ph-l1', 'bits 64\nvcvtpd2ph xmm0, ymm1\n'),
    ('avx10-vcvtpd2ph-zmm-bcst', 'bits 64\nvcvtpd2ph xmm0, qword [rax]{1to8}\n'),
    ('avx10-vcvtqq2ph-zmm', 'bits 64\nvcvtqq2ph xmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtqq2ph-l0', 'bits 64\nvcvtqq2ph xmm0, xmm1\n'),
    ('avx10-vcvtqq2ph-l1', 'bits 64\nvcvtqq2ph xmm0, ymm1\n'),
    ('avx10-vcvtqq2ph-zmm-bcst', 'bits 64\nvcvtqq2ph xmm0, qword [rax]{1to8}\n'),
    ('avx10-vcvtuqq2ph-l0', 'bits 64\nvcvtuqq2ph xmm0, xmm1\n'),
    ('avx10-vcvtuqq2ph-l1', 'bits 64\nvcvtuqq2ph xmm0, ymm1\n'),
    # TC-191 / ADR-0134：AVX512-FP16 FMA（30 助记符）。
    ('avx10-vfmadd132ph-zmm', 'bits 64\nvfmadd132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmadd132ph-zmm-bcst', 'bits 64\nvfmadd132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmadd132ph-l0', 'bits 64\nvfmadd132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmadd132ph-l1', 'bits 64\nvfmadd132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsub132ph-zmm', 'bits 64\nvfmsub132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsub132ph-zmm-bcst', 'bits 64\nvfmsub132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsub132ph-l0', 'bits 64\nvfmsub132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsub132ph-l1', 'bits 64\nvfmsub132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmadd132ph-zmm', 'bits 64\nvfnmadd132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmadd132ph-zmm-bcst', 'bits 64\nvfnmadd132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmadd132ph-l0', 'bits 64\nvfnmadd132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmadd132ph-l1', 'bits 64\nvfnmadd132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmsub132ph-zmm', 'bits 64\nvfnmsub132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmsub132ph-zmm-bcst', 'bits 64\nvfnmsub132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmsub132ph-l0', 'bits 64\nvfnmsub132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmsub132ph-l1', 'bits 64\nvfnmsub132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmaddsub132ph-zmm', 'bits 64\nvfmaddsub132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmaddsub132ph-zmm-bcst', 'bits 64\nvfmaddsub132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmaddsub132ph-l0', 'bits 64\nvfmaddsub132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmaddsub132ph-l1', 'bits 64\nvfmaddsub132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsubadd132ph-zmm', 'bits 64\nvfmsubadd132ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsubadd132ph-zmm-bcst', 'bits 64\nvfmsubadd132ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsubadd132ph-l0', 'bits 64\nvfmsubadd132ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsubadd132ph-l1', 'bits 64\nvfmsubadd132ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmadd132sh-reg', 'bits 64\nvfmadd132sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmadd132sh-mem', 'bits 64\nvfmadd132sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfmsub132sh-reg', 'bits 64\nvfmsub132sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmsub132sh-mem', 'bits 64\nvfmsub132sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmadd132sh-reg', 'bits 64\nvfnmadd132sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmadd132sh-mem', 'bits 64\nvfnmadd132sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmsub132sh-reg', 'bits 64\nvfnmsub132sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmsub132sh-mem', 'bits 64\nvfnmsub132sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfmadd213ph-zmm', 'bits 64\nvfmadd213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmadd213ph-zmm-bcst', 'bits 64\nvfmadd213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmadd213ph-l0', 'bits 64\nvfmadd213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmadd213ph-l1', 'bits 64\nvfmadd213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsub213ph-zmm', 'bits 64\nvfmsub213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsub213ph-zmm-bcst', 'bits 64\nvfmsub213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsub213ph-l0', 'bits 64\nvfmsub213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsub213ph-l1', 'bits 64\nvfmsub213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmadd213ph-zmm', 'bits 64\nvfnmadd213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmadd213ph-zmm-bcst', 'bits 64\nvfnmadd213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmadd213ph-l0', 'bits 64\nvfnmadd213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmadd213ph-l1', 'bits 64\nvfnmadd213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmsub213ph-zmm', 'bits 64\nvfnmsub213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmsub213ph-zmm-bcst', 'bits 64\nvfnmsub213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmsub213ph-l0', 'bits 64\nvfnmsub213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmsub213ph-l1', 'bits 64\nvfnmsub213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmaddsub213ph-zmm', 'bits 64\nvfmaddsub213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmaddsub213ph-zmm-bcst', 'bits 64\nvfmaddsub213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmaddsub213ph-l0', 'bits 64\nvfmaddsub213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmaddsub213ph-l1', 'bits 64\nvfmaddsub213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsubadd213ph-zmm', 'bits 64\nvfmsubadd213ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsubadd213ph-zmm-bcst', 'bits 64\nvfmsubadd213ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsubadd213ph-l0', 'bits 64\nvfmsubadd213ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsubadd213ph-l1', 'bits 64\nvfmsubadd213ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmadd213sh-reg', 'bits 64\nvfmadd213sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmadd213sh-mem', 'bits 64\nvfmadd213sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfmsub213sh-reg', 'bits 64\nvfmsub213sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmsub213sh-mem', 'bits 64\nvfmsub213sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmadd213sh-reg', 'bits 64\nvfnmadd213sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmadd213sh-mem', 'bits 64\nvfnmadd213sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmsub213sh-reg', 'bits 64\nvfnmsub213sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmsub213sh-mem', 'bits 64\nvfnmsub213sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfmadd231ph-zmm', 'bits 64\nvfmadd231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmadd231ph-zmm-bcst', 'bits 64\nvfmadd231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmadd231ph-l0', 'bits 64\nvfmadd231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmadd231ph-l1', 'bits 64\nvfmadd231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsub231ph-zmm', 'bits 64\nvfmsub231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsub231ph-zmm-bcst', 'bits 64\nvfmsub231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsub231ph-l0', 'bits 64\nvfmsub231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsub231ph-l1', 'bits 64\nvfmsub231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmadd231ph-zmm', 'bits 64\nvfnmadd231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmadd231ph-zmm-bcst', 'bits 64\nvfnmadd231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmadd231ph-l0', 'bits 64\nvfnmadd231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmadd231ph-l1', 'bits 64\nvfnmadd231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfnmsub231ph-zmm', 'bits 64\nvfnmsub231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfnmsub231ph-zmm-bcst', 'bits 64\nvfnmsub231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfnmsub231ph-l0', 'bits 64\nvfnmsub231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfnmsub231ph-l1', 'bits 64\nvfnmsub231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmaddsub231ph-zmm', 'bits 64\nvfmaddsub231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmaddsub231ph-zmm-bcst', 'bits 64\nvfmaddsub231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmaddsub231ph-l0', 'bits 64\nvfmaddsub231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmaddsub231ph-l1', 'bits 64\nvfmaddsub231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmsubadd231ph-zmm', 'bits 64\nvfmsubadd231ph zmm0, zmm1, zmm2, {rn-sae}\n'),
    ('avx10-vfmsubadd231ph-zmm-bcst', 'bits 64\nvfmsubadd231ph zmm0, zmm1, word [rax]{1to32}\n'),
    ('avx10-vfmsubadd231ph-l0', 'bits 64\nvfmsubadd231ph xmm0, xmm1, xmm2\n'),
    ('avx10-vfmsubadd231ph-l1', 'bits 64\nvfmsubadd231ph ymm0, ymm1, ymm2\n'),
    ('avx10-vfmadd231sh-reg', 'bits 64\nvfmadd231sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmadd231sh-mem', 'bits 64\nvfmadd231sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfmsub231sh-reg', 'bits 64\nvfmsub231sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfmsub231sh-mem', 'bits 64\nvfmsub231sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmadd231sh-reg', 'bits 64\nvfnmadd231sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmadd231sh-mem', 'bits 64\nvfnmadd231sh xmm0, xmm1, word [rax]\n'),
    ('avx10-vfnmsub231sh-reg', 'bits 64\nvfnmsub231sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vfnmsub231sh-mem', 'bits 64\nvfnmsub231sh xmm0, xmm1, word [rax]\n'),
    # TC-192 / ADR-0135：AVX512-FP16 标量转换（10 助记符 / 20 形式）。
    ('avx10-vcvtsh2ss', 'bits 64\nvcvtsh2ss xmm0, xmm1, xmm2\n'),
    ('avx10-vcvtsh2ss-sae', 'bits 64\nvcvtsh2ss xmm0, xmm1, xmm2, {sae}\n'),
    ('avx10-vcvtsh2ss-mem', 'bits 64\nvcvtsh2ss xmm0, xmm1, word [rax]\n'),
    ('avx10-vcvtss2sh', 'bits 64\nvcvtss2sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vcvtss2sh-mem', 'bits 64\nvcvtss2sh xmm0, xmm1, dword [rax]\n'),
    ('avx10-vcvtsh2sd', 'bits 64\nvcvtsh2sd xmm0, xmm1, xmm2, {sae}\n'),
    ('avx10-vcvtsd2sh', 'bits 64\nvcvtsd2sh xmm0, xmm1, xmm2, {rn-sae}\n'),
    ('avx10-vcvtsh2si', 'bits 64\nvcvtsh2si eax, xmm1, {rn-sae}\n'),
    ('avx10-vcvtsh2si-r64', 'bits 64\nvcvtsh2si rax, xmm1, {rn-sae}\n'),
    ('avx10-vcvtsh2usi', 'bits 64\nvcvtsh2usi rax, xmm1, {rn-sae}\n'),
    ('avx10-vcvttsh2si', 'bits 64\nvcvttsh2si eax, xmm1, {sae}\n'),
    ('avx10-vcvttsh2usi', 'bits 64\nvcvttsh2usi rax, xmm1, {sae}\n'),
    ('avx10-vcvtsi2sh-r32', 'bits 64\nvcvtsi2sh xmm0, xmm1, eax\n'),
    ('avx10-vcvtsi2sh-r64', 'bits 64\nvcvtsi2sh xmm0, xmm1, rax, {rn-sae}\n'),
    ('avx10-vcvtsi2sh-m32', 'bits 64\nvcvtsi2sh xmm0, xmm1, dword [rax]\n'),
    ('avx10-vcvtsi2sh-m64', 'bits 64\nvcvtsi2sh xmm0, xmm1, qword [rax]\n'),
    ('avx10-vcvtusi2sh-r32', 'bits 64\nvcvtusi2sh xmm0, xmm1, eax\n'),
    ('avx10-vcvtusi2sh-r64', 'bits 64\nvcvtusi2sh xmm0, xmm1, rax, {rn-sae}\n'),
    ('avx10-vcvtusi2sh-m32', 'bits 64\nvcvtusi2sh xmm0, xmm1, dword [rax]\n'),
    ('avx10-vcvtusi2sh-m64', 'bits 64\nvcvtusi2sh xmm0, xmm1, qword [rax]\n'),
    # TC-193 / ADR-0136：AVX10.1/10.2 FP16/FP8 转换（26 助记符）。
    ('avx10-vcvt2ps2phx', 'bits 64\nvcvt2ps2phx zmm0, zmm1, zmm2\n'),
    ('avx10-vcvthf82ph', 'bits 64\nvcvthf82ph zmm0, ymm1\n'),
    ('avx10-vcvtph2hf8', 'bits 64\nvcvtph2hf8 ymm0, zmm1\n'),
    ('avx10-vcvtph2hf8s', 'bits 64\nvcvtph2hf8s ymm0, zmm1\n'),
    ('avx10-vcvtph2bf8', 'bits 64\nvcvtph2bf8 ymm0, zmm1\n'),
    ('avx10-vcvtph2bf8s', 'bits 64\nvcvtph2bf8s ymm0, zmm1\n'),
    ('avx10-vcvt2ph2hf8', 'bits 64\nvcvt2ph2hf8 zmm0, zmm1, zmm2\n'),
    ('avx10-vcvt2ph2hf8s', 'bits 64\nvcvt2ph2hf8s zmm0, zmm1, zmm2\n'),
    ('avx10-vcvt2ph2bf8', 'bits 64\nvcvt2ph2bf8 zmm0, zmm1, zmm2\n'),
    ('avx10-vcvt2ph2bf8s', 'bits 64\nvcvt2ph2bf8s zmm0, zmm1, zmm2\n'),
    ('avx10-vcvtbiasph2hf8', 'bits 64\nvcvtbiasph2hf8 ymm0, zmm1, zmm2\n'),
    ('avx10-vcvtbiasph2hf8s', 'bits 64\nvcvtbiasph2hf8s ymm0, zmm1, zmm2\n'),
    ('avx10-vcvtbiasph2bf8', 'bits 64\nvcvtbiasph2bf8 ymm0, zmm1, zmm2\n'),
    ('avx10-vcvtbiasph2bf8s', 'bits 64\nvcvtbiasph2bf8s ymm0, zmm1, zmm2\n'),
    ('avx10-vcvtph2ibs', 'bits 64\nvcvtph2ibs zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtph2iubs', 'bits 64\nvcvtph2iubs zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvttph2ibs', 'bits 64\nvcvttph2ibs zmm0, zmm1, {sae}\n'),
    ('avx10-vcvttph2iubs', 'bits 64\nvcvttph2iubs zmm0, zmm1, {sae}\n'),
    ('avx10-vcvtps2ibs', 'bits 64\nvcvtps2ibs zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvtps2iubs', 'bits 64\nvcvtps2iubs zmm0, zmm1, {rn-sae}\n'),
    ('avx10-vcvttps2ibs', 'bits 64\nvcvttps2ibs zmm0, zmm1, {sae}\n'),
    ('avx10-vcvttps2iubs', 'bits 64\nvcvttps2iubs zmm0, zmm1, {sae}\n'),
    ('avx10-vcvtbf162ibs', 'bits 64\nvcvtbf162ibs zmm0, zmm1\n'),
    ('avx10-vcvtbf162iubs', 'bits 64\nvcvtbf162iubs zmm0, zmm1\n'),
    ('avx10-vcvttbf162ibs', 'bits 64\nvcvttbf162ibs zmm0, zmm1\n'),
    ('avx10-vcvttbf162iubs', 'bits 64\nvcvttbf162iubs zmm0, zmm1\n'),
    ('avx10-vcvt2ps2phx-mem512', 'bits 64\nvcvt2ps2phx zmm0, zmm1, [rax+0x40]\n'),
    ('avx10-vcvthf82ph-mem256', 'bits 64\nvcvthf82ph ymm0, [rax+0x40]\n'),
    ('avx10-vcvt2ph2bf8-mem512', 'bits 64\nvcvt2ph2bf8 zmm0, zmm1, [rax+0x40]\n'),
    ('avx10-vcvtbiasph2hf8-mem512', 'bits 64\nvcvtbiasph2hf8 ymm0, zmm1, [rax+0x40]\n'),
    ('avx10-vcvtph2ibs-mem512', 'bits 64\nvcvtph2ibs zmm0, [rax+0x40]\n'),
    ('avx10-mask', 'bits 64\nvcvtph2hf8 ymm0{k1}, zmm1\n'),
    ('avx10-mask', 'bits 64\nvcvt2ph2hf8 zmm0{k1}, zmm1, zmm2\n'),
    ('avx10-mask', 'bits 64\nvcvthf82ph zmm0{k1}, ymm1\n'),
    ('avx10-mask', 'bits 64\nvcvt2ps2phx zmm0{k1}, zmm1, zmm2\n'),
    ('avx10-mask', 'bits 64\nvcvtph2ibs zmm0{k1}, zmm1\n'),
    # TC-194 / ADR-0137：AVX512-BF16 转换与 AVX-NE-CONVERT（8 助记符）。
    ('bf16-vcvtne2ps2bf16', 'bits 64\nvcvtne2ps2bf16 zmm0, zmm1, zmm2\n'),
    ('bf16-vcvtne2ps2bf16-mem', 'bits 64\nvcvtne2ps2bf16 zmm0, zmm1, [rax+0x40]\n'),
    ('bf16-vcvtne2ps2bf16-bcst', 'bits 64\nvcvtne2ps2bf16 zmm0, zmm1, [rax+0x40]{1to16}\n'),
    ('bf16-vcvtne2ps2bf16-mask', 'bits 64\nvcvtne2ps2bf16 zmm0{k1}{z}, zmm1, zmm2\n'),
    ('bf16-vcvtneps2bf16', 'bits 64\nvcvtneps2bf16 ymm0, zmm1\n'),
    ('bf16-vcvtneps2bf16-mem', 'bits 64\nvcvtneps2bf16 xmm0, [rax+0x40]\n'),
    ('bf16-vcvtneps2bf16-bcst', 'bits 64\nvcvtneps2bf16 ymm0, [rax+0x40]{1to16}\n'),
    ('bf16-vcvtneps2bf16-mask', 'bits 64\nvcvtneps2bf16 ymm0{k1}{z}, zmm1\n'),
    ('bf16-vcvtneebf162ps', 'bits 64\nvcvtneebf162ps xmm0, [rax+0x40]\n'),
    ('bf16-vcvtneebf162ps-256', 'bits 64\nvcvtneebf162ps ymm0, [rax]\n'),
    ('bf16-vcvtneobf162ps', 'bits 64\nvcvtneobf162ps ymm0, [rax]\n'),
    ('bf16-vcvtneeph2ps', 'bits 64\nvcvtneeph2ps xmm0, [rax]\n'),
    ('bf16-vcvtneoph2ps', 'bits 64\nvcvtneoph2ps ymm0, [rax]\n'),
    ('bf16-vbcstnebf162ps', 'bits 64\nvbcstnebf162ps xmm0, [rax+0x40]\n'),
    ('bf16-vbcstnebf162ps-256', 'bits 64\nvbcstnebf162ps ymm0, [rax]\n'),
    ('bf16-vbcstnesh2ps', 'bits 64\nvbcstnesh2ps ymm0, [rax]\n'),
    # TC-195 / ADR-0138：AVX10.2 浮点非转换（45 助记符）。
    ('tc195-vaddbf16', 'bits 64\nvaddbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vaddbf16-bcst', 'bits 64\nvaddbf16 zmm0, zmm1, [rax]{1to32}\n'),
    ('tc195-vaddbf16-mask', 'bits 64\nvaddbf16 zmm0{k1}{z}, zmm1, zmm2\n'),
    ('tc195-vsubbf16', 'bits 64\nvsubbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vmulbf16', 'bits 64\nvmulbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vdivbf16', 'bits 64\nvdivbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vmaxbf16', 'bits 64\nvmaxbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vminbf16', 'bits 64\nvminbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vminmaxbf16', 'bits 64\nvminmaxbf16 zmm0, zmm1, zmm2, 1\n'),
    ('tc195-vminmaxbf16-bcst', 'bits 64\nvminmaxbf16 zmm0, zmm1, [rax]{1to32}, 1\n'),
    ('tc195-vsqrtbf16', 'bits 64\nvsqrtbf16 zmm0, zmm1\n'),
    ('tc195-vscalefbf16', 'bits 64\nvscalefbf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vgetexpbf16', 'bits 64\nvgetexpbf16 zmm0, zmm1\n'),
    ('tc195-vgetmantbf16', 'bits 64\nvgetmantbf16 zmm0, zmm1, 1\n'),
    ('tc195-vrcpbf16', 'bits 64\nvrcpbf16 zmm0, zmm1\n'),
    ('tc195-vrsqrtbf16', 'bits 64\nvrsqrtbf16 zmm0, zmm1\n'),
    ('tc195-vreducebf16', 'bits 64\nvreducebf16 zmm0, zmm1, 1\n'),
    ('tc195-vrndscalebf16', 'bits 64\nvrndscalebf16 zmm0, zmm1, 1\n'),
    ('tc195-vfpclassbf16', 'bits 64\nvfpclassbf16 k1, zmm0, 1\n'),
    ('tc195-vfpclassbf16-bcst', 'bits 64\nvfpclassbf16 k1, [rax]{1to32}, 1\n'),
    ('tc195-vcmpbf16', 'bits 64\nvcmpbf16 k1, zmm0, zmm1, 0\n'),
    ('tc195-vcomisbf16', 'bits 64\nvcomisbf16 xmm0, xmm1\n'),
    ('tc195-vfmadd132bf16', 'bits 64\nvfmadd132bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfmadd213bf16', 'bits 64\nvfmadd213bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfmadd231bf16', 'bits 64\nvfmadd231bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfmsub132bf16', 'bits 64\nvfmsub132bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfmsub213bf16', 'bits 64\nvfmsub213bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfmsub231bf16', 'bits 64\nvfmsub231bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmadd132bf16', 'bits 64\nvfnmadd132bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmadd213bf16', 'bits 64\nvfnmadd213bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmadd231bf16', 'bits 64\nvfnmadd231bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmsub132bf16', 'bits 64\nvfnmsub132bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmsub213bf16', 'bits 64\nvfnmsub213bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vfnmsub231bf16', 'bits 64\nvfnmsub231bf16 zmm0, zmm1, zmm2\n'),
    ('tc195-vminmaxps', 'bits 64\nvminmaxps zmm0, zmm1, zmm2, 1\n'),
    ('tc195-vminmaxps-bcst', 'bits 64\nvminmaxps zmm0, zmm1, [rax]{1to16}, 1\n'),
    ('tc195-vminmaxpd', 'bits 64\nvminmaxpd zmm0, zmm1, zmm2, 1\n'),
    ('tc195-vminmaxph', 'bits 64\nvminmaxph zmm0, zmm1, zmm2, 1\n'),
    ('tc195-vminmaxss', 'bits 64\nvminmaxss xmm0, xmm1, xmm2, 1\n'),
    ('tc195-vminmaxsd', 'bits 64\nvminmaxsd xmm0, xmm1, xmm2, 1\n'),
    ('tc195-vminmaxsh', 'bits 64\nvminmaxsh xmm0, xmm1, xmm2, 1\n'),
    ('tc195-vminmaxps-sae', 'bits 64\nvminmaxps zmm0, zmm1, zmm2, {sae}, 1\n'),
    ('tc195-vminmaxsh-sae', 'bits 64\nvminmaxsh xmm0, xmm1, xmm2, {sae}, 1\n'),
    ('tc195-vcomxss', 'bits 64\nvcomxss xmm0, xmm1\n'),
    ('tc195-vucomxss', 'bits 64\nvucomxss xmm0, xmm1\n'),
    ('tc195-vcomxsd', 'bits 64\nvcomxsd xmm0, xmm1\n'),
    ('tc195-vucomxsd', 'bits 64\nvucomxsd xmm0, xmm1\n'),
    ('tc195-vcomxsh', 'bits 64\nvcomxsh xmm0, xmm1\n'),
    ('tc195-vucomxsh', 'bits 64\nvucomxsh xmm0, xmm1\n'),
    ('tc195-vcomxss-sae', 'bits 64\nvcomxss xmm0, xmm1, {sae}\n'),
    # TC-196 / ADR-0139：AVX10.2 整数 VNNI 与媒体（14 助记符 / 29 形式）。
    ('tc196-vpdpbssd', 'bits 64\nvpdpbssd zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpbssd-128', 'bits 64\nvpdpbssd xmm0, xmm1, xmm2\n'),
    ('tc196-vpdpbssd-256', 'bits 64\nvpdpbssd ymm0, ymm1, ymm2\n'),
    ('tc196-vpdpbssd-mask', 'bits 64\nvpdpbssd zmm0{k1}{z}, zmm1, zmm2\n'),
    ('tc196-vpdpbssd-bcst', 'bits 64\nvpdpbssd zmm0, zmm1, [rax]{1to16}\n'),
    ('tc196-vpdpbssd-bcst-disp',
     'bits 64\nvpdpbssd zmm0, zmm1, [rax+0x40]{1to16}\n'),
    ('tc196-vpdpbssds', 'bits 64\nvpdpbssds zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpbsud', 'bits 64\nvpdpbsud zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpbsuds', 'bits 64\nvpdpbsuds zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpbuud', 'bits 64\nvpdpbuud zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpbuuds', 'bits 64\nvpdpbuuds zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwsud', 'bits 64\nvpdpwsud zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwsud-bcst', 'bits 64\nvpdpwsud zmm0, zmm1, [rax]{1to16}\n'),
    ('tc196-vpdpwsuds', 'bits 64\nvpdpwsuds zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwusd', 'bits 64\nvpdpwusd zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwusd-bcst', 'bits 64\nvpdpwusd zmm0, zmm1, [rax]{1to16}\n'),
    ('tc196-vpdpwusds', 'bits 64\nvpdpwusds zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwuud', 'bits 64\nvpdpwuud zmm0, zmm1, zmm2\n'),
    ('tc196-vpdpwuud-bcst', 'bits 64\nvpdpwuud zmm0, zmm1, [rax]{1to16}\n'),
    ('tc196-vpdpwuuds', 'bits 64\nvpdpwuuds zmm0, zmm1, zmm2\n'),
    ('tc196-vdpphps', 'bits 64\nvdpphps zmm0, zmm1, zmm2\n'),
    ('tc196-vdpphps-128', 'bits 64\nvdpphps xmm0, xmm1, xmm2\n'),
    ('tc196-vdpphps-256', 'bits 64\nvdpphps ymm0, ymm1, ymm2\n'),
    ('tc196-vdpphps-bcst', 'bits 64\nvdpphps zmm0, zmm1, [rax]{1to16}\n'),
    ('tc196-vdpphps-mask', 'bits 64\nvdpphps zmm0{k1}{z}, zmm1, zmm2\n'),
    ('tc196-vmpsadbw-xmm', 'bits 64\nvmpsadbw xmm0, xmm1, xmm2, 1\n'),
    ('tc196-vmpsadbw-ymm', 'bits 64\nvmpsadbw ymm0, ymm1, ymm2, 1\n'),
    ('tc196-vmpsadbw-zmm', 'bits 64\nvmpsadbw zmm0, zmm1, zmm2, 1\n'),
    ('tc196-vmpsadbw-mask', 'bits 64\nvmpsadbw ymm0{k1}, ymm1, ymm2, 1\n'),
    # TC-197 / ADR-0140：AVX-512 FP16 遗留非转换（比较 / 归约 / 复数乘）。
    ('tc197-vcomish', 'bits 64\nvcomish xmm0, xmm1\n'),
    ('tc197-vcomish-sae', 'bits 64\nvcomish xmm0, xmm1, {sae}\n'),
    ('tc197-vcomish-mem', 'bits 64\nvcomish xmm0, word [rax]\n'),
    ('tc197-vucomish', 'bits 64\nvucomish xmm0, xmm1\n'),
    ('tc197-vreduceph-zmm', 'bits 64\nvreduceph zmm0, zmm1, 1\n'),
    ('tc197-vreduceph-ymm', 'bits 64\nvreduceph ymm0, ymm1, 1\n'),
    ('tc197-vreduceph-xmm', 'bits 64\nvreduceph xmm0, xmm1, 1\n'),
    ('tc197-vreduceph-bcst',
     'bits 64\nvreduceph zmm0, [rax]{1to32}, 1\n'),
    ('tc197-vreduceph-mask',
     'bits 64\nvreduceph zmm0{k1}{z}, zmm1, 1\n'),
    ('tc197-vreducesh', 'bits 64\nvreducesh xmm0, xmm1, 1\n'),
    ('tc197-vrndscaleph', 'bits 64\nvrndscaleph zmm0, zmm1, 1\n'),
    ('tc197-vrndscalesh', 'bits 64\nvrndscalesh xmm0, xmm1, 1\n'),
    ('tc197-vfcmulcsh', 'bits 64\nvfcmulcsh xmm0, xmm1, xmm2\n'),
    ('tc197-vfcmulcsh-2op', 'bits 64\nvfcmulcsh xmm0, xmm1\n'),
    ('tc197-vfmulcsh', 'bits 64\nvfmulcsh xmm0, xmm1, xmm2\n'),
    ('tc197-vfcmulcph', 'bits 64\nvfcmulcph zmm0, zmm1, zmm2\n'),
    ('tc197-vfcmulcph-bcst',
     'bits 64\nvfcmulcph zmm0, zmm1, [rax]{1to16}\n'),
    ('tc197-vfmulcph', 'bits 64\nvfmulcph zmm0, zmm1, zmm2\n'),
    ('tc197-vfmulcph-bcst',
     'bits 64\nvfmulcph zmm0, zmm1, [rax]{1to16}\n'),
    # TC-198 / ADR-0141：HINT_NOP 保留 NOP 族（opcode 组边界与三种宽度）。
    ('tc198-hn21-ax', 'bits 64\nhint_nop21 ax\n'),
    ('tc198-hn21-eax', 'bits 64\nhint_nop21 eax\n'),
    ('tc198-hn21-rax', 'bits 64\nhint_nop21 rax\n'),
    ('tc198-hn21-mem16', 'bits 64\nhint_nop21 [rax]\n'),
    ('tc198-hn21-mem32', 'bits 64\nhint_nop21 dword [rax]\n'),
    ('tc198-hn21-r8w', 'bits 64\nhint_nop21 r8w\n'),
    ('tc198-hn23-ax', 'bits 64\nhint_nop23 ax\n'),
    ('tc198-hn24-eax', 'bits 64\nhint_nop24 eax\n'),
    ('tc198-hn31-eax', 'bits 64\nhint_nop31 eax\n'),
    ('tc198-hn32-ax', 'bits 64\nhint_nop32 ax\n'),
    ('tc198-hn39-eax', 'bits 64\nhint_nop39 eax\n'),
    ('tc198-hn40-ax', 'bits 64\nhint_nop40 ax\n'),
    ('tc198-hn43-rax', 'bits 64\nhint_nop43 rax\n'),
]

# 期望标签：未登记者按 `same` 判。gap 的字符串写清原因，便于对照 ADR-0074 §4.2。
EXPECT = {
    'colon-equals': 'nasm_err',
    # TC-189 / ADR-0133：NASM 3.02 对 AVX512-FP16 标量与 16 位广播使用
    # 4 字节元组刻度（SDM 为 2），disp8 压缩结果不同，见 BUG-039。
    'avx10-vaddph-bcst-disp2':
        'diff:NASM 3.02 的 FP16 广播按 4 字节元组算 disp8（BUG-039）',
    'avx10-vmaxsh-disp4':
        'diff:NASM 3.02 的 FP16 标量按 4 字节元组算 disp8（BUG-039）',
    # TC-122：带类型的 global 在 -f bin 下 NASM 于符号定义处报错，tatum 在
    # 声明处拒收；两侧都拒绝，语义一致，登记 nasm_err。
    'global-typed-data': 'nasm_err',
    'global-typed-global': 'nasm_err',
    # TC-123 / ADR-0087 D4：NASM 的 float_const 两段舍入在两个中点值上与
    # tatum 的单次 tie-down 舍入差 1 LSB。显式登记 diff，禁止静默通过。
    'struc-nested': 'gap:嵌套 struc 语义不确定，tatum 拒收（AS246）',
    # incbin 的所有负例 NASM 自己就拒绝（宏参数个数、%pathsearch 文件名、
    # skip/count 非数值），两侧都报错，登记 nasm_err 而非 gap。
    'incbin-missing': 'nasm_err',
    'incbin-no-arg': 'nasm_err',
    'incbin-non-string': 'nasm_err',
    'incbin-second-str': 'nasm_err',
    'incbin-four-args': 'nasm_err',
    # 64 位下 NASM 照发 es:/cs:/ss:/ds: 前缀（硬件忽略），tatum 按
    # ADR-0031 D5 报 AS056；fs/gs 两侧逐字节相同，不登记。
    'brackets-seg-64-es': 'gap:64 位 es:/cs:/ss:/ds: 前缀 tatum 拒绝（AS056）',
    # 这几种写法 NASM 在 -f bin 下自己就拒绝（二进格式没有符号类型与外部引用；
    # struc 只收一个名字、struc 里不能发字节、at/iend 必须在 istruc 内），
    # 两侧都必须报错，故登记为 nasm_err 而不是 gap。
    'common': 'nasm_err',
    'default-invalid': 'nasm_err',
    'global-type': 'nasm_err',
    'extern': 'nasm_err',
    'struc-with-base': 'nasm_err',
    'struc-db-inside': 'nasm_err',
    'at-outside-istruc': 'nasm_err',
    'iend-outside-istruc': 'nasm_err',
    'at-unknown-member': 'nasm_err',
    # 段超越必须写在方括号内首位、整条指令只能有一个；NASM 与 tatum
    # 都拒绝这三种错位/冲突写法（文案不同，语义一致）。
    'brackets-seg-not-first': 'nasm_err',
    'brackets-seg-conflict': 'nasm_err',
    'brackets-seg-outside-conflict': 'nasm_err',
}


def run(cmd, cwd):
    p = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True,
                       errors='replace')
    return p.returncode, (p.stdout or '') + (p.stderr or '')


def classify(want, rc_n, rc_t, same):
    """实际类别（与 EXPECT 同构）。"""
    if rc_n != 0:
        return 'nasm_err'
    if rc_t != 0:
        return 'tatum_err'
    return 'same' if same else 'bytes_diff'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--tatum', required=True)
    ap.add_argument('--nasm', default=None)
    ap.add_argument('--syntax', default='nasm')
    ap.add_argument('--filter', default=None)
    ap.add_argument('--verbose', action='store_true')
    a = ap.parse_args()

    nasm = a.nasm or shutil.which('nasm')
    if not nasm:
        print('SKIP: 找不到 nasm（--nasm 指定或放进 PATH）')
        return 77
    if not os.path.exists(a.tatum):
        print('SKIP: 找不到 tatum: %s' % a.tatum)
        return 77

    work = tempfile.mkdtemp(prefix='tatum-nasm-matrix-')

    rows = []
    bad = 0
    for name, src in CASES:
        if a.filter and a.filter not in name:
            continue
        d = os.path.join(work, name)
        os.makedirs(d, exist_ok=True)
        with open(os.path.join(d, 'case.asm'), 'w', encoding='utf-8',
                  newline='\n') as f:
            f.write(src)
        # incbin 用例要读同目录的 payload.bin（nasm 的搜索路径是当前目录）
        with open(os.path.join(d, 'payload.bin'), 'wb') as f:
            f.write(bytes(range(4)))
        rc_n, out_n = run([nasm, '-f', 'bin', '-o', 'n.bin', 'case.asm'], d)
        rc_t, out_t = run([a.tatum, '--no-config', '--frontend=asm',
                           '--syntax', a.syntax,
                           '-f', 'bin', '-o', 't.bin', 'case.asm'], d)
        same = False
        if rc_n == 0 and rc_t == 0:
            with open(os.path.join(d, 'n.bin'), 'rb') as f:
                nb = f.read()
            with open(os.path.join(d, 't.bin'), 'rb') as f:
                tb = f.read()
            same = nb == tb

        want = EXPECT.get(name, 'same')
        want_kind = want.split(':', 1)[0]
        got = classify(want, rc_n, rc_t, same)
        # gap 条目只要求「nasm 通过、tatum 拒绝」；diff 条目只要求「两侧都
        # 通过但字节不同」。任一情况被修掉，标签必须同步——这时判失败，
        # 而不是静默通过。
        if want.startswith('gap:'):
            ok = (got == 'tatum_err')
            if got == 'same':
                got = 'same（gap 已补上，请更新 EXPECT）'
        elif want.startswith('diff:'):
            ok = (got == 'bytes_diff')
            if got == 'same':
                got = 'same（diff 已消除，请更新 EXPECT）'
        else:
            ok = (got == want_kind)
        if not ok:
            bad += 1
        note = ''
        if rc_n != 0:
            note = 'nasm: ' + (out_n.strip().splitlines() or ['?'])[0][:70]
        elif rc_t != 0:
            lines = [l for l in out_t.splitlines() if 'error' in l]
            note = (lines or ['?'])[0].split('error')[-1][:70]
        elif got == 'bytes_diff':
            note = 'n=%d t=%d 字节' % (len(nb), len(tb))
        elif want_kind not in ('same', 'gap', 'diff'):
            note = 'nasm=%d' % rc_n
        rows.append((name, rc_n == 0, rc_t == 0, got, want, ok, note))

    if not a.filter or a.verbose:
        print('%-26s %-5s %-5s %-11s %-11s %-4s %s'
              % ('case', 'nasm', 'tatum', 'got', 'expect', 'ok', 'note'))
        for r in rows:
            print('%-26s %-5s %-5s %-11s %-11s %-4s %s'
                  % (r[0], 'ok' if r[1] else 'FAIL', 'ok' if r[2] else 'FAIL',
                     r[3], r[4].split(':', 1)[0], 'yes' if r[5] else 'NO',
                     r[6]))

    n_nasm = sum(1 for r in rows if r[1])
    n_same = sum(1 for r in rows if r[3] == 'same')
    print('\n%d 条：nasm 通过 %d，逐字节相同 %d，与 EXPECT 不符 %d'
          % (len(rows), n_nasm, n_same, bad))
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
