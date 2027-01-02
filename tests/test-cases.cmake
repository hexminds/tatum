# test-cases.cmake — 每个 CTest 用例的说明数据（单一数据源）。
#
# 每个用例用一条 tatum_case_descr() 描述，字段含义：
#   NAME        用例名，与 add_test(NAME ...) 完全一致
#   GROUP       分组，取值：正常用例 / 错误用例 / 单元测试 / 检查脚本
#   PURPOSE     测试目的：验证什么行为（具体到指令、指令序列或选项名）
#   CONDITIONS  测试条件：输入文件、命令行参数、环境变量、期望文件、
#               驱动脚本（run_case/run_fail/run_deps）及特殊参数
#               （HEX/NORMALIZE/USE_STDIN 等）
#   RESULTS     可能出现的测试结果：通过标准；失败时最可能的含义
#
# 字段书写约束（gen_test_docs.py 的解析格式）：
#   - 每条记录固定 5 个字段、固定顺序，每个字段一行、双引号包裹；
#   - 字段内不得出现双引号、换行、ASCII 分号（cmake_parse_arguments
#     会把它当列表分隔符截断字段）或 ${ 序列（CMake 会做变量展开）；
#   - 路径用 <golden>、<build> 等占位符描述，不要写死构建机器路径。
#
# 消费方（修改本文件后必须同步验证）：
#   - tests/gen_test_docs.py        → 重新生成 docs/test-cases.md
#   - tests/gen_test_report.py     → 渲染到 HTML 报告用例详情页
#   - CTest: test_docs_sync         → 校验覆盖与文档同步
#
# 新增、改名或删除测试用例时，必须在本文件维护对应条目，否则
# test_docs_sync 失败。

function(tatum_case_descr)
    set(one_value NAME GROUP PURPOSE CONDITIONS RESULTS)
    cmake_parse_arguments(TCD "" "${one_value}" "" ${ARGN})
    foreach(f IN LISTS one_value)
        if(NOT DEFINED TCD_${f})
            message(FATAL_ERROR "tatum_case_descr 缺少字段 ${f}：${TCD_NAME}")
        endif()
    endforeach()
    get_property(existing GLOBAL PROPERTY "tcd:${TCD_NAME}:group")
    if(DEFINED existing AND NOT existing STREQUAL ""
       AND NOT existing STREQUAL "NOTFOUND")
        message(FATAL_ERROR "用例说明重复定义：${TCD_NAME}")
    endif()
    set_property(GLOBAL PROPERTY "tcd:${TCD_NAME}:group" "${TCD_GROUP}")
    set_property(GLOBAL PROPERTY "tcd:${TCD_NAME}:purpose" "${TCD_PURPOSE}")
    set_property(GLOBAL PROPERTY "tcd:${TCD_NAME}:conditions" "${TCD_CONDITIONS}")
    set_property(GLOBAL PROPERTY "tcd:${TCD_NAME}:results" "${TCD_RESULTS}")
endfunction()

# ================================================================
# 各用例说明（按分组排列）
# ================================================================
# test-cases-part-a1.cmake — 批次 A1：正常用例说明（24 条）。
# 记录格式与约束见 tests/test-cases.cmake 头部说明；本文件仅包含 tatum_case_descr 记录。

tatum_case_descr(
    NAME golden_define_basic
    GROUP "正常用例"
    PURPOSE "验证 %define 单行宏的基本替换：WIDTH、HEIGHT 替换为展开体 32、16，无宏体的 EMPTY 展开为空并保留两侧空白；输入使用 db、mov 行承载展开结果，分号注释与未知 %thing 原样保留"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，默认配置、无附加参数；期望 <golden>/expected/define_basic.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %define 替换、空宏空白处理或未知记号透传回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_define_param
    GROUP "正常用例"
    PURPOSE "验证 %define 带参宏的实参代入：%1、%2 与宏体中的裸形参名按位置替换，%0 得实参个数，嵌套调用 SUM2(AREA(1, 2)) 先展开内层，花括号内的逗号不分割实参，反引号字符串中的形参名不被替换；输入使用 db 行承载结果"
    CONDITIONS "输入 <golden>/cases/define_param.asm，默认配置、无附加参数；期望 <golden>/expected/define_param.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为形参代入、%0 计数、嵌套展开或实参分割回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_xdefine
    GROUP "正常用例"
    PURPOSE "验证 %define 与 %xdefine 的展开时机差异：lazy 定义时保留宏体 a + 1，到 db 引用时按当前 a 值展开为 2 + 1；eager 在定义时即展开为 1 + 1"
    CONDITIONS "输入 <golden>/cases/xdefine.asm，默认配置、无附加参数；期望 <golden>/expected/xdefine.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %xdefine 立即展开或 %define 延迟展开语义回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_assign
    GROUP "正常用例"
    PURPOSE "验证 %assign 数值宏与表达式求值：乘法优先级（1 + 2 * 3 得 7）、负号（-5）、左移（1 << 4 得 16）、引用已有宏（TOTAL + 1 得 8）；字符常量 'ab' 按小端折成数值 25185（ADR-0051 D1）后展开为 dw 25185——dw 与常量同宽，是能装下折叠值的合法写法。用例不写裸 db ch（下游必然拒收，由 golden_assign_charconst_db 端到端钉住），也不写 db ch & 0xFF 之类的显式取低位：那会丢掉 'b'、且与 trunc/掩码的单测重复，钉进 golden 只会让期望文件看起来像在演示一个假修复。折叠值写出来的字节由 golden_assign_charconst_bytes 断言"
    CONDITIONS "输入 <golden>/cases/assign.asm，默认配置、无附加参数；期望 <golden>/expected/assign.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %assign 表达式求值、运算符优先级、已赋值宏引用或字符常量折叠回归（若输出 'ab' 表示 ADR-0051 的纯数值语义被改回保留原文）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_assign_charconst_bytes
    GROUP "正常用例"
    PURPOSE "端到端钉住字符常量在数据伪指令里的四条路线：%assign 只存数值（'ab' 折成 25185 = 0x6261），按元素宽度写回即还原字符字节——dw/dd/dq 三档都断言，文本层面是同一个数值、字节层面是零扩展到元素宽度；64 位满宽用 8 个字符顶到上限，'abcdefgh' 折成 7523094288207667809 = 0x6867666564636261，只有 dq 装得下，这是「上限 8 字节」的正向一侧；db 'ab' 走字符串路径（ADR-0031 D7，宽度 1 无需填充）；%define 'ab' 字符串宏是 PP027 告警指引的写法，证明那条提示照着能用。前段用例 golden_assign 只比较中间文本、钉不住字节，故单立一条真汇编的用例"
    CONDITIONS "输入 <golden>/cases/assign_charconst_bytes.asm；run_pipeline.cmake 先以 -E 产出 .pp 中间文件（要求退出码 0，%assign 折叠的 PP027 警告不视为失败），再以 --syntax=nasm --no-preprocess -f bin 汇编中间文件；期望 <golden>/expected/assign_charconst_bytes.hex，按字节比较"
    RESULTS "通过：两段退出码均为 0，产物为 61 62 61 62 00 00 61 62 00 00 00 00 00 00 61 62 63 64 65 66 67 68 61 62 61 62（26 字节：dw/dd/dq 三档折叠值 + dq 满宽 8 字符 + db 'ab' + %define 后的 db 'ab'）；失败：前段中断、后段拒绝（折叠值宽度写错、或字符串被当数值检查）、或字节不符（%assign 折叠值、64 位拼接顺序、字符串逐字节写出、零填充口径回归）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_assign_charconst_too_long
    GROUP "错误用例"
    PURPOSE "钉住字符常量的 64 位上限（EX006）：'abcdefghi' 是 9 个字符 = 72 位，%assign 折叠时就必须拒收，不能静默取前 8 个字节、也不能退回 NASM 的「告警加截断」——上限是硬边界。与 golden_assign_charconst_bytes 的 8 字符满宽互为正负两侧：同一条上限，一边折成 0x6867666564636261 能装进 dq，一边多一个字符就出界"
    CONDITIONS "输入 <golden>/fail_cases/assign_charconst_too_long.asm；由 run_fail.cmake 驱动（ARGS 缺省补 --syntax=nasm -E），EXPECT_RC=1、EXPECT_ERRORS=1，stderr 匹配 EX006 与 character constant too long"
    RESULTS "通过：退出码 1、恰好 1 条 error、文案含 character constant too long (max 8 bytes)；失败：退出码 0（上限被放宽或静默截断前 8 字节）、错误条数不是 1（次生错误泄漏，例如后续 %else 或 %endif 失去配对）、或诊断码不再是 EX006；有意修改用例时须同步更新期望文案"
)

tatum_case_descr(
    NAME golden_assign_charconst_db
    GROUP "错误用例"
    PURPOSE "端到端钉住「数据伪指令不做静默截断」这条契约（ADR-0031 D2 / FR-72）：%assign 把字符常量 'ab' 折成数值 25185 之后，db 必须报 AS023 值域错误并拒收，不能像 NASM 那样告警后截断成 0x61。够不着的两段只有串起来才测得到——折叠在 preproc、值域检查在 lang"
    CONDITIONS "输入 <golden>/fail_cases/assign_charconst_db.asm；run_pipeline_fail.cmake 先以 -E 产出 .pp 中间文件（要求退出码 0），再以 --syntax=nasm --no-preprocess -f bin 汇其中间文件（要求退出码 1）"
    RESULTS "通过：前段退出码 0；后段退出码 1、stderr 匹配 value 25185 out of range for db、且不留下目标文件；失败：前段就报错（用例本身坏了）、后段退出码为 0（越界值被静默接受或截断）、诊断文案变化，或失败运行仍写出了产物"
)

tatum_case_descr(
    NAME golden_number_overflow_warn
    GROUP "正常用例"
    PURPOSE "端到端钉住收窄点的 warn 档（ADR-0068 / FR-96）：--number-overflow warn 下 A 族越界（字段宽度固定、截断即语义）报 AS241 警告并按字段宽度取低位、照常出产物——db 300 出 2C、dw 0x12345 出 45 23、dd 0x1FFFFFFFF 出 FF FF FF FF、mov al 300 出 B0 2C、mov byte [rax] 300 出 C6 00 2C。这串字节必须与 trunc(...) / & 掩码写法完全相同：warn 档只改严厉度，不改「截断」的定义"
    CONDITIONS "输入 <golden>/cases/number_overflow_warn.asm；run_pipeline.cmake 先以 -E 产出 .pp（退出码 0），再以 --syntax=nasm --no-preprocess -f bin --number-overflow warn 汇编（退出码 0、stderr 带 AS241）；期望 <golden>/expected/number_overflow_warn.hex，按字节比较"
    RESULTS "通过：两段退出码均为 0，产物 12 字节 2C 45 23 FF FF FF FF B0 2C C6 00 2C，stderr 匹配 AS241 且文案含 truncated to 8 bits；失败：后段退出码非 0（warn 档没生效、仍按 error 拒收）、字节不符（截断宽度算错，例如 db 取 16 位）、或 AS241 没发出（诊断降级丢失）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_number_overflow_error
    GROUP "错误用例"
    PURPOSE "同一份源的默认档（--number-overflow 缺省为 error）：A 族越界仍报 AS023 并拒收、不留产物（ADR-0031 D2 / FR-72 不变）。与 golden_number_overflow_warn 互为正负两路——档位只改严厉度与是否出产物，不改「越界」这件事本身的判定"
    CONDITIONS "输入 <golden>/cases/number_overflow_warn.asm；run_pipeline_fail.cmake 先以 -E 产出 .pp（退出码 0），再以 --syntax=nasm --no-preprocess -f bin 汇编（要求退出码 1、无产物）"
    RESULTS "通过：后段退出码 1、stderr 匹配 AS023 且文案含 value 300 out of range for db、不留下目标文件；失败：后段退出码 0（默认档被意外放宽成 warn，等于默认行为变更）、诊断码变成 AS241、或失败运行仍写出了产物"
)

tatum_case_descr(
    NAME golden_charconst_truncate
    GROUP "正常用例"
    PURPOSE "钉住「折叠值与字面量走同一条 A 族通道」（ADR-0068 D2/D3）：warn 档下 %assign 折出的 64 位常量装进 db/dw/dd/dq 时按字段宽度截断并各报 AS241——db 出 61、dw 出 61 62、dd 出 61 62 63 64、dq 满宽不告警（出 61 62 63 64 65 66 67 68）。它证明 warn 档不区分值来自字面量还是宏折叠，也把「字符常量折叠 → 越界截断」串成闭环"
    CONDITIONS "输入 <golden>/cases/charconst_truncate.asm；run_pipeline.cmake 先以 -E 产出 .pp（退出码 0，PP027 折叠告警不视为失败），再以 --syntax=nasm --no-preprocess -f bin --number-overflow warn 汇编（退出码 0、stderr 带 AS241）；期望 <golden>/expected/charconst_truncate.hex，按字节比较"
    RESULTS "通过：两段退出码均为 0，产物 15 字节 61 61 62 61 62 63 64 61 62 63 64 65 66 67 68，stderr 匹配 AS241 且文案含 7523094288207667809；失败：后段退出码非 0（warn 档对折叠值没生效）、字节不符（截断宽度算错或 64 位拼接顺序反了）、或 AS241 没发出；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_charconst_truncate_error
    GROUP "错误用例"
    PURPOSE "同一份折叠常量源的默认档（--number-overflow 缺省 error）：db/dw/dd 仍按 AS023 拒收、不留产物。与 golden_charconst_truncate 配对，钉住「截断只由档位打开、不由值的来源打开」——ADR-0031 D2 的不静默截断没有被字符常量的折叠路径绕开"
    CONDITIONS "输入 <golden>/cases/charconst_truncate.asm；run_pipeline_fail.cmake 先以 -E 产出 .pp（退出码 0），再以 --syntax=nasm --no-preprocess -f bin 汇编（要求退出码 1、无产物）"
    RESULTS "通过：后段退出码 1、stderr 匹配 AS023 且文案含 value 7523094288207667809 out of range for db、不留下目标文件；失败：后段退出码 0（默认档被放宽）、诊断码变成 AS241（档位判定反了）、或失败运行仍写出了产物"
)

tatum_case_descr(
    NAME golden_times_mbr
    GROUP "正常用例"
    PURPOSE "端到端钉住 times 与段首偏移 $$（ADR-0073）：IBM PC 引导扇区要求产物恰好 512 字节、末两字节 55 AA，填充量由 times 510-($-$$) db 0 按当前位置反算。产物与 nasm -f bin 逐字节一致，证明 layout 期计数、$$ 的节基址口径与 NASM 同义"
    CONDITIONS "输入 <golden>/cases/times_mbr.asm（bits 16 + org 0x7C00 + 25 字节代码 + times 填充 + dw 0xAA55）；run_pipeline.cmake 先以 -E 产出 .pp，再以 --syntax=nasm --no-preprocess -f bin 汇编；期望 <golden>/expected/times_mbr.hex（512 字节），按字节比较"
    RESULTS "通过：两段退出码均为 0，产物 512 字节且末两字节 55 AA，其余为 0 填充；失败：产物不是 512 字节（times 计数算错、$-$$ 不是节内偏移、或 org 未参与）、尾部签名不在 510、或编码字节与 NASM 不同；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_times_mbr_grow
    GROUP "正常用例"
    PURPOSE "钉住 times 的核心收益——布局自我约束：同一份引导扇区只把 mov ah, 0x0E（2 字节）换成 mov ax, 0x0E01（3 字节），产物仍是 512 字节、签名仍在偏移 510。手算常量（#const USED + resb 510 - USED）在这里会变成 513 字节、签名落到 511-512 且编译器不报错"
    CONDITIONS "输入 <golden>/cases/times_mbr_grow.asm（与 times_mbr 仅差一行）；run_pipeline.cmake 先以 -E 产出 .pp，再以 --syntax=nasm --no-preprocess -f bin 汇编；期望 <golden>/expected/times_mbr_grow.hex，按字节比较"
    RESULTS "通过：产物 512 字节、末两字节 55 AA，且与 times_mbr 有 18 个字节不同（代码变长引起后续位移变化）；失败：产物 513 字节（times 未按当前位置反算）、签名不在 510、或与 nasm -f bin 不同；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_times_forward_ref
    GROUP "错误用例"
    PURPOSE "钉住 times 计数是 critical expression（ADR-0073 D3）：times later-$$ db 0 里 later 在下面才定义，放置这条语句时它在符号表里不存在，必须在布局期就拒绝。诊断是 AS242 并点名符号，不是 AS012 的 undefined symbol——问题不是符号不存在，是布局期还不能要它的值"
    CONDITIONS "输入 <golden>/fail_cases/times_forward_ref.asm；run_pipeline_fail.cmake 先以 -E 产出 .pp（退出码 0），再以 --syntax=nasm --no-preprocess -f bin 汇编（要求退出码 1、无产物）"
    RESULTS "通过：后段退出码 1、stderr 匹配 AS242 且文案含 later is not defined yet、不留下目标文件；失败：后段退出码 0（前向引用被接受，布局会拿到上一轮的值）、诊断码是 AS012（丢掉了布局期这层约束）、或失败运行仍写出了产物"
)

tatum_case_descr(
    NAME golden_cli_number_overflow_invalid
    GROUP "错误用例"
    PURPOSE "验证 --number-overflow 只接受 error / warn：取值 bogus 按用法错误拒绝（退出码 2），不会退回默认档继续汇编（ADR-0068 D2，与 --branch-relax 同形态）"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --number-overflow=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid number overflow mode；失败：退出码为 0 或 1 表示取值校验未生效（会被当成合法档位静默汇编），消息不匹配表示诊断文案或取值集合变化"
)

tatum_case_descr(
    NAME golden_icase
    GROUP "正常用例"
    PURPOSE "验证 %idefine、%iassign、%ixdefine 的大小写不敏感宏：MAGIC、Magic、magic 均命中，COUNT 与 count、PAIR 同理；%undef MAGIC 后 db magic 不再展开而原样输出"
    CONDITIONS "输入 <golden>/cases/icase.asm，默认配置、无附加参数；期望 <golden>/expected/icase.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为大小写不敏感查找或 %undef 取消定义回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_concat
    GROUP "正常用例"
    PURPOSE "验证 %+ 记号拼接：宏参数与数字拼接（12 %+ 34 得 1234）、参数与后缀拼接（myvar %+ _t 得 myvar_t）、拼接结果重新词法化并继续宏展开（a %+ b 命中 %define ab 得 99），以及 PRE %+ ff 得 0xff；db 行承载结果"
    CONDITIONS "输入 <golden>/cases/concat.asm，默认配置、无附加参数；期望 <golden>/expected/concat.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %+ 拼接、拼接后重扫描或宏展开顺序回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_escape
    GROUP "正常用例"
    PURPOSE "验证 %% 转义为字面百分号：db 行中 %% eax 输出 % 1（转义后 eax 仍展开），宏 pct 体内的 %1 %% 2 展开为 10 % 2，普通行 100 %% 100 输出 100 % 100，mov 行中的 %ebx 原样保留"
    CONDITIONS "输入 <golden>/cases/escape.asm，默认配置、无附加参数；期望 <golden>/expected/escape.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %% 转义渲染、转义后继续展开或未知 %name 透传回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment
    GROUP "正常用例"
    PURPOSE "验证注释处理：分号行注释（行首与行尾）原样保留，%dnl 丢弃该行其余内容（位于行首时整行无输出），%define 定义行与宏体中的分号注释不进入宏体；输入使用 db 与 %define、%dnl"
    CONDITIONS "输入 <golden>/cases/comment.asm，默认配置、无附加参数；期望 <golden>/expected/comment.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为分号注释保留、%dnl 截断范围或宏体注释剥离回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_block
    GROUP "正常用例"
    PURPOSE "验证默认丢弃式块注释 /** 与 **/ 的删除：同行注释删除后两侧空白保留（db 1 与 db 2 仍在同一行），跨行注释内容被移除但其换行保留为空行，后续 db 3 正常输出"
    CONDITIONS "输入 <golden>/cases/comment_block.asm，默认配置、无附加参数；期望 <golden>/expected/comment_block.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 /** 块注释删除范围或跨行换行保留策略回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_block_scope
    GROUP "正常用例"
    PURPOSE "验证块注释的词法作用域：/** 注释跨 %if 条件块与 %macro 定义边界，注释内的 %endif 与 %endmacro 不生效；字符串常量中的 /* 序列不开启注释，宏 M 随后展开输出 db 7 与 db 8"
    CONDITIONS "输入 <golden>/cases/comment_block_scope.asm，默认配置、无附加参数；期望 <golden>/expected/comment_block_scope.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或条件/宏未闭合报错，多为块注释跨条件与宏边界的吞并范围或字符串内注释识别回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_undef
    GROUP "正常用例"
    PURPOSE "验证 %undef 取消宏定义：temp 取消后 db temp 原样输出；并验证同名宏重复 %define 时后定义覆盖前定义（a 由 1 变为 2）"
    CONDITIONS "输入 <golden>/cases/undef.asm，默认配置、无附加参数；期望 <golden>/expected/undef.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %undef 生效范围或重复定义覆盖顺序回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_continuation
    GROUP "正常用例"
    PURPOSE "验证行尾续行符（反斜杠）的处理：%define 的参数表与宏体跨行书写并合并为单行定义，普通 db 行的加法表达式跨行书写后合并输出 1 + 2"
    CONDITIONS "输入 <golden>/cases/continuation.asm，默认配置、无附加参数；期望 <golden>/expected/continuation.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为续行拼接、续行处空白处理或宏定义跨行解析回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_include_rel
    GROUP "正常用例"
    PURPOSE "验证 %include 相对路径按当前文件所在目录解析：cases/include_rel.asm 包含 inc/common.inc（其中 %define VALUE 77），被包含文件的宏定义对外部可见，db VALUE 输出 77"
    CONDITIONS "输入 <golden>/cases/include_rel.asm（包含 <golden>/cases/inc/common.inc），默认配置、无附加参数（不传 -I）；期望 <golden>/expected/include_rel.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：包含文件未找到或输出差异，多为相对包含路径解析（当前文件目录优先）或包含文件宏定义可见性回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_if_basic
    GROUP "正常用例"
    PURPOSE "验证 %if、%elif、%else、%endif 的分支选择：LEVEL 为 2 时 %if LEVEL > 3 不成立、%elif LEVEL == 2 成立并输出 db 2；%if 0 跳过区域内的 %error 与 %warning 不触发，随后 db 5 正常输出"
    CONDITIONS "输入 <golden>/cases/if_basic.asm，默认配置、无附加参数；期望 <golden>/expected/if_basic.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或非预期诊断，多为条件表达式求值、分支选择或跳过区域不执行回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_if_nested
    GROUP "正常用例"
    PURPOSE "验证嵌套条件块：%if ON 内的 %if 0、%else、%if 1 逐层匹配并输出 db 2；%if 0 跳过区域中的畸形 %define、未知 %bogus、未闭合字符串与嵌套 %if 均不产生诊断，随后 db 4 输出"
    CONDITIONS "输入 <golden>/cases/if_nested.asm，默认配置、无附加参数；期望 <golden>/expected/if_nested.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或多余诊断，多为嵌套条件匹配或跳过区域不做语法与宏校验的行为回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_ifdef
    GROUP "正常用例"
    PURPOSE "验证 %ifdef 与 %ifndef 依据宏是否已定义而非其值选择分支：FOO 定义时输出 db 1，%undef FOO 后由 %ifndef 输出 db 4；%ifdef foo 因大小写敏感不成立，db 5 不输出"
    CONDITIONS "输入 <golden>/cases/ifdef.asm，默认配置、无附加参数；期望 <golden>/expected/ifdef.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %ifdef/%ifndef 判定、%undef 后状态或宏名大小写敏感回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_ifidn
    GROUP "正常用例"
    PURPOSE "验证 %ifidn 与 %ifidni 的记号序列比较：大小写敏感比较、大小写不敏感比较、比较前先宏展开（NAME 展开为 alpha 后与 alpha 相等），以及括号内逗号不分割参数（(a, b) 视为一个序列）；各成立分支输出对应 db"
    CONDITIONS "输入 <golden>/cases/ifidn.asm，默认配置、无附加参数；期望 <golden>/expected/ifidn.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为比较前宏展开、大小写比较策略或括号深度参数分割回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_iftypes
    GROUP "正常用例"
    PURPOSE "验证 %ifnum、%ifstr、%iftoken、%ifempty 的形状判断：参数先宏展开（NUM 展开为 42 后判为数字），4 + 2 不是单个数字记号，'x' 为字符串常量，%iftoken 要求恰好一个记号，%ifempty 对展开为空的 EMPTY 成立；各成立分支输出对应 db"
    CONDITIONS "输入 <golden>/cases/iftypes.asm，默认配置、无附加参数；期望 <golden>/expected/iftypes.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为形状判定（数字、字符串、单记号、空参数）或参数先展开行为回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_basic
    GROUP "正常用例"
    PURPOSE "验证 %macro 与 %endmacro 多行宏定义与调用：emit 两次调用分别按位置代入 %1、%2，宏体内以分号开头的保留式行注释随每次展开一起输出"
    CONDITIONS "输入 <golden>/cases/macro_basic.asm，默认配置、无附加参数；期望 <golden>/expected/macro_basic.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为多行宏参数代入、宏体注释保留或调用展开回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_args
    GROUP "正常用例"
    PURPOSE "验证多行宏的实参展开与计数：sum 的 %1、%2 代入含运算符的表达式并对 %define 宏 VAL 二次展开（结果为 1 + 2 + 3 * 7），argc 的 %0 返回实参个数 3；输入使用 db 行"
    CONDITIONS "输入 <golden>/cases/macro_args.asm，默认配置、无附加参数；期望 <golden>/expected/macro_args.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为实参展开、%0 计数或实参内宏二次展开回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_local
    GROUP "正常用例"
    PURPOSE "验证 %% 宏局部标号的唯一化：spin 两次调用中的 %%top 分别展开为 ..@1.top 与 ..@2.top，dec 与 jnz 引用同一次展开内的标号"
    CONDITIONS "输入 <golden>/cases/macro_local.asm，默认配置、无附加参数；期望 <golden>/expected/macro_local.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %% 标号唯一后缀生成或同一展开内引用一致性回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_local_name
    GROUP "正常用例"
    PURPOSE "验证 %local 声明宏局部标识符：done 在每次 twice 展开中整体重命名为 ..@1.done 与 ..@2.done，jmp done 与标签 done: 同步替换，两次调用互不冲突"
    CONDITIONS "输入 <golden>/cases/macro_local_name.asm，默认配置、无附加参数；期望 <golden>/expected/macro_local_name.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %local 重命名范围或不同展开间唯一性回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_rotate
    GROUP "正常用例"
    PURPOSE "验证 %rotate 在 %rep 循环中轮转宏实参：pair 的 %rep 2 每次输出当前 %1（先 10 后 20），每次 %rotate 1 将实参列表左移一位"
    CONDITIONS "输入 <golden>/cases/macro_rotate.asm，默认配置、无附加参数；期望 <golden>/expected/macro_rotate.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %rotate 轮转方向或 %rep 内实参状态保持回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_rep
    GROUP "正常用例"
    PURPOSE "验证 %rep 与 %endrep 的重复展开：循环体执行 3 次，每次 %assign i i + 1 递增计数宏，db i 依次输出 1、2、3"
    CONDITIONS "输入 <golden>/cases/macro_rep.asm，默认配置、无附加参数；期望 <golden>/expected/macro_rep.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异，多为 %rep 次数、循环体重复执行或循环内 %assign 状态更新回归；有意修改用例时须同步更新期望文件"
)
# test-cases-part-a2.cmake — 批次 A2：24 个正常用例（golden 批量注册）的说明数据。
# 每条记录固定 NAME/GROUP/PURPOSE/CONDITIONS/RESULTS 五个字段。

tatum_case_descr(
    NAME golden_macro_rep_nested
    GROUP "正常用例"
    PURPOSE "验证嵌套 %rep 块的逐层展开顺序，以及内层 %exitrep 只结束最内层循环、外层 %rep 仍继续下一轮迭代（每轮输出 db 1 与 db 2）"
    CONDITIONS "输入 <golden>/cases/macro_rep_nested.asm，默认配置、无附加参数；期望 <golden>/expected/macro_rep_nested.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为嵌套 %rep 配对、%exitrep 作用范围或展开顺序回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_nested
    GROUP "正常用例"
    PURPOSE "验证 %macro 定义的 outer 宏体内调用另一个多行宏 inner 的嵌套展开，以及宏体内 %if 条件对调用的控制：outer 1, 7 输出 db 7，outer 0, 8 不展开 inner"
    CONDITIONS "输入 <golden>/cases/macro_nested.asm，默认配置、无附加参数；期望 <golden>/expected/macro_nested.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为宏体内嵌套宏调用、实参传递或 %if 条件控制回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_empty_arg
    GROUP "正常用例"
    PURPOSE "验证 %macro pair 的两个形参均可接受空实参：pair 1, 省略第二参数、pair ,2 省略第一参数，空实参按空记号序列代入且保留逗号分隔记号"
    CONDITIONS "输入 <golden>/cases/macro_empty_arg.asm，默认配置、无附加参数；期望 <golden>/expected/macro_empty_arg.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为空实参代入、参数个数校验或空白渲染回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_ctx_stack
    GROUP "正常用例"
    PURPOSE "验证 %push、%pop、%repl 维护的上下文栈与 %ifctx、%ifnctx、%elifctx、%else 的分支选择，包括上下文名大小写敏感（%ifnctx OUTER 在当前 outer 上下文下为真）"
    CONDITIONS "输入 <golden>/cases/ctx_stack.asm，默认配置、无附加参数；期望 <golden>/expected/ctx_stack.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为上下文栈 push/pop/repl 配对、%ifctx 系列分支或名称大小写敏感性回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_imacro
    GROUP "正常用例"
    PURPOSE "验证 %imacro 定义大小写不敏感多行宏 emit，emit、EMIT、Emit 三种拼写均能调用并正确代入 db 参数"
    CONDITIONS "输入 <golden>/cases/macro_imacro.asm，默认配置、无附加参数；期望 <golden>/expected/macro_imacro.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %imacro 大小写不敏感查找或调用回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_range
    GROUP "正常用例"
    PURPOSE "验证多行宏参数范围 1-3 的默认值填充（缺省时取 30、40）与 %0 实际参数个数，以及 %rotate 1 后 %1 至 %3 的映射变化"
    CONDITIONS "输入 <golden>/cases/macro_range.asm，默认配置、无附加参数；期望 <golden>/expected/macro_range.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为参数范围默认值填充、%0 计数或 %rotate 位移回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_defstr
    GROUP "正常用例"
    PURPOSE "验证 %defstr 在定义点把宏体或记号序列捕获为字符串常量（含引号与反斜杠转义），且后续 %undef 与 %define 重定义 VER 不影响已捕获的 SC"
    CONDITIONS "输入 <golden>/cases/str_defstr.asm，默认配置、无附加参数；期望 <golden>/expected/str_defstr.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %defstr 定义点捕获、字符串转义或宏重定义隔离回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_deftok
    GROUP "正常用例"
    PURPOSE "验证 %deftok 把字符串常量还原为记号序列：覆盖含空格与逗号的反引号字符串、普通字符串、空字符串以及由 %defstr 生成的字符串宏"
    CONDITIONS "输入 <golden>/cases/str_deftok.asm，默认配置、无附加参数；期望 <golden>/expected/str_deftok.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %deftok 记号还原、空字符串或字符串宏展开回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_strcat
    GROUP "正常用例"
    PURPOSE "验证 %strcat 按顺序拼接多个字符串常量，覆盖空串参与拼接及 %define 字符串宏作为参数的情况"
    CONDITIONS "输入 <golden>/cases/str_strcat.asm，默认配置、无附加参数；期望 <golden>/expected/str_strcat.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %strcat 拼接、空串或字符串宏参数回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_strlen
    GROUP "正常用例"
    PURPOSE "验证 %strlen 计算字符串常量的逻辑长度：转义序列（换行、反引号）按单个字符计数，空串长度为 0"
    CONDITIONS "输入 <golden>/cases/str_strlen.asm，默认配置、无附加参数；期望 <golden>/expected/str_strlen.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %strlen 长度计算或转义序列计数回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_substr
    GROUP "正常用例"
    PURPOSE "验证 %substr 从字符串常量按 1 起始索引、负索引与可选长度截取子串，覆盖长度越界截断与长度为 0 返回空串的边界"
    CONDITIONS "输入 <golden>/cases/str_substr.asm，默认配置、无附加参数；期望 <golden>/expected/str_substr.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %substr 起始索引、负索引、长度截断或零长度边界回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_str_str
    GROUP "正常用例"
    PURPOSE "验证 %str 将括号内记号序列先展开再转为字符串常量，覆盖逗号、嵌套 %str、空参数，以及 %str 与左括号间有空格时不作为调用处理（此时括号内记号仍照常展开）"
    CONDITIONS "输入 <golden>/cases/str_str.asm，默认配置、无附加参数；期望 <golden>/expected/str_str.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %str 括号识别、记号串化、嵌套转义或宏展开回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_define_paren_zero
    GROUP "正常用例"
    PURPOSE "验证 %define 零参数函数式宏 f 仅在紧邻括号时展开（f() 展开、f ( ) 与裸 f 保持字面量），以及对象宏别名 alias 与 %xdefine、%assign 定义时求值的差异"
    CONDITIONS "输入 <golden>/cases/define_paren_zero.asm，默认配置、无附加参数；期望 <golden>/expected/define_paren_zero.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为零参函数式宏调用识别（紧邻括号要求）或 %xdefine/%assign 定义时求值回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_rmacro
    GROUP "正常用例"
    PURPOSE "验证 %rmacro 允许 nest 宏在执行期间递归调用自身，递归由 %if %1 < 3 终止，实参以原文逐层代入形成嵌套括号"
    CONDITIONS "输入 <golden>/cases/macro_rmacro.asm，默认配置、无附加参数；期望 <golden>/expected/macro_rmacro.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %rmacro 递归展开、%if 终止条件或递归深度控制回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_name_refs
    GROUP "正常用例"
    PURPOSE "验证多行宏内建 %?（调用处拼写）与 %??（声明处拼写）在不同大小写调用下的替换结果，以及 %irmacro 体内 %ifidn %?, Loud 对实际调用名的比较"
    CONDITIONS "输入 <golden>/cases/macro_name_refs.asm，默认配置、无附加参数；期望 <golden>/expected/macro_name_refs.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %? 与 %?? 替换、调用名拼写保留或 %ifidn 比较回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_label_prefix
    GROUP "正常用例"
    PURPOSE "验证 %%here 生成每次调用唯一的局部标签 ..@N.here，%00 提供同次调用的前缀并与 %+ 拼接出 ..@N.lo、..@N.hi，两次调用序号递增"
    CONDITIONS "输入 <golden>/cases/macro_label_prefix.asm，默认配置、无附加参数；期望 <golden>/expected/macro_label_prefix.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %% 局部标签唯一前缀、%00 前缀或 %+ 拼接回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_exitmacro
    GROUP "正常用例"
    PURPOSE "验证 %exitmacro 只终止当前宏展开：可位于 %if 与 %rep 内，退出后跳过剩余行与未执行迭代，且内层宏退出不阻止外层宏继续输出"
    CONDITIONS "输入 <golden>/cases/macro_exitmacro.asm，默认配置、无附加参数；期望 <golden>/expected/macro_exitmacro.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %exitmacro 作用范围（仅当前宏）、%if/%rep 内退出或剩余行跳过回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_default_expr
    GROUP "正常用例"
    PURPOSE "验证多行宏默认值可引用先前形参（如 %1、%2），并在每次调用时按实际实参重新解析；%0 反映实际传入的参数个数"
    CONDITIONS "输入 <golden>/cases/macro_default_expr.asm，默认配置、无附加参数；期望 <golden>/expected/macro_default_expr.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为默认值引用先前形参、逐次解析或 %0 计数回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_label_call
    GROUP "正常用例"
    PURPOSE "验证宏调用行前的标签链（label: 与 label::）按调用点逐个单独输出，随后展开 prologue 或大小写不敏感的 %imacro ipro 宏体"
    CONDITIONS "输入 <golden>/cases/macro_label_call.asm，默认配置、无附加参数；期望 <golden>/expected/macro_label_call.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为调用点标签输出、宏在标签后展开或 %imacro 大小写不敏感调用回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_exit_cond_cleanup
    GROUP "正常用例"
    PURPOSE "验证 %exitrep 与 %exitmacro 在 %if 块内触发时静默丢弃未闭合条件帧、不报 unterminated conditional block，并跳过 %rep 剩余迭代与宏剩余行"
    CONDITIONS "输入 <golden>/cases/exit_cond_cleanup.asm，默认配置、无附加参数；期望 <golden>/expected/exit_cond_cleanup.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %exitrep/%exitmacro 退出时条件帧清理或剩余内容跳过回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_namespace
    GROUP "正常用例"
    PURPOSE "验证 %define 单行宏与 %macro 多行宏处于独立命名空间、同名互不覆盖：db NAME 取单行宏值而独立 NAME 行调用多行宏，%undef 同时删除两者，%ifdef 与 %ifndef 任一命名空间命中即视为已定义"
    CONDITIONS "输入 <golden>/cases/namespace.asm，默认配置、无附加参数；期望 <golden>/expected/namespace.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为单行宏与多行宏命名空间隔离、%undef 双命名空间删除或 %ifdef/%ifndef 判定回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_unmacro
    GROUP "正常用例"
    PURPOSE "验证 %ifmacro 与 %ifnmacro 只检查多行宏命名空间（不把 %define sv 视为宏），以及 %unmacro 删除多行宏全部重载且匹配大小写不敏感（%unmacro FOO 删除 %imacro Foo）"
    CONDITIONS "输入 <golden>/cases/unmacro.asm，默认配置、无附加参数；期望 <golden>/expected/unmacro.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为 %unmacro 删除全部重载与大小写不敏感匹配，或 %ifmacro/%ifnmacro 只查多行宏的回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_overload
    GROUP "正常用例"
    PURPOSE "验证同名多行宏按参数范围 1、2、3-4 重载并在调用时依据实际实参个数选择对应定义，覆盖 1 至 3 个参数的 pick 调用"
    CONDITIONS "输入 <golden>/cases/macro_overload.asm，默认配置、无附加参数；期望 <golden>/expected/macro_overload.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为按实参个数选择重载定义或重载注册回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_macro_label_chain
    GROUP "正常用例"
    PURPOSE "验证一行内连续标签链 first: second: 位于宏调用之前时，每个标签按调用点单独成行输出，随后再展开 emit 宏体"
    CONDITIONS "输入 <golden>/cases/macro_label_chain.asm，默认配置、无附加参数；期望 <golden>/expected/macro_label_chain.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（比较前 CRLF 归一化为 LF）；失败：输出差异或进程非零退出，多为连续标签链逐行输出或宏展开顺序回归；有意修改用例时须同步更新期望文件"
)
tatum_case_descr(
    NAME golden_comment_block_keep
    GROUP "正常用例"
    PURPOSE "验证默认注释规则表下块注释 /* */ 按原文保留、双分号行注释整行丢弃：输入首行为双分号丢弃行注释，另含行内块注释 db 1 /* kept */ db 2、跨行块注释与 db 3 普通行"
    CONDITIONS "输入 <golden>/cases/comment_block_keep.asm，无附加参数；期望 <golden>/expected/comment_block_keep.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为默认注释规则表或块注释保留逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_drop_block
    GROUP "正常用例"
    PURPOSE "验证不可保留块注释 /** **/ 被删除：行内注释删除后保留原有空白，跨行注释删除但保留其内部换行，输入含 db 1 /** dropped **/ db 2 与跨行 /** dropped multi **/"
    CONDITIONS "输入 <golden>/cases/comment_drop_block.asm，无附加参数；期望 <golden>/expected/comment_drop_block.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为不可保留块注释删除或内部换行保留逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_drop_line
    GROUP "正常用例"
    PURPOSE "验证不可保留的双分号行注释连同其后文本从行中删除：输入 db 1 后接双分号丢弃行注释，应只输出 db 1，紧随的 db 2 行不受影响"
    CONDITIONS "输入 <golden>/cases/comment_drop_line.asm，无附加参数；期望 <golden>/expected/comment_drop_line.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为不可保留行注释删除逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_keep_block
    GROUP "正常用例"
    PURPOSE "验证可保留块注释 /* ... */ 按原文输出，覆盖行内注释 db 1 /* kept */ db 2、行首跨行注释 /* kept 与 multi */ 以及其后的 db 3"
    CONDITIONS "输入 <golden>/cases/comment_keep_block.asm，无附加参数；期望 <golden>/expected/comment_keep_block.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），注释文本与缩进逐字节保留；失败：输出差异，多为可保留块注释原文保留逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_keep_line
    GROUP "正常用例"
    PURPOSE "验证可保留的单分号行注释连同注释文本按原文输出：输入 db 1 后接单分号保留行注释，应原样保留分号与空格，下一行 db 2 不受影响"
    CONDITIONS "输入 <golden>/cases/comment_keep_line.asm，无附加参数；期望 <golden>/expected/comment_keep_line.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为可保留行注释原文保留逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_nesting_cli
    GROUP "正常用例"
    PURPOSE "验证命令行 --comment-nesting=on 开启块注释嵌套：输入含 %define X 9 与 db X /** outer /** inner **/ leak **/ db 2，内层 /** 与首个 **/ 成对匹配、外层再匹配第二个 **/"
    CONDITIONS "输入 <golden>/cases/comment_nesting.asm，附加参数 --comment-nesting=on；期望 <golden>/expected/comment_nesting_on.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出为 db 9  db 2；失败：输出差异，多为嵌套起止符配对逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_nesting_config
    GROUP "正常用例"
    PURPOSE "验证配置文件键 comment-nesting=true 与命令行 --comment-nesting=on 等价，输入中嵌套的 /** 与 **/ 按成对匹配解析"
    CONDITIONS "输入 <golden>/cases/comment_nesting.asm，附加参数 --config=<golden>/configdir/comment_nesting.jsonc（该文件设置 comment-nesting 为 true）；期望 <golden>/expected/comment_nesting_on.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），结果与 golden_comment_nesting_cli 相同；失败：输出差异，多为配置文件键 comment-nesting 未被读取或合并问题；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_nesting_default
    GROUP "正常用例"
    PURPOSE "验证默认未开启嵌套时块注释在首个结束符 **/ 处终止，输入 db X /** outer /** inner **/ leak **/ db 2 中其后文本 leak **/ 按普通记号保留"
    CONDITIONS "输入 <golden>/cases/comment_nesting.asm，无附加参数（沿用默认 comment-nesting=off）；期望 <golden>/expected/comment_nesting_off.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出为 db 9  leak **/ db 2；失败：输出差异，多为默认嵌套关闭行为或首个结束符终止逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_comment_priority_keep
    GROUP "正常用例"
    PURPOSE "验证 --comment-priority=keep 时起始符冲突优先可保留规则：输入 db 1 后接双分号保留行注释、db 2 后接双星号块注释与 db 3，两类注释均按可保留注释原文输出"
    CONDITIONS "输入 <golden>/cases/comment_priority_keep.asm，附加参数 --comment-priority=keep；期望 <golden>/expected/comment_priority_keep.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），两行注释原文保留；失败：输出差异，多为注释优先级选择逻辑回归（默认 discard 时这两类注释应被丢弃）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_cond_env
    GROUP "正常用例"
    PURPOSE "验证 %ifenv/%ifnenv/%elifenv 在环境变量存在时的条件选择：运行前设置 TATUM_TEST_ENV=1，%ifenv 分支输出 db 1，%ifnenv 不命中，%elifenv 分支输出 db 4"
    CONDITIONS "输入 <golden>/cases/cond_env.asm，无附加参数；run_case.cmake 在运行前设置环境变量 TATUM_TEST_ENV 为 1（ENV_NAME/ENV_VALUE）；期望 <golden>/expected/cond_env.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），仅含 db 1 与 db 4 两行；失败：输出差异，多为 %ifenv/%ifnenv/%elifenv 判定或环境变量读取回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_cond_env_empty
    GROUP "正常用例"
    PURPOSE "验证空环境变量按不存在处理：运行前把 TATUM_TEST_EMPTY_ENV 设为空值，输入中 %ifenv 判假跳过 db 9，%elifnenv 命中输出 db 8"
    CONDITIONS "输入 <golden>/cases/cond_env_empty.asm，无附加参数；run_case.cmake 在运行前设置环境变量 TATUM_TEST_EMPTY_ENV 为空字符串（ENV_NAME/ENV_VALUE，值为空）；期望 <golden>/expected/cond_env_empty.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出仅 db 8；失败：输出差异，多为空环境变量的存在性判定回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_cli_comment
    GROUP "正常用例"
    PURPOSE "验证命令行 --comment=/ 覆盖配置文件 tatum.jsonc 中的注释符，而文件提供的指令前缀 ! 仍生效：输入 !define VALUE 42 与 db VALUE # VALUE 中 # 不再是注释，两个 VALUE 均展开"
    CONDITIONS "输入 <golden>/cases/config_comment.asm，附加参数 --config=<golden>/configdir/tatum.jsonc 与 --comment=/（配置文件设置 comment 为 #、directive-prefix 为 !）；期望 <golden>/expected/config_comment_cli.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出为 db 42 # 42；失败：输出差异，多为命令行覆盖配置文件的优先级或 --comment 改写首条行注释规则回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_default
    GROUP "正常用例"
    PURPOSE "验证未指定 --config/--no-config 时自动读取工作目录下的默认配置文件 tatum.jsonc，使注释符 # 与指令前缀 ! 生效，!define VALUE 42 展开且 # 后文本作为注释保留"
    CONDITIONS "工作目录设为 <golden>/configdir（其中含 tatum.jsonc），输入 <golden>/cases/config_comment.asm，无附加参数；期望 <golden>/expected/config_comment.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出为 db 42 # VALUE；失败：输出差异，多为默认配置文件查找或 JSONC 解析回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_empty_ws_drop
    GROUP "正常用例"
    PURPOSE "验证配置文件同时设置 whitespace=preserve 与 empty-ws=drop 时与命令行组合等价：空宏前后均有空白时删除后继空白，输入含 %define EMPTY 与四行含 EMPTY 的 db 语句"
    CONDITIONS "输入 <golden>/cases/empty_ws.asm，附加参数 --config=<golden>/configdir/empty_ws.jsonc（设置 whitespace 为 preserve、empty-ws 为 drop）；期望 <golden>/expected/empty_ws_drop.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），结果与 golden_empty_ws_drop 相同；失败：输出差异，多为配置键 whitespace/empty-ws 未被读取或合并回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_file
    GROUP "正常用例"
    PURPOSE "验证 --config 显式指定 JSONC 配置文件后可解析其中的 // 行注释与尾逗号，并应用注释符 # 与指令前缀 !，使 !define VALUE 42 生效"
    CONDITIONS "输入 <golden>/cases/config_comment.asm，附加参数 --config=<golden>/configdir/tatum.jsonc（含 // 注释与尾逗号）；期望 <golden>/expected/config_comment.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出为 db 42 # VALUE；失败：输出差异，多为显式配置文件解析（注释与尾逗号）或键应用回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_no_config
    GROUP "正常用例"
    PURPOSE "验证 --no-config 跳过工作目录中的默认配置文件 tatum.jsonc，恢复内置指令前缀 % 与分号行注释：输入 define_basic.asm 的 %define 宏正常展开、分号注释原样保留"
    CONDITIONS "工作目录设为 <golden>/configdir（其中含 tatum.jsonc），输入 <golden>/cases/define_basic.asm，附加参数 --no-config；期望 <golden>/expected/define_basic.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为 --no-config 未阻止默认配置加载或内置默认值恢复不正确；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_config_whitespace_preserve
    GROUP "正常用例"
    PURPOSE "验证配置文件 whitespace=preserve 与命令行 --whitespace=preserve 等价：输入中含 %define EMPTY、%define WIDTH 32 及多行 db 语句，被修改行按记号前的原始空白渲染"
    CONDITIONS "输入 <golden>/cases/whitespace_preserve.asm，附加参数 --config=<golden>/configdir/whitespace_preserve.jsonc（设置 whitespace 为 preserve）；期望 <golden>/expected/whitespace_preserve.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），结果与 golden_whitespace_preserve 相同；失败：输出差异，多为配置键 whitespace 未被读取或空白保留渲染回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_empty_ws_drop
    GROUP "正常用例"
    PURPOSE "验证 --whitespace=preserve 配合 --empty-ws=drop 时空宏删除仅保留前导空白、删除后继空白，输入含 %define EMPTY 及 db EMPTY 7、db  EMPTY  8、db EMPTY、db,EMPTY 10 四种位置"
    CONDITIONS "输入 <golden>/cases/empty_ws.asm，附加参数 --whitespace=preserve 与 --empty-ws=drop；期望 <golden>/expected/empty_ws_drop.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），后继空白被删除；失败：输出差异，多为空宏空白删除策略回归（与 keep 模式混淆）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_empty_ws_keep
    GROUP "正常用例"
    PURPOSE "验证 --whitespace=preserve 配合 --empty-ws=keep（默认值）时空宏前后均有空白时同时保留前导与后继空白，输入含 %define EMPTY 及四种含 EMPTY 的 db 行"
    CONDITIONS "输入 <golden>/cases/empty_ws.asm，附加参数 --whitespace=preserve 与 --empty-ws=keep；期望 <golden>/expected/empty_ws_keep.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），后继空白保留；失败：输出差异，多为空宏空白保留策略回归（与 drop 模式混淆）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_show_config_actual_default
    GROUP "正常用例"
    PURPOSE "验证 --show-config=actual 配合 --no-config 时输出实际生效配置，且不读取配置文件与输入文件，合并结果等于内置默认配置"
    CONDITIONS "无输入文件，附加参数 --show-config=actual 与 --no-config；run_case.cmake 以 CAPTURE_STDOUT 捕获标准输出；期望 <golden>/expected/show_config_default.json"
    RESULTS "通过：标准输出 JSON 与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为内置默认值或配置合并逻辑变化，修改配置默认值时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_show_config_actual_merged
    GROUP "正常用例"
    PURPOSE "验证 --show-config=actual 输出按命令行优先于配置文件、配置文件优先于内置默认合并后的配置：配置文件提供 directive-prefix 为 !、line-markers=true、max-include=32 等，命令行覆盖 whitespace、empty-ws、comment-priority、comment-nesting、max-depth、max-rep"
    CONDITIONS "无输入文件，附加参数 --show-config=actual、--config=<golden>/configdir/show_config_actual.jsonc，以及 --whitespace=preserve、--empty-ws=drop、--comment-priority=keep、--comment-nesting=off、--max-depth=64、--max-rep=1000；run_case.cmake 以 CAPTURE_STDOUT 捕获标准输出；期望 <golden>/expected/show_config_actual.json"
    RESULTS "通过：标准输出 JSON 与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），directive-prefix 为 !、line-markers 为 true、comment-nesting 为 false、max-depth 为 64、max-rep 为 1000；失败：输出差异，多为合并优先级或配置项变化，须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_show_config_default
    GROUP "正常用例"
    PURPOSE "验证 --show-config=default 输出当前版本的内置默认配置 JSON，且按实现约定不读取配置文件与输入文件"
    CONDITIONS "无输入文件，附加参数 --show-config=default；run_case.cmake 以 CAPTURE_STDOUT 捕获标准输出；期望 <golden>/expected/show_config_default.json"
    RESULTS "通过：标准输出 JSON 与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较）；失败：输出差异，多为内置默认值或 JSON 输出格式变化，修改配置默认值时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_whitespace_preserve
    GROUP "正常用例"
    PURPOSE "验证 --whitespace=preserve 时被修改行按每个记号前的原始空白输出：输入定义空宏 EMPTY 与 WIDTH 32，含 db EMPTY 7、db WIDTH、db WIDTH + 1 及未修改的 db   1"
    CONDITIONS "输入 <golden>/cases/whitespace_preserve.asm，附加参数 --whitespace=preserve；期望 <golden>/expected/whitespace_preserve.asm，run_case.cmake 驱动比较"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），空宏原地删除、WIDTH 替换为 32 且其余空白保留；失败：输出差异，多为空白保留渲染或宏原地替换逻辑回归；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_max_rep_cli
    GROUP "正常用例"
    PURPOSE "验证 --max-rep=5 时 %rep 迭代次数等于上限属于允许的边界情形：输入 %assign i 0、%rep 5 循环累加、%endrep 与 db i 应正常完成并输出 db 5"
    CONDITIONS "输入 <golden>/cases/max_limits.asm，附加参数 --max-rep=5；期望 <golden>/expected/max_limits.asm，run_case.cmake 驱动比较且要求正常退出"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出 db 5；失败：输出差异或非零退出码，多为迭代上限边界判定回归（把等于上限误判为超出）；有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_max_rep_config
    GROUP "正常用例"
    PURPOSE "验证配置文件 max-rep=5 时与命令行 --max-rep=5 等价：输入中 5 次 %rep 迭代的循环正常完成，db i 输出 db 5"
    CONDITIONS "输入 <golden>/cases/max_limits.asm，附加参数 --config=<golden>/configdir/max_rep.jsonc（设置 max-rep 为 5）；期望 <golden>/expected/max_limits.asm，run_case.cmake 驱动比较且要求正常退出"
    RESULTS "通过：预处理输出与期望文件一致（行尾 CRLF 归一化为 LF 后按文本比较），输出 db 5；失败：输出差异或非零退出码，多为配置键 max-rep 未被读取或合并回归；有意修改用例时须同步更新期望文件"
)
# test-cases 说明数据（B2 批，共 25 条）。
# 格式与约束见 tests/test-cases.cmake 文件头；本文件由 test-cases.cmake 汇总使用。

tatum_case_descr(
    NAME golden_cli_replace_existing
    GROUP "正常用例"
    PURPOSE "验证目标输出文件已存在时汇编器以原子替换方式重写输出，且不残留临时文件"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，无附加参数；run_case.cmake 驱动，PREEXISTING=1 先向输出文件 <build>/replace_existing.out 写入 stale 旧内容；期望 <golden>/expected/define_basic.asm"
    RESULTS "通过：退出码 0，输出内容与 define_basic.asm 一致，且 <build>/replace_existing.out.tmp 不存在；失败：输出差异说明宏展开或输出替换回归，残留 tmp 说明临时文件清理失败"
)

tatum_case_descr(
    NAME golden_cmdline_define
    GROUP "正常用例"
    PURPOSE "验证命令行短选项 -DWITHDEF=123 预定义宏 WITHDEF，使输入中唯一的 db WITHDEF 展开为 db 123"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm（内容为 db WITHDEF），附加参数 -DWITHDEF=123；期望 <golden>/expected/cmdline_define.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 123，与期望文件一致；失败：输出差异，多为命令行宏定义未生效或宏展开回归"
)

tatum_case_descr(
    NAME golden_cmdline_define_abbrev
    GROUP "正常用例"
    PURPOSE "验证长选项唯一前缀缩写 --def=WITHDEF=123 与 --define 等价，预定义宏后 db WITHDEF 展开为 db 123"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm（内容为 db WITHDEF），附加参数 --def=WITHDEF=123；期望 <golden>/expected/cmdline_define.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 123，与期望文件一致；失败：输出差异，多为长选项缩写匹配或命令行宏定义回归"
)

tatum_case_descr(
    NAME golden_cmdline_define_long
    GROUP "正常用例"
    PURPOSE "验证长选项 --define=WITHDEF=123 预定义宏 WITHDEF，输入中的 db WITHDEF 展开为 db 123"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm（内容为 db WITHDEF），附加参数 --define=WITHDEF=123；期望 <golden>/expected/cmdline_define.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 123，与期望文件一致；失败：输出差异，多为长选项解析或命令行宏定义回归"
)

tatum_case_descr(
    NAME golden_cmdline_permute
    GROUP "正常用例"
    PURPOSE "验证 GNU 排列语义下选项可位于操作数之后，操作数后的 -DWITHDEF=123 仍被识别并预定义宏，使 db WITHDEF 展开为 db 123"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm（内容为 db WITHDEF），输入文件作为操作数先给出，附加参数 ARGS_POST=-DWITHDEF=123 置于操作数之后；期望 <golden>/expected/cmdline_define.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 123，与期望文件一致；失败：输出差异，多为参数排列（操作数后选项）解析回归"
)

tatum_case_descr(
    NAME golden_cmdline_stdin
    GROUP "正常用例"
    PURPOSE "验证以 - 作为输入文件名时从标准输入读取源文件，处理结果与直接传入 define_basic.asm 相同"
    CONDITIONS "输入内容取自 <golden>/cases/define_basic.asm，由 run_case.cmake 的 USE_STDIN=1 经标准输入传入，命令为 tatum -E -o <build>/cmdline_stdin.out -；期望 <golden>/expected/define_basic.asm"
    RESULTS "通过：输出与 define_basic.asm 一致；失败：输出差异说明标准输入读取路径或预处理回归"
)

tatum_case_descr(
    NAME golden_include_abs
    GROUP "正常用例"
    PURPOSE "验证 %include 能以绝对路径找到并读取被包含文件；输入由 include_abs.asm.in 在配置期展开 @GOLDEN_DIR@ 生成，绝对路径指向 cases/libdir/libdir.inc，包含后输出 db 55"
    CONDITIONS "输入为配置期生成的 <build>/include_abs.asm，其中 %include 的路径为 <golden>/cases/libdir/libdir.inc 的绝对路径，无附加参数；期望 <golden>/expected/include_abs.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 55，与期望文件一致；失败：输出差异，多为绝对路径包含、配置期路径展开或包含后宏展开回归"
)

tatum_case_descr(
    NAME golden_include_long
    GROUP "正常用例"
    PURPOSE "验证长选项 --include=DIR 指定头文件搜索目录后，输入中的 %include libdir.inc 能在该目录找到文件并把 LIBVAL 展开为 55"
    CONDITIONS "输入 <golden>/cases/include_path.asm（内容为 %include libdir.inc 与 db LIBVAL），附加参数 --include=<golden>/cases/libdir；期望 <golden>/expected/include_path.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 55，与期望文件一致；失败：输出差异，多为长选项 --include 解析或包含搜索路径回归"
)

tatum_case_descr(
    NAME golden_include_macro
    GROUP "正常用例"
    PURPOSE "验证 %include 的参数为宏时先展开为字符串常量；输入先定义宏 REL 为字符串 libdir.inc（带引号），再 %include REL，从 -I 目录读取文件后把 LIBVAL 展开为 55"
    CONDITIONS "输入 <golden>/cases/include_macro.asm，附加参数 -I<golden>/cases/libdir；期望 <golden>/expected/include_macro.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 55，与期望文件一致；失败：输出差异，多为 %include 参数的宏展开或字符串常量识别回归"
)

tatum_case_descr(
    NAME golden_include_path
    GROUP "正常用例"
    PURPOSE "验证 %include 的相对文件名经 -I 搜索路径定位；输入中的 %include libdir.inc 从 libdir 目录读取并把 LIBVAL 展开为 55"
    CONDITIONS "输入 <golden>/cases/include_path.asm，附加参数 -I<golden>/cases/libdir；期望 <golden>/expected/include_path.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 55，与期望文件一致；失败：输出差异，多为包含文件搜索顺序或路径拼接回归"
)

tatum_case_descr(
    NAME golden_lang_basic
    GROUP "正常用例"
    PURPOSE "验证原生 tatum 方言 --syntax=tatum 配合 --emit-asm 输出规范化汇编；输入覆盖 #const、#expr 函数、#var、#while 循环、带语句参数的 #macro、#local 标签以及带 step 的 #for 范围循环"
    CONDITIONS "输入 <golden>/cases/lang_basic.ttm，附加参数 --syntax=tatum 与 --emit-asm；期望 <golden>/expected/lang_basic.asm，由 run_case.cmake 按文本比较"
    RESULTS "通过：输出与期望汇编一致，包含 db 16 加 n、循环展开与 ..@2.done 局部标签；失败：输出差异，多为语言前端执行、宏展开或 IR 汇编输出回归"
)

tatum_case_descr(
    NAME golden_lang_bin
    GROUP "正常用例"
    PURPOSE "验证原生 tatum 方言默认 flat binary 输出；输入覆盖 org 0x10、.text 与 .data 节、全局标签 start 与局部标签 .helper、前向引用 fwd 以及 db/dw/dd/dq 数据伪指令"
    CONDITIONS "输入 <golden>/cases/lang_bin.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_bin.hex"
    RESULTS "通过：生成的二进制字节与期望十六进制一致，含小端数据与标签地址；失败：字节差异，多为 flat binary 布局、org 基址、节拼接或前向引用解析回归"
)

tatum_case_descr(
    NAME golden_lang_seg_override
    GROUP "正常用例"
    PURPOSE "验证 bits 16 的段超越前缀：段寄存器写在方括号外（es:/cs:/ss:/ds:），前缀字节 26/2E/36/3E 发在指令最前，且不影响 ModRM 的 16 位寻址形态"
    CONDITIONS "输入 <golden>/cases/lang_seg_override.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_seg_override.hex（21 字节，与 NASM 3.02 逐字节一致）"
    RESULTS "通过：字节含 268b07/2e8b04/368b4600/3e8b05/268b4004/26c60701；失败：字节差异，多为段前缀缺失、发错位置或宽度前缀顺序（26 必须在 66 之前）回归"
)

tatum_case_descr(
    NAME golden_lang_far_ptr
    GROUP "正常用例"
    PURPOSE "验证 bits 16 的远指针写法：<seg>:<off> 远跳转编 EA/9A（off16 在前、seg16 在后）、jmp/call far [mem] 编 FF /5 与 FF /3、les/lds 编 C4/C5，并可与段超越前缀组合"
    CONDITIONS "输入 <golden>/cases/lang_far_ptr.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_far_ptr.hex（27 字节，与 NASM 3.02 逐字节一致）"
    RESULTS "通过：字节含 ea78563412/9a78563412/ff2f/ff1f/26ff6808/c407/c57604/26c45510；失败：字节差异，多为远指针两段顺序、操作码选错（近 FF /4 与远 FF /5 混淆）或 far 修饰符丢失回归"
)

tatum_case_descr(
    NAME golden_lang_indirect_near
    GROUP "正常用例"
    PURPOSE "验证 bits 16 的近间接 jmp/call：寄存器形式编 FF /4、FF /2（jmp ax=FF E0、call ax=FF D0），内存形式编 FF /4、FF /2（jmp [bx]=FF 27、call [bx]=FF 17，裸写法与 word 前缀等价），并覆盖 16 位寻址形态、段超越与 disp16 绝对地址"
    CONDITIONS "输入 <golden>/cases/lang_indirect_near.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_indirect_near.hex（28 字节，与 NASM 3.02 逐字节一致，经 iced-x86 反汇编核对）"
    RESULTS "通过：字节含 ffe0/ffd0/ff27/ff17/ff6004/26ff27/36ff5600/ff263412/ff2f；失败：字节差异，多为近 FF /4 与远 FF /5 混淆（far 被丢弃）、D64 行的裸内存误判成 64 位、或 16 位寻址 mod/rm 编错"
)

tatum_case_descr(
    NAME golden_lang_desc_rm_prefix
    GROUP "正常用例"
    PURPOSE "验证描述符类指令的操作数宽度前缀：sldt/str/smsw 的寄存器目的在非默认宽度时发 0x66（bits 64 的 sldt ax=66 0F 00 C0、bits 16 的 sldt eax=66 0F 00 C0），内存形式不发 66（sldt word [rax]=0F 00 00），lmsw/lldt 等只有 16 位形式不受影响"
    CONDITIONS "输入 <golden>/cases/lang_desc_rm_prefix.asm（先 bits 16 段后 bits 64 段），附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_desc_rm_prefix.hex（62 字节，前 30 字节 bits 16、后 32 字节 bits 64；smsw 两行按 SDM 修正 NASM 的漏 66/丢 REX.W，已用 iced-x86 按对应位宽反汇编核对 18 条指令逐条还原）"
    RESULTS "通过：字节含 0f00c0（bits 16 sldt ax）/660f00c0（bits 64 sldt ax）/660f01e0/480f01e0/0f0000；失败：字节差异，多为 16 位形式漏发 0x66（写成 32 位目的）、bits 16 下的 32 位形式未发 0x66、或内存形式被误加 0x66"
)

tatum_case_descr(
    NAME golden_lang_push_pop_16
    GROUP "正常用例"
    PURPOSE "验证 bits 16 下 push/pop 的裸内存操作数：宽度由模式给（push [bx]=FF 37、pop [bx]=8F 07，不发射 0x66），显式 word 与裸写法同字节，并覆盖 disp16 绝对地址、16 位寻址形态与段超越（push es:[bx]=26 FF 37、pop ss:[bp]=36 8F 46 00）"
    CONDITIONS "输入 <golden>/cases/lang_push_pop_16.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_push_pop_16.hex（30 字节，与 NASM 3.02 逐字节一致，经 iced-x86 反汇编核对）"
    RESULTS "通过：字节含 ff37/8f07/ff363412/8f063412/ff7004/26ff37/368f4600/ff33/8f05；失败：字节差异，多为裸内存被 m64 的 D64 行接走（报 64 位操作数不可用）或误加 0x66 前缀"
)

tatum_case_descr(
    NAME golden_lang_listing
    GROUP "正常用例"
    PURPOSE "验证 --list/-l 清单输出：表头两行、段切换标记、每条语句的行号与段内地址、机器码字节列与源码列；16 位模式下地址列宽 4，超过 8 字节的 db 数据续行只保留字节列"
    CONDITIONS "输入 <golden>/cases/lang_listing.asm（bits 16 + org 0x100 + cpu 8086 的 .COM 小程序），附加参数 --syntax=tatum 与 -l 指定清单文件；run_case.cmake 以 COMPARE 比较清单文本而非二进制；期望 <golden>/expected/lang_listing.lst，路径前缀由 NORMALIZE 归一为 <root>"
    RESULTS "通过：清单文本与期望逐行一致，二进制同时照常生成；失败：文本差异，多为地址列宽、字节切分、续行缩进、段标记或源码列渲染回归"
)

tatum_case_descr(
    NAME golden_pp_list
    GROUP "正常用例"
    PURPOSE "验证文本预处理（--syntax=nasm -E）的预处理清单：行号 + 展开后语句 + 文件标记，不含地址与机器码（ADR-0070 D1/D2）"
    CONDITIONS "输入 <golden>/cases/pp_list.asm，参数 -l 指向临时清单文件；由 run_case.cmake 以 COMPARE 比清单文本，NORMALIZE 把绝对路径换成 <root>"
    RESULTS "通过：清单逐行等于 expected/pp_list.lst（头部两行、; file 一行、四条语句行）；失败：行号错位、混入地址列、或头部标识缺失"
)

tatum_case_descr(
    NAME golden_pp_list_macro
    GROUP "正常用例"
    PURPOSE "验证展开链尾注与 %rep 不去重：宏调用带 ; `m`、%rep 两轮各带 ; `@1`/`@2`、%include 切换打 ; file（ADR-0070 D2/D3）"
    CONDITIONS "输入 <golden>/cases/pp_list_macro.asm（%define + %macro + %rep 2 + %include pp_list_inc.asm），参数 -l；run_case.cmake 比文本"
    RESULTS "通过：第 7 行出现两次且链不同，include 前后各打一次 ; file；失败：只出现一次（说明复用了 marker 的去重），或链文本缺失"
)

tatum_case_descr(
    NAME golden_asm_pipeline
    GROUP "正常用例"
    PURPOSE "验证一条命令走完宏替换 + 汇编（--syntax=nasm）时 -l 给的是汇编清单：源行号、宏展开链、段内地址与机器码字节俱全（ADR-0071 D1/D4）"
    CONDITIONS "输入 <golden>/cases/asm_pipeline.asm（%define + %macro + %rep 3 + %include pp_list_inc.asm + 分支），参数 --syntax=nasm 与 -l 指向临时清单；run_case.cmake 以 COMPARE 比清单文本，NORMALIZE 把绝对路径换成 <root>"
    RESULTS "通过：清单逐行等于 expected/asm_pipeline.lst（表头不带 (source ...)、三条 db 带 <- @1 <- %fill、include 切换打 ; source、末尾 symbols/xref/stats 与 000A 字节一致）；失败：行号是 .pp 的、宏链缺失，或地址/字节列为空"
)

tatum_case_descr(
    NAME golden_asm_pipeline_bin
    GROUP "正常用例"
    PURPOSE "验证流水线产物与两步式等价：--syntax=nasm 的 flat binary 逐字节等于「先预处理再汇编」（ADR-0071 D3）"
    CONDITIONS "同一份 cases/asm_pipeline.asm，参数 --syntax=nasm；run_case.cmake 以 HEX 比二进制"
    RESULTS "通过：十六进制等于 expected/asm_pipeline.hex（030303aabbb83412ebf6）；失败：字节不同，多为流水线里配置未透传或行标记误入产物"
)

tatum_case_descr(
    NAME golden_cli_default_derives_bin
    GROUP "正常用例"
    PURPOSE "验证默认调用（不给 -o、不给 --syntax）就出产物：默认方言是 tatum，直接汇编，产物名由输入名派生（ADR-0072 D1/D2）"
    CONDITIONS "输入 <golden>/cases/default_derive.asm（bits 16 + 标签 + 分支，自包含无宏），进程 cwd 是独立目录，以绝对路径传入；run_default.cmake 断言 <stem>.bin 出现并按 HEX 比字节"
    RESULTS "通过：cwd 下生成 default_derive.bin 且十六进制等于 03ebfd（证明派生产物落在 cwd 而不是输入所在目录）；失败：没有产物、命名不是 .bin，或字节不同"
)

tatum_case_descr(
    NAME golden_pp_list_deps
    GROUP "错误用例"
    PURPOSE "验证 -l 与 -M 互斥：-M 丢弃预处理结果，没有可列的语句（ADR-0070 D4）"
    CONDITIONS "输入 <golden>/cases/pp_list.asm，参数 -l 与 -M 同时给出；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 --list and --dependencies are mutually exclusive；失败：静默接受或诊断文案不符"
)

tatum_case_descr(
    NAME golden_lang_list_emit_asm
    GROUP "错误用例"
    PURPOSE "验证 --list 与 --emit-asm 互斥：--emit-asm 只转储语句 IR，没有二进制可供列出"
    CONDITIONS "输入 <golden>/cases/lang_bin.asm，附加参数 --syntax=tatum、--emit-asm 与 -l；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 --list and --emit-asm are mutually exclusive；失败：退出码不符或缺少该诊断，多为选项冲突校验回归"
)

tatum_case_descr(
    NAME golden_lang_list_stdout
    GROUP "错误用例"
    PURPOSE "验证清单与二进制输出不能同时写到标准输出：-o - 与 -l - 同占 stdout 时拒绝，避免清单覆盖二进制字节"
    CONDITIONS "输入 <golden>/cases/lang_listing.asm，附加参数 --syntax=tatum、-o - 与 -l -（显式要 stdout，不触发派生）；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 listing and output cannot both go to stdout；失败：退出码不符或缺少该诊断，多为输出目标冲突校验回归"
)

tatum_case_descr(
    NAME golden_lang_list_same_output
    GROUP "错误用例"
    PURPOSE "验证清单与二进制不能写同一个文件：目标文件尚不存在时也必须拒绝，否则清单会覆盖刚写好的二进制（早期实现按 inode 判定，新文件判不出来）"
    CONDITIONS "输入 <golden>/cases/lang_listing.asm，附加参数 --syntax=tatum、-o 与 -l 指向构建目录下的同一个 .bin；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 --list and --output must be different files；失败：退出码为 0（清单覆盖了二进制）或缺少该诊断，多为同文件判定回归"
)

tatum_case_descr(
    NAME golden_lang_list_dump_tokens
    GROUP "错误用例"
    PURPOSE "验证清单与 --dump-tokens 互斥：转储记号流时不汇编，没有可列的内容"
    CONDITIONS "输入 <golden>/cases/lang_dump_tokens.ttm，附加参数 --syntax=tatum、--dump-tokens 与 -l；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 --list and --dump-tokens are mutually exclusive；失败：退出码不符或缺少该诊断，多为选项冲突校验回归"
)

tatum_case_descr(
    NAME golden_lang_list_duplicate
    GROUP "错误用例"
    PURPOSE "验证 -l 只能给出一次：重复给出时明确报错，而不是静默采用后一个（避免误以为前一个清单也会生成）"
    CONDITIONS "输入 <golden>/cases/lang_bin.asm，附加参数 --syntax=tatum 与两个 -l；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 duplicate list option；失败：退出码不符或缺少该诊断，多为选项重复校验回归"
)

tatum_case_descr(
    NAME golden_lang_list_empty_name
    GROUP "错误用例"
    PURPOSE "验证 --list= 的空值被拒绝：空文件名会被当成「不写清单」或落到意外位置"
    CONDITIONS "输入 <golden>/cases/lang_bin.asm，附加参数 --syntax=tatum 与 --list=（等号后为空）；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 含 empty list file name；失败：退出码不符或缺少该诊断，多为选项值校验回归"
)

tatum_case_descr(
    NAME golden_lang_cli_branch_auto
    GROUP "正常用例"
    PURPOSE "验证直接分支默认采用 auto 松弛策略并选择 rel8 编码；输入 lang_branch.asm 的 jmp done 生成 eb 01，前后 ret 生成 c3"
    CONDITIONS "输入 <golden>/cases/lang_branch.asm（jmp done、ret、done: ret），附加参数 --syntax=tatum 且不指定 --branch-relax；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/lang_branch_auto.hex"
    RESULTS "通过：二进制为 eb 01 c3 c3，与期望一致；失败：字节差异，多为分支松弛策略、rel8 选择或目标地址计算回归"
)

tatum_case_descr(
    NAME golden_lang_cli_branch_none
    GROUP "正常用例"
    PURPOSE "验证 --branch-relax=none 关闭分支松弛后直接分支固定使用 rel32 编码；同一输入中的 jmp done 生成 e9 01 00 00 00"
    CONDITIONS "输入 <golden>/cases/lang_branch.asm，附加参数 --syntax=tatum 与 --branch-relax=none；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/lang_branch_none.hex"
    RESULTS "通过：二进制为 e9 01 00 00 00 c3 c3，与期望一致；失败：字节差异，多为 --branch-relax 选项处理或 rel32 编码回归"
)

tatum_case_descr(
    NAME golden_apx_ccmp
    GROUP "正常用例"
    PURPOSE "验证 APX 条件族 ccmp/ctest 的 map4 SCC 编码：DFV 写进 P1 的 VEXDEST3/210（位序 OF/SF/ZF/CF），SCC 写进 byte3 低 4 位；覆盖 rm,reg、reg,rm、rm,imm 三种方向与 8/16/32 位立即数"
    CONDITIONS "输入 <golden>/cases/apx_ccmp.asm（bits 64 + cpu apx，8 条 ccmp/ctest），附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/apx_ccmp.hex（54 字节，与 NASM 3.02 逐字节一致）"
    RESULTS "通过：字节等于期望（含 62 F4 84 05 39 D8、62 F4 94 04 39 03、62 6C 84 0F 39 F8）；失败：字节差异，多为 DFV 位序、SCC 映射、EVEX P0 扩展位或立即数宽度回归"
)

tatum_case_descr(
    NAME golden_apx_ccmp_listing
    GROUP "正常用例"
    PURPOSE "验证 ccmp/ctest 的清单输出：新表面语法 dfv 装饰符按记号规范化渲染（dfv = cf），机器码字节列与源码列对齐，符号/xref 为空时仍打三节表头"
    CONDITIONS "输入 <golden>/cases/apx_ccmp.asm，附加参数 --syntax=tatum 与 -l 指向临时清单；run_case.cmake 以 COMPARE 比较清单文本，NORMALIZE 把路径前缀归一为 <root>；期望 <golden>/expected/apx_ccmp.lst"
    RESULTS "通过：清单逐行等于期望（8 条语句、36 字节、符号与 xref 各 0）；失败：文本差异，多为 dfv 记号渲染、地址列宽、续行缩进或统计数字回归"
)

tatum_case_descr(
    NAME golden_lang_cli_default_asm
    GROUP "正常用例"
    PURPOSE "验证原生 tatum 方言未指定 --emit-asm 时默认输出 flat binary 并包含真实指令编码；输入覆盖循环、宏与 #local，期望输出含 mov rax, 1 等指令字节"
    CONDITIONS "输入 <golden>/cases/lang_basic.ttm，附加参数仅 --syntax=tatum（不含 --emit-asm）；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/lang_basic.hex"
    RESULTS "通过：二进制字节与期望十六进制一致，起始为 db 结果与 mov rax 等编码；失败：字节差异，多为默认输出格式选择或指令编码回归"
)

tatum_case_descr(
    NAME golden_lang_elf64_basic
    GROUP "正常用例"
    PURPOSE "验证 ELF64 ET_REL 端到端输出；输入覆盖带属性的 .text(exec)、.data(write)、.bss(nobits) 节、global 符号 _start、extern 符号 puts，以及数据、立即数、内存与分支重定位"
    CONDITIONS "输入 <golden>/cases/lang_elf64_basic.asm，附加参数 --syntax=tatum 与 --format=elf64；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/lang_elf64_basic.hex（完整目标文件字节）"
    RESULTS "通过：目标文件字节与期望十六进制一致（以 ELF 魔数 7f454c46 开头）；失败：字节差异，多为 ELF 头、节头表、符号表或重定位项生成回归"
)

tatum_case_descr(
    NAME golden_str_defstr_pipeline
    GROUP "正常用例"
    PURPOSE "验证 preproc 到 lang 的字符串链路（ADR-0069）：%defstr 回写的中间文本是反引号形态，改前 lang 词法器不认（LX004）；本条把 hello world、含引号与反斜杠的实参、数值宏展开四种形态端到端汇编成字节"
    CONDITIONS "输入 <golden>/cases/str_defstr.asm；run_pipeline.cmake 先跑 preproc 得到中间文本，再以 --syntax=nasm --no-preprocess -f bin 汇编，按十六进制字节比较 <golden>/expected/str_defstr.hex"
    RESULTS "通过：18 字节与期望一致（含 %defstr 保留的引号原文）；失败：中间文本或反引号串解码回归"
)

tatum_case_descr(
    NAME golden_quote_semantics
    GROUP "正常用例"
    PURPOSE "验证引号与转义语义（ADR-0069）：单/双引号串原样保留反斜杠、反引号串解码 NASM 全集转义（控制字符、八进制、\\xH、\\u/\\U 的 UTF-8 编码、五个单字符转义），以及反引号与单引号字符常量进立即数的字节"
    CONDITIONS "输入 <golden>/cases/quote_semantics.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/quote_semantics.hex"
    RESULTS "通过：字节与期望一致（单/双引号串 61 5c 6e 62、反引号串 61 0a 62 起）；失败：字节差异，多为引号转义语义或字符常量打包回归"
)

tatum_case_descr(
    NAME golden_lang_facilities
    GROUP "正常用例"
    PURPOSE "验证汇编期设施：$ 表示当前位置、align 对齐、resw 与 resb 保留空间，以及双引号串 Hi\\n（不处理转义，四个字节）和字符常量 A 加 1 的编码"
    CONDITIONS "输入 <golden>/cases/lang_facilities.asm，附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按十六进制字节比较；期望 <golden>/expected/lang_facilities.hex"
    RESULTS "通过：二进制字节与期望一致，包含字符串字节 48 69 5c 6e 与末尾 42；失败：字节差异，多为位置计数、对齐填充、保留空间或字符串字符常量编码回归"
)

tatum_case_descr(
    NAME golden_lang_8086_short
    GROUP "正常用例"
    PURPOSE "验证 bits 16 的 8086 原生短编码与三个别名：A0–A3（mov al/ax 与绝对地址互传，含段超越 26 A1 34 12）、90+r（xchg ax,bx=93 与 xchg ax,ax=90）、40+r/48+r（inc ax=40、dec si=4E）、累加器立即数 04/05…3C/3D 与 A8/A9，以及 retn/retn 4、loopz/loopnz"
    CONDITIONS "输入 <golden>/cases/lang_8086_short.asm（先 bits 16 段 83 字节、后 bits 64 段 23 字节），附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_8086_short.hex（106 字节；bits 16 段与 NASM 3.02 逐字节一致，bits 64 段按 ADR-0012 D1 锁「不变」——NASM 在 64 位也选 93/04/A8，Tatum 只在 16 位选短编码，故两侧不同是刻意的；42 条指令已用 iced-x86 1.22.0 按对应位宽逐条反汇编核对）"
    RESULTS "通过：字节含 a03412/a13412/a23412/a33412/26a13412/93/90/40/4e/0412/053412/83c012/a812/a93412/c3/c20400/e1fe/e0fe；失败：字节差异，多为 moffs 未生效（仍出 8A 06）、inc/dec 退回 FF /N、累加器立即数退回 80/81、或短行被长行的行序抢先"
)

tatum_case_descr(
    NAME golden_lang_8086_branch
    GROUP "正常用例"
    PURPOSE "验证 cpu 8086 下的长条件分支展开：目标超出 rel8 时不用 386 的 0F 8x，而是「取反的短跳 + jmp rel16」5 字节（je→75 03 E9、jne→74 03 E9），jmp 的 rel16 仍用 8086 原生的 E9，rel8 内的 jcc 仍用短分支"
    CONDITIONS "输入 <golden>/cases/lang_8086_branch.asm（bits 16 + cpu 8086 + org 0x7C00，跨 200 字节的前向与后向分支，共 220 字节），附加参数 --syntax=tatum；run_case.cmake 以 HEX=1 按小写十六进制字节比较；期望 <golden>/expected/lang_8086_branch.hex（与 NASM 3.02 的 bits 16/cpu 8086 逐字节一致；展开形态另用 iced-x86 1.22.0 按 16 位核对「取反条件 + jmp 目标」）"
    RESULTS "通过：字节以 7503e9d000 7403e9cb00 e9c800 开头、以 e928ff 7401 90 90 收尾；失败：字节差异，多为长条件分支仍发 0F 8x（缺展开）、展开时条件未取反、jmp 也未展开（错发 EB/E9 混用）、或 jmp 的 rel16 被误当条件分支展开"
)

tatum_case_descr(
    NAME golden_line_markers
    GROUP "正常用例"
    PURPOSE "验证 --line-markers 在输出中插入 %line 指令，使注释、宏定义与宏调用展开后的内容仍指向源文件原始行号与路径"
    CONDITIONS "输入 <golden>/cases/line_markers.asm（含注释、%define、%macro 及其调用），附加参数 --line-markers；run_case.cmake 以 NORMALIZE=<golden> 把路径前缀归一化为 <root>；期望 <golden>/expected/line_markers.asm"
    RESULTS "通过：%line 指令的行号与文件路径（归一化后）和期望一致；失败：差异多为行号追踪或宏展开位置记录回归，有意修改用例时须同步更新期望文件"
)

tatum_case_descr(
    NAME golden_pathsearch
    GROUP "正常用例"
    PURPOSE "验证 %pathsearch 在 -I 搜索路径中定位 libdir.inc 并定义路径宏 LIB，随后 %include LIB 展开该宏读取文件，把 LIBVAL 展开为 55"
    CONDITIONS "输入 <golden>/cases/pathsearch.asm，附加参数 -I<golden>/cases/libdir；期望 <golden>/expected/pathsearch.asm，由 run_case.cmake 驱动比较"
    RESULTS "通过：输出为 db 55，与期望文件一致；失败：输出差异，多为 %pathsearch 搜索、路径宏定义或 %include 宏展开回归"
)

tatum_case_descr(
    NAME golden_prefix
    GROUP "正常用例"
    PURPOSE "验证 -p! 把指令前缀改为感叹号后，!define、!ifdef、!endif 与 !str 等指令按新前缀识别和执行，普通文本中的旧前缀不再触发指令"
    CONDITIONS "输入 <golden>/cases/prefix.asm，附加参数 -p!；期望 <golden>/expected/prefix.asm（依次为 db 42、db 1 与反引号包裹 abc 的 db），由 run_case.cmake 驱动比较"
    RESULTS "通过：输出与期望文件一致；失败：输出差异，多为自定义前缀分发、条件指令或字符串指令处理回归"
)

tatum_case_descr(
    NAME golden_rep_line_markers
    GROUP "正常用例"
    PURPOSE "验证 %rep 正文多次展开时每行仍保留正文在源文件中的原始行号，--line-markers 输出的 %line 指令重复指向第 3 行而非展开序号"
    CONDITIONS "输入 <golden>/cases/rep_line_markers.asm（db 1、%rep 2 内的 db 2、%endrep、db 3），附加参数 --line-markers；run_case.cmake 以 NORMALIZE=<golden> 把路径前缀归一化为 <root>；期望 <golden>/expected/rep_line_markers.asm"
    RESULTS "通过：两次展开的 db 2 前均为 %line 3，db 3 前为 %line 5，与期望一致；失败：差异多为 %rep 展开行号记录或行标记输出回归"
)

tatum_case_descr(
    NAME golden_depend
    GROUP "正常用例"
    PURPOSE "验证 %depend 显式声明的依赖与 %include 实际包含的文件都被 -M 收集，并按输入文件名推导目标 depend.o，以 stdout 输出相对路径依赖规则"
    CONDITIONS "由 run_deps.cmake 驱动；WORKING_DIR=<golden>，CASE=cases/depend.asm（相对工作目录），附加参数 -Icases/libdir，未设置 DEPS_OUT 故依赖写入 stdout；期望 <golden>/expected/depend.deps"
    RESULTS "通过：stdout 与 depend.deps 完全一致且 stderr 为空；失败：依赖规则差异，多为依赖收集、路径形式或 -M 输出回归"
)

tatum_case_descr(
    NAME golden_depend_output
    GROUP "正常用例"
    PURPOSE "验证 -M 与 -o 组合把依赖规则写入指定文件，且目标路径含空格时按 Make 规则转义；依赖内容仍包含源文件与 %include 的文件"
    CONDITIONS "由 run_deps.cmake 驱动；WORKING_DIR=<golden>，CASE=cases/depend.asm，附加参数 -Icases/libdir，DEPS_OUT=<build>/dep dir/depend.o，NORMALIZE=<build> 把构建目录前缀归一化为 <root>；期望 <golden>/expected/depend_o.deps"
    RESULTS "通过：依赖文件内容与 depend_o.deps 一致、stdout 与 stderr 为空且不残留 .tmp；失败：差异多为 -M -o 写文件、含空格路径转义或临时文件清理回归"
)

tatum_case_descr(
    NAME golden_cli_help
    GROUP "正常用例"
    PURPOSE "验证 -h 立即输出帮助并以成功状态退出，其后的非法选项 --bogus 不再被解析报错"
    CONDITIONS "直接 add_test 执行 tatum -h --bogus，无驱动脚本；CTest 要求退出码 0，PASS_REGULAR_EXPRESSION 为 usage:，FAIL_REGULAR_EXPRESSION 为 unrecognized option 或 invalid option"
    RESULTS "通过：退出码 0，stdout 含 usage:，且不出现 unrecognized option 或 invalid option 文本；失败：退出码非 0 或输出不符，多为 -h 未立即生效或帮助文本回归"
)

tatum_case_descr(
    NAME golden_cli_version
    GROUP "正常用例"
    PURPOSE "验证 -V 立即输出版本号并以成功状态退出，其后的非法选项 --bogus 不再被解析报错"
    CONDITIONS "直接 add_test 执行 tatum -V --bogus，无驱动脚本；CTest 要求退出码 0，PASS_REGULAR_EXPRESSION 为 tatum [0-9]，FAIL_REGULAR_EXPRESSION 为 unrecognized option 或 invalid option"
    RESULTS "通过：退出码 0，stdout 匹配 tatum 加版本号，且不出现 unrecognized option 或 invalid option 文本；失败：退出码非 0 或输出不符，多为 -V 未立即生效或版本号格式回归"
)
# 错误用例说明（批次 C1，共 46 条）。
# 期望模式取自 tests/golden/CMakeLists.txt 的 GOLDEN_FAIL_CASES 列表。

tatum_case_descr(
    NAME golden_fail_divzero
    GROUP "错误用例"
    PURPOSE "验证表达式求值器对除零的检测：%assign x 1 / 0 在计算赋值表达式时报 division by zero，拒绝继续求值"
    CONDITIONS "输入 <golden>/fail_cases/fail_divzero.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 division by zero；失败：退出码为 0 表示除零未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_param_range
    GROUP "错误用例"
    PURPOSE "验证单行宏 %define 定义时的参数引用范围检查：%define bad(a) 只声明 1 个参数，宏体引用 %2 在定义阶段即报参数越界"
    CONDITIONS "输入 <golden>/fail_cases/fail_param_range.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 out of range；失败：退出码为 0 表示越界引用未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_unknown_directive
    GROUP "错误用例"
    PURPOSE "验证未知预处理指令的诊断：首行 %bogus 不被识别为任何内建指令，报 unknown directive 并终止，而不是当作普通源码继续处理"
    CONDITIONS "输入 <golden>/fail_cases/fail_unknown_directive.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 unknown directive；失败：退出码为 0 表示未知指令被静默接受（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_argcount
    GROUP "错误用例"
    PURPOSE "验证函数式单行宏的实参个数检查：%define m(a,b) 声明 2 个参数，db m(1) 只传 1 个实参即调用 m，报参数数量不符"
    CONDITIONS "输入 <golden>/fail_cases/fail_argcount.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects 2 argument；失败：退出码为 0 表示缺参调用未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_include
    GROUP "错误用例"
    PURPOSE "验证 %include 对被包含文件的查找：目标 no_such_file_xyz.inc 不存在时报 include file not found，不得静默跳过包含"
    CONDITIONS "输入 <golden>/fail_cases/fail_include.asm（首行为 %include no_such_file_xyz.inc），默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 not found；失败：退出码为 0 表示缺失包含文件被忽略（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_endif_unmatched
    GROUP "错误用例"
    PURPOSE "验证条件块配对检查：文件仅有一行孤立的 %endif 而未开启任何 %if，报 %endif without matching %if"
    CONDITIONS "输入 <golden>/fail_cases/fail_endif_unmatched.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 without matching；失败：退出码为 0 表示孤立 %endif 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_elif_without_if
    GROUP "错误用例"
    PURPOSE "验证 %elif 的上下文检查：文件首行为孤立的 %elif 1，没有前置 %if，报 %elif without matching %if，不得当作独立条件块处理"
    CONDITIONS "输入 <golden>/fail_cases/fail_elif_without_if.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 without matching；失败：退出码为 0 表示孤立 %elif 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_unterminated_if
    GROUP "错误用例"
    PURPOSE "验证 %if 条件块必须闭合：%if 1 之后直到文件结束都没有 %endif，报 unterminated conditional block 并终止"
    CONDITIONS "输入 <golden>/fail_cases/fail_unterminated_if.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 unterminated conditional block；失败：退出码为 0 表示未闭合条件块未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_user_error
    GROUP "错误用例"
    PURPOSE "验证 %error 的用户自定义诊断：%error 消息中的宏 REASON 先展开为 missing config，再以 build failed 前缀文本报错并终止汇编"
    CONDITIONS "输入 <golden>/fail_cases/fail_user_error.asm（先 %define REASON missing config，再在 %if 1 块内执行 %error build failed: REASON），默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 missing config；失败：退出码为 0 表示 %error 未终止汇编（回归），stderr 不匹配表示诊断文案、宏展开行为或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_if_divzero
    GROUP "错误用例"
    PURPOSE "验证 %if 条件表达式的求值错误处理：条件 1/0 触发 division by zero 诊断，而不是把条件静默当作假值继续"
    CONDITIONS "输入 <golden>/fail_cases/fail_if_divzero.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 division by zero；失败：退出码为 0 表示条件除零被静默吞掉（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_unterminated
    GROUP "错误用例"
    PURPOSE "验证多行宏定义必须闭合：%macro m 1 之后直到文件结束都没有 %endmacro，报 unterminated %macro 并终止"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_unterminated.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 unterminated %macro；失败：退出码为 0 表示未闭合宏定义未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_argcount
    GROUP "错误用例"
    PURPOSE "验证多行宏调用的实参个数检查：%macro m 2 声明 2 个参数，调用 m 1 只给 1 个实参时报参数数量不符"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_argcount.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects 2 argument；失败：退出码为 0 表示缺参宏调用未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_rotate_no_macro
    GROUP "错误用例"
    PURPOSE "验证 %rotate 的上下文限制：在宏展开之外执行 %rotate 1 被拒绝，报 outside of a macro"
    CONDITIONS "输入 <golden>/fail_cases/fail_rotate_no_macro.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 outside of a macro；失败：退出码为 0 表示宏外 %rotate 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_local_outside
    GROUP "错误用例"
    PURPOSE "验证 %local 的上下文限制：在宏展开之外执行 %local orphan 被拒绝，报 outside of a macro"
    CONDITIONS "输入 <golden>/fail_cases/fail_local_outside.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 outside of a macro；失败：退出码为 0 表示宏外 %local 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_local_dup
    GROUP "错误用例"
    PURPOSE "验证宏内 %local 名字的唯一性：宏 m 连续两次声明 %local a，调用 m 时第二次声明报 local name already declared，避免同一次展开中局部名冲突"
    CONDITIONS "输入 <golden>/fail_cases/fail_local_dup.asm（宏 m 内重复 %local a，随后调用 m），默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 already declared；失败：退出码为 0 表示重复局部名未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_ifenv_args
    GROUP "错误用例"
    PURPOSE "验证 %ifenv 的参数检查：指令后缺少环境变量名时报 expects exactly one environment variable name，不得默认按未设置处理"
    CONDITIONS "输入 <golden>/fail_cases/fail_ifenv_args.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 environment variable name；失败：退出码为 0 表示缺参 %ifenv 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_exitrep
    GROUP "错误用例"
    PURPOSE "验证 %exitrep 的上下文限制：在 %rep 块之外执行 %exitrep 被拒绝，报 outside of a %rep block"
    CONDITIONS "输入 <golden>/fail_cases/fail_exitrep.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 outside of a %rep；失败：退出码为 0 表示 %rep 外 %exitrep 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_rep_unterminated
    GROUP "错误用例"
    PURPOSE "验证 %rep 块必须闭合：%rep 2 之后直到文件结束都没有 %endrep，报 unterminated %rep 并终止"
    CONDITIONS "输入 <golden>/fail_cases/fail_rep_unterminated.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 unterminated %rep；失败：退出码为 0 表示未闭合 %rep 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_param_range
    GROUP "错误用例"
    PURPOSE "验证宏展开时的参数引用范围检查：%macro m 1 仅声明 1 个参数，宏体 db %2 在调用 m 1 展开时被判参数越界并中止展开"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_param_range.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 out of range；失败：退出码为 0 表示展开期越界引用未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_endmacro_orphan
    GROUP "错误用例"
    PURPOSE "验证 %endmacro 必须与 %macro 配对：文件首行孤立的 %endmacro 报 %endmacro without matching %macro"
    CONDITIONS "输入 <golden>/fail_cases/fail_endmacro_orphan.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 without matching；失败：退出码为 0 表示孤立 %endmacro 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_rep_negative
    GROUP "错误用例"
    PURPOSE "验证 %rep 迭代次数必须非负：%rep -1 报 negative iteration count，而不是静默按 0 次展开"
    CONDITIONS "输入 <golden>/fail_cases/fail_rep_negative.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 negative iteration count；失败：退出码为 0 表示负迭代次数未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_rep_too_large
    GROUP "错误用例"
    PURPOSE "验证 %rep 迭代次数上限：%rep 0x7fffffffffffffff 超过默认 max-rep 上限 1000000，在展开前报 exceeds limit，避免失控展开"
    CONDITIONS "输入 <golden>/fail_cases/fail_rep_too_large.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 exceeds limit；失败：退出码为 0 表示超限迭代未被拒绝（回归），stderr 不匹配表示诊断文案、默认上限或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_recursive
    GROUP "错误用例"
    PURPOSE "验证普通 %macro 的直接递归保护：宏 r 在宏体内调用自身 r，报 recursive invocation 并提示改用 %rmacro"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_recursive.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 recursive invocation；失败：退出码为 0 表示普通宏递归未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_pop_empty
    GROUP "错误用例"
    PURPOSE "验证 %pop 必须与 %push 配对：上下文栈为空时执行 %pop 报 without matching %push"
    CONDITIONS "输入 <golden>/fail_cases/fail_pop_empty.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 without matching %push；失败：退出码为 0 表示空栈 %pop 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_repl_empty
    GROUP "错误用例"
    PURPOSE "验证 %repl 必须在 %push 建立的上下文内使用：空上下文栈上执行 %repl foo 报 without matching %push"
    CONDITIONS "输入 <golden>/fail_cases/fail_repl_empty.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 without matching %push；失败：退出码为 0 表示空栈 %repl 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_range
    GROUP "错误用例"
    PURPOSE "验证宏参数范围声明合法性：%macro bad 3-1 的最小值大于最大值，报 invalid parameter range 并拒绝定义"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_range.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 invalid parameter range；失败：退出码为 0 表示非法范围未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_defaults
    GROUP "错误用例"
    PURPOSE "验证宏默认值个数检查：%macro bad 1-2 只有 1 个可选参数，却给出 5,6 两个默认值，报 too many default values"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_defaults.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 too many default values；失败：退出码为 0 表示多余默认值未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_min_args
    GROUP "错误用例"
    PURPOSE "验证可变参数宏的实参数量下限：%macro m 2-3 声明至少 2 个参数，调用 m 1 只给 1 个实参时报 expects between 2 and 3 argument"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_min_args.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects between 2 and 3 argument；失败：退出码为 0 表示实参不足未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_defstr_name
    GROUP "错误用例"
    PURPOSE "验证 %defstr 的参数检查：指令后缺少宏名时报 requires a macro name，不得生成匿名宏"
    CONDITIONS "输入 <golden>/fail_cases/fail_defstr_name.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 requires a macro name；失败：退出码为 0 表示缺名 %defstr 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_str_argtype
    GROUP "错误用例"
    PURPOSE "验证 %strlen 的操作数类型检查：%strlen S 123 的第二个操作数 123 不是字符串常量，报 expects a string constant"
    CONDITIONS "输入 <golden>/fail_cases/fail_str_argtype.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects a string constant；失败：退出码为 0 表示非字符串操作数未被拒绝（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_strcat_type
    GROUP "错误用例"
    PURPOSE "验证 %strcat 的逐参数类型检查：%strcat S 后第 1 个实参为字符串 a、第 2 个实参为数字 1，后者不是字符串常量时报 is not a string constant"
    CONDITIONS "输入 <golden>/fail_cases/fail_strcat_type.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 is not a string constant；失败：退出码为 0 表示非字符串实参未被拒绝（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_paren_zero_args
    GROUP "错误用例"
    PURPOSE "验证零参数函数式单行宏的调用检查：%define f() 定义的 f 不允许实参，调用 f(2) 报 expects 0 argument，而不是忽略多余实参"
    CONDITIONS "输入 <golden>/fail_cases/fail_paren_zero_args.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects 0 argument；失败：退出码为 0 表示多余实参未被拒绝（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_rmacro_depth
    GROUP "错误用例"
    PURPOSE "验证 %rmacro 的递归深度上限：允许递归的宏 r 无限自调用，达到默认 max-depth 上限 256 时报 depth exceeds，防止无限递归耗尽资源"
    CONDITIONS "输入 <golden>/fail_cases/fail_rmacro_depth.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 depth exceeds；失败：退出码为 0 表示递归深度未受限（回归或挂起），stderr 不匹配表示诊断文案、默认上限或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_exitmacro
    GROUP "错误用例"
    PURPOSE "验证 %exitmacro 的上下文限制：在宏展开之外执行 %exitmacro 被拒绝，报 outside of a macro"
    CONDITIONS "输入 <golden>/fail_cases/fail_exitmacro.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 outside of a macro；失败：退出码为 0 表示宏外 %exitmacro 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_default_param_range
    GROUP "错误用例"
    PURPOSE "验证宏默认值中的参数引用检查：%macro m 0-1 的默认值 %5 引用了不存在的第 5 个参数，调用 m 补齐默认值时判参数越界"
    CONDITIONS "输入 <golden>/fail_cases/fail_default_param_range.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 out of range；失败：退出码为 0 表示默认值越界引用未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_define_dup_param
    GROUP "错误用例"
    PURPOSE "验证单行宏形参名唯一性：%define dup(a,a) 的参数列表重复声明 a，报 duplicate parameter name 并拒绝定义"
    CONDITIONS "输入 <golden>/fail_cases/fail_define_dup_param.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 duplicate parameter name；失败：退出码为 0 表示重复形参未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_pathsearch
    GROUP "错误用例"
    PURPOSE "验证 %pathsearch 的搜索失败诊断：在包含路径中找不到 no_such.inc 时报 pathsearch file not found，不得把未找到当作空结果"
    CONDITIONS "输入 <golden>/fail_cases/fail_pathsearch.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 not found；失败：退出码为 0 表示搜索失败被静默忽略（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_depend
    GROUP "错误用例"
    PURPOSE "验证 %depend 对依赖文件的检查：依赖文件 no_such_file_xyz.inc 不存在时报 depend file not found，避免产生缺失的依赖信息"
    CONDITIONS "输入 <golden>/fail_cases/fail_depend.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 depend file；失败：退出码为 0 表示缺失依赖未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_unmacro_args
    GROUP "错误用例"
    PURPOSE "验证 %unmacro 的参数检查：指令后缺少宏名时报 requires a macro name，不得删除未指定的宏"
    CONDITIONS "输入 <golden>/fail_cases/fail_unmacro_args.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 requires a macro name；失败：退出码为 0 表示缺名 %unmacro 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_ifmacro_args
    GROUP "错误用例"
    PURPOSE "验证 %ifmacro 的参数检查：指令后缺少宏名时报 expects exactly one macro name，而不是按宏不存在处理"
    CONDITIONS "输入 <golden>/fail_cases/fail_ifmacro_args.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 expects exactly one macro name；失败：退出码为 0 表示缺参 %ifmacro 未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_overload_overlap
    GROUP "错误用例"
    PURPOSE "验证多行宏重载的区间不得重叠：先定义 %macro dup 1 再定义 %macro dup 1-2，后者与 1-1 重叠时报 overlaps existing definition"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_overload_overlap.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 overlaps existing definition；失败：退出码为 0 表示重叠重载未被拒绝（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_overload_nomatch
    GROUP "错误用例"
    PURPOSE "验证多行宏重载匹配失败的诊断：pick 仅有 1 参数和 2 参数两个版本，以 3 个实参调用时报 no overload of macro，而不是静默选择其一"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_overload_nomatch.asm（调用 pick 1, 2, 3），默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 no overload of macro；失败：退出码为 0 表示无匹配重载未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)

tatum_case_descr(
    NAME golden_fail_macro_overload_case
    GROUP "错误用例"
    PURPOSE "验证同名多行宏重载的大小写敏感性必须一致：%macro mix 与 %imacro mix 混用时报 must agree on case sensitivity，并拒绝后一个定义"
    CONDITIONS "输入 <golden>/fail_cases/fail_macro_overload_case.asm，默认配置、无附加参数；由 run_fail.cmake 驱动，要求非零退出，stderr 按该用例登记的失败模式匹配"
    RESULTS "通过：非零退出且 stderr 匹配 must agree on case sensitivity；失败：退出码为 0 表示大小写敏感性冲突未被检测（回归），stderr 不匹配表示诊断文案或检测逻辑变化，若有意修改期望模式须同步更新 CMakeLists 与本说明"
)
# 错误用例说明（批次 C2，共 45 条）。
# 期望模式与 EXPECT_RC 取自 tests/golden/CMakeLists.txt 的对应注册块。

tatum_case_descr(
    NAME golden_cli_comment_invalid
    GROUP "错误用例"
    PURPOSE "验证 --comment 参数只接受单个合法标点：多字符值 ab 按用法错误拒绝（退出码 2），而不是被截取为合法注释符"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --comment=ab；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid comment character；失败：退出码为 0 或 1 表示用法校验未生效或走了别的错误路径，消息不匹配表示诊断文案或注释符校验规则变化"
)

tatum_case_descr(
    NAME golden_cli_comment_nesting_invalid
    GROUP "错误用例"
    PURPOSE "验证 --comment-nesting 只接受 on/off：取值 bogus 按用法错误拒绝（退出码 2），不会静默当作 off 继续处理"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --comment-nesting=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid comment nesting mode；失败：退出码为 0 或 1 表示取值校验未生效，消息不匹配表示诊断文案或模式取值集合变化"
)

tatum_case_descr(
    NAME golden_cli_comment_priority_invalid
    GROUP "错误用例"
    PURPOSE "验证 --comment-priority 只接受 keep/discard：取值 bogus 按用法错误拒绝（退出码 2），避免非法优先级进入注释处理"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --comment-priority=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid comment priority；失败：退出码为 0 或 1 表示取值校验未生效，消息不匹配表示诊断文案或模式取值集合变化"
)

tatum_case_descr(
    NAME golden_cli_depend_stdin
    GROUP "错误用例"
    PURPOSE "验证 -M 依赖模式与标准输入组合且未给 -o 时无法推导依赖目标，按用法错误拒绝（退出码 2），而不是输出空目标规则"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 -M；USE_STDIN=1 使 Tatum 以 - 读取标准输入且无 -o；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 dependency output requires an output file；失败：退出码为 0 或 1 表示该选项组合未被拒绝，消息不匹配表示诊断文案或 -M 前置校验变化"
)

tatum_case_descr(
    NAME golden_cli_duplicate_output
    GROUP "错误用例"
    PURPOSE "验证重复指定 -o 输出选项按用法错误拒绝（退出码 2），避免后一个输出路径静默覆盖前一个"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm，附加参数依次为 -o <build>/dup1.out 与第二个 -o <build>/dup2.out；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 duplicate output option；失败：退出码为 0 或 1 表示重复 -o 未被检测，消息不匹配表示选项解析诊断变化"
)

tatum_case_descr(
    NAME golden_cli_no_input_code
    GROUP "错误用例"
    PURPOSE "验证工具级诊断带稳定错误码与级别标记（ADR-0056 D1 D5）：没有输入文件时报 tatum: error[CL008]: no input file，断言的是完整前缀而不只是消息正文"
    CONDITIONS "不传任何输入文件（run_fail.cmake 的 NO_CASE），无附加参数；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 tatum: error[CL008]: no input file；失败：码或 error 级别标记缺失说明诊断渲染退回旧格式，码不等于 CL008 说明归类被改动"
)

tatum_case_descr(
    NAME golden_cli_config_error_code
    GROUP "错误用例"
    PURPOSE "验证配置文件错误按文件相关诊断渲染：带位置与码（configdir/bad.jsonc:2: error[CL013]: unknown key），且不再加 tatum 前缀前缀（ADR-0056 D5）"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --config=<golden>/configdir/bad.jsonc，该文件内容为未知键 bogus；由 run_fail.cmake 驱动，EXPECT_RC=2，并用 FAIL_REGULAR_EXPRESSION 守「不得出现 tatum 前缀」"
    RESULTS "通过：退出码 2、stderr 含 bad.jsonc:2: error[CL013]: unknown key 且不含 tatum 前缀；失败：前缀回来了说明有人退回手工拼接 fprintf，行号或码不符说明配置诊断的定位或归类漂移"
)

tatum_case_descr(
    NAME golden_cli_empty_output
    GROUP "错误用例"
    PURPOSE "验证 --output= 的空文件名为用法错误（退出码 2），在打开输出前拒绝，而不是落入运行时写文件错误"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm，附加参数 --output=；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 empty output file name；失败：退出码为 0 或 1 表示空输出名未被当作用法错误，消息不匹配表示诊断文案或校验位置变化"
)

tatum_case_descr(
    NAME golden_cli_empty_ws_invalid
    GROUP "错误用例"
    PURPOSE "验证 --empty-ws 只接受 keep/drop：取值 bogus 按用法错误拒绝（退出码 2），不会静默当作 keep 继续处理"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --empty-ws=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid empty whitespace mode；失败：退出码为 0 或 1 表示取值校验未生效，消息不匹配表示诊断文案或模式取值集合变化"
)

tatum_case_descr(
    NAME golden_cli_invalid_define
    GROUP "错误用例"
    PURPOSE "验证命令行 -D 定义的宏名必须以合法标识符起始：-D1FOO=1 以数字开头的名字被拒绝并报诊断，而不是被静默定义"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm，附加参数 -D1FOO=1；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 invalid macro name；失败：退出码为 0 表示非法宏名被接受（回归），退出码为 2 表示错误被误归为用法错误，消息不匹配表示诊断文案变化"
)

tatum_case_descr(
    NAME golden_cli_max_depth_invalid
    GROUP "错误用例"
    PURPOSE "验证 --max-depth 必须是合法正整数：abc 不是数字，按用法错误拒绝（退出码 2），避免非法深度上限进入预处理配置"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --max-depth=abc；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid max-depth；失败：退出码为 0 或 1 表示上限取值校验未生效，消息不匹配表示诊断文案或取值范围变化"
)

tatum_case_descr(
    NAME golden_cli_max_include_invalid
    GROUP "错误用例"
    PURPOSE "验证 --max-include 必须是合法正整数：-1 为负值，按用法错误拒绝（退出码 2），避免负上限破坏包含深度检查"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --max-include=-1；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid max-include；失败：退出码为 0 或 1 表示上限取值校验未生效，消息不匹配表示诊断文案或取值范围变化"
)

tatum_case_descr(
    NAME golden_cli_max_rep_invalid
    GROUP "错误用例"
    PURPOSE "验证 --max-rep 的下界为 1：取值 0 按用法错误拒绝（退出码 2），避免 0 次迭代上限造成异常语义"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --max-rep=0；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid max-rep；失败：退出码为 0 或 1 表示上限取值校验未生效，消息不匹配表示诊断文案或取值范围变化"
)

tatum_case_descr(
    NAME golden_cli_output_unwritable
    GROUP "错误用例"
    PURPOSE "验证输出目标不可替换（-o 指向已存在的构建目录）时报错并以退出码 1 失败，而不是把目录当成输出文件或残留临时文件"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 -o <build>，其中 <build> 为已存在的测试构建目录；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 cannot write output file；失败：退出码为 0 表示写输出错误未被检测，消息不匹配表示输出提交或诊断文案变化"
)

tatum_case_descr(
    NAME golden_cli_prefix_alnum
    GROUP "错误用例"
    PURPOSE "验证 -p 指令前缀不能是字母或数字：-p1 按用法错误拒绝（退出码 2），防止前缀与标识符或数字字面量混淆"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 -p1；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid prefix character；失败：退出码为 0 或 1 表示前缀字符校验未生效，消息不匹配表示合法字符集合或诊断文案变化"
)

tatum_case_descr(
    NAME golden_cli_prefix_multichar
    GROUP "错误用例"
    PURPOSE "验证 -p 指令前缀必须是单个字符：-pab 为多字符值，按用法错误拒绝（退出码 2）"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 -pab；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid prefix character；失败：退出码为 0 或 1 表示前缀长度校验未生效，消息不匹配表示诊断文案或校验逻辑变化"
)

tatum_case_descr(
    NAME golden_cli_same_file
    GROUP "错误用例"
    PURPOSE "验证输入文件与 -o 输出为同一文件时拒绝处理（退出码 1），避免成功路径覆盖源文件"
    CONDITIONS "先把 <golden>/cases/define_basic.asm 复制为 <build>/same_file_input.asm 作为输入（COPY_CASE），附加参数 -o <build>/same_file_input.asm；ORIGINAL=<golden>/cases/define_basic.asm 用于校验输入内容未被修改；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1、stderr 匹配 input and output are the same file，且输入文件内容保持不变；失败：退出码为 0 表示同文件保护未生效，消息不匹配表示检测逻辑或诊断文案变化，输入被改动时 run_fail.cmake 直接报错"
)

tatum_case_descr(
    NAME golden_cli_show_config_invalid
    GROUP "错误用例"
    PURPOSE "验证 --show-config 只接受 default/actual：取值 bogus 按用法错误拒绝（退出码 2），不会输出任何配置 JSON"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --show-config=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid show-config；失败：退出码为 0 或 1 表示取值校验未生效，消息不匹配表示诊断文案或模式取值集合变化"
)

tatum_case_descr(
    NAME golden_cli_unknown_option
    GROUP "错误用例"
    PURPOSE "验证未知长选项 --bogus 被识别为选项解析错误并给出诊断，而不是被当作输入文件或静默忽略"
    CONDITIONS "输入 <golden>/cases/cmdline_define.asm，附加参数 --bogus；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 unrecognized option；失败：退出码为 0 表示未知选项未被检测（回归），消息不匹配表示选项解析或诊断文案变化"
)

tatum_case_descr(
    NAME golden_cli_whitespace_invalid
    GROUP "错误用例"
    PURPOSE "验证 --whitespace 只接受 normalize/preserve：取值 bogus 按用法错误拒绝（退出码 2），不会静默当作 normalize 继续处理"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --whitespace=bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid whitespace mode；失败：退出码为 0 或 1 表示取值校验未生效，消息不匹配表示诊断文案或模式取值集合变化"
)

tatum_case_descr(
    NAME golden_config_bad
    GROUP "错误用例"
    PURPOSE "验证 --config 指定的 JSONC 内容非法（含未知键 bogus）时报错，并给出配置文件行号与原因，退出码 2"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --config=<golden>/configdir/bad.jsonc，该文件内容为未知键 bogus；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 unknown key；失败：退出码为 0 表示非法配置被接受（回归），消息不匹配表示配置解析诊断或键名校验变化"
)

tatum_case_descr(
    NAME golden_config_bad_default
    GROUP "错误用例"
    PURPOSE "验证工作目录中的默认配置文件 tatum.jsonc 存在但内容非法（directive-prefix 设为 #）时报错退出，而不是静默退回内置默认配置"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，WORKING_DIR=<golden>/configdir_bad，其中 tatum.jsonc 将 directive-prefix 设为 #；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 invalid directive prefix character；失败：退出码为 0 表示默认配置错误被静默忽略（回归），消息不匹配表示前缀字符校验或诊断文案变化"
)

tatum_case_descr(
    NAME golden_config_conflict
    GROUP "错误用例"
    PURPOSE "验证 --config 与 --no-config 互斥：同时给出时按用法错误拒绝（退出码 2），不会暗中选择其中一种配置来源"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --config=<golden>/configdir/tatum.jsonc 与 --no-config；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 mutually exclusive；失败：退出码为 0 或 1 表示互斥校验未生效，消息不匹配表示诊断文案或选项组合规则变化"
)

tatum_case_descr(
    NAME golden_config_missing
    GROUP "错误用例"
    PURPOSE "验证 --config 指定的文件不存在时报错（退出码 2），而不是静默忽略显式配置并继续使用内置默认值"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --config=no_such_config.jsonc；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 cannot open configuration file；失败：退出码为 0 或 1 表示缺失的显式配置未被当作错误，消息不匹配表示诊断文案或配置加载流程变化"
)

tatum_case_descr(
    NAME golden_config_same_char
    GROUP "错误用例"
    PURPOSE "验证合并配置文件与命令行后的最终注释符不得与指令前缀相同：配置把注释符设为 #、指令前缀设为 !，命令行 --comment=! 使两者冲突，应按用法错误拒绝（退出码 2）"
    CONDITIONS "输入 <golden>/cases/define_basic.asm，附加参数 --config=<golden>/configdir/tatum.jsonc 与 --comment=!；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 must differ；失败：退出码为 0 或 1 表示合并后的字符冲突未被检测，消息不匹配表示最终配置校验逻辑或诊断文案变化"
)

tatum_case_descr(
    NAME golden_depend_error
    GROUP "错误用例"
    PURPOSE "验证 -M 依赖模式下源文件出错（%include 目标不存在）时只报错误、不输出依赖规则，并以退出码 1 失败"
    CONDITIONS "输入 <golden>/fail_cases/fail_include.asm（%include 引用不存在的 no_such_file_xyz.inc），附加参数 -M，EXPECT_EMPTY_STDOUT=1 要求标准输出为空；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1、stderr 匹配 not found 且 stdout 为空；失败：退出码为 0 表示源文件错误未被检测，stdout 非空表示出错后仍输出了依赖规则，消息不匹配表示诊断文案变化"
)

tatum_case_descr(
    NAME golden_fail_fatal
    GROUP "错误用例"
    PURPOSE "验证 %fatal 立即终止处理：后续 db 2 不输出，且错误发生在未闭合的 %if 1 内也不会级联报告 unterminated conditional block"
    CONDITIONS "输入 <golden>/fail_cases/fail_fatal.asm（db 1 后在 %if 1 中执行 %fatal stop here），EXPECT_STDOUT=<golden>/fail_cases/fail_fatal.stdout（仅含 db 1）；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1、stdout 与期望文件一致、stderr 匹配 stop here 且不匹配 unterminated conditional block；失败：退出码为 0 表示 %fatal 未生效，stdout 不符表示终止后仍继续输出，出现 unterminated conditional block 表示级联诊断回归"
)

tatum_case_descr(
    NAME golden_fail_ifdef_badarg
    GROUP "错误用例"
    PURPOSE "验证 %ifdef 参数个数非法（FOO BAR，两个名字）时只报告参数错误，不在文件尾级联报告未闭合条件块"
    CONDITIONS "输入 <golden>/fail_cases/fail_ifdef_badarg.asm（内容为 %ifdef FOO BAR，且没有 %endif）；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零、stderr 匹配 expects exactly one macro name 且不匹配 unterminated conditional block；失败：退出码为 0 表示参数错误未被检测，出现 unterminated conditional block 表示级联诊断回归，消息不匹配表示诊断文案变化"
)

tatum_case_descr(
    NAME golden_fail_location
    GROUP "错误用例"
    PURPOSE "验证诊断位置格式为 文件:行:列: error: 消息：位于第 1 行第 1 列的未知指令 %bogus 报告为 unknown directive"
    CONDITIONS "输入 <golden>/fail_cases/fail_unknown_directive.asm（第 1 行为 %bogus stuff here）；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 fail_unknown_directive.asm:1:1: error: unknown directive；失败：退出码为 0 表示未知指令未被检测，消息不匹配表示诊断位置、格式或指令名发生变化"
)

tatum_case_descr(
    NAME golden_fail_prefix_unknown
    GROUP "错误用例"
    PURPOSE "验证自定义指令前缀 -p! 下未知指令诊断使用实际前缀字符，报告 unknown directive '!bogus'，而不是内置的 % 前缀"
    CONDITIONS "输入 <golden>/fail_cases/fail_prefix_unknown.asm（内容为 !bogus），附加参数 -p!；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 unknown directive '!bogus'；失败：退出码为 0 表示未知指令未被检测，消息不匹配表示前缀分发或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_align_invalid
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言下 align 参数必须是 2 的幂：align 3 在汇编期报错并失败，而不是按 3 字节对齐"
    CONDITIONS "输入 <golden>/fail_cases/lang_align_invalid.asm（第 2 行为 align 3），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 align argument must be a positive power of two；失败：退出码为 0 表示非法对齐未被检测，消息不匹配表示对齐校验或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_asm_duplicate
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言汇编期对重复标签定义的检测：同一文件两次定义 x 时报 duplicate symbol 'x' 并失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_asm_duplicate.asm（两行分别为 x: db 1 与 x: db 2），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 duplicate symbol 'x'；失败：退出码为 0 表示重复定义未被检测，消息不匹配表示符号表诊断或重复定义规则变化"
)

tatum_case_descr(
    NAME golden_lang_asm_insn
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言汇编期遇到不支持的指令助记符 xtest 时报告 unsupported instruction 'xtest' 并失败，而不是编码为无效机器码"
    CONDITIONS "输入 <golden>/fail_cases/lang_asm_insn.asm（xtest），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 unsupported instruction 'xtest'；失败：退出码为 0 表示未知助记符未被拒绝，消息不匹配表示指令表覆盖或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_asm_range
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言汇编期对数据伪指令做取值检查：db 300 超出 8 位可表示范围并报错失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_asm_range.asm（db 300），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 out of range for db；失败：退出码为 0 表示越界值未被检测，消息不匹配表示值域检查或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_asm_undefined
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言汇编期对未定义符号的检测：数据表达式 db nowhere 中 nowhere 未定义，报 undefined symbol 'nowhere' 并失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_asm_undefined.asm（db nowhere），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 undefined symbol 'nowhere'；失败：退出码为 0 表示未定义符号未被检测，消息不匹配表示符号解析或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_break_outside
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言执行期检查：#break 不在任何循环内时报告 #break outside loop 并失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_break_outside.ttm（首行为 #break），附加参数 --syntax=tatum 与 --emit-asm；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 #break outside loop；失败：退出码为 0 表示循环上下文检查未生效，消息不匹配表示执行期诊断或循环深度维护变化"
)

tatum_case_descr(
    NAME golden_lang_cli_dependencies
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言下 -M 与 --emit-asm 互斥（ADR-0241 D2）：同时给出时按用法错误拒绝（退出码 2）"
    CONDITIONS "输入 <golden>/cases/lang_basic.ttm，附加参数 --syntax=tatum、--emit-asm 与 -M；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 --dependencies and --emit-asm are mutually exclusive；失败：退出码为 0 或 1 表示互斥未被拒绝，消息不匹配表示选项组合校验或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_cli_emit_without_lang
    GROUP "错误用例"
    PURPOSE "验证 --emit-asm 与 -E（停在宏/展开阶段）互斥（CL006，退出码 2）"
    CONDITIONS "输入 <golden>/cases/lang_basic.ttm，附加参数 --syntax=nasm -E 与 --emit-asm（-E 停在展开、--emit-asm 是汇编期输出）；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 --preprocess (-E) and --emit-asm are mutually exclusive；失败：退出码为 0 或 1 表示选项校验未生效，消息不匹配表示诊断文案或选项依赖规则变化"
)

tatum_case_descr(
    NAME golden_lang_cli_invalid_frontend
    GROUP "错误用例"
    PURPOSE "验证 --frontend 已移除（ADR-0260 D1）：--frontend=lang 按未知选项拒绝（CL011，退出码 2）"
    CONDITIONS "输入 <golden>/cases/lang_basic.ttm，附加参数 --frontend=lang；由 run_fail.cmake 驱动，EXPECT_RC=2"
    RESULTS "通过：退出码 2 且 stderr 匹配 unrecognized option；失败：退出码为 0 或 1 表示已移除的选项仍被接受，消息不匹配表示诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_elf64_cross_diff
    GROUP "错误用例"
    PURPOSE "验证 ELF64 输出下跨节符号差无法表示为单一重定位：a 定义在 .text、here 定义在 .data 时 a - here 报错失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_elf64_cross_diff.asm（.text 中定义 a，.data 中 dq a - here），附加参数 --syntax=tatum 与 --format=elf64；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 symbol difference requires both symbols to be defined in the same section；失败：退出码为 0 表示跨节差值未被拒绝，消息不匹配表示重定位校验或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_elf64_imm_sym
    GROUP "错误用例"
    PURPOSE "验证 ELF64 输出下外部符号不能作为普通指令的立即数操作数：extern ext 后 add rax, ext 被拒绝并失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_elf64_imm_sym.asm（extern ext 后 add rax, ext），附加参数 --syntax=tatum 与 --format=elf64；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 symbol reference is not allowed in the immediate operand；失败：退出码为 0 表示非法符号立即数未被拒绝，消息不匹配表示立即数重定位规则或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_elf64_org
    GROUP "错误用例"
    PURPOSE "验证 org 仅适用于 flat binary：ELF64 输出下执行 org 0x100 被拒绝并失败，而不是静默忽略加载地址"
    CONDITIONS "输入 <golden>/fail_cases/lang_elf64_org.asm（org 0x100 后 nop），附加参数 --syntax=tatum 与 --format=elf64；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 org requires flat binary output；失败：退出码为 0 表示 ELF64 下的 org 未被拒绝，消息不匹配表示输出格式校验或诊断文案变化"
)

tatum_case_descr(
    NAME golden_lang_redefinition
    GROUP "错误用例"
    PURPOSE "验证原生 tatum 方言执行期对同一作用域重复定义的检测：两次 #const a 在定义第二个同名常量时报 redefinition of 'a' 并失败"
    CONDITIONS "输入 <golden>/fail_cases/lang_redefinition.ttm（两行 #const a，值分别为 1 与 2），附加参数 --syntax=tatum 与 --emit-asm；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 redefinition of 'a'；失败：退出码为 0 表示重复定义未被检测，消息不匹配表示作用域规则或执行期诊断变化"
)

tatum_case_descr(
    NAME golden_lang_trace
    GROUP "错误用例"
    PURPOSE "验证宏展开链回溯：inner 宏内引用未定义符号时，错误的附注信息包含正在展开的 #macro 'inner'，便于定位展开来源"
    CONDITIONS "输入 <golden>/fail_cases/lang_trace.ttm（outer 宏调用 inner，inner 中执行 #const x = missing + 1，随后调用 outer），附加参数 --syntax=tatum 与 --emit-asm；由 run_fail.cmake 驱动，EXPECT_RC=1"
    RESULTS "通过：退出码 1 且 stderr 匹配 in expansion of #macro 'inner'；失败：退出码为 0 表示错误未被检测，消息不匹配表示宏展开回溯栈或附注文案变化"
)

tatum_case_descr(
    NAME golden_max_depth_cli
    GROUP "错误用例"
    PURPOSE "验证 --max-depth 调低后递归宏触发深度上限错误：自调用的 %rmacro r 在 --max-depth=1 下报 depth exceeds，而不是无限展开"
    CONDITIONS "输入 <golden>/fail_cases/fail_rmacro_depth.asm（%rmacro r 0 的宏体再次调用 r，并在文件末调用 r），附加参数 --max-depth=1；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 depth exceeds；失败：退出码为 0 表示深度上限未生效（可能递归失控），消息不匹配表示限额检查或诊断文案变化"
)

tatum_case_descr(
    NAME golden_max_include_cli
    GROUP "错误用例"
    PURPOSE "验证 --max-include 调低后自包含文件触发嵌套上限错误：fail_include_depth.asm 包含 selfinc.inc，后者又包含自身，在 --max-include=1 下报 nesting exceeds"
    CONDITIONS "输入 <golden>/fail_cases/fail_include_depth.asm（%include selfinc.inc，而 selfinc.inc 又包含自身），附加参数 --max-include=1；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 nesting exceeds；失败：退出码为 0 表示包含深度上限未生效（可能无限包含），消息不匹配表示限额检查或诊断文案变化"
)

tatum_case_descr(
    NAME golden_max_rep_exceeded
    GROUP "错误用例"
    PURPOSE "验证 --max-rep 调低后超过上限的 %rep 迭代次数被拒绝：%rep 0x7fffffffffffffff 在 --max-rep=10 下报超出限制并失败"
    CONDITIONS "输入 <golden>/fail_cases/fail_rep_too_large.asm（%rep 0x7fffffffffffffff 内含 nop），附加参数 --max-rep=10；由 run_fail.cmake 驱动，未设置 EXPECT_RC，仅要求退出码非零"
    RESULTS "通过：退出码非零且 stderr 匹配 exceeds limit；失败：退出码为 0 表示迭代上限未生效，消息不匹配表示限额检查或诊断文案变化"
)
# 批次 D：单元测试可执行文件与检查脚本

tatum_case_descr(
    NAME test_strutil
    GROUP "单元测试"
    PURPOSE "验证 SBuf 动态缓冲（追加/扩容/steal）与字符串辅助函数 str_dup、str_dup_n、str_trim_dup、str_lower_dup 的基本行为与边界"
    CONDITIONS "tests/unit/test_strutil.c 编译为独立可执行文件，链接 tatum_util，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，stdout 报告 N checks passed；失败：退出码 1，stderr 打印 FAIL 文件:行号: 条件，表示缓冲或字符串工具回归")

tatum_case_descr(
    NAME test_lexer
    GROUP "单元测试"
    PURPOSE "验证预处理器词法：记号种类、空白与列号、单/双/反引号字符串、行/块注释规则（四种默认表示、保留性优先级冲突、跨行、嵌套开关、起始符最长匹配）、注释剥离辅助函数、两字符运算符与前缀记号"
    CONDITIONS "tests/unit/test_lexer.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示词法规则回归")

tatum_case_descr(
    NAME test_lang_lexer
    GROUP "单元测试"
    PURPOSE "验证原生 tatum 方言词法：标识符与数字字面量规则、字符串反斜杠转义、// 与 /* */ 注释、换行与分号语句边界、圆括号/方括号内换行抑制、花括号内不抑制、元语句前缀（默认与自定义）、CRLF、BOM、源位置、多字符运算符与变参后缀、词法错误"
    CONDITIONS "tests/unit/test_lang_lexer.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示新语言词法规则回归")

tatum_case_descr(
    NAME test_lang_parser
    GROUP "单元测试"
    PURPOSE "验证原生 tatum 方言语法：普通语句边界与右花括号规则、#const/#var/赋值、#local、#expr/#macro 形参类别/默认值/变参、#if/#elseif/#else 嵌套、#while/#repeat/#for（列表/范围/step/表达式序列）、#break/#continue/#return、表达式优先级与结合性、调用与零参调用、语法错误诊断与源位置"
    CONDITIONS "tests/unit/test_lang_parser.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示语法解析或诊断位置回归")

tatum_case_descr(
    NAME test_lang_exec
    GROUP "单元测试"
    PURPOSE "验证新语言执行器（lex→parse→exec→IR 渲染全路径）：作用域链与块内遮蔽、同作用域重定义报错、int64 运算/回绕/短路/除零/移位/字面量溢出、#var 与赋值、#repeat/#while/#for、#break/#continue/#return 跳出嵌套循环、#expr 默认参数与重定义、defined/is_macro、#macro 四类形参/默认值/变参/stmt 吞剩余记号、宏卫生与形参遮蔽、#local 新鲜名与位置校验、嵌套宏禁止、未定义函数/宏实参错误、max-rep/max-depth 上限"
    CONDITIONS "tests/unit/test_lang_exec.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示执行语义或错误检测回归")

tatum_case_descr(
    NAME test_lang_symbol
    GROUP "单元测试"
    PURPOSE "验证汇编符号表：定义/查找、完整名（含点号与双点局部拼写）、大小写敏感、重复定义诊断（错误计数、保留原值）、批量定义的哈希散布"
    CONDITIONS "tests/unit/test_lang_symbol.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示符号管理回归")

tatum_case_descr(
    NAME test_lang_asm_data
    GROUP "单元测试"
    PURPOSE "验证汇编器数据定义与布局：db/dw/dd/dq 宽度与小端、float/double IEEE-754 位模式、引号与转义语义、收窄点、org、section、cpu 型号与 128 位指令集能力掩码、浮点数据伪指令、incbin，以及汇编期设施（times/equ/align/resb/resw/resd/resq）与数据表达力"
    CONDITIONS "tests/unit/test_lang_asm_data.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示数据定义或布局行为回归")

tatum_case_descr(
    NAME test_lang_asm_expr
    GROUP "单元测试"
    PURPOSE "验证汇编器表达式求值：远指针（段:偏移）符号求值、操作数宽度默认、FIXED n64 模式限定、#assert 的 Tier B/C 断言，以及 format/org/section-size/symbol 等内省内建函数"
    CONDITIONS "tests/unit/test_lang_asm_expr.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示表达式求值行为回归")

tatum_case_descr(
    NAME test_lang_asm_symbol
    GROUP "单元测试"
    PURPOSE "验证汇编器符号与清单：标签/局部标签/标签链/前向引用、标签名保留字规则、清单输出与符号表、交叉引用（xref）访问分类与规模化、源位置标记、展开链与 %rep 迭代序号、寄存器名解析（寄存器表索引与 16/32 位可用性）、逐语句地址与字节收集、-f bin 的无类型 global，以及 reflect 元数据"
    CONDITIONS "tests/unit/test_lang_asm_symbol.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示符号表、清单或交叉引用行为回归")

tatum_case_descr(
    NAME test_lang_asm_cfi
    GROUP "单元测试"
    PURPOSE "验证 .cfi_* 调用帧信息指令族（ADR-0282 D2/D3）：x86-64 与 i386 两套 ABI 的 CIE 逐字节布局（version 1、增广 zR、代码对齐 1、数据对齐 -8/-4、返回地址寄存器 16/8）、FDE 的 CIE 指针与 initial_location 重定位、多帧共用同一 CIE、remember/restore_state 与 register/restore/def_cfa 指令字节，以及全部 AS301 错误路径（非 ELF 输出、帧外指令、未闭合帧、重复 startproc、非法偏移与操作数、族外 .cfi_lsda）；非 NASM 方言保持 AS165"
    CONDITIONS "tests/unit/test_lang_asm_cfi.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：字节布局、重定位或诊断码/位置与期望不符"
)

tatum_case_descr(
    NAME eh_frame_e2e
    GROUP "检查脚本"
    PURPOSE "ELF .eh_frame 端到端（TC-465 / ADR-0282 Slice A）：tatum -f elf64/elf32 汇编两个带 .cfi_* 的对象，tatum-link 静态链接后解析产物，核对 .eh_frame 为 SHF_ALLOC 且落在 RX PT_LOAD 内、多个输入的重复 CIE 合并为一条、每条 FDE 的 CIE 指针解析回该 CIE、initial_location（pcrel 回填）与 address_range 等于 .text 中各函数的真实地址与长度、重复链接逐字节一致，以及畸形 .eh_frame（CIE 指针越界）原样保留且链接不崩溃"
    CONDITIONS "tests/link/eh_frame_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构断言，不依赖宿主可执行"
    RESULTS "通过：退出码 0，CIE/FDE 结构与地址/长度断言全部成立；失败：CIE 数量、FDE 指针、地址或长度不符、重复链接不一致，或链接器崩溃"
)

tatum_case_descr(
    NAME debug_passthrough_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link -g 调试透传端到端（TC-465 / ADR-0282 Slice B，TC-538 / ADR-0315）：静态 ELF32 的 .symtab/.strtab（16 字节 Elf32_Sym、入口 VMA 与节号）与 .debug_* 节（非可分配、携带入口 VMA），PE32+/PE32 的 .debug$S/.debug$T（特征码 0x40000240、CodeView 子节与类型记录合法、S_LABEL32 的 SECREL/SECTION 已按最终节地址回填），PE32+ -g 搭配 -l kernel32 保留 .idata 与 .debug$S/.debug$T（Windows 追加运行退出码 42），多对象 -g（TC-525 / BUG-091）合并为单一特征码、每类子节各一、标签齐全的符合规范 CodeView 流，重复链接逐字节一致，无 -g 时不出现调试节，以及 -g 对 OMF/二进制/动态 ELF -l/--target=kex 仍报 LK009，格式门控消息为「only valid for ELF, PE or Mach-O output」、动态 ELF -l 消息为「only valid for static ELF output」"
    CONDITIONS "tests/link/debug_passthrough_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构断言，Windows 追加运行 PE -g -l kernel32"
    RESULTS "通过：退出码 0，ELF32 与 PE（含 -l kernel32）调试节结构、符号编码、重定位回填（含多对象 -g 的 CodeView 合并，TC-525 / BUG-091）与负例诊断全部成立；失败：任一断言不成立或链接失败"
)

tatum_case_descr(
    NAME test_lang_asm_reloc
    GROUP "单元测试"
    PURPOSE "验证汇编器指令编码与重定位：mov/ALU/移位/jmp/jcc/SSE/SSE2/SSE3/SSSE3/SSE4/AVX/AVX2/AVX-512/FMA3/x87/字符串/原子/系统/80286/8086/APX/XOP/AMX/Key Locker/AES/MMX/F16C 等指令的编码（ModRM/SIB/disp/RIP 相对/REX/REX2/EGPR/立即数宽度选择/自动放松/短形式择优）、混合 VEX/EVEX 助记符的逐形式扩展门控，以及 NASM/MASM/asm86 方言差异与错误路径"
    CONDITIONS "tests/unit/test_lang_asm_reloc.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示指令编码或重定位行为回归")

tatum_case_descr(
    NAME test_lang_pool
    GROUP "单元测试"
    PURPOSE "验证前端文本驻留池（ADR-0037）：相同内容返回同一指针的内容去重、长度口径（空串、切片语义、内嵌 NUL 与同前缀串的区分）、8 KiB 分块 arena 的跨块与超块长串、3000 项跨哈希表扩容后早先条目仍可命中、统计接口对 NULL 安全"
    CONDITIONS "tests/unit/test_lang_pool.c 编译为独立可执行文件，链接 tatum_util，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示驻留去重或 arena 分配回归（会连带影响前端所有文本所有权）")

tatum_case_descr(
    NAME test_lang_obj
    GROUP "单元测试"
    PURPOSE "验证目标对象中间表示与 elf64 writer：bin writer 节拼接与空输出、global/extern 流程与错误、节属性默认表/显式覆盖/align 合并/属性错误、nobits 不写字节、elf64 最小输出与字节级 golden（header/节表/.rela.*/符号表/字符串表）、数据重定位（db/dw/dd/dq 类型与加数、$ 对节符号、同节差消解）、内存操作数 RIP 相对与 [rel]/[abs] 覆盖、mov r64/r32 立即数重定位、分支 PLT32 与本地短分支松弛、imm8 含符号引用报错"
    CONDITIONS "tests/unit/test_lang_obj.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示对象文件布局或重定位计算回归")

tatum_case_descr(
    NAME test_lang_omf
    GROUP "单元测试"
    PURPOSE "验证 tatum -f omf 的 16 位 DOS OMF 写出（TC-312 / TC-317 / ADR-0223）：记录序列 THEADR→LNAMES→SEGDEF→PUBDEF→EXTDEF→LEDATA→FIXUPP→MODEND、整条记录校验和为零、变长索引、段落对齐 ACBP=0x68、FIXUPP 的 16 位偏移/PC 相对字节、EXTDEF 索引、LEDATA 1 KiB 分块与 LIDATA 重复串（单/双字节周期、重定位字段旁路，D13）"
    CONDITIONS "tests/unit/test_lang_omf.c 直接构造 LangObj 并调用 lang_obj_write_omf，再逐记录解析校验；不依赖外部工具"
    RESULTS "通过：105 项检查全部通过；失败：记录类型/顺序、校验和、LNAMES/SEGDEF/PUBDEF/EXTDEF 字节、FIXUPP 位域、分块偏移或 LIDATA 记录体不符，多为 OMF writer 回归"
)

tatum_case_descr(
    NAME test_theme
    GROUP "单元测试"
    PURPOSE "验证终端配色模块（ADR-0103）：17 个角色默认值完整且精确、角色名与枚举双向映射、扁平 JSONC 主题的接受路径（注释、尾逗号、BOM、空字符串、256 色与 38;2 真彩色）与拒绝路径（未知键、重复键、非法 color、SGR 含字母/反斜杠/首尾或双分号/超长且报出正确行号）、数值键 tab 的接受范围（1..16）与拒绝路径（0、17、写成字符串、重复、半截数字）、theme_print 输出可被自身重新解析且带上 tab，以及显示级分类器对反汇编行与源码行（标签定义、段寄存器后随冒号、数据伪指令、字符串、行注释、语句分隔符、rep 前缀、元前缀、局部标签）的分段角色"
    CONDITIONS "tests/unit/test_theme.c 编译为独立可执行文件，链接 tatum_util，无输入文件与命令行参数，由 CTest 直接执行；渲染结果经 tmpfile 读回比对"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印 got/want 与失败行号，表示角色表、解析器或分类器回归")

tatum_case_descr(
    NAME test_lineedit
    GROUP "单元测试"
    PURPOSE "验证 raw-mode 行编辑器（ADR-0104）：历史的环形缓冲/连续去重/空行不入史、东亚宽度表（CJK 与假名记 2 列、组合字符与控制符记 0 列）与非法 UTF-8 的按字节前进、码点边界上的插入/退格/删除/左右移/Home/End、Ctrl-K/U/W 的删到行尾/行首/前一个词、空行 Ctrl-D 报 EOF 而非空行 Ctrl-D 删字、Ctrl-C 报取消、撞缓冲上限置 truncated、粘贴进来的控制符按空格插入、Tab 按显示列推进到下一个制表位（行首落满、行中补齐、宽字符后按列算、le_set_tab_width 的钳位与截断），以及 le_render 的重绘协议（单行「回车 + 提示符 + 文本 + 擦除 + 光标回位」、满行补真换行、宽字符整字折行、多行时按上次行数上移、Ctrl-L 清屏重绘、行首命令字用 command 角色）"
    CONDITIONS "tests/unit/test_lineedit.c 编译为独立可执行文件，链接 tatum_util，无输入文件与命令行参数，由 CTest 直接执行；平台层（le_term_init/le_read_key）不覆盖，重绘字节流经 tmpfile 读回比对"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印 got/want 与失败行号，表示编辑语义或重绘协议回归（重绘协议是本实现的确定契约，改实现须同步改期望值）")

tatum_case_descr(
    NAME test_exec
    GROUP "单元测试"
    PURPOSE "验证 16 位离线执行引擎（ADR-0112 / TC-159）：白名单逐类指令的寄存器、内存与标志语义按 SDM Vol.2 指令页推导，ModRM 的 16 位寻址与 disp8/disp16，CALL/RET 栈行为，HLT 停机；未支持操作码、截断、非 16 位与停机后再单步都必须拒绝且 CPU 快照逐字段不变；寄存器名访问含 AH/SP/FLAGS；TC-477/ADR-0284 增加 CPU 配置门控与 EXEC_ERR_UD 回滚、CPUID 各叶、16 位段式实模式默认段/超越/A20 与失败回滚；TC-478/ADR-0285 增加端口 I/O 钩子（E4–E7/EC–EF 宽度与拒绝）、陷阱覆盖与实模式 IVT 帧/IRET/STI/CLI/SYSCALL、inject_irq 掩码/唤醒/回滚、全模式 halted 强制、确定性指令/周期计数与失败回滚；TC-479/ADR-0286 增加整数 ALU 补全（AND/OR/XOR/TEST/NOT/NEG、移位、LEA、group-1）、PUSHF/POPF、INTO、段寄存器 MOV/PUSH/POP 与实模式 #UD 投递（EXEC_ERR_FAULT）；TC-480/ADR-0287 增加 ADC/SBB/XCHG、MUL/IMUL/DIV/IDIV（可移植 128 位乘除辅助函数）与 #DE（平坦 EXEC_ERR_DIVIDE 与段式向量 0 投递）、98/99 转换、CLC/STC/CMC、循环移位（ROL/ROR/RCL/RCR）、带 F2/F3 前缀的字符串指令与 CLD/STD、4096 字节写日志容量（含 4000 字节 rep stosw 与 4097 字节回滚）、LOOP/LOOPE/LOOPNE/JCXZ/JECXZ/JRCXZ 与 RET imm16；TC-481/ADR-0288 增加 LAHF/SAHF/XLAT、PUSHA/POPA（64 位拒收）、PUSH imm、ENTER（嵌套层级 0/1/2 与分配）、LEAVE、二/三操作数 IMUL 与 MOVZX/MOVSX 语义，以及按指令 CPU 配置门控（i80186/i386 键、截断优先级、段式 #UD 向量 6 投递）；TC-482/ADR-0289 增加 Phase 7 条件与位操作/交换整数族：SETcc、CMOVcc（全部 16 个条件码、字节寄存器组、内存目标与源、假条件仍读源）、BT/BTS/BTR/BTC（寄存器/立即数/内存位串位移含负偏移）、BSF/BSR、SHLD/SHRD（计数 0/1/掩码/超宽度与 OF 规则）、XADD、CMPXCHG、BSWAP（16 位操作数尺寸拒收），以及 i386/i486/i686 逐指令 CPU 配置门控、截断优先级与段式 #UD 向量 6 投递；TC-483/ADR-0290 增加 Phase 8：F0 LOCK 前缀在可锁定内存形式上的接受与无锁结果一致性、非可锁定操作码/寄存器目的/重复前缀/截断拒绝、CMPXCHG8B/CMPXCHG16B（相等/不等、32/16/64 位与 66 前缀、REX.B 基址、锁形、越界回滚）、RDRAND/RDSEED（确定性数值、标志、66 前缀、REX.B、计数器/IP 依赖、重放确定性、内存形式与 REX.R 拒绝），以及 cx8/cx16/rdrand/rdseed 逐指令 CPU 配置门控、ModRM 优先 0F C7 分派、截断优先级与段式 #UD 向量 6 投递；TC-484/ADR-0291 增加 Phase 9：确定性计时计数器（RDTSC/RDTSCP/RDPMC）、PAUSE（F3 90）与 UD2（0F 0B）、XGETBV/XSETBV、SYSENTER/SYSEXIT（全模式 EXEC_TRAP_SYSCALL 宿主陷阱）、规范 512 字节 FXSAVE/FXRSTOR 及其越界回滚与段式回绕，以及 i586/rdtscp/i686/sse2/i386/xsave/fxsr 逐指令 CPU 配置门控与 ModRM 优先 0F 01/0F AE 分派；TC-488/ADR-0292 增加 Phase 10：0F AE 组 LFENCE/MFENCE/SFENCE/CLFLUSH/LDMXCSR/STMXCSR、F3 0F 位操作 POPCNT/TZCNT/LZCNT、0F 38 字节序交换 MOVBE 及逐指令 CPU 配置门控（sse/sse2/popcnt/bmi1/abm/movbe）；TC-489/ADR-0293 增加 Phase 11：CLFLUSHOPT/CLWB（66 0F AE /7,/6）、CRC32（F2 0F 38 F0/F1，Castagnoli 0x82F63B78）、ADCX/ADOX（66/F3 0F 38 F6，仅更新 CF/OF）及逐指令 CPU 配置门控（sse2/sse42/adx）；TC-490/ADR-0294 增加 Phase 12：ENDBR64/ENDBR32（F3 0F 1E FA/FB）、SERIALIZE（0F 01 E8）、RDPID（F3 0F C7 /7）、PREFETCHNTA/T0/T1/T2（0F 18 /0..3）、PREFETCHW/PREFETCHWT1（0F 0D /1,/2）及逐指令 CPU 配置门控（cet/serialize/rdpid/sse/prefetchw/prefetchwt1）；TC-492/ADR-0295 增加 Phase 13：多字节 NOP（0F 1F /0，仅解码跳过不访存）、CLDEMOTE（0F 1C /0）、3DNow! PREFETCH（0F 0D /0）、基线 WAIT/FWAIT（9B）及逐指令 CPU 配置门控（i686/cldemote/amd3dnow）；TC-493/ADR-0296 增加 Phase 14：VEX 3 字节 GPR 前缀解码器（C4，map 0F38，L0，NP）与 BMI1（ANDN/BEXTR/BLSR/BLSMSK/BLSI，逐指令 CPU 配置门控 bmi1）；TC-494/ADR-0297 增加 Phase 15：VEX3 map 0F3A/pp 扩展与 BMI2（BZHI/PEXT/PDEP/MULX/SHLX/SARX/SHRX/RORX，逐指令 CPU 配置门控 bmi2）"
    CONDITIONS "tests/unit/test_exec.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数；默认 64 KiB 或经 exec_init_mem 配置更大内存，镜像经 exec_load_image 装载"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：打印断言行号，表示语义、标志或失败路径回滚回归")

tatum_case_descr(
    NAME test_tatum_embed
    GROUP "单元测试"
    PURPOSE "验证无头 C11 嵌入 API Phase 1（ADR-0281 / TC-475）：四种方言内存汇编的 flat binary、源行与 byte_offset 映射、cpu_profile 防注入校验、结构化诊断数组与上限、诊断上下文隔离、单条反汇编包装、可配置平坦内存执行（含 VGA 0xB8000 与越界 EXEC_ERR_MEM_RANGE）、失败步 CPU/内存不变、提交时合并内存写回调与重入保护；TC-477/ADR-0284 增加反汇编解剖字节段、CPU 配置字段校验与 CPUID、A20 访问器、16 位段式实模式翻译与 reset 保留配置；TC-478/ADR-0285 增加公开端口/陷阱回调、inject_irq 与计数访问器、TatumEmbedCpuState 状态快照（struct_size 前缀、校验、in_step 拒绝与宿主属性保留）；TC-479/ADR-0286 增加 TATUM_EMBED_EXEC_FAULT 结果码与文案、实模式 #UD 投递与写回调/重入/reset 保留、平铺与 32 位保持 EXEC_ERR_UD、公开 API 示例指令序列；TC-480/ADR-0287 增加 TATUM_EMBED_EXEC_DIVIDE 结果码与文案、平坦 16/32/64 位 #DE 零状态变化、段式实模式 #DE 向量 0 投递与写回调/重入保护，以及经公开句柄执行 REP STOSW 程序的字节/计数/写回调与状态快照重放；TC-481/ADR-0288 增加 8086/80186/386 配置下 186/386 整数形式的执行与 TATUM_EMBED_EXEC_UD/EXEC_FAULT、PUSHA/POPA 写回调、ENTER 帧写入、64 位 PUSHA 拒收与段式 #UD 向量 6 投递；TC-482/ADR-0289 增加 Phase 7 公开契约：386/486/pentium-pro/all 配置下 SETcc/BT*/SHLD/XADD/CMPXCHG/BSWAP/CMOVcc 的结果码与计数器、SETcc/BTS/SHLD/XADD/CMPXCHG 内存形式写回调、TATUM_EMBED_EXEC_UD/EXEC_UNSUPPORTED 零状态变化与段式向量 6 投递；TC-483/ADR-0290 增加 Phase 8 公开契约：486/pentium/ivybridge/broadwell/all 配置下 LOCK 内存形式、CMPXCHG8B/CMPXCHG16B、RDRAND/RDSEED 的结果码、计数器、写回调与确定性数值，LOCK 非可锁定/寄存器目的与门控形式的 TATUM_EMBED_EXEC_UNSUPPORTED/EXEC_UD 零状态变化与段式向量 6 投递；TC-484/ADR-0291 增加 Phase 9 公开契约：sandybridge/pentium2/486dx 配置下 RDTSC/RDTSCP/RDPMC/PAUSE/XGETBV/XSETBV/SYSENTER/SYSEXIT/FXSAVE/UD2 的结果码、计数器、陷阱回调与段式向量 6 投递；TC-488/ADR-0292 增加 Phase 10 公开契约：icelake 配置下 LFENCE/STMXCSR/POPCNT/MOVBE 的端到端执行与结果码；TC-489/ADR-0293 增加 Phase 11 公开契约：broadwell 配置下 CLWB/CRC32/ADCX/ADOX 的端到端执行与结果码；TC-490/ADR-0294 增加 Phase 12 公开契约：全特性配置下 ENDBR64/SERIALIZE/RDPID/PREFETCHT0/PREFETCHW/PREFETCHWT1 的端到端执行与结果码；TC-492/ADR-0295 增加 Phase 13 公开契约：全特性配置下多字节 NOP/CLDEMOTE/PREFETCH/FWAIT 的端到端执行与结果码；TC-493/ADR-0296 增加 Phase 14 公开契约：haswell 配置下 VEX3 BMI1（ANDN/BEXTR/BLSR/BLSMSK/BLSI）的端到端执行与结果码；TC-494/ADR-0297 增加 Phase 15 公开契约：haswell 配置下 VEX3 BMI2（BZHI/PEXT/PDEP/MULX/SHLX/SARX/SHRX/RORX）的端到端执行与结果码"
    CONDITIONS "tests/unit/test_tatum_embed.c 编译为独立可执行文件，链接 tatum_embed，只包含公开头与内部 diag.h（用于验证调用方诊断上下文不被串改），由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：打印断言行号并返回 1，表示嵌入 API 字节、映射、诊断或执行语义偏离 ADR-0281")

tatum_case_descr(
    NAME test_console
    GROUP "单元测试"
    PURPOSE "验证控制台代码页对齐（TC-147 / ADR-0252，BUG-095 / TC-539 修订）：Windows 下任一标准流是控制台时将输出代码页切到 CP_UTF8（禁止 _O_U8TEXT，避免 MSVC UCRT 窄字符 stdio 触发 0xC0000409）；stdin 是控制台时将输入代码页切到 CP_UTF8；重定向句柄保持原值；初始化后窄字符 fputs 正常；后续调用恒 false；POSIX 上恒为 false"
    CONDITIONS "tests/unit/test_console.c 编译为独立可执行文件，链接 tatum_util，无输入文件与命令行参数，由 CTest 直接执行；先用 GetConsoleMode 判断标准流是否控制台，再按修订后的 ADR-0252 D3 契约断言性质"
    RESULTS "通过：退出码 0，6 项 CHECK 断言全部通过；失败：断言失败并打印失败行号，表示代码页未按控制台附着状态切换、窄字符写入失败、重复调用返回 true，或 POSIX 下返回 true")

tatum_case_descr(
    NAME test_lang_disasm
    GROUP "单元测试"
    PURPOSE "验证反汇编器：一张表同时验解码文本与往返（重新汇编出的字节必须与原字节一致），覆盖 FIXED、/o 与 +rd 族、16 位八种寻址、32/64 位 SIB 与无基址、RIP 相对标记、/n /N /s 与立即数、rel8/rel16/条件分支/jcxz 族、MOFFS、远指针、ENTER、x87、3DNow!、MMX、传统 SSE 的 pp=0/1/2/3、字符串族、描述符族、in/out，以及 lock/段/67 前缀与认不出退化成 db；另有整段多语句往返用例抓前缀串味；TC-477/ADR-0284 增加编码解剖字节段划分与未知/截断/纯前缀/不可编码时 n_fields=0"
    CONDITIONS "tests/unit/test_lang_disasm.c 编译为独立可执行文件，链接 tatum_asm，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印字节、期望文本与实际文本，表示解码或可重编性回归")

tatum_case_descr(
    NAME test_expr
    GROUP "单元测试"
    PURPOSE "验证表达式求值器：运算符优先级与结合性、各进制字面量、字符常量，以及除零、溢出、移位等非法运算的错误检测"
    CONDITIONS "tests/unit/test_expr.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示求值或错误检测回归")

tatum_case_descr(
    NAME test_macro
    GROUP "单元测试"
    PURPOSE "验证宏存储的哈希表实现：插入/查找/替换/删除，以及宏名的大小写规则"
    CONDITIONS "tests/unit/test_macro.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示宏表存储逻辑回归")

tatum_case_descr(
    NAME test_expand
    GROUP "单元测试"
    PURPOSE "验证单行宏展开：无参/有参宏调用形态、%N/%0 代入、实参预展开、花括号分组、%xdefine/%assign 的定义时机、i 变体、%undef、%+、%%、未知 %name 透传、自递归保护与别名尾调用、preserve 空白渲染（空宏删除与空白合并、empty-ws 的 keep/drop）"
    CONDITIONS "tests/unit/test_expand.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示宏展开语义回归")

tatum_case_descr(
    NAME test_directives
    GROUP "单元测试"
    PURPOSE "逐指令验证预处理器指令：经内存源驱动 %define/%macro 族、字符串指令、%str/%+、条件与上下文、%include/%pathsearch/%depend、%rep/%exitrep、%error/%warning/%fatal、%dnl；每个用例注释标明所验证的隐藏特性（转义、嵌套配对、命名空间分离、条件栈边界等）"
    CONDITIONS "tests/unit/test_directives.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示指令语义回归")

tatum_case_descr(
    NAME test_diag
    GROUP "单元测试"
    PURPOSE "验证诊断机制：诊断 sink 回调、计数与 diag_reset、嵌套绑定恢复、tatum_run_stream 端到端回调与上下文恢复"
    CONDITIONS "tests/unit/test_diag.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示诊断回调或状态管理回归")

tatum_case_descr(
    NAME test_opts
    GROUP "单元测试"
    PURPOSE "验证命令行选项解析：短选项聚簇、粘连/分离参数、长选项 --name=value、唯一前缀缩写、歧义检测、-- 终止符与错误消息"
    CONDITIONS "tests/unit/test_opts.c 直接编译 src/opts.c 为独立可执行文件（不链接核心库），无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示命令行解析回归")

tatum_case_descr(
    NAME test_config
    GROUP "单元测试"
    PURPOSE "验证配置解析：JSONC 默认值、comments 规则表（行/块乘保留/不保留四种组合、keep 缺省、空数组、互斥键、重复起始符）、旧键 comment、comment-priority、whitespace、comment-nesting、max-depth/max-include/max-rep（正整数、边界 1 与 1000000000、非法值）、branch-relax、config_print 输出可重新解析且字段一致、尾逗号、BOM、转义、未知键/重复键/类型错误、注释符与前缀相同、文件读取与不存在"
    CONDITIONS "tests/unit/test_config.c 直接编译 src/config.c 为独立可执行文件（不链接核心库），无输入文件与命令行参数，由 CTest 直接执行"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示配置解析或输出回归")

tatum_case_descr(
    NAME macro_nasm_macros
    GROUP "单元测试"
    PURPOSE "由 NASM 测试套件（BSD-2-Clause）改写的宏/预处理器用例：%imacro、%macro 参数范围/默认值/%0、空实参与 %rotate、%ifmacro/%ifnmacro、%if/%elif/%ifidn、%iftoken/%ifempty、%ifenv、%+ 拼接、%rep/%exitrep、%xdefine 时机、嵌套 %include；以 CTest 标签 macro 独立分类"
    CONDITIONS "tests/unit/nasm_macros/test_nasm_macros.c 编译为独立可执行文件，链接 tatum_preproc，无输入文件与命令行参数，由 CTest 直接执行（可用 ctest -L macro 单独筛选）"
    RESULTS "通过：退出码 0，全部 CHECK 断言通过；失败：断言失败并打印具体条件与行号，表示与 NASM 行为对齐的宏语义回归")

tatum_case_descr(
    NAME doc_cpu_names
    GROUP "检查脚本"
    PURPOSE "校验 docs/syntax-v0.1.md 9.3 节与 tools/cpus.dat 的 cpu/isa 名称一致：文档中每个反引号名称必须能在数据表解析（忽略大小写与连字符/下划线/点号），表中每个键与型号必须写入文档，且每个名称至少有词法可用的写法（数字开头的型号须有字母别名）"
    CONDITIONS "tests/check_doc_cpu_names.py，只读检查、不依赖构建产物；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0；失败：文档与数据表漂移（键名拼写错误、新增型号漏写文档或文档写出表中不接受的名称），stderr 指出具体名称")

tatum_case_descr(
    NAME insn_tables_gen
    GROUP "检查脚本"
    PURPOSE "校验指令表生成器一致性：在临时目录重新生成指令表头文件，必须与已提交头文件完全一致；非法数据行必须被干净拒绝（报错而不是生成坏表）"
    CONDITIONS "tests/check_insn_tables.py，在临时目录运行生成器、只读检查；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0；失败：生成结果与提交头文件不一致（数据表或生成器未同步更新）或非法行未被拒绝")

tatum_case_descr(
    NAME nasm_unimplemented_gen
    GROUP "检查脚本"
    PURPOSE "校验 NASM 未实现助记符保留表一致性（TC-273）：用 NASM 3.02 的 x86/insns.dat 与 tools/insns.dat 重新求差集，必须与已提交的 tools/nasm_unimplemented.dat 和 src/lang_asm_reserved.h 一致，否则说明 tatum 指令表或 NASM 源更新后未重新生成"
    CONDITIONS "tools/gen_nasm_unimplemented.py --check，只读检查不写盘；CTest 在找到 Python 解释器时注册；NASM 源是外部文件，缺失时以 77 退出按跳过处理"
    RESULTS "通过：退出码 0，重新计算的差集与两个生成物逐字节一致；失败：生成物缺失或与重新计算的差集不同（改了 tools/insns.dat 或 NASM 源后未运行生成器），stderr 指出哪个文件过期"
)

tatum_case_descr(
    NAME unit_python
    GROUP "检查脚本"
    PURPOSE "Python 黑盒单元测试：调用编译出的 Tatum 可执行文件，以断言式测试验证命令行行为与输出；交互运行支持彩色输出，CTest 下以 --no-color --quiet 保持日志干净"
    CONDITIONS "tests/unit_tests.py，带 --no-color --quiet --tatum <构建目录>/tatum 运行；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0，全部断言通过；失败：断言失败并打印用例名与差异，表示命令行或输出行为回归")

tatum_case_descr(
    NAME unit_dbg
    GROUP "检查脚本"
    PURPOSE "交互式汇编前端 tatum-dbg 的黑盒测试：经 stdin 送入命令序列，逐行比对 banner、A 模式的地址与字节回显、D 执行内存转储（含执行后栈写入可见）、O 与 B 的切换回滚、U 反汇编、R 寄存器查看/设置、T 单步与 HLT 后停机、E 写执行内存、P 持久断点（A 重装配后保留、G 无参并入）、F 标志位查看/置位、C 条件断点（单比较、条件为假时继续、为真才停）、M 只写观察点（写命中/只读不触发/写回原值不触发/列表增删清）、G 连续执行到 HLT/断点/DB013 步数上限、W 落盘字节，并断言 stderr 文案（含 DB004/DB005/DB012/DB013）与退出码；工具级消息必须带 DB 码（tatum-dbg: error[DBxxx]:）且不伪装成第 1 条语句的错误，语句本身的错仍带会话坐标与 AS 码"
    CONDITIONS "tests/unit_tests_dbg.py，带 --exe <构建目录>/tatum-dbg 运行；stdin 不是终端因此不打印提示符，输出为纯结果；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0 且全部用例 ok；失败：打印用例名与期望/实际行差异，表示交互器契约、逐语句字节收集或诊断形态回归")

tatum_case_descr(
    NAME unit_disasm
    GROUP "检查脚本"
    PURPOSE "反汇编出口的黑盒测试：tatum --disasm 的版式（地址列宽随位宽、字节列 23 后两空格）、--base 平移地址与分支目标、--disasm-bits 取 16/32/64、空文件、认不出退化成 db、RIP 相对行尾标注、与 -o/--list/--emit-asm/--dump-tokens 互斥、非法 --disasm-bits 与 --base、缺输入文件、帮助文本；并以 golden 的 lang_* 用例逐语句验往返（模式随清单里的 bits 行切换，db 等数据语句跳过）"
    CONDITIONS "tests/unit_tests_disasm.py，带 --exe <构建目录>/tatum 运行；只读临时目录中的字节文件；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0 且全部用例 ok（含至少 60 条 golden 语句往返）；失败：打印用例名与期望/实际行差异，表示命令行契约或反汇编可重编性回归")

tatum_case_descr(
    NAME fuzz_smoke
    GROUP "检查脚本"
    PURPOSE "变异 fuzz 冒烟：每轮先掷出口，约 2/3 走汇编（把 tests/fuzz/seeds 下的四个种子——64 位 GPR、16 位实模式、VEX/EVEX 向量、preproc 宏——做确定性随机变异：单字节替换、词汇片段插入、区间删除、块复制、整行增删，喂给 lang/preproc 两个前端与 bin/elf64 两种输出），约 1/3 走反汇编（造任意字节喂给 --disasm：纯随机 / 前缀密集 / 混合 / 整块重复 endbr64，长度含 0，随机配 --disasm-bits、--base、--suppress、--show-suppressed，并周期性打「输入不存在」的早退）；两条出口共用一份判据——退出码属于 {0,1,2}、stderr 不含 AddressSanitizer 或 runtime error、单轮不超时"
    CONDITIONS "tests/fuzz/fuzz_smoke.py，带 --tatum <构建目录>/tatum 运行；默认 120 轮、固定 --seed 保证可复现（同一 seed + 同一版脚本同一序列），出口配比由 --disasm-share 控制（默认 1/3）；-DTATUM_SANITIZE=address 的构建树上同一脚本另做内存安全判定（CTest 自动注入 ASan 运行时目录到 PATH）；CTest 在找到 Python 解释器时注册"
    RESULTS "通过：打印「N/N ok」与 assemble=/disasm= 两档计数并退出码 0；失败：打印第几轮判红、走的哪条出口与可直接粘贴执行的复现命令，样本与 stderr 落在 <构建目录>/fuzz-failures/（汇编样本为 .asm、反汇编样本为 .bin），表示崩溃、死循环或越界")

tatum_case_descr(
    NAME fuzz_short
    GROUP "检查脚本"
    PURPOSE "覆盖率引导 fuzz（ADR-0105 / TC-145）：libFuzzer 驱动进程内 harness，按输入首字节的 2/3 + 1/3 分派——汇编侧走公共 `tatum_run_stream()`（`asm` 全前端与 `lang` 前端各占一半，输出到系统临时文件、诊断走只计数 sink，并校验「返回 0 就不允许出现 ERROR 诊断」这条契约），反汇编侧逐条 `lang_disasm_one()` 并把每行渲染进 tmpfile；2 万轮、单轮 10 s 上限"
    CONDITIONS "只在 -DTATUM_FUZZ=ON 的 clang-cl 树里注册（默认 MSVC 树与 CI 无 clang_rt.fuzzer，注册上去只会永远 SKIP）；语料从 tests/fuzz/corpus 复制到构建目录后作为可写语料使用，词典 tests/fuzz/tatum.dict"
    RESULTS "通过：打印「Done N runs」与 cov/ft/exec/s 统计并退出码 0；失败：libFuzzer 报崩溃/超时并把最小化输入写成构建目录下的 crash-*（另开 BUG 卡定性，不在本用例内修）")

tatum_case_descr(
    NAME test_docs_sync
    GROUP "检查脚本"
    PURPOSE "校验测试用例说明的覆盖与同步：tests/test-cases.cmake 必须覆盖全部注册的 CTest 用例且无多余条目、分组合法，重新生成的 docs/test-cases.md 必须与已提交文档逐字节一致"
    CONDITIONS "tests/gen_test_docs.py --check，只读检查；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0，输出注册用例总数；失败：新增/改名/删除测试用例后未同步维护说明，或修改说明后未重新生成 docs/test-cases.md，stderr 列出具体用例"
)

tatum_case_descr(
    NAME diag_codes_check
    GROUP "检查脚本"
    PURPOSE "校验诊断错误码表与源码的一致性（ADR-0056 D6）：码格式合法、同前缀内无重复且无空洞、源码里出现的码都已登记、已登记的码都有调用点、一个码只对应一个级别，且 docs/diagnostics.md 与 src/diag_codes.def 同步"
    CONDITIONS "tests/gen_diag_codes.py --check，只读检查；CTest 在找到 Python 解释器时注册，未找到则跳过；脚本自带 --self-test 对四类违规做注入式自检"
    RESULTS "通过：退出码 0，输出码总数与已打码调用点覆盖率；失败：新增诊断码后未登记、登记了却没用、同码混用两个级别、序号出现空洞，或改了数据文件却没重新生成 docs/diagnostics.md"
)

tatum_case_descr(
    NAME golden_lang_dump_tokens
    GROUP "正常用例"
    PURPOSE "验证 --dump-tokens 把原生 tatum 方言词法记号流转储为每行一条的 行列 种类 原文 格式：覆盖元前缀、标识符、十进制与 0x/0b/0o 数字、浮点、1to16 广播数字、转义字符串、行注释与跨行块注释（吞换行）、分号、括号内换行不产生语句边界、双点与三点运算符、美元符、EOF 位置"
    CONDITIONS "输入 tests/golden/cases/lang_dump_tokens.ttm；参数 --syntax=tatum --dump-tokens；驱动 run_case；期望 tests/golden/expected/lang_dump_tokens.dump"
    RESULTS "通过：退出码 0 且转储输出与期望逐行一致；失败：记号种类、原文转义或行列位置与实现不符（多为词法行为回归或转储格式漂移）")

tatum_case_descr(
    NAME golden_lang_doc_bad_format
    GROUP "错误用例"
    PURPOSE "验证 --emit-doc 的取值只接受 html markdown json 其他值按 CL001 用法错误拒绝"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=tatum --emit-doc bogus 驱动 run_fail EXPECT_RC=2"
    RESULTS "通过 退出码 2 且 stderr 含 invalid doc format 失败 说明格式枚举未校验")

tatum_case_descr(
    NAME golden_lang_doc_wrong_frontend
    GROUP "错误用例"
    PURPOSE "验证 --emit-doc 仅允许 --syntax=tatum 显式 --syntax=masm 时按 CL007 用法错误拒绝"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=masm --emit-doc html 驱动 run_fail EXPECT_RC=2"
    RESULTS "通过 退出码 2 且 stderr 含 requires --syntax=tatum 失败 说明方言约束缺失")

tatum_case_descr(
    NAME golden_lang_doc_conflict
    GROUP "错误用例"
    PURPOSE "验证 --emit-doc 与 --dump-tokens 互斥 按 CL006 用法错误拒绝"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=tatum --emit-doc html --dump-tokens 驱动 run_fail EXPECT_RC=2"
    RESULTS "通过 退出码 2 且 stderr 含 mutually exclusive 失败 说明互斥校验缺失")

tatum_case_descr(
    NAME golden_lang_doc_json
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc json 把 lang 文档注释渲染为稳定 JSON：常量、变量、#expr 形参类别与返回类型、#macro 副作用标签、标签的源位置均来自 AST"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=tatum --emit-doc json 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc.json"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明文档模型或 JSON 渲染漂移")

tatum_case_descr(
    NAME golden_lang_doc_markdown
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc markdown 把同一文档模型渲染为 API Markdown 包括参数列表 返回类型与标签段"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=tatum --emit-doc markdown 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc.markdown"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明 Markdown 渲染格式漂移")

tatum_case_descr(
    NAME golden_lang_doc_html
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc html 输出自包含单页 HTML 每条目带锚点 参数列表与源位置"
    CONDITIONS "输入 tests/golden/cases/lang_doc.ttm 参数 --syntax=tatum --emit-doc html 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc.html"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明 HTML 转义或版式漂移")

tatum_case_descr(
    NAME golden_lang_doc_struct_json
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc json 为 #struct 输出 kind=struct 与 fields 字段名/类型数组 支持邻接与 @target 绑定 邻接前的文档不落到后续 #const 上 空结构体 fields 为空数组"
    CONDITIONS "输入 tests/golden/cases/lang_doc_struct.ttm 参数 --syntax=tatum --emit-doc json 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc_struct.json"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明 #struct 文档模型或 JSON 渲染漂移")

tatum_case_descr(
    NAME golden_lang_doc_struct_markdown
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc markdown 为 #struct 渲染 ## 名称 (struct 位置) 与 Fields 字段列表 且不改变同文件未注释 #const 的归属"
    CONDITIONS "输入 tests/golden/cases/lang_doc_struct.ttm 参数 --syntax=tatum --emit-doc markdown 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc_struct.markdown"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明 #struct Markdown 渲染格式漂移")

tatum_case_descr(
    NAME golden_lang_doc_struct_html
    GROUP "正常用例"
    PURPOSE "验证 --emit-doc html 为 #struct 在条目行输出 struct 徽标与字段列表 且转义和非结构条目渲染保持一致"
    CONDITIONS "输入 tests/golden/cases/lang_doc_struct.ttm 参数 --syntax=tatum --emit-doc html 驱动 run_case 的 CAPTURE_STDOUT 模式 期望 tests/golden/expected/lang_doc_struct.html"
    RESULTS "通过 退出码 0 且标准输出逐字节一致 失败 说明 #struct HTML 渲染或字段列表漂移")

tatum_case_descr(
    NAME test_lang_doc
    GROUP "单元测试"
    PURPOSE "验证 lang 文档注释的 span 捕获 行注释与块注释 记号流不变 文档模型挂载与渲染 含 #struct 邻接/@target 绑定与字段列表 以及 DC001 DC002 DC003 校验"
    CONDITIONS "可执行 test_lang_doc 由 tests/unit/CMakeLists.txt 注册 直接调用 lang_lex lang_parse 与 lang_doc_*"
    RESULTS "通过 全部 CHECK 通过 失败 说明词法侧通道改变了记号流或文档模型未与 AST 对齐")

tatum_case_descr(
    NAME golden_lang_multi_lex
    GROUP "错误用例"
    PURPOSE "验证词法层多错误恢复（ADR-0039 D2）：两处未结束字符串与一处非法字符各报一条、共三条，而不是在第一条处终止；恢复过程中不产生次生诊断"
    CONDITIONS "输入 <golden>/fail_cases/lang_multi_lex.asm（两行 db 后跟未结束的单双引号字符串，第三行 db @），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=3"
    RESULTS "通过：退出码 1、恰好三条 : error: 且含 unexpected character '@'；失败：条数不是三说明恢复未前进或多吐了次生诊断，文案不匹配说明词法诊断漂移"
)

tatum_case_descr(
    NAME golden_lang_multi_parse
    GROUP "错误用例"
    PURPOSE "验证语法层多错误恢复（ADR-0039 D3）：三条失败的元语句各报一条、共三条，同步到下一条语句边界后继续，且失败语句整条丢弃不影响后续语句的解析"
    CONDITIONS "输入 <golden>/fail_cases/lang_multi_parse.ttm（#bogus 1 / db 1 / #const = 5 / db 2 / #expr），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=3"
    RESULTS "通过：退出码 1、恰好三条 : error: 且含 unknown directive 'bogus'；失败：条数偏多说明同步产生了次生诊断，偏少说明同步吞掉了后续语句"
)

tatum_case_descr(
    NAME golden_lang_multi_exec
    GROUP "错误用例"
    PURPOSE "验证执行层多错误恢复（ADR-0039 D4）：三处宏元数错误各报一条、共三条，失败路径已解退宏帧故后续语句仍被执行"
    CONDITIONS "输入 <golden>/fail_cases/lang_multi_exec.ttm（#macro m(a) 后连续三次 m(1, 2)），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=3"
    RESULTS "通过：退出码 1、恰好三条 : error: 且含 expects 1..1 argument；失败：条数小于三说明失败中断了列表遍历，大于三说明宏帧未解退导致连锁伪错误"
)

tatum_case_descr(
    NAME golden_lang_multi_asm
    GROUP "错误用例"
    PURPOSE "验证汇编层多错误恢复（ADR-0039 D5）：第一趟收三个坏助记符、第二趟收未定义符号，共四条——即「出错后仍跑第二趟」这一口径的集成证据"
    CONDITIONS "输入 <golden>/fail_cases/lang_multi_asm.asm（bogus1..bogus3 + db nowhere），附加参数 --syntax=tatum；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=4"
    RESULTS "通过：退出码 1、恰好四条 : error: 且含 undefined symbol 'nowhere'；失败：条数为三说明第二趟没跑（未定义符号被藏起来），偏多说明两趟重复报同一条错误"
)

tatum_case_descr(
    NAME golden_lang_max_errors
    GROUP "错误用例"
    PURPOSE "验证错误条数上限（ADR-0039 D6）：五处汇编期错误在 --max-errors 2 下只输出两条，并补一条 too many errors (limit 2), stopping"
    CONDITIONS "输入 <golden>/fail_cases/lang_max_errors.asm（bogus1..bogus5），参数 --syntax=tatum --max-errors 2；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=3（两条错误 + 一条终止说明）"
    RESULTS "通过：退出码 1、恰好三条 : error: 且含 too many errors (limit 2), stopping；失败：条数不是三说明上限未生效或终止说明缺失"
)

tatum_case_descr(
    NAME golden_lang_max_errors_off
    GROUP "错误用例"
    PURPOSE "验证 --max-errors 0 表示不限制：同一份五处错误的文件在关闭上限后把五条全部输出"
    CONDITIONS "输入 <golden>/fail_cases/lang_max_errors.asm，参数 --syntax=tatum --max-errors 0；由 run_fail.cmake 驱动，EXPECT_RC=1、EXPECT_ERRORS=5"
    RESULTS "通过：退出码 1、恰好五条 : error: 且含 unsupported instruction 'bogus5'；失败：条数少于五说明 0 被当成了上限 0，末尾错误缺失说明循环提前结束"
)

tatum_case_descr(
    NAME golden_lang_dump_tokens_err
    GROUP "错误用例"
    PURPOSE "验证词法错误时 --dump-tokens 仍把已扫描的部分记号写往标准输出，再以退出码 1 终止并报 invalid numeric literal（输入 db 0x1G 只转储 db 一个记号）"
    CONDITIONS "输入 tests/golden/fail_cases/lang_dump_tokens_err.asm；参数 --syntax=tatum --dump-tokens；驱动 run_fail（EXPECT_STDOUT 比对标准输出 + PASS_REGULAR_EXPRESSION 匹配错误文案）"
    RESULTS "通过：退出码 1、标准输出与期望部分转储一致、stderr 含 invalid numeric literal；失败：错误路径不再转储部分记号、诊断文案漂移或退出码变化")

tatum_case_descr(
    NAME golden_lang_cli_dump_without_lang
    GROUP "错误用例"
    PURPOSE "验证 --dump-tokens 与 -E（停在宏/展开阶段）互斥（CL006，退出码 2）"
    CONDITIONS "输入 tests/golden/cases/lang_basic.ttm；参数 --syntax=nasm -E 与 --dump-tokens；驱动 run_fail（EXPECT_RC=2 + PASS_REGULAR_EXPRESSION 匹配提示）"
    RESULTS "通过：退出码 2 且 stderr 含 --preprocess (-E) and --dump-tokens are mutually exclusive；失败：选项校验缺失或提示文案变化")

tatum_case_descr(
    NAME golden_cli_suppress_warn
    GROUP "错误用例"
    PURPOSE "验证 --suppress PP072 把那条 %warning 完全丢弃（ADR-0057 D4）：退出码仍为 0、stderr 为空、不产生任何替代输出"
    CONDITIONS "输入 tests/golden/fail_cases/suppress_warn.asm（一行 %warning + nop）；参数 --suppress=PP072；驱动 run_fail（EXPECT_RC=0、EXPECT_ERRORS=0、FAIL_REGULAR_EXPRESSION 禁止出现 warning）"
    RESULTS "通过：无 warning 输出且退出码 0；失败：抑制未生效（警告仍出现）或抑制越界影响退出码")

tatum_case_descr(
    NAME golden_cli_suppress_warn_keep
    GROUP "错误用例"
    PURPOSE "上一条的对照组：不带 --suppress 时必须出现 warning[PP072]，证明抑制用例不是「本来就没有输出」"
    CONDITIONS "同一输入文件；无抑制参数；驱动 run_fail（EXPECT_RC=0 + PASS_REGULAR_EXPRESSION 匹配 warning[PP072]: keep me）"
    RESULTS "通过：stderr 含 warning[PP072]: keep me 且退出码 0；失败：默认行为被改动（警告消失或降级）")

tatum_case_descr(
    NAME golden_cli_suppress_env
    GROUP "错误用例"
    PURPOSE "验证第三来源 TATUM_SUPPRESS 与命令行等价（ADR-0057 D3）"
    CONDITIONS "同一输入文件；CTest 环境变量 TATUM_SUPPRESS=PP072；无命令行抑制参数；驱动 run_fail（EXPECT_RC=0 + FAIL_REGULAR_EXPRESSION 禁止出现 warning）"
    RESULTS "通过：环境变量生效、stderr 为空；失败：环境变量未被读取或合并顺序出错")

tatum_case_descr(
    NAME golden_cli_suppress_error
    GROUP "错误用例"
    PURPOSE "验证 error 级别的码不可抑制（ADR-0057 D1）：--suppress PP071 直接判用法错误，而不是静默失效"
    CONDITIONS "同一输入文件；参数 --suppress=PP072 --suppress=PP071；驱动 run_fail（EXPECT_RC=2 + PASS_REGULAR_EXPRESSION 匹配 error[CL017]）"
    RESULTS "通过：退出码 2 且 stderr 含 error[CL017]: suppress 'PP071': error codes cannot be suppressed；失败：error 被静默接受")

tatum_case_descr(
    NAME golden_disasm_unknown_bytes
    GROUP "正常用例"
    PURPOSE "验证反汇编的未识别字节会开口（ADR-0058 D2/D4）：四类原因各一个 DS 码，默认开、按类只报首条、运行末尾一行汇总，同时 stdout 与改动前逐字节相同"
    CONDITIONS "用例源 cases/disasm_unknown_bytes.asm 只有 db 字节序列（90 66 8E C0 D6 66 67）；run_disasm.cmake 先以默认 tatum 方言 -f bin 生成 flat binary 再 --disasm --disasm-bits 32；分别比较 stdout、stderr 与退出码"
    RESULTS "通过：stdout 四行不变、stderr 三行（+0x1 DS001、+0x6 DS003、DS005 汇总 3 of 7 bytes 42.9%）、退出码 0；失败：少报、多报、汇总百分比或计数错、或 stdout 被改动")

tatum_case_descr(
    NAME golden_disasm_trunc_unencodable
    GROUP "正常用例"
    PURPOSE "验证 DS002（输入在指令中间结束）与 DS004（合法 x86 但 Tatum 语法写不出）两类各自成码，并验证偏移 0 也渲染成 +0x0 而不是退化成无位置形态"
    CONDITIONS "用例源 db 0x8C, 0x00, 0xB8, 0x01, 0x00；参数 --disasm-bits 32；run_disasm.cmake 现汇编成 flat binary 后反汇编，分别比较 stdout、stderr 与退出码"
    RESULTS "通过：stdout 三行、stderr 三行（+0x0 DS004、+0x2 DS002、DS005 汇总 3 of 5 bytes 60.0%，计数按 DS002 后 DS004 排列）、退出码 0；失败：偏移 0 丢坐标、两类串码或汇总计数错")

tatum_case_descr(
    NAME golden_cli_show_suppressed
    GROUP "正常用例"
    PURPOSE "验证 --show-suppressed（ADR-0059 D2）在批处理路径上的形态：被抑制的诊断仍然丢弃（stderr 里不能出现 warning 行），只在末尾补一条 note[CL020] 统计，说明丢了几条、分别是什么码"
    CONDITIONS "用例源 fail_cases/suppress_warn.asm（%warning keep me，产 PP072）；参数 --suppress=PP072 --show-suppressed；驱动 run_fail（EXPECT_RC=0 + EXPECT_ERRORS=0 + PASS_REGULAR_EXPRESSION 匹配 note[CL020]: suppressed 1 diagnostic: PP072 x1，另加 FAIL_REGULAR_EXPRESSION warning）"
    RESULTS "通过：stderr 只有那条 CL020、退出码 0；失败：被抑制的诊断又出现了（退回「降级」形态）或统计缺失/计数错")

tatum_case_descr(
    NAME golden_disasm_show_suppressed
    GROUP "正常用例"
    PURPOSE "验证 --show-suppressed 在反汇编这条出口上也生效（ADR-0059 D5：两处都得在解绑 Diag 之前出统计）；同时钉住「DS 全被抑制时 DS005 汇总也不发」这条既有口径"
    CONDITIONS "用例源 cases/disasm_unknown_bytes.asm；参数 --disasm-bits 32 --suppress DS --show-suppressed；期望 stderr 只有 tatum: note[CL020]: suppressed 2 diagnostics: DS001 x1, DS003 x1，stdout 与不抑制时逐字节相同"
    RESULTS "通过：stdout 四行不变、stderr 一行、退出码 0；失败：反汇编路径漏接统计、或 DS005 汇总在被抑制时仍然发出")

tatum_case_descr(
    NAME golden_disasm_suppress_all
    GROUP "正常用例"
    PURPOSE "验证 --suppress DS 关掉整个反汇编诊断前缀（ADR-0057 D1 + ADR-0058 D4），而清单本身不受影响"
    CONDITIONS "同 golden_disasm_unknown_bytes；参数 --disasm-bits 32 --suppress DS；期望 stderr 为空文件"
    RESULTS "通过：stderr 为空、stdout 与不抑制时逐字节相同、退出码 0；失败：抑制未生效或清单被连带改动")

tatum_case_descr(
    NAME golden_disasm_suppress_one
    GROUP "正常用例"
    PURPOSE "验证按精确码抑制 DS001 后，其他类照报且汇总里不再出现 DS001 的计数与字节（抑制即丢弃，不参与聚合）"
    CONDITIONS "同上；参数 --disasm-bits 32 --suppress DS001；期望 stderr 只剩 DS003 首条与 DS005 汇总（1 of 7 bytes 14.3%，DS003 x1）"
    RESULTS "通过：DS001 不出现且汇总只统计 DS003；失败：被抑制的类仍计入汇总，或 DS003 被连带抑制")

tatum_case_descr(
    NAME golden_disasm_clean
    GROUP "正常用例"
    PURPOSE "验证全部可解码时反汇编完全静默（不因「有 db 才算问题」的口径误报）"
    CONDITIONS "用例源 db 0x90, 0x90, 0xC3；参数 --disasm-bits 32；期望 stderr 为空"
    RESULTS "通过：三行清单、stderr 空、退出码 0；失败：出现任何 DS 诊断")

tatum_case_descr(
    NAME golden_disasm_suppress_config
    GROUP "正常用例"
    PURPOSE "验证配置文件里的 suppress 对 --disasm 生效（ADR-0058 D5：三个抑制来源与批处理对齐）"
    CONDITIONS "工作目录放 disasm_cfg_ok/tatum.jsonc（内容只有一条 suppress 键，值为 DS）；同一份未识别字节；无命令行抑制参数；期望 stderr 为空"
    RESULTS "通过：stderr 为空、退出码 0；失败：--disasm 仍不读配置文件")

tatum_case_descr(
    NAME golden_disasm_bad_config
    GROUP "错误用例"
    PURPOSE "验证配置文件非法时 --disasm 报错终止而不是静默跳过（ADR-0058 D5 的代价，用户已确认接受）"
    CONDITIONS "工作目录放 disasm_cfg_bad/tatum.jsonc（语法错误）；驱动 run_disasm（EXPECT_RC=2，期望 stderr 为 tatum.jsonc:1: error[CL013]）"
    RESULTS "通过：退出码 2 且 stderr 为 CL013、stdout 为空；失败：配置错误被忽略并照常输出清单")

tatum_case_descr(
    NAME golden_syntax_nasm_ttm_warn
    GROUP "正常用例"
    PURPOSE "钉住源文件后缀契约（ADR-0259 / TC-410）：.ttm 文件配合 --syntax=nasm 时发出 CL025 告警（提示 tatum 的 # 指令在 NASM 方言下可能无法汇编）但仍照常编译、退出码 0、产物字节与默认方言一致"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn_plain.ttm（不含 '#' 指令），附加参数 --syntax=nasm；run_case.cmake 以 HEX=1 按小写十六进制比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 PASS_REGULAR_EXPRESSION 断言 stderr 匹配 warning[CL025]"
    RESULTS "通过：退出码 0、产物 10 11、stderr 出现 CL025；失败：告警缺失（CL025 未发出）、告警升级成错误（退出码非 0）、或字节不符（方言切换改动了产物）"
)

tatum_case_descr(
    NAME golden_syntax_masm_ttm_warn
    GROUP "正常用例"
    PURPOSE "钉住源文件后缀契约（ADR-0259 / TC-410）：.ttm 文件配合 --syntax=masm 时同样发出 CL025 告警但仍照常编译、退出码 0、产物字节与默认方言一致——masm 与 nasm 是同一告警的两条方言分支"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn_plain.ttm（不含 '#' 指令），附加参数 --syntax=masm；run_case.cmake 以 HEX=1 按小写十六进制比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 PASS_REGULAR_EXPRESSION 断言 stderr 匹配 warning[CL025]"
    RESULTS "通过：退出码 0、产物 10 11、stderr 出现 CL025；失败：告警缺失、告警升级成错误、或字节不符"
)

tatum_case_descr(
    NAME golden_syntax_asm86_ttm_silent
    GROUP "正常用例"
    PURPOSE "负向钉住 CL025 的方言边界（ADR-0259 / TC-410）：只有 nasm/masm 触发告警，.ttm 配合 --syntax=asm86 必须保持静默、正常编译"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn_plain.ttm（不含 '#' 指令），附加参数 --syntax=asm86；run_case.cmake 以 HEX=1 比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 FAIL_REGULAR_EXPRESSION 断言 stderr 不含 CL025"
    RESULTS "通过：退出码 0、产物 10 11、stderr 无 CL025；失败：asm86 方言也被误报 CL025（告警的方言集合被放宽）"
)

tatum_case_descr(
    NAME golden_syntax_nasm_stdin_silent
    GROUP "正常用例"
    PURPOSE "负向钉住 CL025 的输入边界（ADR-0259 / TC-410）：标准输入（输入名为 -）配合 --syntax=nasm 不得触发告警，因为 - 没有 .ttm 后缀可判"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn_plain.ttm 经标准输入传入（USE_STDIN=1，命令行为 --syntax=nasm -o <out> -）；run_case.cmake 以 HEX=1 比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 FAIL_REGULAR_EXPRESSION 断言 stderr 不含 CL025"
    RESULTS "通过：退出码 0、产物 10 11、stderr 无 CL025；失败：标准输入被误判为 .ttm 而误报（后缀判定未排除 -）"
)

tatum_case_descr(
    NAME golden_ttm_default_silent
    GROUP "正常用例"
    PURPOSE "负向钉住 CL025 的默认方言边界（ADR-0259 / TC-410）：.ttm 文件在默认方言（tatum）下不得告警，只有显式指定 nasm/masm 才触发"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn.ttm（含 #const），附加参数 --syntax=tatum（默认 tatum 方言）；run_case.cmake 以 HEX=1 比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 FAIL_REGULAR_EXPRESSION 断言 stderr 不含 CL025"
    RESULTS "通过：退出码 0、产物 10 11、stderr 无 CL025；失败：默认方言也被误报（告警触发条件未限定在 nasm/masm）"
)

tatum_case_descr(
    NAME golden_syntax_nasm_asm_silent
    GROUP "正常用例"
    PURPOSE "负向钉住 CL025 的后缀边界（ADR-0259 / TC-410）：同样含 # 指令的内容放在 .asm 文件里配合 --syntax=nasm 不得告警——告警由 .ttm 后缀触发，而非由内容里的 # 指令触发"
    CONDITIONS "输入 <golden>/cases/syntax_ttm_warn.asm（不含 '#' 指令，与 syntax_ttm_warn_plain.ttm 等价），附加参数 --syntax=nasm；run_case.cmake 以 HEX=1 比较，期望 <golden>/expected/syntax_ttm_warn.hex，并以 FAIL_REGULAR_EXPRESSION 断言 stderr 不含 CL025"
    RESULTS "通过：退出码 0、产物 10 11、stderr 无 CL025；失败：.asm 文件也被误报（后缀判定未区分 .ttm 与 .asm）"
)

tatum_case_descr(
    NAME lexer_dfa_gen
    GROUP "检查脚本"
    PURPOSE "校验词法 DFA 生成器一致性：在临时目录用 tools/lexer-dfa.json 重新生成，必须与已提交的 lexer-dfa.js、corpus.json、lexer-dfa.svg 及 syntax-v0.1.md 的 AUTOGEN 区域逐字节一致；未知字符类、缺少见证、孤立状态等非法数据必须被干净拒绝"
    CONDITIONS "tests/check_lexer_dfa.py，在临时目录运行 tools/gen_lexer_dfa.py、只读检查；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0；失败：数据源与已提交制品漂移（改 lexer-dfa.json 或生成器后未重新生成）或非法数据未被拒绝")

tatum_case_descr(
    NAME lexer_dfa_diff
    GROUP "检查脚本"
    PURPOSE "词法 DFA 语料差分测试：对 tests/lexer_diff/corpus.json 的每条见证（覆盖全部转移边与错误路径），真 tatum --syntax=tatum --dump-tokens 的输出与 lexer-dfa.js 的 δ 解释器输出必须逐字节一致（含行列与诊断文案），保证文档 DFA、网站演示器与 C 实现三方同步"
    CONDITIONS "tests/lexer_diff/diff_lexer_dfa.py --tatum <构建目录>/tatum；调用 Node 运行 docs/web/js/lexer-dfa-cli.js；未找到 Node 时以 77 退出按跳过处理"
    RESULTS "通过：退出码 0，全部见证两输出一致；失败：某见证的记号转储、退出码或诊断不一致（词法行为漂移或数据源未同步），stderr 指出具体见证与差异")

tatum_case_descr(
    NAME web_demo_smoke
    GROUP "检查脚本"
    PURPOSE "网页演示器无头冒烟（TC-304）：用本机 Chrome/Edge 的 CDP 打开 docs/web/index.html，读取页面自带的全部交互示例并逐一驱动步进按钮，断言 UI 记号流、诊断文本与步数同页内 TATUM_LEXER_DFA.simulate() 一致，同时校验状态图节点与边已渲染，每个示例留截图到 .screenshots/demo-smoke/（已被 .gitignore 忽略）。它是 lexer_dfa_diff 的界面层补充，不替代其 C/JS 逐字节判据"
    CONDITIONS "website/scripts/demo-smoke.mjs，由 CTest 用找到的 Node 直接运行；需要 Node 22+（内建 WebSocket）与本机 Chrome/Edge，可用环境变量 TATUM_DEMO_BROWSER 指定浏览器；任一依赖缺失时脚本以 77 退出按跳过处理；Node 本身缺失时注册为 Python 打印原因并退出 77"
    RESULTS "通过：退出码 0，全部示例的记号流、诊断与步数均与页内模拟器一致；失败：某示例的记号流、诊断、步数或结束状态不符（页面脚本或演示器数据漂移），或状态图未渲染，输出给出示例序号、源码与差异"
)

tatum_case_descr(
    NAME test_link_coff
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 COFF AMD64 读取（TC-308 / P25-M3）：手工构造单节目标文件，断言节名/大小、REL32 重定位的偏移与符号名、未定义符号登记，以及机器类型不是 0x8664 时干净失败并报 LK003；覆盖 COMDAT ANY 去重、长符号名的 /offset 与 00000000+offset 两种形式（符号表条目与重定位引用均解析为完整长名）"
    CONDITIONS "tests/unit/test_link_coff.c 直接编译 src/link 下的非 main 源文件，链接 tatum_util；输入为内存中构造的 COFF 字节，不依赖外部文件"
    RESULTS "通过：43 项检查全部通过（节、重定位、符号、长名与错误路径）；失败：读取结果或诊断码与期望不符，多为 COFF 布局或符号名解析回归"
)

tatum_case_descr(
    NAME test_link_merge
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的节合并与符号解析（TC-308）：两个对象合并后 .text 按 16 字节对齐拼接，start 与 foo 的偏移、REL32 的合并后偏移正确；重复强定义报 LK004，未定义且无导入源报 LK005"
    CONDITIONS "tests/unit/test_link_merge.c 构造两个 COFF 目标文件并调用 link_coff_load_mem 与 link_imports_resolve"
    RESULTS "通过：19 项检查全部通过；失败：合并偏移、符号定义状态或诊断码不符，多为对齐或符号登记回归"
)

tatum_case_descr(
    NAME test_link_omf
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 OMF 读取、合并与 MZ/COM 写出（TC-312 / TC-317 / TC-318）：内存构造两个 16 位 OMF 模块，校验变长索引与校验和、同名段按字节对齐合并、EXTDEF/PUBDEF 符号偏移、FIXUPP 转成 ABS16/PC16 并回填、MZ 头的 SS:SP/CS:IP 与 .COM 的装入偏移；组与公共符号覆盖 GRPDEF 重排、COMDEF 分配、唯一组时并入组（D12）；LIDATA 覆盖平铺/嵌套/多顶层块、紧随 FIXUPP 与错误码（D13）；Microsoft Library 覆盖第二/第一链接成员、长名成员、按需拉取与迭代、未引用成员不拉、LK029/LK030/LK004（D14）；负例覆盖 LK024/LK025/LK026/LK028/LK013"
    CONDITIONS "tests/unit/test_link_omf.c 直接编译 src/link 下的非 main 源文件，输入为手工构造的 OMF 与库字节，不依赖外部工具"
    RESULTS "通过：473 项检查全部通过；失败：合并偏移、回填值、MZ/COM 布局、库字典解析或诊断码与期望不符，多为 OMF/库读写或布局回归"
)

tatum_case_descr(
    NAME test_ar_lib
    GROUP "单元测试"
    PURPOSE "验证 tatum-ar 的 Microsoft Library 写出/读取与 OMF 符号收集（TC-321 / ADR-0226）：内存构造 16/32 位 OMF 成员，校验全局头、两个链接成员的大端/小端计数与成员偏移、符号名顺序、偶数填充、// 长名表与 /偏移 引用、两次构建逐字节一致；t 的成员名解析与 x 的安全名判据；负例覆盖 AR002（校验和、缺 THEADR/MODEND、far COMDEF、非 ELF64/截断 ELF）、AR005（同名成员）、AR006（跨成员重复符号）、AR008（与 OMF 混放）与 AR004（损坏归档）；ELF64 段验证 ELF64 ET_REL 成员扫描（全局/弱符号收集）、GNU/SVR4 归档布局（单 `/` 符号索引、`//` 长名表 `name/\n`、`name/` 与 `/offset` 字段）、空归档与解析回读（ADR-0248）"
    CONDITIONS "tests/unit/test_ar_lib.c 直接编译 src/ar 下的非 main 源文件，输入为手工构造的 OMF 与归档字节，不依赖外部工具"
    RESULTS "通过：全部检查通过；失败：归档字段、成员偏移、符号索引、长名解析或诊断码与期望不符，多为归档写出或 OMF 扫描回归"
)

tatum_case_descr(
    NAME ar_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-ar 归档端到端（TC-321 / ADR-0226，TC-322 / ADR-0227，TC-374 / ADR-0238，ADR-0254）：用 tatum -f omf 汇编 16/32 位夹具，tatum-ar r 打包后由 tatum-link -l 拉取，断言与直接传多个 .obj 的链接产物逐字节相同；另覆盖 tatum -f win64 生成 COFF64 对象打入 .lib 并由 tatum-link -l 拉取运行（Windows 宿主），以及 OMF 与 COFF 混放报 AR008 且不改写原归档；核对两个链接成员的符号与成员偏移、t 的成员清单、x 的还原字节、// 长名表、16/32 位成员混放与两次归档逐字节一致；增量段验证分批 r 合并、同名成员原位替换、d 删除、删空归档（140 字节）与失败不改写归档；q/s 段（ADR-0254）验证 q 追加与同名/命令行内重名报 AR005、s 篡改索引后重建为规范字节、s 保持空 Microsoft/GNU 归档布局；负例覆盖 AR001（用法，退出码 2）、AR002、AR003、AR004、AR005、AR006、AR008；ELF64 段（ADR-0248）验证 tatum -f elf64 对象打包为 GNU/SVR4 归档、单 `/` 符号索引、t/x/d、可复现性、tatum-link -L -l 按需拉取与直接链接逐字节相同、缺符号 LK005、成员损坏 LK030 与 ELF/OMF 混放 AR008；Darwin/BSD Mach-O 段（TC-466 / ADR-0283 Slice C）验证 tatum -f macho64/macho32 对象打包为 BSD 归档：全局头与 60 字节成员头（time/uid/gid/mode 固定 0）、8 字节成员对齐与换行填充、`__.SYMDEF SORTED` 索引的 ranlib 项（strx 与成员头偏移）按符号名排序、字符串表长度与 NUL 结尾字符串、t/x 隐藏索引与还原字节、同批再打包逐字节一致、长成员名 `#1/<len>` 前置名字字节、s 重建规范索引、d 删除重建索引、删空保留 Darwin 布局并可再次 r 合并、q 追加、32 位 Mach-O 成员、外部 `#1/` 索引与 NUL 填充名字读取、Mach-O 与 ELF 混放 AR008 且不改写原归档、畸形 Mach-O 报 AR002"
    CONDITIONS "tests/link/ar_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link --ar <构建目录>/tatum-ar；所有宿主做结构与字节比较，不设运行断言"
    RESULTS "通过：退出码 0，归档结构、t/x、长名、可复现性、合并/替换/删除与链接结果均相符；失败：字典偏移、符号顺序、成员名、成员顺序、链接回填或诊断码与期望不符"
)

tatum_case_descr(
    NAME bin_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link 平二进制输出端到端（TC-392 / ADR-0246）：用 tatum -f elf64 现场汇编两模块夹具并 --oformat=binary 链接，逐字节核对 .text/.rodata/.data 布局顺序与绝对重定位回填（低半核 0x100000 与高半核 0xFFFFFFFF80100000）、.bss 省略与两次链接逐字节一致；--section-first .multiboot 把 magic 0xE85250D6 顶到文件偏移 0；另含 P29-M2 / TC-396 合并护栏——多 .o + 高半核 + --section-first .multiboot + 边界符号 _end 与跨模块 _start 回填的唯一组合逐字节锁定；负例覆盖 -l/--dynamic-linker/--subsystem/--lma-base/Mach-O/OMF（LK009 退出码 2）、缺失 --section-first 节（LK009 退出码 1）与无 --oformat=binary 时误用 --section-first（LK009 退出码 2）"
    CONDITIONS "tests/link/bin_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构/字节 Golden，不设运行断言"
    RESULTS "通过：退出码 0，正例字节与推导值一致、负例诊断码与退出码符合；失败：镜像字节、节顺序、重定位回填、.bss 省略或诊断码与期望不符"
)

tatum_case_descr(
    NAME test_link_script
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 链接脚本解析、表达式求值、布局与 --keep-section（TC-463 / ADR-0279）：注释/数字/模式/赋值语法与 LK031、缺失或重复 ENTRY/SECTIONS、重复输出节、非法 ALIGN、除零与未定义符号 LK032、显式 VMA 对齐与 VMA/LMA 重叠 LK033、32 位溢出 LK008、脚本赋值与强符号冲突 LK004、--keep-section 词干净化与边界符号解析及词干冲突 LK032、脚本平二进制按 LMA 排布"
    CONDITIONS "tests/unit/test_link_script.c 直接编译 src/link 下的非 main 源文件，输入为内存中手工构造的节与脚本文本，不依赖外部工具"
    RESULTS "通过：全部检查通过；失败：解析、表达式、VMA/LMA、符号或诊断码与期望不符，多为脚本布局回归"
)

tatum_case_descr(
    NAME test_link_export
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 导出表与 PE 基址重定位（TC-464 / ADR-0280）：.def 子集解析（LIBRARY/EXPORTS/注释/name=internal/@ordinal/DATA）、未指定序号按最小空闲分配、导出名或序号重复与非法名 LK034、未定义导出符号 LK010、转发导出与格式错误 LK034、.edata 的 IMAGE_EXPORT_DIRECTORY 字段与按名排序的 EAT/ENPT/EORDT/字符串布局、.reloc 的 DIR64 块头/页 RVA/偶奇填充与 PE32 的 HIGHLOW、Characteristics 的 DLL 与 RELOCS_STRIPPED 位及数据目录 0/5"
    CONDITIONS "tests/unit/test_link_export.c 直接编译 src/link 下的非 main 源文件，输入为内存中构造的节、符号与 LinkImage，.def 临时文件写在当前目录后删除，不依赖外部工具"
    RESULTS "通过：全部检查通过；失败：.def 解析、序号分配、.edata/.reloc 字节或诊断码与期望不符"
)

tatum_case_descr(
    NAME link_script_e2e
    GROUP "检查脚本"
    PURPOSE "链接脚本与 --keep-section 端到端（TC-463 / ADR-0279）：用 tatum -f elf64/elf32/win64 现场汇编夹具并链接，逐字节核对高半 VMA 低 LMA 的每节 PT_LOAD、页同余文件偏移、节头顺序、入口与 VMA 重定位、ELF32 脚本、平二进制 AT() 空隙与 VMA 重定位、--keep-section 原名保留与 __start_/__stop_ 边界符号、两次链接一致及负例 LK031/LK032/LK033/LK008/LK009/LK010/LK004"
    CONDITIONS "tests/link/script_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构/字节 Golden 与诊断码断言，不设运行断言"
    RESULTS "通过：退出码 0，正例字节与推导值一致、负例诊断码与退出码符合；失败：ELF/二进制布局、重定位回填、边界符号或诊断码与期望不符"
)

tatum_case_descr(
    NAME reloc_export_e2e
    GROUP "检查脚本"
    PURPOSE "PE ASLR / DLL 导出与 ELF64 PIE / -shared 端到端（TC-464 / ADR-0280）：用 tatum -f win64/win32/elf64 现场汇编夹具并链接，核对 ELF64 -shared 的 ET_DYN/导出 .dynsym（st_value 为基址相对 VMA、st_shndx 映射输出节）/R_X86_64_64 与 RELATIVE/.rela.dyn/DT_SONAME/DT_RELA*、--export 过滤与 --soname 覆盖、-pie 的 e_entry/DF_1_PIE/无 PT_INTERP/仅导入 .dynsym、PE DLL 的 IMAGE_FILE_DLL 与 RELOCS_STRIPPED、.edata 的导出目录与 EAT/ENPT/EORDT、按名排序、序数基与间隙、.reloc 的 DIR64/HIGHLOW 块、数据目录 0/5、PE 两次链接一致，以及负例 LK035/LK034/LK010/LK009；Windows 宿主另加载 DLL 调用导出，Linux 宿主运行静态 PIE"
    CONDITIONS "tests/link/reloc_export_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构断言在所有宿主运行，DLL 加载仅 Windows 宿主、静态 PIE 执行仅 Linux 宿主"
    RESULTS "通过：退出码 0，结构断言与负例诊断码/退出码一致，宿主加载/运行通过；失败：头字段、导出目录、重定位表或诊断码与期望不符"
)

tatum_case_descr(
    NAME data_import_e2e
    GROUP "检查脚本"
    PURPOSE "数据导入端到端（TC-466 / ADR-0283 Slice A）：用 tatum -f elf64/elf32/win64/macho64 现场汇编夹具并链接，核对 PE 的 __imp_<name> 解析到 .idata IAT 槽且不追加 .text 桩（.data 指针等于 IAT 槽 VA、导入名去掉 __imp_ 前缀、无匹配导出报 LK005）、ELF64 的 STT_OBJECT 导入经 .got 槽与 .rela.dyn 的 R_X86_64_GLOB_DAT（槽在文件中为 0、r_offset 为槽 VA、r_info 指向导入 dynsym 索引、GOTPCREL 位移指向槽 VA、dynsym 为 STT_OBJECT）、Mach-O 的 data 导出生成 __DATA,__got 8 字节指针槽与 POINTER 绑定且无 __stubs、PC32 指向槽 VA；负例覆盖 ELF64 直接引用数据符号 LK017、TLS 导入 LK017、ELF32 数据导入 LK017、Mach-O TLS 导出 LK017；Windows 宿主运行 PE 数据导入、Linux 宿主运行 ELF64 数据导入"
    CONDITIONS "tests/link/data_import_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构断言在所有宿主运行，PE 运行仅 Windows 宿主、ELF64 运行仅 Linux 宿主"
    RESULTS "通过：退出码 0，各格式数据导入结构断言与负例诊断码符合；失败：IAT 槽、GLOB_DAT、__got 槽、重定位回填或诊断码与期望不符"
)

tatum_case_descr(
    NAME tls_local_exec_e2e
    GROUP "检查脚本"
    PURPOSE "ELF64 本地执行 TLS 端到端（TC-466 / ADR-0283 Slice B）：用 tatum --syntax nasm -f elf64 现场汇编含 .tdata（8 字节）与 .tbss（16 字节）的夹具，核对目标文件两节均带 SHF_TLS（0x403）、符号为 STT_TLS、.rela.text 含两条 R_X86_64_TPOFF32（23）；链接后的 ELF64 含 PT_TLS（p_vaddr 等于 .tdata VMA、p_filesz=8、p_memsz=24、p_align=8），fs: 绝对寻址字段的 TPOFF32 值为 -24 与 -16；负例覆盖 64 位字段 AS256、ELF32/win64/macho64/omf 的 AS020、非 TLS 目标 LK008、-shared 的 LK035；Linux 宿主运行静态可执行并校验 fs: 相对读取结果（49），有 GNU ld 时交叉核对 PT_TLS 与 TPOFF32 字节"
    CONDITIONS "tests/link/tls_local_exec_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构断言在所有宿主运行，运行与 GNU ld 交叉核对仅 Linux 宿主"
    RESULTS "通过：退出码 0，目标文件/可执行文件的 TLS 标志、重定位值、PT_TLS 与负例诊断码符合；失败：任一字段、TPOFF32 数值或诊断码与期望不符"
)

tatum_case_descr(
    NAME link_coff_comdat_e2e
    GROUP "检查脚本"
    PURPOSE "COFF COMDAT 端到端（TC-462 / ADR-0278 D2）：用 tatum -f win64 汇编带 `section name(comdat=<选择>, leader=<符号>, assoc=<节>)` 声明的对象，交给 tatum-link 逐条核对 COFF COMDAT 选择规则 1-6——nodup 重复报 LK004（退出码 1）、any 丢弃重复段并保留第一份、same_size 同大小成功而不同大小报 LK004、exact 内容相同成功而内容不同报 LK004、largest 保留较大者、assoc 关联节随主 COMDAT 一起丢弃且内容只出现一次；另核对非 COMDAT 重复定义仍报 LK004 与同一输入两次链接逐字节一致"
    CONDITIONS "tests/link/coff_comdat_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做退出码、诊断码与 PE 镜像字节断言，不设运行断言"
    RESULTS "通过：退出码 0，六种选择规则的链接结果与 PE 节字节均与推导值一致；失败：链接退出码、LK004 诊断或 PE 节字节与期望不符"
)

tatum_case_descr(
    NAME test_link_pe
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 PE32+ 布局与写出（TC-308 / P25-M3）：检查 MZ/PE 签名、AMD64 机器、PE32+ magic、入口 RVA、镜像基址、节表与文件偏移，断言两次构建逐字节一致；构造带导出表的假 DLL 验证导入解析、IAT 槽、FF 25 跳转桩与 REL32 重定位；覆盖单条与多条 RUNTIME_FUNCTION 的 SEH .pdata/.xdata（Exception Directory 覆盖全部条目、ADDR32NB 逐字段回填）以及独立 static COFF 库 + short-import 库的双库混合解析"
    CONDITIONS "tests/unit/test_link_pe.c 直接构造 LinkImage 与最小 PE32+ DLL/COFF 库字节，不依赖系统 DLL"
    RESULTS "通过：155 项检查全部通过；失败：头部字段、节偏移、导入表、桩、SEH 条目或重定位不符，多为 PE 布局回归"
)

tatum_case_descr(
    NAME test_link_elf
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 ELF64 ET_REL 读取与静态链接（TC-309）：构造带 PC32/64/32/32S/16/8 重定位的 ET_REL，校验节合并、局部符号唯一名、符号偏移、ET_EXEC 头字段、入口地址与逐字节可复现；GOT 系列重定位报 LK016，非 ET_REL 或非 ELF 报 LK012"
    CONDITIONS "tests/unit/test_link_elf.c 直接编译 src/link 下的非 main 源文件，输入为内存中手工构造的 ELF64 字节，不依赖外部工具"
    RESULTS "通过：全部检查通过；失败：合并偏移、重定位结果、ELF 头或诊断码与期望不符，多为 ELF 读写或布局回归"
)

tatum_case_descr(
    NAME test_link_bin
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 平二进制输出（TC-392 / ADR-0246）：ELF64/ELF32/COFF64 输入下按 .text→.rodata/.rdata→.data→.bss 固定顺序布局、rva==file_off、.bss 不写文件字节、--section-first 顶置与缺失节报 LK009、ADR-0245 边界符号（__bss_start/__bss_end/_end 等）在 binary 下的解析，以及 -e 入口与 LK008 越界门禁"
    CONDITIONS "tests/unit/test_link_bin.c 直接编译 src/link 下的非 main 源文件，输入为内存中手工构造的 ELF64/ELF32/COFF64 字节，不依赖外部工具"
    RESULTS "通过：85 项检查全部通过；失败：节顺序、RVA/文件偏移、.bss 省略、边界符号或诊断码与期望不符，多为平二进制布局回归"
)

tatum_case_descr(
    NAME test_link_elf_dyn
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 ELF64 动态链接（TC-309）：从含 .dynsym 的假 ET_DYN 按名查导出，校验 PLT 桩、.got.plt 槽、.dynsym 条目、.rela.plt 的 JUMP_SLOT、.dynamic 的 DT_NEEDED/DT_STRTAB/DT_SYMTAB/DT_JMPREL/DT_BIND_NOW 与逐字节可复现；缺符号报 LK015，数据符号报 LK017，非法动态库报 LK014"
    CONDITIONS "tests/unit/test_link_elf_dyn.c 构造最小 ET_DYN 与 LinkImage，不依赖系统 libc"
    RESULTS "通过：全部检查通过；失败：动态表内容、PLT 位移或诊断码与期望不符，多为动态链接布局回归"
)

tatum_case_descr(
    NAME test_link_macho
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 Mach-O 64 MH_OBJECT 读取与静态链接（TC-310 / TC-469）：构造带 __text/__data/__bss 与 BRANCH/UNSIGNED 重定位的对象，校验节合并、符号偏移、pcrel 加数归一化、本地节号重定位、MH_EXECUTE 布局、LC_MAIN 入口、ad-hoc 签名的 SuperBlob/CodeDirectory/codeLimit 与首页哈希，以及两次构建逐字节一致；含 zerofill（__bss）时校验 __DATA 的 vmsize 大于 filesize、__LINKEDIT 的 vmaddr 越过 __DATA 的 vmsize 而 fileoff 只按 filesize 前进（__data+5000 B __bss 与仅 100 B __bss 两种布局）；非法头报 LK018、不支持的重定位报 LK021、入口缺失报 LK010"
    CONDITIONS "tests/unit/test_link_macho.c 直接编译 src/link 下的非 main 源文件，输入为内存中手工构造的 Mach-O 字节，不依赖 macOS 工具"
    RESULTS "通过：132 项检查全部通过；失败：合并偏移、重定位结果、布局或签名结构与期望不符，多为 Mach-O 读写或签名布局回归"
)

tatum_case_descr(
    NAME test_link_macho_dyn
    GROUP "单元测试"
    PURPOSE "验证 tatum-link 的 Mach-O 动态链接（TC-310）：从假 MH_DYLIB 的 nlist 按名查导出并区分函数/数据，校验 __stubs 的 FF 25 桩、__got 槽、__stubs 位移、立即绑定 opcodes（ordinal/symbol/type/segment/DO_BIND/DONE）与 LC_LOAD_DYLIB/LC_DYLD_INFO_ONLY；数据符号报 LK017、缺导出报 LK020、非法动态库报 LK019"
    CONDITIONS "tests/unit/test_link_macho_dyn.c 构造最小 MH_DYLIB 与 LinkImage，不依赖系统 libSystem"
    RESULTS "通过：39 项检查全部通过；失败：导出识别、桩/槽字节、绑定 opcodes 或诊断码与期望不符，多为动态链接布局回归"
)

tatum_case_descr(
    NAME link_pe64_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link Windows PE32+ 端到端（TC-308 / TC-369 / TC-371 / TC-372 / P25-M3）：用 tatum -f win64 汇编夹具，链接时从 kernel32.dll 导出表解析 ExitProcess（含显式 -L System32 与裸 -l kernel32.dll），运行产物并断言退出码 42；另验证 MASM PROC FRAME 生成 .pdata/.xdata 与 PE32+ Exception Directory（DataDirectory[3]）及运行时 RtlLookupFunctionEntry，含大栈帧 UWOP_ALLOC_LARGE 与两个 PROC FRAME 的多函数 SEH（Exception Directory 含两条以上条目、两个函数均可查表）；负例覆盖未定义符号 LK005、重复定义 LK004、入口缺失 LK010、选项错误 LK009 与无输入 LK001"
    CONDITIONS "tests/link/pe64_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；仅 Windows 宿主运行，非 Windows 或缺少产物时以 77 退出按跳过处理"
    RESULTS "通过：退出码 0，正例退出码 42 且导入表正确、五条负例的退出码与诊断码符合；失败：产物无法加载、退出码不符或导入表/诊断码与期望不符"
)

tatum_case_descr(
    NAME uefi_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link PE UEFI 子系统端到端（TC-499 / ADR-0299）：用 tatum -f win64 汇编只含 EfiMain（mov rax, EfiMain 与 ret）的对象，不传 -l 分别以 --subsystem efi_application/efi_boot_service_driver/efi_runtime_driver 链接并解析 PE32+ 头——Machine 0x8664、Magic 0x020B、OptionalHeader 0xF0、Subsystem 10/11/12、AddressOfEntryPoint 等于 .text RVA、导入目录与 IAT 目录 RVA/Size 全 0、无 .idata 与 .reloc 节、Characteristics 带 RELOCS_STRIPPED、.text 首字节 48 B8 与 8 字节绝对地址等于 image_base + RVA、无选项与 console/windows 仍为 3/2；--reloc 链接验证 Characteristics 去 RELOCS_STRIPPED、.reloc 目录与节一致、首块 page 0x1000 size 0x0C 一条 offset 0x002 的 DIR64；负例 efi_unknown 与 ELF64 输入 + efi_application 均报 LK009 退出码 2"
    CONDITIONS "tests/link/uefi_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构与字节断言，不设运行断言，缺少产物时以 77 退出"
    RESULTS "通过：退出码 0，PE32+ 头字段、零导入目录、重定位表与负例诊断码均符合；失败：Subsystem、入口、导入目录、Characteristics、.reloc 字节或诊断码与期望不符"
)

tatum_case_descr(
    NAME elf64_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link ELF64 端到端（TC-309 / TC-382 / TC-393）：用 tatum -f elf64 汇编夹具并静态链接，所有宿主检查 ET_EXEC、无 PT_INTERP、两次链接逐字节一致；Linux 宿主追加运行并断言退出码 42、以 -l c 动态链接 glibc 检查 PT_INTERP/PT_DYNAMIC、动态节与 DT_NEEDED 的 libc 以及 LK014。所有宿主还覆盖高半核 --image-base 与 --lma-base（默认 p_paddr == p_vaddr；显式 LMA 时 PT_LOAD p_paddr = lma_base + 段偏移而 p_vaddr 保持高半核；非 PT_LOAD 头不变）；负例覆盖未定义符号 LK005、入口缺失 LK010、--subsystem 误用 LK009、格式混用 LK013、损坏 ELF 头 LK012、基址/LMA 越过位宽 LK008 与 --lma-base 非法数值/动态 ELF/非 ELF 输出的 LK009。另以 -g/--emit-symtab 验证静态 ELF64 产物含 .symtab/.strtab 与非 alloc .debug_* 节、_start 符号携带最终 VMA 且 DW_AT_low_pc/DW_LNE_set_address/aranges 已回填；负例 -g 配 -l/ELF32/PE/--oformat=binary 报 LK009。TC-528 / BUG-093：未对齐 3 字节 .data 后接 8 字节对齐 NOBITS .bss 的最小布局，默认与 -g 链接都成功且节头表、非 NOBITS 节内容不越界不重叠（NOBITS 不向文件流填充），-g 产物 .debug_*/.symtab/.strtab 齐备"
    CONDITIONS "tests/link/elf64_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；全部宿主的 ELF/PE 夹具由 tatum 现场汇编，结构断言与 -g 结构断言/负例门禁所有宿主运行，运行产物与 glibc 动态链接仅 Linux"
    RESULTS "通过：退出码 0，静态与动态产物结构与动态表正确、裸机基址/LMA 与各负例的诊断码符合、-g 产物符号表与 .debug_* 重定位回填正确、含 .bss 布局的默认与 -g 产物节头自洽（Linux 追加运行退出码 42）；失败：产物结构、p_paddr、符号表/.debug_*、节头偏移或诊断码与期望不符"
)

tatum_case_descr(
    NAME macho64_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link macOS Mach-O 64 端到端（TC-310 / TC-469）：用 tatum -f macho64 汇编夹具并链接为 MH_EXECUTE，所有宿主解析头、__PAGEZERO/__TEXT/__DATA/__LINKEDIT、LC_MAIN、LC_BUILD_VERSION、LC_LOAD_DYLINKER 与 LC_CODE_SIGNATURE，校验 ad-hoc 签名 SuperBlob、CodeDirectory 的 codeLimit/页哈希与特殊槽，且 __LINKEDIT 的 vmaddr 页对齐并不落入 __TEXT/__DATA 的 vmsize 范围、fileoff 紧跟 __DATA 的 filesize；含 __bss 的静态夹具（仅 100 B zerofill 与 __data+5000 B __bss）做同样的结构校验；macOS 上追加 -l system 动态产物的 __stubs/__got、LC_LOAD_DYLIB、LC_DYLD_INFO_ONLY 立即绑定 opcodes，并运行静态（含两个 __bss 夹具）与动态产物断言退出码 42"
    CONDITIONS "tests/link/macho64_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构检查所有宿主运行，运行断言仅 macOS，非 macOS 以 77 退出按跳过处理"
    RESULTS "通过：退出码 0（macOS）或 77（非 macOS，结构检查已通过），静态/含 __bss 静态/动态结构正确且运行退出码 42；失败：结构、签名、绑定或退出码与期望不符"
)

tatum_case_descr(
    NAME macho_symtab_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link -g Mach-O 原生符号表（TC-521 / ADR-0306，TC-522 / ADR-0307）：用 tatum -f macho64 汇编夹具并链接；静态镜像（-g 汇编）解析 LC_SYMTAB/nlist_64、字符串表、LC_DYSYMTAB、__LINKEDIT 边界与重算的 ad-hoc 签名，核对 N_SECT 符号 n_type/n_sect/n_value 与节内偏移；动态镜像（-g -l system，extern _exit）追加核对 LC_DYLD_INFO_ONLY 绑定 opcode 含 _exit、尾部 N_UNDF|N_EXT 条目（n_sect 0、n_desc 0x0100 库号 1、n_value 0）与 LC_DYSYMTAB iundefsym/nundefsym 分段；负例仅 binary 输出 -g 报 LK009，无 -g 的静态与动态镜像 LC_SYMTAB/LC_DYSYMTAB 均保持全零；macOS 追加运行退出码 42、otool -l/-tV 与 --disasm-symbols 标签对照及动态镜像 nm -u"
    CONDITIONS "tests/link/macho_symtab_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构检查所有宿主运行，运行、otool 与 nm 对照仅 macOS"
    RESULTS "通过：退出码 0，符号表结构、地址与负例诊断均符合 ADR-0306/ADR-0307；失败：符号缺失/地址或库号错误、LC_DYSYMTAB 计数不符、签名或 __LINKEDIT 越界、LK009 缺失或默认符号表非零"
)

tatum_case_descr(
    NAME link_pe32_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link Windows PE32 端到端（TC-311）：用 tatum -f win32 汇编夹具，链接时从 kernel32.dll 导出表解析 ExitProcess，校验 PE32 可选头（0x10B/0xE0）、i386 机器、BaseOfData、4 字节 ILT/IAT 与 FF 25 绝对桩，运行产物断言退出码 42；负例覆盖未定义符号 LK005、入口缺失 LK010、32 位基址越界 LK009 与 32/64 位混链 LK023"
    CONDITIONS "tests/link/pe32_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构检查所有宿主运行，运行断言仅 Windows，非 Windows 以 77 退出按跳过处理"
    RESULTS "通过：退出码 0（Windows）或 77（非 Windows，结构检查已通过），产物退出码 42 且头部/导入槽正确；失败：结构、桩字节、运行退出码或诊断码与期望不符"
)

tatum_case_descr(
    NAME elf32_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link Linux ELF32 端到端（TC-311）：用 tatum -f elf32 汇编夹具并链接为 ELFCLASS32/EM_386/ET_EXEC，校验 32 位程序头与节头、R_386_32 绝对地址与 R_386_PC32 相对调用的回填结果、两次链接逐字节一致；Linux 上运行静态产物断言退出码 42；找到 i386 glibc 与解释器时追加 -l c 动态链接，校验 .rel.plt/DT_PLTREL=DT_REL/DT_NEEDED 并运行；负例覆盖 LK005/LK010/LK023/LK012/LK014"
    CONDITIONS "tests/link/elf32_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；结构检查所有宿主运行，静态运行仅 Linux，动态运行仅在有 i386 glibc 与解释器时执行，非 Linux 以 77 退出按跳过处理"
    RESULTS "通过：退出码 0（Linux）或 77（非 Linux，结构检查已通过），静态/动态结构与重定位结果正确、运行退出码 42；失败：结构、重定位、动态表、运行退出码或诊断码与期望不符"
)

tatum_case_descr(
    NAME macho32_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-link Mach-O 32 端到端（TC-311）：用 tatum -f macho32 汇编夹具并链接为 MH_MAGIC/CPU_TYPE_I386/MH_EXECUTE，解析 32 位 LC_SEGMENT、段与节地址、LC_MAIN 入口文件偏移，校验 __text 中的绝对地址与 PC 相对调用回填、两次链接逐字节一致；-l system 在无 32 位 libSystem 的宿主上应报 LK019；负例覆盖 LK005/LK010/LK023"
    CONDITIONS "tests/link/macho32_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；现代 macOS 无 i386 运行时，所有宿主只做结构 Golden，不设运行断言"
    RESULTS "通过：退出码 0，头/段/节/LC_MAIN 与重定位结果正确、动态库缺失报 LK019；失败：结构、重定位、诊断码或可复现性与期望不符"
)

tatum_case_descr(
    NAME masm_pp_e2e
    GROUP "检查脚本"
    PURPOSE "MASM 方言预处理器端到端（TC-328 / ADR-0231 B3）：用 --syntax masm 汇编夹具并逐字节比对手工推导的产物，覆盖宏的命名形参与默认值、VARARG、LOCAL 唯一名、`&` 连接、IF/ELSEIF/IFDEF/IFE、REPT/IRP/IRPC、TEXTEQU/CATSTR/SIZESTR/INSTR 与 INCLUDE；负例断言 AS286（.ERR 族）、AS287（:REQ 缺实参、实参过多、未闭合 MACRO/IF、孤立 ENDM）、AS288（条件表达式非常量）"
    CONDITIONS "tests/masm/masm_pp_e2e.py --tatum <构建目录>/tatum；所有宿主同口径，无外部依赖"
    RESULTS "通过：退出码 0，8 个正例字节与推导值一致、8 个负例诊断码相符；失败：展开文本、字节序列或诊断码与期望不符"
)

tatum_case_descr(
    NAME dos_omf_e2e    GROUP "检查脚本"
    PURPOSE "tatum-link 16 位 DOS OMF/MZ 端到端（TC-312 / TC-317 / TC-318 / ADR-0223）：用 tatum -f omf 汇编两个模块并链接为 MZ，校验 OMF 记录序列与校验和、MZ 头（MZ/页数/minalloc/SS:SP/CS:IP）与镜像中的 16 位偏移和近调用回填；.COM 校验文件即装入映像；组、公共符号与唯一组并入 DGROUP（D12）；LIDATA 夹具以 times 重复串断言 0xA2 记录与展开镜像（D13）；Python 打包 Microsoft Library 后用 -l/-L 链接，断言与直接传多个 .obj 逐字节相同、未引用成员不进入镜像（D14）；负例覆盖 LK010/LK005/LK028/LK024/LK029/LK030；找到 NASM 时追加 nasm -f obj 互操作"
    CONDITIONS "tests/link/dos_omf_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主只做结构 Golden（无 DOS 运行环境），NASM 缺失时只跳过互操作子项"
    RESULTS "通过：退出码 0，记录结构、MZ/COM 布局、库按需拉取与回填值正确，负例诊断码相符；失败：记录校验、头字段、回填偏移、库字典或诊断码与期望不符"
)

tatum_case_descr(
    NAME omf32_writer
    GROUP "检查脚本"
    PURPOSE "tatum -f omf 的 32 位 writer（TC-319 / ADR-0224）：用 bits 32 夹具校验 SEGDEF 的 P 位与 0x98/0x99、PUBDEF 的 0x90/0x91、LEDATA 的 0xA0/0xA1、LIDATA 的 0xA2/0xA3、FIXUPP 的 0x9D（LOC=9）与 MODEND 0x8B，并与 nasm -f obj 的 use32 产物做节/符号/数据/外部 FIXUPP 语义对拍；负例覆盖 bits 64 的 AS283、16 位段超 64 KiB 的 OB004、8/64 位重定位的 AS020；NASM 缺失时只跑结构 Golden"
    CONDITIONS "tests/link/omf32_writer.py --tatum <构建目录>/tatum；NASM 缺失时跳过语义对拍子项"
    RESULTS "通过：退出码 0，记录形状、校验和、32 位字段与 NASM 语义一致，负例诊断码相符；失败：记录类型/宽度、字段值、校验和或语义比较与期望不符"
)

tatum_case_descr(
    NAME omf32_link
    GROUP "检查脚本"
    PURPOSE "tatum-link 32 位 OMF → PE32（TC-320 / ADR-0225）：用 tatum -f omf 的 OMF-386 夹具（P 位、0x9D、0x8B）链接为 PE32，校验机器类型、PE32 可选头、入口/镜像基址/子系统、.text/.data/.idata 节表、导入描述符、4 字节 IAT 槽与 FF 25 绝对桩；用 Python 构造的最小 PE32 DLL 校验 -l 的 .dll 后缀识别与 .lib 静态库按需拉取，两次链接逐字节一致；NASM 存在时追加 nasm -f obj 的 use32 互操作；Windows 宿主追加 kernel32 真实导入并运行断言退出码；负例覆盖 LK009（.com/--dynamic-linker）、LK023（16/32 混链）、LK025（同模块混位宽节、32 位 LOC=1）、LK029/LK006/LK010"
    CONDITIONS "tests/link/omf32_link.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link；所有宿主做结构 Golden，Windows 追加运行断言，NASM 缺失时只跳过互操作子项"
    RESULTS "通过：退出码 0，PE32 头/节/导入/IAT 桩与静态库回填正确、两次链接一致，负例诊断码相符；失败：头字段、节属性、导入表、调用回填、可复现性、运行退出码或诊断码与期望不符"
)

tatum_case_descr(
    NAME nasm_diff_8086
    GROUP "检查脚本"
    PURPOSE "8086 形式级对拍：对 286 条代表写法（SDM 的 8086 opcode 行 + 16 位寻址全组合 + 186 专有形式的门控反例），在 bits 16 + cpu 8086 下分别用 Tatum 与 NASM 3.02 汇编并逐字节比较，按脚本内的期望标签判定——same（必须逐字节相同）、bytes（同长不同字节的等价编码）、len（缺短编码形式，已知缺口）、tatum_err/nasm_err（单侧拒绝）、both_err（两侧都拒绝的门控反例）"
    CONDITIONS "tests/compare_nasm/nasm_diff.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时文件写系统临时目录"
    RESULTS "通过：退出码 0，每条用例的实际类别与 EXPECT 表登记的一致（未登记者默认 same）；失败：某用例类别与登记不符（编码行为漂移，或缺口修掉后忘了同步标签），stderr 给出源码写法、实际/期望类别与两侧字节"
)

tatum_case_descr(
    NAME nasm_syntax_matrix
    GROUP "检查脚本"
    PURPOSE "NASM 方言逐条对照：对 2200 条 NASM 写法（覆盖 ADR-0074 D2 的词法规则与 D3 的伪指令，外加 struc 一族、括号分组、NOTBASE 的 base/index 互换、VEX 可省略操作数、整型数据伪指令里的浮点字面量、方括号伪指令、[absolute] 绝对空间、[list] 清单开关、[warning] 警告开关与 [map] 映射），分别用 nasm 3.02 与 tatum --syntax=nasm 各编一次 -f bin 并逐字节比较，按脚本内的 EXPECT 表判定类别——same（两边通过且字节相同）、nasm_err（两边都必须拒绝）、gap:<原因>（NASM 通过而 Tatum 拒绝，原因对应 ADR-0074 §4.2 的登记项）、diff:<原因>（两边都通过但字节不同）"
    CONDITIONS "tests/compare_nasm/nasm_syntax_matrix.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时文件写系统临时目录"
    RESULTS "通过：退出码 0，每条用例的实际类别与 EXPECT 登记一致（当前 2200 条：NASM 通过 2089 条、逐字节相同 2041 条、其余 111 条为 nasm_err、48 条登记为已知缺口或字节差）；失败：某条实际类别与登记不符（编码行为漂移，或缺口修掉后忘了同步标签），输出给出用例名、实际/期望类别与两侧诊断首行"
)

tatum_case_descr(
    NAME nasm_macro_matrix
    GROUP "检查脚本"
    PURPOSE "NASM 宏/预处理器逐条对照：对 155 条用例（按 NASM 3.02 手册第 5 章预处理器的 5.1–5.14 节、第 6 章标准宏、第 7 章标准宏包分节），分别用 nasm 3.02 与 tatum --syntax=nasm 各编一次 -f bin 并逐字节比较，按脚本内的 EXPECT 表判定类别——same（两边通过且字节相同）、nasm_err（两边都必须拒绝）、gap:<原因>（NASM 通过而 Tatum 拒绝）、diff:<原因>（两边都通过但字节不同，属静默偏差，比 gap 危险）"
    CONDITIONS "tests/compare_nasm/nasm_macro_matrix.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时文件写系统临时目录；需要环境变量的两条用例（%env、%!ENV）由脚本自行设置 PROBE_ENV"
    RESULTS "通过：退出码 0，每条用例的实际类别与 EXPECT 登记一致（TC-116 后共 176 条：166 条逐字节相同、0 条登记为静默字节差、8 条登记为 Tatum 拒收、2 条 nasm_err，缺口分块见 docs/comparison/nasm-macro-gap-2026-11.md）；失败：某条实际类别与登记不符（宏层行为漂移，或缺口修掉后忘了同步标签），输出给出章节、用例名、实际/期望类别与两侧诊断首行，并按章节打印缺口计数"
)

tatum_case_descr(
    NAME nasm_struct_layout
    GROUP "检查脚本"
    PURPOSE "原生 #struct 布局对拍（ADR-0276 / TC-458）：同一份记录布局分别用原生 #struct、NASM struc 与 MASM STRUCT 表达，逐字段比较偏移与大小。packed 用例与 NASM 的 struc（不填充）同口径，自然对齐用例与 MASM 的 STRUCT（成员自然对齐）同口径；NASM 腿逐字节比较产物，MASM 腿用 .err 断言偏移与大小"
    CONDITIONS "tests/compare_nasm/nasm_struct_layout.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm / NASM_EXE 指定，未找到 NASM 时以 77 退出按跳过处理；MASM 腿需要 ML64_EXE，缺失时该腿跳过。脚本为只读对拍，临时文件写系统临时目录"
    RESULTS "通过：退出码 0，6 条用例的原生产物字节与期望一致，NASM 腿逐字节相同（MASM 腿在有 ML64_EXE 时断言通过）；失败：某条用例的偏移或大小与期望不符，输出给出用例名、实际字节与期望字节"
)

tatum_case_descr(
    NAME nasm_corpus_syntax
    GROUP "检查脚本"
    PURPOSE "语料端到端对拍（ADR-0074 §5.2）：把入库的 NASM 语料 libjpeg-turbo SIMD 的 91 个 .asm 直接交给 tatum --syntax=nasm 汇编（按子目录给 elf32/elf64 与预定义宏），产物按 SHF_ALLOC PROGBITS 节字节与 nasm 3.02 同参数产物逐字节比较。nasm 自己也编不过的 20 个片段文件不进分母，剩下 71 个为 eligible；仍挂着的已知缺口登记在脚本的 KNOWN_GAP 里（TC-109 后已清空，机制保留），缺口补上而条目没删也算失败"
    CONDITIONS "tools/e2e/nasm_syntax_corpus.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 或语料目录缺失时以 77 退出按跳过处理。脚本为只读对拍，临时文件写系统临时目录，单次约 1 分钟"
    RESULTS "通过：退出码 0，eligible 的每个文件要么逐字节相同、要么在 KNOWN_GAP 里登记（当前 71/71 逐字节相同）；失败：出现未登记的文件失败（Tatum 报错、节集合不同或字节不同），或某文件已能编过却仍登记为缺口，输出给出文件名、诊断码与首个错误"
)

tatum_case_descr(
    NAME iced_check_8086
    GROUP "检查脚本"
    PURPOSE "8086 解码回读：对 nasm_diff.py 同一套 286 条写法，用 iced-x86 1.22.0 把 Tatum 产出的字节按 16 位反汇编，核对四条判据——解码长度之和等于代码长度（无残留/越界字节）、解出且仅解出一条指令（含 rep/lock 前缀的写法也算一条）、助记符与源码一致（别名归一：sal/shl、jz/je、retn/ret、loopz/loope 等）、源码写出的通用寄存器出现在解码结果里（用于抓「写 16 位、编 32 位」一类静默降级，BUG-012 即此法发现）"
    CONDITIONS "tests/compare_nasm/iced_check.py --tatum <构建目录>/tatum；需要 Python 包 iced-x86（pip install iced-x86），未安装时以 77 退出按跳过处理；Tatum 报错的写法（已知缺口）跳过不判"
    RESULTS "通过：退出码 0，266 例（另 20 例因 Tatum 报错跳过）全部满足四条判据；失败：某例字节无法按 16 位解完、解出多条指令、助记符不符或寄存器宽度被改，输出给出源码写法、实际字节与解码文本"
)

tatum_case_descr(
    NAME bochs_diff
    GROUP "检查脚本"
    PURPOSE "Optional black-box differential check between tatum-dbg and a local Bochs binary on 16-bit real-mode snippets (ADR-0324 M1 / TC-554): compares final GPRs (AX/BX/CX/DX/BP/SI/DI/IP) and arithmetic status flags (CF/PF/AF/ZF/SF/OF, mask 0x08D5)."
    CONDITIONS "tests/compare_bochs/bochs_diff.py --tatum <build>/tatum --tatum-dbg <build>/tatum-dbg; requires Bochs plus BIOS-bochs-latest and VGABIOS-lgpl-latest.bin (exits 77 SKIP when absent)."
    RESULTS "Pass: exit 0 and all snippets match Bochs; fail: exit 1 with per-case register/flag mismatches on stderr."
)

tatum_case_descr(
    NAME win64_coff_struct
    GROUP "检查脚本"
    PURPOSE "COFF（win64）结构对拍：5 个用例（call+绝对寻址+全局符号、数据节 64 位重定位、三节含 bss、符号 type 的 function/object、NASM 方言 global add:function）分别用 tatum -f win64 与 NASM 3.02 -f win64 产出 .obj，解析后比较三张表——同名节的字节序列（.bss 比大小）、重定位四元组 (目标节名, offset, COFF 类型, 目标符号名)、全局符号集合 (名字, 所在节名, 值, Type)。不比整文件：NASM 写 TimeDateStamp 与记录绝对路径的 .file 符号，逐字节不可比（ADR-0045 D5）。type 用例两侧源不同（Tatum 写 type f function，NASM 写 global f:function，ADR-0046），TC-125 用例两侧都用 --syntax=nasm 的 global add:function 并断言 COFF Type=0x20（ADR-0089）"
    CONDITIONS "tests/compare_nasm/coff_struct.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时目录写系统临时文件"
    RESULTS "通过：退出码 0，5 个用例的节/重定位/全局符号均与 NASM 一致；失败：某用例的节字节、重定位四元组或全局符号集合不同，stderr 给出用例名、两侧字节与两侧表项")

tatum_case_descr(
    NAME macho64_struct
    GROUP "检查脚本"
    PURPOSE "Mach-O（macho64）结构对拍：3 个用例（call+rip 相对+数据 64 位重定位+bss、四节含本地符号与长符号名、符号 type 的 function/object）分别用 tatum -f macho64 与 NASM 3.02 -f macho64 产出 .o，解析后比较四组事实——头字段（magic/cputype/cpusubtype/filetype/ncmds/sizeofcmds）、单个无名段的 vmaddr/maxprot/initprot、节的 (sectname, segname, size, flags, 字节)、重定位集合 (节名, 节内 offset, pcrel, length, extern, type, 目标符号名)、符号集合 (名字, n_type, 节名, 节内 value)。不比 addr/offset/align/vmsize/filesize 与重定位顺序：Tatum 按节对齐上抬偏移并在文件填零、重定位按 addr 升序，NASM 的 align 恒 0、重定位按创建顺序（ADR-0047 D6 三条刻意差异）。类型用例两侧源不同：Tatum 写 type f function，NASM 的 macho64 无符号类型语法，断言的是 type 不产生字节（ADR-0047 D3）"
    CONDITIONS "tests/compare_nasm/macho_struct.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时目录写系统临时文件"
    RESULTS "通过：退出码 0，3 个用例的段/节/重定位/符号均与 NASM 一致；失败：某用例的头字段、节字节或大小、flags、重定位集合、符号集合不同，stderr 给出用例名与两侧表项")

tatum_case_descr(
    NAME obj32_struct
    GROUP "检查脚本"
    PURPOSE "32 位三格式（elf32/win32/macho32）结构对拍：6 个用例（call+绝对寻址+数据重定位+bss、四节含本地符号与长符号名、窄字段重定位 16/8 位、符号 type 的 function/object、NASM 方言 global add:function、NASM 方言 wrt ..gotpc）分别用 tatum -f elf32/-f win32/-f macho32 与 NASM 3.02 同格式产出对象文件，解析后比较四组事实——格式标识（e_machine / Machine / cputype+cpusubtype+filetype 与结构尺寸）、节的 (名字, 大小, 屏蔽重定位字段后的字节) 集合、重定位集合 (节名, 字段偏移, 归一成 abs32/pc32/gotpc/abs16/abs8 的语义类型, 目标)，其中已定义目标折成「所在节 + 节内有效偏移＝符号值+字段值」、未定义目标比符号名，以及符号集合 (名字, 绑定, 所在节, 节内值)。TC-125 的 ELF32 用例还比较 st_info 类型位 0x12；TC-126 的用例钉住 ELF32 的 R_386_GOTPC，win32 与 macho32 两侧都拒（wrt ..gotpc 非 ELF）。不比 align、节文件偏移、Mach-O 的 addr 与节 flags 的 LOC/EXT_RELOC 两位、COFF 的节 flags 与 TimeDateStamp/元符号：ELF32 的 REL 把加数写进字段、NASM 的 macho32 把 pc 相对位移写成 0−指令末尾，两者链接语义等价但字节不同（ADR-0048 D8）。win32 的 16/8 位重定位用例两侧都必须报错（ADR-0048 D5）"
    CONDITIONS "tests/compare_nasm/obj32_struct.py --tatum <构建目录>/tatum；NASM 从 PATH 找或 --nasm 指定；未找到 NASM 时以 77 退出按跳过处理。脚本为只读对拍，临时目录写系统临时文件"
    RESULTS "通过：退出码 0，6 个用例 × 3 格式的结构与 NASM 一致；失败：某组合的格式字段、节字节或大小、重定位集合、符号集合不同，或本应报错的 win32 窄重定位意外成功，stderr 给出「用例名 / 格式」与两侧表项")

tatum_case_descr(
    NAME check_docs
    GROUP "检查脚本"
    PURPOSE "校验文档框架一致性：AGENTS.md 与 docs 下受控文档的 frontmatter 字段完整且取值合法、doc_id 全局唯一、ADR 文件名与 adr_id 一致且编号从 0001 起连续、adr/README.md 索引覆盖全部 ADR、相对 Markdown 链接目标存在、docs/index.md 登记全部根级文档；并自检校验逻辑能检出注入的错误（缺字段、adr_id 不一致、坏链、ADR 编号缺号）"
    CONDITIONS "tests/check_docs.py --selftest，只读检查仓库文档并在临时目录构造最小仓库做负例自检；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0，输出 check_docs OK 与 selftest 4/4；失败：存在 frontmatter、编号、索引或链接问题，或自检未能检出注入的错误（说明校验逻辑失效）")

tatum_case_descr(
    NAME mirror_parity
    GROUP "检查脚本"
    PURPOSE "中文镜像 frontmatter 版本对齐（TC-417 / document-versioning.md §4）：遍历 docs/ 下每份英文受控文档（不含 zh-Hans/ 与 superpowers/），比较其 docs/zh-Hans/ 镜像的 version 与 last_reviewed——两者逐字相同记为 aligned；不一致且 version 不高于英文源时，只有在 tests/zh_hans_mirror_baseline.txt 中登记过的条目才算通过，未登记的判错；镜像 version 高于英文源（数值更大）永远判错，即使在基线中也不例外；缺少镜像只打印警告不判错"
    CONDITIONS "tests/check_docs.py --mirror-parity；只读检查仓库文档与基线文件 tests/zh_hans_mirror_baseline.txt，无外部依赖；CTest 在找到 Python 解释器时注册，未找到则跳过"
    RESULTS "通过：退出码 0，输出 check_mirror_parity 摘要（对齐对数 / 落后于基线的对数 / 超前的对数）与缺少镜像的警告行；失败：存在未登记在基线中的版本不一致，或镜像 version 超前英文源，stderr 列出每对文件名与两侧 version/last_reviewed")

tatum_case_descr(
    NAME container_formats_e2e
    GROUP "检查脚本"
    PURPOSE "tatum --disasm 容器格式自动识别端到端（TC-517 / ADR-0304）：用 tatum -f macho64/elf64/win64 现场汇编最小 .text 夹具并用 tatum-link 链接成可执行文件，核对自动识别魔数与类后以 64 位宽度反汇编代码节（目标文件的指令序列恰为 nop/mov eax/mov+ret 且地址连续、可执行文件用容器虚拟地址、不把头魔数解成 iret/cli、不产生 DS001/DS002 头字节告警）；显式 --disasm-bits 32 与 --base 0x100 保持 flat 语义（32 位 / 16 位地址列）；--disasm-flat 缺 --disasm 报 CL006 退 2、帮助文本列出 --disasm-flat；以 Mach-O 魔数开头的裸二进制在 --disasm-flat 下走 flat 解码且畸形容器安全回落；无魔数裸二进制仍按 16 位 flat 缺省解码"
    CONDITIONS "tests/disasm/container_formats.py --tatum <构建目录>/tatum --tatum-link <构建目录>/tatum-link；临时目录现场汇编与链接，无外部依赖，所有宿主同口径"
    RESULTS "通过：退出码 0，三种容器的对象与可执行文件指令/地址、flat 兼容与覆盖、CLI 契约与畸形回落均符合；失败：把容器头当 16 位指令解码、位宽或虚拟地址错误、代码节缺失、--disasm-flat 未生效、CL006 缺失或畸形容器崩溃"
)

tatum_case_descr(
    NAME disasm_symbols_e2e
    GROUP "检查脚本"
    PURPOSE "tatum --disasm --disasm-symbols 可选符号标签端到端（TC-520 / ADR-0305，TC-523 / ADR-0308）：用 tatum -f macho64/elf64/win64 现场汇编含 _start/helper/gval 的多符号夹具，核对可执行代码段符号输出 ADDR NAME: 标签行（数据符号不输出、按地址排序去重、标签紧邻同址指令前），去掉标签行后默认输出与带选项输出逐字节一致；无导出的链接产物无标签行；PE 侧用 tatum-link -shared --export/--def 生成 PE32+ 与 PE32 DLL，核对具名导出成为标签（数据导出被过滤、别名共享同址且按名排序、标签紧邻同址指令前）、导出目录 RVA 越界时静默无标签；tatum -f win64 -g + tatum-link -g 生成的无导出 PE 镜像核对 .debug$S 的 CodeView S_LABEL32 成为标签（COFF 符号表与导出目录均为空、数据符号不输出、去掉标签行后与默认输出一致、无 -g 对照镜像无标签、签名损坏或记录长度截断时静默无标签且退 0；TC-524 / ADR-0309）；--disasm-symbols 缺 --disasm 报 CL006 退 2、--help 列出该选项、--disasm-flat 下无标签、Mach-O LC_SYMTAB symoff 越界时安全忽略；macOS 上与 otool -tV 首个标签地址对照"
    CONDITIONS "tests/disasm/symbol_labels.py --tatum <构建目录>/tatum --tatum-link <构建目录>/tatum-link --real-macho <构建目录>/tatum；临时目录现场汇编与链接（PE 导出用 .def 临时文件，-g 镜像用 tatum -f win64 -g 与 tatum-link -g），无外部依赖（otool 对照仅 macOS 可用时执行）"
    RESULTS "通过：退出码 0，标签行位置/顺序/过滤（含 PE 导出目录具名导出来源与 PE CodeView .debug$S S_LABEL32 来源）、默认输出不变、CLI 契约与畸形符号表/导出目录/.debug$S 容错均符合；失败：缺少标签、数据符号或转发导出泄露、改动指令行、flat 模式仍输出标签、CL006 缺失或畸形符号表/导出目录崩溃"
)

tatum_case_descr(
    NAME explain_e2e
    GROUP "检查脚本"
    PURPOSE "tatum --explain / --explain-bytes 单指令编码解剖端到端（TC-527 / ADR-0310）：文本模式经内存汇编管线逐字核对解剖报告块（text/bits/length/fields/cpu 行；legacy opcode+imm32、bits 指令 + REX reg,reg、VEX、EVEX {k1}{z}+SIB+disp8xN 与 cpu: avx512f 门控行、XOP m=8），字节模式用 --disasm-bits 解码十六进制并核对同块（EVEX 往返、16 位缺省 opcode+imm16、REX reg,reg）；失败契约：缺参数 CL011、双模式/与 --disasm 或 -o 或位置参数联用 CL006、非法 hex 与空串 CL026、尾随字节 CL027、多条或零条指令 CL028、字节无匹配形式 CL029、文本汇编错误保留 AS121 且退 2；--help 列出两个选项；--disasm 默认输出回归不变"
    CONDITIONS "tests/cli/explain_e2e.py --tatum <构建目录>/tatum；期望字节串与 cpu 行来自本仓汇编器实测探针与 insns.dat/cpus.dat 数据行（mov B8/o+id feat -、vmovaps VEX 行 feat avx、$fma231ps EVEX 行 feat avx512f、vprotb XOP 行 feat xop），临时目录运行，无外部依赖"
    RESULTS "通过：退出码 0，全部解剖块逐字节一致且失败路径各自命中指定期望码并退 2；失败：报告块与期望不符、期望码缺失、退出码不符或 --disasm 默认输出被改动"
)

tatum_case_descr(
    NAME audit_e2e
    GROUP "检查脚本"
    PURPOSE "tatum --report-isa / --target-cpu 最小 ISA 审计报告端到端（TC-531 / ADR-0311）：报告式模式经内存汇编管线逐字核对审计块（source/statements/isa/min-profile 行；门控与 no-data-row 未决桶计数、SSE/AVX2/SHA 并集、子集最小覆盖型号 8086/haswell/excavator/silvermont/goldmont-plus/zen）、--target-cpu core2 违规行带源行号（AVX2 与 SHA 越界指令按源码顺序列出）、连续两次运行逐字节一致、纯指令文件为空集时 isa: none 且 min-profile: 8086；失败契约：--target-cpu 缺 --report-isa CL030、缺参数 CL011、未知型号 CL031、与 --disasm/-o/--explain 联用 CL006、汇编错误保留 AS121 且不打印报告并退 2；--help 列出两个选项；不带选项的正常汇编回归不变"
    CONDITIONS "tests/cli/audit_e2e.py --tatum <构建目录>/tatum；期望并集与 min-profile 行来自本仓汇编器实测探针与 insns.dat feat 列、cpus.dat 型号闭包（movaps feat sse、vpbroadcastd ymm feat avx2、sha1msg1 feat sha、in/out 手写家族无数据行），临时目录运行，无外部依赖"
    RESULTS "通过：退出码 0，审计块逐字节一致且失败路径各自命中指定期望码并退 2；失败：报告块与期望不符、期望码缺失、退出码不符、报告不确定或正常汇编输出被改动"
)

tatum_case_descr(
    NAME version_e2e
    GROUP "检查脚本"
    PURPOSE "工具链版本标识端到端（TC-532 / ADR-0312）：六个面向用户的二进制（tatum / tatum-dbg / tatum-link / tatum-ar / tatum-nm / tatum-objdump）的 --version 输出单行 `<tool> <X.Y.Z>[+g<rev12>][.dirty]`、退出码 0、stderr 为空，tatum 与 tatum-dbg 的 -V 与 --version 相同，六者 --help 首行与各自身份行一致且含 usage 行；tatum 的 -V/--version 立即生效不解析其后非法选项；声明版本运行时取自 CMakeLists.txt 与 CHANGELOG.md 且两者一致；tools/version.py --check 输出 OK version、--print 与二进制身份逐字一致、--header 写入（内容不变时不改 mtime、过期重写）且宏 TATUM_VERSION/TATUM_REVISION/TATUM_DIRTY 与身份行一致"
    CONDITIONS "tests/cli/version_e2e.py --tatum <构建目录>/tatum；同名二进制取自同一 bin 目录；期望版本运行时从 CMakeLists.txt 与 CHANGELOG.md 解析（不硬编码），临时目录验证 --header，无外部依赖"
    RESULTS "通过：退出码 0，五工具身份行与 --help 首行、version.py 三模式全部符合；失败：任一身份行格式/版本不符、stderr 非空、--help 首行不一致、声明版本不一致、--header 重写语义或宏不符"
)

tatum_case_descr(
    NAME nm_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-nm ELF64 符号表列印端到端（TC-416 / ADR-0262 Phase 1）：用 tatum -f elf64 现场汇编夹具（.text/.data/.rodata/.bss 四类节的全局与本地符号、未定义外部符号），由 tatum-nm 列印符号表并逐字节比对 GNU nm 兼容的 `address [size] type name` 布局与类型字母映射（T/t 文本、D/d 数据、R/r 只读、B/b 零段、U 未定义）；断言五种模式——默认按名字典序、-n 按地址升序且未定义殿后、-g 仅全局/外部、-u 仅未定义、-S 追加大小列（仅已定义符号打印大小、未定义符号无大小），以及缺失输入的退出码 1 + stderr 诊断（INV-07）；TC-466 / ADR-0283 Slice D 段覆盖 ELF64 `.tdata`/`.tbss` 映射为 D/B、Mach-O 64/32（节字母 T/D/B/R、n_value 地址、宽度 16/8、-S 大小 0、-g/-u/-n 过滤，非 x86 或非 MH_OBJECT 报 NM004、截断报 NM003）、OMF 16/32（PUBDEF 为 T/D/B/R、EXTDEF 为 U、宽度 4/8、-S 大小 0、畸形报 NM003），以及 GNU/COFF、Darwin/BSD Mach-O 与 OMF 归档成员按内容魔数分派并输出 `member:`/`path:member:` 头"
    CONDITIONS "tests/nm/nm_e2e.py --tatum <构建目录>/tatum --nm <构建目录>/tatum-nm；归档分派段另用同目录 tatum-ar 现场打包；夹具由 tatum 现场汇编到临时目录，无外部依赖，所有宿主同口径"
    RESULTS "通过：退出码 0，五种模式的符号顺序、类型字母、地址/大小宽度、ELF/Mach-O/OMF 符号表与归档分派及缺失输入退出码/诊断均符合；失败：符号顺序、类型映射、字段宽度、旗标过滤、归档成员分派或退出码与期望不符"
)

tatum_case_descr(
    NAME objdump_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-objdump 目标文件检查器端到端（TC-537 / ADR-0314 M1）：用同构建目录的 tatum/tatum-link/tatum-ar 现场生成 ELF64/32、PE/COFF 对象与 PE32+ 镜像、Mach-O 64/32、OMF 16/32、平坦二进制与归档夹具，覆盖全部 D2 动作（-f/-h/-p/-t/-T/-r/-R/-s/-d/-D/-j/--disassemble-section/-x）、两次运行字节确定性、ELF64 -d 与 tatum --disasm 反汇编行逐字一致、--help/--version 身份行契约及 OD001..OD012 错误路径（缺失/空/截断/畸形归档/fat Mach-O 与平坦二进制回退提示）"
    CONDITIONS "tests/objtools/objdump_e2e.py --tatum <构建目录>/tatum --link <构建目录>/tatum-link --ar <构建目录>/tatum-ar --objdump <构建目录>/tatum-objdump；临时目录现场汇编与链接，无外部依赖，三宿主同口径"
    RESULTS "通过：退出码 0，全部格式与动作输出、确定性、反汇编一致性、CLI 契约与错误码均符合；失败：格式误识别、动作输出缺失、非确定性、反汇编不一致或错误码/退出码不符"
)

tatum_case_descr(
    NAME objcopy_e2e
    GROUP "检查脚本"
    PURPOSE "tatum-objcopy end-to-end (TC-540 / ADR-0314 M2): verifies byte-identical ELF64/ELF32 round-trip for tatum outputs, ELF <-> flat binary conversion (-I/-O/-B), section selection/removal (-j/-R), attribute edits (--rename-section/--set-section-flags/--set-section-alignment), payload edits (--add-section/--update-section/--dump-section), stripping (-S/-g/--strip-unneeded), CLI identity (--help/--version/--info) and OC001..OC010 error paths"
    CONDITIONS "tests/objtools/objcopy_e2e.py --tatum <build>/tatum --objdump <build>/tatum-objdump --objcopy <build>/tatum-objcopy --ar <build>/tatum-ar; generates temporary fixtures on the fly with no external dependencies"
    RESULTS "Pass: exit 0 with byte-identical ELF64/32 round-trip, expected section/symbol edits, and matching OC error codes/exit codes; fail: round-trip mismatch, broken reloc/symtab remapping, or wrong exit/error code"
)

tatum_case_descr(
    NAME test_emu
    GROUP "单元测试"
    PURPOSE "Isolated deterministic PC chipset/peripheral bus unit tests (TC-559 / ADR-0324 M5a): verifies EmuBus port/MMIO dispatch, width masking, open-bus reads, tick/reset fan-out, ExecCpu IN/OUT attachment, dual 8259A PIC (ICW1-ICW4, cascade IRQ2, OCW1-OCW3, EOI), 8254 PIT (modes 0/2/3, latch, IRQ0), 16550 UART (DLAB, TX/RX ring buffers, loopback, IRQ4), MC146818 CMOS/RTC (NMI mask, NVRAM, deterministic BCD tick rollover), and 8042 PS/2 + A20 gate (self-test, output port, fast A20 0x92, scancode queue IRQ1)"
    CONDITIONS "Standalone C11 executable test_emu linked against tatum_emu and tatum_asm; zero global state, zero malloc, zero host wall-clock access, zero external dependencies"
    RESULTS "Pass: exit 0 with all 63 checks passed; fail: non-zero exit with diagnostic line number for bus dispatch, IRQ cascade, timer mode, UART framing/IRQ, RTC rollover, or PS/2 A20/scancode regression"
)

tatum_case_descr(
    NAME test_emu_m5b
    GROUP "单元测试"
    PURPOSE "Headless M5b PC peripheral unit tests (TC-560 / ADR-0324 M5b): verifies VGA text mode + Bochs VBE/BGA framebuffer (0x3C0-0x3DF, 0x01CE/0x01CF, ID 0xB0C5, deterministic retrace, banked 0xA0000 and LFB MMIO), PCI Type-1 config space (0xCF8/0xCFC, enable bit gating, BAR size-mask probing, open-bus absent slots), IDE/ATA PIO controller (0x1F0-0x1F7 + 0x3F6, IDENTIFY 0xEC, LBA28/LBA48 READ/WRITE, memory & callback backends, ABRT/nIEN/SRST/IRQ), and ExecCpu bus integration"
    CONDITIONS "Standalone C11 executable test_emu_m5b linked against tatum_emu and tatum_asm; zero global state, zero malloc, zero host wall-clock access, zero host filesystem access"
    RESULTS "Pass: exit 0 with 48 checks, 0 failed; fail: non-zero exit with diagnostic line number for VGA/VBE, PCI config/BAR probe, IDE PIO, or ExecCpu integration regression"
)

tatum_case_descr(
    NAME test_emu_apic
    GROUP "单元测试"
    PURPOSE "Local APIC (xAPIC) and ExecCpu MMIO routing unit tests (TC-562 / ADR-0324 M5 optional): verifies register layout with 16-byte stride (ID/VERSION/TPR/PPR/LDR/DFR/SVR, ISR/TMR/IRR banks, ESR, LVT entries, ICR, APIC timer), SVR enable gating, TPR/PPR priority filtering with in-service masking, EOI clearing the highest-priority ISR bit, ICR self/destination-field/all-excluding-self shorthands with level-trigger TMR recording, deterministic APIC timer divide/decrement/one-shot/periodic-expiry behavior, and guest-code MMIO routing through emu_bus_attach_mmio (MMIO hit, RAM fallback miss, guest MMIO store, attachment clear restoring plain memory)"
    CONDITIONS "Standalone C11 executable test_emu_apic linked against tatum_emu and tatum_asm; zero global state, zero malloc, zero host wall-clock access, zero host filesystem access; expected values hand-derived from Intel SDM Vol. 3 Ch. 12"
    RESULTS "Pass: exit 0 with all checks, 0 failed; fail: non-zero exit with diagnostic line number for register layout, enable/priority gating, EOI/ISR, ICR delivery, timer expiry, or MMIO routing regression"
)
tatum_case_descr(
    NAME test_emu_apic_io
    GROUP "单元测试"
    PURPOSE "I/O APIC (82093AA-compatible) unit tests (TC-563 / ADR-0324 M5 optional): verifies indirect register access through IOREGSEL/IOWIN (ID write masking to bits 24-27, read-only VERSION/ARB, non-window offsets inert, non-dword widths ignored), reset restoring masked REDTBL defaults while preserving the board-level Local APIC attachment, REDTBL round-trips with full RTE field encode/decode (vector, delivery mode, polarity, trigger mode, mask, destination ID bits 63:56), redirection delivery into the attached Local APIC (masked drop, destination mismatch drop, unmasked edge delivery, level-triggered Remote IRR recording with re-assert drop while set, level-only lower forwarding, out-of-range pins inert), and end-to-end guest programming of IOREDTBL through the MMIO routing path"
    CONDITIONS "Standalone C11 executable test_emu_apic_io linked against tatum_emu and tatum_asm; zero global state, zero malloc, zero host wall-clock access, zero host filesystem access; expected values hand-derived from Intel SDM Vol. 3 Ch. 12 and the 82093AA register map"
    RESULTS "Pass: exit 0 with 89 checks, 0 failed; fail: non-zero exit with diagnostic line number for register access, REDTBL round-trip, redirection delivery, level-trigger semantics, or guest MMIO programming regression"
)
tatum_case_descr(
    NAME test_exec_irq_modes
    GROUP "单元测试"
    PURPOSE "exec_inject_irq in protected and long mode unit tests (TC-564 / ADR-0324 M2/M4/M5): verifies 32-bit interrupt-gate injection (EFLAGS/CS/EIP frame push, IF cleared on gate 0xE, preserved on trap gate 0xF, HLT wake), IF=0 masked rejection with zero state change, absent-gate escalation to #DF delivery (report-as-success mapping) and double-absence triple fault with terminal halt, ring-3 to ring-0 injection through the 32-bit TSS ESP0/SS0 stack switch with the SS/ESP/EFLAGS/CS/EIP frame, 64-bit long-mode gate injection (5-qword SS/RSP/RFLAGS/CS/RIP frame with 16-byte RSP alignment, IRETQ round-trip), and IST1 stack switch via the TSS64 IST area, plus vector-range/NULL/flat-mode rejection regressions"
    CONDITIONS "Standalone C11 executable test_exec_irq_modes linked against tatum_asm; direct architectural state setup (CR0.PE, GDTR/IDTR, descriptor bytes, TSS memory); zero malloc, zero host wall-clock access; expected values hand-derived from Intel SDM Vol. 3 Ch. 6 and Ch. 12"
    RESULTS "Pass: exit 0 with 72 checks, 0 failed; fail: non-zero exit with diagnostic line number for gate frame, IF semantics, TSS/IST stack switch, escalation mapping, or rejection regression"
)
