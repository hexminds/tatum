# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

set(GOLDEN_DIR ${CMAKE_CURRENT_SOURCE_DIR})

set(GOLDEN_CASES
    define_basic
    define_param
    xdefine
    assign
    icase
    concat
    escape
    comment
    comment_block
    comment_block_scope
    undef
    continuation
    include_rel
    if_basic
    if_nested
    ifdef
    ifidn
    iftypes
    macro_basic
    macro_args
    macro_local
    macro_local_name
    macro_rotate
    macro_rep
    macro_rep_nested
    macro_nested
    macro_empty_arg
    ctx_stack
    macro_imacro
    macro_range
    str_defstr
    str_deftok
    str_strcat
    str_strlen
    str_substr
    str_str
    define_paren_zero
    macro_rmacro
    macro_name_refs
    macro_label_prefix
    macro_exitmacro
    macro_default_expr
    macro_label_call
    exit_cond_cleanup
    namespace
    unmacro
    macro_overload
    macro_label_chain
)

foreach(c ${GOLDEN_CASES})
    add_test(NAME golden_${c}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            -DCASE=${GOLDEN_DIR}/cases/${c}.asm
            -DEXPECTED=${GOLDEN_DIR}/expected/${c}.asm
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${c}.out
            -P ${GOLDEN_DIR}/run_case.cmake)
endforeach()

# 默认注释表：块注释保留、丢行注释
add_test(NAME golden_comment_block_keep
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_block_keep.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_block_keep.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_block_keep.out
        -P ${GOLDEN_DIR}/run_case.cmake)

# 四种注释表示方式：';' 保留行、';;' 丢弃行、"/ *" 保留块、"/ **" 丢弃块
add_test(NAME golden_comment_keep_line
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_keep_line.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_keep_line.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_keep_line.out
        -P ${GOLDEN_DIR}/run_case.cmake)

add_test(NAME golden_comment_drop_line
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_drop_line.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_drop_line.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_drop_line.out
        -P ${GOLDEN_DIR}/run_case.cmake)

add_test(NAME golden_comment_keep_block
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_keep_block.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_keep_block.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_keep_block.out
        -P ${GOLDEN_DIR}/run_case.cmake)

add_test(NAME golden_comment_drop_block
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_drop_block.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_drop_block.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_drop_block.out
        -P ${GOLDEN_DIR}/run_case.cmake)

# --comment-priority=keep：起始符冲突时优先可保留规则
add_test(NAME golden_comment_priority_keep
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_priority_keep.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_priority_keep.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_priority_keep.out
        -DARGS=--comment-priority=keep
        -P ${GOLDEN_DIR}/run_case.cmake)

# --comment-priority 取值非法：按用法错误拒绝
add_test(NAME golden_cli_comment_priority_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--comment-priority=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_comment_priority_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid comment priority")

# --number-overflow 取值非法：按用法错误拒绝（ADR-0068）
add_test(NAME golden_cli_number_overflow_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--number-overflow=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_number_overflow_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid number overflow mode")

# 块注释嵌套：默认关闭（首个结束符终止注释）
add_test(NAME golden_comment_nesting_default
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_nesting.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_nesting_off.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_nesting_default.out
        -P ${GOLDEN_DIR}/run_case.cmake)

# --comment-nesting=on：内层起止符成对匹配
add_test(NAME golden_comment_nesting_cli
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_nesting.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_nesting_on.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_nesting_cli.out
        -DARGS=--comment-nesting=on
        -P ${GOLDEN_DIR}/run_case.cmake)

# 配置文件 comment-nesting=true：与命令行 --comment-nesting=on 等价
add_test(NAME golden_comment_nesting_config
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/comment_nesting.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/comment_nesting_on.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/comment_nesting_config.out
        -DARGS=--config=${GOLDEN_DIR}/configdir/comment_nesting.jsonc
        -P ${GOLDEN_DIR}/run_case.cmake)

# --comment-nesting 取值非法：按用法错误拒绝
add_test(NAME golden_cli_comment_nesting_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--comment-nesting=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_comment_nesting_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid comment nesting mode")

# --whitespace=preserve：原地替换，保留记号间原始空白
add_test(NAME golden_whitespace_preserve
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/whitespace_preserve.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/whitespace_preserve.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/whitespace_preserve.out
        -DARGS=--whitespace=preserve
        -P ${GOLDEN_DIR}/run_case.cmake)

# --whitespace 取值非法：按用法错误拒绝
add_test(NAME golden_cli_whitespace_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--whitespace=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_whitespace_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid whitespace mode")

# 配置文件 whitespace=preserve：与命令行 --whitespace=preserve 等价
add_test(NAME golden_config_whitespace_preserve
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/whitespace_preserve.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/whitespace_preserve.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_whitespace_preserve.out
        -DARGS=--config=${GOLDEN_DIR}/configdir/whitespace_preserve.jsonc
        -P ${GOLDEN_DIR}/run_case.cmake)

# --empty-ws=keep：空宏前后均有空白时保留后继空白（默认）
add_test(NAME golden_empty_ws_keep
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/empty_ws.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/empty_ws_keep.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/empty_ws_keep.out
        "-DARGS=--whitespace=preserve;--empty-ws=keep"
        -P ${GOLDEN_DIR}/run_case.cmake)

# --empty-ws=drop：空宏前后均有空白时删除后继空白，保留前导空白
add_test(NAME golden_empty_ws_drop
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/empty_ws.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/empty_ws_drop.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/empty_ws_drop.out
        "-DARGS=--whitespace=preserve;--empty-ws=drop"
        -P ${GOLDEN_DIR}/run_case.cmake)

# 配置文件 empty-ws=drop：与命令行 --empty-ws=drop 等价
add_test(NAME golden_config_empty_ws_drop
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/empty_ws.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/empty_ws_drop.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_empty_ws_drop.out
        -DARGS=--config=${GOLDEN_DIR}/configdir/empty_ws.jsonc
        -P ${GOLDEN_DIR}/run_case.cmake)

# --empty-ws 取值非法：按用法错误拒绝
add_test(NAME golden_cli_empty_ws_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--empty-ws=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_empty_ws_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid empty whitespace mode")

# --show-config default/actual：输出默认配置与合并后的实际配置（JSON）
add_test(NAME golden_show_config_default
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DEXPECTED=${GOLDEN_DIR}/expected/show_config_default.json
        -DCAPTURE_STDOUT=1
        -DARGS=--show-config=default
        -P ${GOLDEN_DIR}/run_case.cmake)

add_test(NAME golden_show_config_actual_default
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DEXPECTED=${GOLDEN_DIR}/expected/show_config_default.json
        -DCAPTURE_STDOUT=1
        "-DARGS=--show-config=actual;--no-config"
        -P ${GOLDEN_DIR}/run_case.cmake)

add_test(NAME golden_show_config_actual_merged
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DEXPECTED=${GOLDEN_DIR}/expected/show_config_actual.json
        -DCAPTURE_STDOUT=1
        "-DARGS=--show-config=actual;--config=${GOLDEN_DIR}/configdir/show_config_actual.jsonc;--whitespace=preserve;--empty-ws=drop;--comment-priority=keep;--comment-nesting=off;--max-depth=64;--max-rep=1000"
        -P ${GOLDEN_DIR}/run_case.cmake)

# --show-config 取值非法：按用法错误拒绝
add_test(NAME golden_cli_show_config_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--show-config=bogus
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_show_config_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid show-config")

# --max-rep=5：迭代次数等于上限时允许（边界值）
add_test(NAME golden_max_rep_cli
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/max_limits.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/max_limits.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/max_rep_cli.out
        -DARGS=--max-rep=5
        -P ${GOLDEN_DIR}/run_case.cmake)

# 配置文件 max-rep：与命令行 --max-rep 等价
add_test(NAME golden_max_rep_config
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/max_limits.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/max_limits.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/max_rep_config.out
        -DARGS=--config=${GOLDEN_DIR}/configdir/max_rep.jsonc
        -P ${GOLDEN_DIR}/run_case.cmake)

# --max-rep 调低后超过上限报错
add_test(NAME golden_max_rep_exceeded
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_rep_too_large.asm
        -DARGS=--max-rep=10
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_max_rep_exceeded PROPERTIES
    PASS_REGULAR_EXPRESSION "exceeds limit")

# --max-depth 调低后递归宏触发深度上限
add_test(NAME golden_max_depth_cli
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_rmacro_depth.asm
        -DARGS=--max-depth=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_max_depth_cli PROPERTIES
    PASS_REGULAR_EXPRESSION "depth exceeds")

# --max-include 调低后自包含文件触发嵌套上限
add_test(NAME golden_max_include_cli
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_include_depth.asm
        -DARGS=--max-include=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_max_include_cli PROPERTIES
    PASS_REGULAR_EXPRESSION "nesting exceeds")

# 上限取值非法：按用法错误拒绝（退出码 2）
add_test(NAME golden_cli_max_rep_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--max-rep=0
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_max_rep_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid max-rep")

add_test(NAME golden_cli_max_depth_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--max-depth=abc
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_max_depth_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid max-depth")

add_test(NAME golden_cli_max_include_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--max-include=-1
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_max_include_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid max-include")

# %include 经 -I 搜索路径
add_test(NAME golden_include_path
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/include_path.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/include_path.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include_path.out
        -DARGS=-I${GOLDEN_DIR}/cases/libdir
        -P ${GOLDEN_DIR}/run_case.cmake)

# %include 参数为展开后得到字符串常量的宏
add_test(NAME golden_include_macro
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/include_macro.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/include_macro.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include_macro.out
        -DARGS=-I${GOLDEN_DIR}/cases/libdir
        -P ${GOLDEN_DIR}/run_case.cmake)

# %pathsearch 定位文件并定义路径宏，%include 展开该宏
add_test(NAME golden_pathsearch
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/pathsearch.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/pathsearch.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pathsearch.out
        -DARGS=-I${GOLDEN_DIR}/cases/libdir
        -P ${GOLDEN_DIR}/run_case.cmake)

# %ifenv/%ifnenv/%elifenv：运行前设置环境变量 TATUM_TEST_ENV
add_test(NAME golden_cond_env
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cond_env.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cond_env.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cond_env.out
        -DENV_NAME=TATUM_TEST_ENV
        -DENV_VALUE=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 空环境变量按“不存在”处理；%elifnenv 命中
add_test(NAME golden_cond_env_empty
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cond_env_empty.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cond_env_empty.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cond_env_empty.out
        -DENV_NAME=TATUM_TEST_EMPTY_ENV
        -DENV_VALUE=
        -P ${GOLDEN_DIR}/run_case.cmake)

# -p 自定义指令前缀（'!'）：指令分发、条件与展开均使用新前缀
add_test(NAME golden_prefix
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/prefix.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/prefix.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/prefix.out
        -DARGS=-p!
        -P ${GOLDEN_DIR}/run_case.cmake)

# %depend + -M：依赖规则输出到 stdout（相对路径；以 GOLDEN_DIR 为工作目录）
add_test(NAME golden_depend
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DWORKING_DIR=${GOLDEN_DIR}
        -DCASE=cases/depend.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/depend.deps
        -DARGS=-Icases/libdir
        -P ${GOLDEN_DIR}/run_deps.cmake)

# %depend + -M -o：依赖写入 -o 指定的文件；目标路径含空格时转义
set(DEP_OUT_PATH "${CMAKE_CURRENT_BINARY_DIR}/dep dir/depend.o")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/dep dir")
add_test(NAME golden_depend_output
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DWORKING_DIR=${GOLDEN_DIR}
        -DCASE=cases/depend.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/depend_o.deps
        -DARGS=-Icases/libdir
        -DDEPS_OUT=${DEP_OUT_PATH}
        -DNORMALIZE=${CMAKE_CURRENT_BINARY_DIR}
        -P ${GOLDEN_DIR}/run_deps.cmake)

# %include 绝对路径（配置期把 GOLDEN_DIR 展开为绝对路径）
configure_file(${GOLDEN_DIR}/cases/include_abs.asm.in
               ${CMAKE_CURRENT_BINARY_DIR}/include_abs.asm @ONLY)
add_test(NAME golden_include_abs
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${CMAKE_CURRENT_BINARY_DIR}/include_abs.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/include_abs.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include_abs.out
        -P ${GOLDEN_DIR}/run_case.cmake)

# 命令行 -D 预定义
add_test(NAME golden_cmdline_define
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cmdline_define.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_define.out
        -DARGS=-DWITHDEF=123
        -P ${GOLDEN_DIR}/run_case.cmake)

# 长选项 --define=value
add_test(NAME golden_cmdline_define_long
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cmdline_define.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_define_long.out
        -DARGS=--define=WITHDEF=123
        -P ${GOLDEN_DIR}/run_case.cmake)

# 长选项唯一前缀缩写 --def=value
add_test(NAME golden_cmdline_define_abbrev
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cmdline_define.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_define_abbrev.out
        -DARGS=--def=WITHDEF=123
        -P ${GOLDEN_DIR}/run_case.cmake)

# 长选项 --include=dir
add_test(NAME golden_include_long
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/include_path.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/include_path.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include_long.out
        -DARGS=--include=${GOLDEN_DIR}/cases/libdir
        -P ${GOLDEN_DIR}/run_case.cmake)

# "-" 从标准输入读取源文件
add_test(NAME golden_cmdline_stdin
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/define_basic.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_stdin.out
        -DUSE_STDIN=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 选项位于操作数之后（GNU 排列语义）
add_test(NAME golden_cmdline_permute
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/cmdline_define.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_permute.out
        -DARGS_POST=-DWITHDEF=123
        -P ${GOLDEN_DIR}/run_case.cmake)

# 未知长选项：非零退出码 + 错误消息
add_test(NAME golden_cli_unknown_option
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DARGS=--bogus
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_unknown_option PROPERTIES
    PASS_REGULAR_EXPRESSION "unrecognized option")

# 重复 -o：视为用法错误
add_test(NAME golden_cli_duplicate_output
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        "-DARGS=-o;${CMAKE_CURRENT_BINARY_DIR}/dup1.out;-o;${CMAKE_CURRENT_BINARY_DIR}/dup2.out"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_duplicate_output PROPERTIES
    PASS_REGULAR_EXPRESSION "duplicate output option")

# 诊断带稳定错误码（ADR-0056 D1/D5）：工具级诊断无文件上下文，渲染为
# `tatum: error[CLxxx]: 消息`。这里断言的是完整前缀，而不只是消息正文——
# 码或级别标记掉了就会红。
add_test(NAME golden_cli_no_input_code
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DNO_CASE=1
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_no_input_code PROPERTIES
    PASS_REGULAR_EXPRESSION "tatum: error\\[CL008\\]: no input file")

# 配置文件错误属「文件相关」诊断：带位置与码，且不再加 `tatum: ` 前缀
# （ADR-0056 D5）。FAIL_REGULAR_EXPRESSION 守的就是后半句——前缀回来了
# 就说明有人退回手工拼接。
add_test(NAME golden_cli_config_error_code
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--config=${GOLDEN_DIR}/configdir/bad.jsonc
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_config_error_code PROPERTIES
    PASS_REGULAR_EXPRESSION "configdir/bad.jsonc:2: error\\[CL013\\]: unknown key"
    FAIL_REGULAR_EXPRESSION "tatum: .*configdir/bad.jsonc")

# 行标记：期望文件中的路径前缀归一化为 <root>
add_test(NAME golden_line_markers
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/line_markers.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/line_markers.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/line_markers.out
        -DARGS=--line-markers
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# %rep 正文各行保留原始行号（诊断与行标记均指向正文实际所在行）
add_test(NAME golden_rep_line_markers
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/rep_line_markers.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/rep_line_markers.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/rep_line_markers.out
        -DARGS=--line-markers
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# -h/--help 立即生效：其后的非法选项不再报错
add_test(NAME golden_cli_help
    COMMAND $<TARGET_FILE:tatum> -h --bogus)
set_tests_properties(golden_cli_help PROPERTIES
    PASS_REGULAR_EXPRESSION "usage:"
    FAIL_REGULAR_EXPRESSION "unrecognized option|invalid option")

# -V/--version 立即生效：其后的非法选项不再报错
add_test(NAME golden_cli_version
    COMMAND $<TARGET_FILE:tatum> -V --bogus)
set_tests_properties(golden_cli_version PROPERTIES
    PASS_REGULAR_EXPRESSION "tatum [0-9]"
    FAIL_REGULAR_EXPRESSION "unrecognized option|invalid option")

# 空输出文件名：按用法错误拒绝，而不是落入运行时输出错误
add_test(NAME golden_cli_empty_output
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DARGS=--output=
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_empty_output PROPERTIES
    PASS_REGULAR_EXPRESSION "empty output file name")

# 错误路径：非零退出码 + stderr 匹配
set(GOLDEN_FAIL_CASES
    "fail_divzero:division by zero"
    "fail_param_range:out of range"
    "fail_unknown_directive:unknown directive"
    "fail_argcount:expects 2 argument"
    "fail_include:not found"
    "fail_endif_unmatched:without matching"
    "fail_elif_without_if:without matching"
    "fail_unterminated_if:unterminated conditional block"
    "fail_user_error:missing config"
    "fail_if_divzero:division by zero"
    "fail_macro_unterminated:unterminated %macro"
    "fail_macro_argcount:expects 2 argument"
    "fail_rotate_no_macro:outside of a macro"
    "fail_local_outside:outside of a macro"
    "fail_local_dup:already declared"
    "fail_ifenv_args:environment variable name"
    "fail_exitrep:outside of a %rep"
    "fail_rep_unterminated:unterminated %rep"
    "fail_macro_param_range:out of range"
    "fail_endmacro_orphan:without matching"
    "fail_rep_negative:negative iteration count"
    "fail_rep_too_large:exceeds limit"
    "fail_macro_recursive:recursive invocation"
    "fail_pop_empty:without matching %push"
    "fail_repl_empty:without matching %push"
    "fail_macro_range:invalid parameter range"
    "fail_macro_defaults:too many default values"
    "fail_macro_min_args:expects between 2 and 3 argument"
    "fail_defstr_name:requires a macro name"
    "fail_str_argtype:expects a string constant"
    "fail_strcat_type:is not a string constant"
    "fail_paren_zero_args:expects 0 argument"
    "fail_rmacro_depth:depth exceeds"
    "fail_exitmacro:outside of a macro"
    "fail_default_param_range:out of range"
    "fail_define_dup_param:duplicate parameter name"
    "fail_pathsearch:not found"
    "fail_depend:depend file"
    "fail_unmacro_args:requires a macro name"
    "fail_ifmacro_args:expects exactly one macro name"
    "fail_macro_overload_overlap:overlaps existing definition"
    "fail_macro_overload_nomatch:no overload of macro"
    "fail_macro_overload_case:must agree on case sensitivity"
)

foreach(spec ${GOLDEN_FAIL_CASES})
    string(REPLACE ":" ";" parts ${spec})
    list(GET parts 0 c)
    list(GET parts 1 re)
    add_test(NAME golden_${c}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            -DCASE=${GOLDEN_DIR}/fail_cases/${c}.asm
            -P ${GOLDEN_DIR}/run_fail.cmake)
    set_tests_properties(golden_${c} PROPERTIES
        PASS_REGULAR_EXPRESSION "${re}")
endforeach()

# 诊断位置格式：file:line:col: error[码]（未知指令位于第 1 行第 1 列）。
# 诊断码是可选契约（ADR-0056 D2），这里把位置、码、消息三者钉在同一行：
# 任何一处回退（丢列号、丢码、改文案）都会红。
add_test(NAME golden_fail_location
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_unknown_directive.asm
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_fail_location PROPERTIES
    PASS_REGULAR_EXPRESSION
    "fail_unknown_directive.asm:1:1: error\\[PP070\\]: unknown directive")

# %fatal 立即终止：后续行不输出，且不级联报告未闭合条件块
add_test(NAME golden_fail_fatal
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_fatal.asm
        -DEXPECT_STDOUT=${GOLDEN_DIR}/fail_cases/fail_fatal.stdout
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_fail_fatal PROPERTIES
    PASS_REGULAR_EXPRESSION "stop here"
    FAIL_REGULAR_EXPRESSION "unterminated conditional block")

# %ifdef 条件参数非法：只报告参数错误，不得在文件尾级联报告未闭合块
add_test(NAME golden_fail_ifdef_badarg
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_ifdef_badarg.asm
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_fail_ifdef_badarg PROPERTIES
    PASS_REGULAR_EXPRESSION "expects exactly one macro name"
    FAIL_REGULAR_EXPRESSION "unterminated conditional block")

# 输出安全：输入与输出为同一文件时必须拒绝，且不得修改源文件
set(SAME_FILE_COPY ${CMAKE_CURRENT_BINARY_DIR}/same_file_input.asm)
add_test(NAME golden_cli_same_file
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        "-DARGS=-o;${SAME_FILE_COPY}"
        -DCOPY_CASE=${SAME_FILE_COPY}
        -DORIGINAL=${GOLDEN_DIR}/cases/define_basic.asm
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_same_file PROPERTIES
    PASS_REGULAR_EXPRESSION "input and output are the same file")

# 输出目标不可替换（目录）：应报错、清理临时文件
add_test(NAME golden_cli_output_unwritable
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        "-DARGS=-o;${CMAKE_CURRENT_BINARY_DIR}"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_output_unwritable PROPERTIES
    PASS_REGULAR_EXPRESSION "cannot write output file")

# 目标输出文件已存在：应原子替换，且不残留临时文件
add_test(NAME golden_cli_replace_existing
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/define_basic.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/replace_existing.out
        -DPREEXISTING=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 命令行 -D 宏名非法（数字起始）：应报错并失败
add_test(NAME golden_cli_invalid_define
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.asm
        -DARGS=-D1FOO=1
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_invalid_define PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid macro name")

# -p 前缀必须是单个合法标点字符：多字符与字母/数字均按用法错误拒绝
add_test(NAME golden_cli_prefix_multichar
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=-pab
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_prefix_multichar PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid prefix character")

add_test(NAME golden_cli_prefix_alnum
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=-p1
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_prefix_alnum PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid prefix character")

# 自定义前缀下的未知指令诊断使用实际前缀字符
add_test(NAME golden_fail_prefix_unknown
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_prefix_unknown.asm
        -DARGS=-p!
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_fail_prefix_unknown PROPERTIES
    PASS_REGULAR_EXPRESSION "unknown directive '!bogus'")

# -M 且输入为 stdin、未给 -o：无法推导依赖目标，按用法错误拒绝
add_test(NAME golden_cli_depend_stdin
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=-M
        -DUSE_STDIN=1
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_depend_stdin PROPERTIES
    PASS_REGULAR_EXPRESSION "dependency output requires an output file")

# -M 时源文件出错：不输出依赖规则，退出码 1
add_test(NAME golden_depend_error
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/fail_include.asm
        "-DARGS=--syntax=nasm;-M"
        -DEXPECT_RC=1
        -DEXPECT_EMPTY_STDOUT=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_depend_error PROPERTIES
    PASS_REGULAR_EXPRESSION "not found")

# 配置文件：--config 指定 JSONC 文件，注释符与指令前缀随配置改变
add_test(NAME golden_config_file
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/config_comment.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/config_comment.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_file.out
        -DARGS=--config=${GOLDEN_DIR}/configdir/tatum.jsonc
        -P ${GOLDEN_DIR}/run_case.cmake)

# 默认配置文件：工作目录中的 tatum.jsonc 被自动读取
add_test(NAME golden_config_default
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DWORKING_DIR=${GOLDEN_DIR}/configdir
        -DCASE=${GOLDEN_DIR}/cases/config_comment.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/config_comment.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_default.out
        -P ${GOLDEN_DIR}/run_case.cmake)

# 命令行 --comment 覆盖配置文件的注释符
add_test(NAME golden_config_cli_comment
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/config_comment.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/config_comment_cli.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_cli_comment.out
        "-DARGS=--config=${GOLDEN_DIR}/configdir/tatum.jsonc;--comment=/"
        -P ${GOLDEN_DIR}/run_case.cmake)

# --no-config 跳过工作目录中的默认配置文件（恢复内置 '%' / ';'）
add_test(NAME golden_config_no_config
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DWORKING_DIR=${GOLDEN_DIR}/configdir
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/define_basic.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/config_no_config.out
        -DARGS=--no-config
        -P ${GOLDEN_DIR}/run_case.cmake)

# --config 指定的文件不存在：用法错误
add_test(NAME golden_config_missing
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--config=no_such_config.jsonc
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_config_missing PROPERTIES
    PASS_REGULAR_EXPRESSION "cannot open configuration file")

# --config 指定的文件内容非法：报告行号与原因
add_test(NAME golden_config_bad
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--config=${GOLDEN_DIR}/configdir/bad.jsonc
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_config_bad PROPERTIES
    PASS_REGULAR_EXPRESSION "unknown key")

# 默认配置文件存在但内容非法：同样报错，不静默退回内置配置
add_test(NAME golden_config_bad_default
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DWORKING_DIR=${GOLDEN_DIR}/configdir_bad
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_config_bad_default PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid directive prefix character")

# --config 与 --no-config 互斥
add_test(NAME golden_config_conflict
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        "-DARGS=--config=${GOLDEN_DIR}/configdir/tatum.jsonc;--no-config"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_config_conflict PROPERTIES
    PASS_REGULAR_EXPRESSION "mutually exclusive")

# --comment 参数非法：按用法错误拒绝
add_test(NAME golden_cli_comment_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        -DARGS=--comment=ab
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_comment_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid comment character")

# 最终注释符与指令前缀相同：拒绝
add_test(NAME golden_config_same_char
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/define_basic.asm
        "-DARGS=--config=${GOLDEN_DIR}/configdir/tatum.jsonc;--comment=!"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_config_same_char PROPERTIES
    PASS_REGULAR_EXPRESSION "must differ")

# ================================================================
# 原生 tatum 方言（--syntax=tatum，ADR-0260）
# ================================================================

# 正常路径：常量、表达式、变量、循环、宏与 #local 的规范化汇编输出
add_test(NAME golden_lang_basic
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_basic.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_basic.out
        "-DARGS=--syntax=tatum;--emit-asm"
        -P ${GOLDEN_DIR}/run_case.cmake)

# flat binary 输出：数据伪指令、标签、局部标签、前向引用、org 与 section
add_test(NAME golden_lang_bin
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_bin.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_bin.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_bin.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# bits 16 段超越前缀：段寄存器写在方括号外，前缀字节 26/2E/36/3E
add_test(NAME golden_lang_seg_override
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_seg_override.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_seg_override.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_seg_override.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# bits 16 远指针：<seg>:<off> 远跳转、far 间接跳转与 les/lds 装载
add_test(NAME golden_lang_far_ptr
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_far_ptr.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_far_ptr.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_far_ptr.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# bits 16 近间接 jmp/call：FF /4、FF /2（含 far + word 前缀的等价性）
add_test(NAME golden_lang_indirect_near
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_indirect_near.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_indirect_near.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_indirect_near.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# bits 16 的 push/pop 裸内存：宽度由模式给，FF /6、8F /0 不发 0x66
add_test(NAME golden_lang_push_pop_16
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_push_pop_16.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_push_pop_16.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_push_pop_16.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 描述符类指令的操作数宽度前缀：bits 16 / bits 64 两个方向各一段
add_test(NAME golden_lang_desc_rm_prefix
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_desc_rm_prefix.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_desc_rm_prefix.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_desc_rm_prefix.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 引号与转义语义（ADR-0069）：单/双引号不处理转义、反引号处理 NASM 全集
add_test(NAME golden_quote_semantics
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/quote_semantics.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/quote_semantics.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/quote_semantics.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 汇编期设施：$、align、res*、字符串与字符常量
add_test(NAME golden_lang_facilities
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_facilities.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_facilities.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_facilities.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 8086 短编码形式与别名（ADR-0012 / TC-009）：moffs、xchg/inc/dec、
# 累加器立即数与 retn/loopz/loopnz
add_test(NAME golden_lang_8086_short
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_8086_short.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_8086_short.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_8086_short.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 8086 长条件分支展开（ADR-0012 D3 / TC-010）：cpu 8086 无 0F 8x，
# 超 rel8 的 jcc 改发「取反短跳 + jmp rel16」；jmp 的 rel16 不展开
add_test(NAME golden_lang_8086_branch
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_8086_branch.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_8086_branch.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_8086_branch.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# ELF64 ET_REL 端到端：节属性、global/extern、数据/立即数/内存/分支重定位
add_test(NAME golden_lang_elf64_basic
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_elf64_basic.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_elf64_basic.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_elf64_basic.o
        -DHEX=1
        "-DARGS=--syntax=tatum;--format=elf64"
        -P ${GOLDEN_DIR}/run_case.cmake)

# 清单输出：-l 写文件，按文本比较（COMPARE）；同时验证二进制输出照常产生
add_test(NAME golden_lang_listing
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_listing.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_listing.lst
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_listing.bin
        "-DARGS=--syntax=tatum;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_listing.lst"
        -DCOMPARE=${CMAKE_CURRENT_BINARY_DIR}/lang_listing.lst
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# 传统前端的预处理清单（ADR-0070 / TC-104）：行号 + 展开后语句，
# 没有地址与字节。文件切换打 `; file`，行尾只在该语句处于展开中时带链。
add_test(NAME golden_pp_list
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/pp_list.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/pp_list.lst
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pp_list.pp
        "-DARGS=-l;${CMAKE_CURRENT_BINARY_DIR}/pp_list.lst"
        -DCOMPARE=${CMAKE_CURRENT_BINARY_DIR}/pp_list.lst
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# 宏、%rep 与 %include 一起：钉住「有链才写尾注」「%rep 同一行两轮在清单里
# 是两行」（marker 会去重，清单不会——这正是两者的分工）与 `; file` 切换。
add_test(NAME golden_pp_list_macro
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/pp_list_macro.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/pp_list_macro.lst
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/pp_list_macro.pp
        "-DARGS=-l;${CMAKE_CURRENT_BINARY_DIR}/pp_list_macro.lst"
        -DCOMPARE=${CMAKE_CURRENT_BINARY_DIR}/pp_list_macro.lst
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# 一条命令走完宏替换 + 汇编（ADR-0071）：--syntax=nasm 下 -l 是汇编清单——
# 行号回指源文件、宏展开链带 @n、地址与机器码字节俱全。表头不重复
# `(source ...)`（D8）。
add_test(NAME golden_asm_pipeline
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/asm_pipeline.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/asm_pipeline.lst
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/asm_pipeline.bin
        "-DARGS=--syntax=nasm;-l;${CMAKE_CURRENT_BINARY_DIR}/asm_pipeline.lst"
        -DCOMPARE=${CMAKE_CURRENT_BINARY_DIR}/asm_pipeline.lst
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# 同一条命令的产物与两步式逐字节一致（钉住「流水线只负责接起来」）
add_test(NAME golden_asm_pipeline_bin
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/asm_pipeline.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/asm_pipeline.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/asm_pipeline_hex.bin
        -DARGS=--syntax=nasm
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 默认调用即可出产物：不给 -o、不给 --syntax，产物名由输入名派生（ADR-0072）
add_test(NAME golden_cli_default_derives_bin
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/default_derive.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/default_derive.hex
        -DOUT_DIR=${CMAKE_CURRENT_BINARY_DIR}/default_derive
        -P ${GOLDEN_DIR}/run_default.cmake)
set_tests_properties(golden_cli_default_derives_bin PROPERTIES
    PASS_REGULAR_EXPRESSION "derived ok")

# 清单与依赖规则互斥：-M 丢弃预处理结果，没有可列的语句（ADR-0070 D4）
add_test(NAME golden_pp_list_deps
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/pp_list.asm
        "-DARGS=-l;${CMAKE_CURRENT_BINARY_DIR}/pp_list_deps.unused.lst;-M"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_pp_list_deps PROPERTIES
    PASS_REGULAR_EXPRESSION "--list and --dependencies are mutually exclusive")

# 清单与 --emit-asm 互斥（都没有二进制可列）
add_test(NAME golden_lang_list_emit_asm
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_bin.asm
        "-DARGS=--syntax=tatum;--emit-asm;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_list.unused2.lst"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_emit_asm PROPERTIES
    PASS_REGULAR_EXPRESSION "--list and --emit-asm are mutually exclusive")

# 清单与二进制输出不能同时去 stdout
# 清单与产物都要 stdout：-l - 与 -o - 同时出现（ADR-0072 起默认产物落文件，
# 所以要显式 -o - 才构成冲突）
add_test(NAME golden_lang_list_stdout
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_listing.asm
        "-DARGS=--syntax=tatum;-o;-;-l;-"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_stdout PROPERTIES
    PASS_REGULAR_EXPRESSION "listing and output cannot both go to stdout")

# 清单与二进制不能写同一个文件；目标尚不存在时也必须拒绝（否则清单会
# 覆盖刚写好的二进制）
add_test(NAME golden_lang_list_same_output
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_listing.asm
        "-DARGS=--syntax=tatum;-o;${CMAKE_CURRENT_BINARY_DIR}/lang_list_same.bin;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_list_same.bin"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_same_output PROPERTIES
    PASS_REGULAR_EXPRESSION "--list and --output must be different files")

# 清单与 --dump-tokens 互斥
add_test(NAME golden_lang_list_dump_tokens
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_dump_tokens.ttm
        "-DARGS=--syntax=tatum;--dump-tokens;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_list.unused3.lst"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_dump_tokens PROPERTIES
    PASS_REGULAR_EXPRESSION "--list and --dump-tokens are mutually exclusive")

# -l 重复给出
add_test(NAME golden_lang_list_duplicate
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_bin.asm
        "-DARGS=--syntax=tatum;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_list.a.lst;-l;${CMAKE_CURRENT_BINARY_DIR}/lang_list.b.lst"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_duplicate PROPERTIES
    PASS_REGULAR_EXPRESSION "duplicate list option")

# -l 的值为空（--list=）
add_test(NAME golden_lang_list_empty_name
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_bin.asm
        "-DARGS=--syntax=tatum;--list="
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_list_empty_name PROPERTIES
    PASS_REGULAR_EXPRESSION "empty list file name")

# org 仅适用于 flat binary：ELF64 输出时拒绝
add_test(NAME golden_lang_elf64_org
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_org.asm
        "-DARGS=--syntax=tatum;--format=elf64"
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_elf64_org PROPERTIES
    PASS_REGULAR_EXPRESSION "org requires flat binary output")

# 外部符号不能作为立即数操作数
add_test(NAME golden_lang_elf64_imm_sym
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_imm_sym.asm
        "-DARGS=--syntax=tatum;--format=elf64"
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_elf64_imm_sym PROPERTIES
    PASS_REGULAR_EXPRESSION
        "symbol reference is not allowed in the immediate operand")

# 跨节符号差：无法表示为单一重定位
add_test(NAME golden_lang_elf64_cross_diff
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_elf64_cross_diff.asm
        "-DARGS=--syntax=tatum;--format=elf64"
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_elf64_cross_diff PROPERTIES
    PASS_REGULAR_EXPRESSION
        "symbol difference requires both symbols to be defined in the same section")

# align 参数不是 2 的幂：汇编期报错
add_test(NAME golden_lang_align_invalid
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_align_invalid.asm
        "-DARGS=--syntax=tatum"
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_align_invalid PROPERTIES
    PASS_REGULAR_EXPRESSION "align argument must be a positive power of two")

# 默认输出（未指定 --emit-asm）为 flat binary，包含指令编码
add_test(NAME golden_lang_cli_default_asm
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_basic.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_basic.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 直接分支位移：默认 auto 松弛到 rel8
add_test(NAME golden_lang_cli_branch_auto
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_branch.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_branch_auto.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_branch_auto.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# --branch-relax=none：固定 rel32
add_test(NAME golden_lang_cli_branch_none
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_branch.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_branch_none.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_branch_none.bin
        "-DARGS=--syntax=tatum;--branch-relax=none"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# TC-259 / ADR-0196：APX ccmp/ctest 的 map4 SCC 编码（DFV 在 P1、
# SCC 在 byte3 低 4 位），字节与 NASM 3.02 逐字节相同。
add_test(NAME golden_apx_ccmp
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/apx_ccmp.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/apx_ccmp.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/apx_ccmp.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)

# 同一用例的清单：新表面语法 `{dfv=...}` 在清单里按记号规范化渲染。
add_test(NAME golden_apx_ccmp_listing
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/apx_ccmp.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/apx_ccmp.lst
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/apx_ccmp_listing.bin
        "-DARGS=--syntax=tatum;-l;${CMAKE_CURRENT_BINARY_DIR}/apx_ccmp.lst"
        -DCOMPARE=${CMAKE_CURRENT_BINARY_DIR}/apx_ccmp.lst
        -DNORMALIZE=${GOLDEN_DIR}
        -P ${GOLDEN_DIR}/run_case.cmake)

# -E（停在展开）与 --emit-asm（汇编期替代输出）互斥
add_test(NAME golden_lang_cli_emit_without_lang
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        "-DARGS=--syntax=nasm;-E;--emit-asm"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_cli_emit_without_lang PROPERTIES
    PASS_REGULAR_EXPRESSION "and --emit-asm are mutually exclusive")

# --frontend 已移除（ADR-0260 D1）：按未识别选项拒绝（CL011，退出码 2）
add_test(NAME golden_lang_cli_invalid_frontend
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        "-DARGS=--frontend=lang"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_cli_invalid_frontend PROPERTIES
    PASS_REGULAR_EXPRESSION "unrecognized option")

# tatum 原生方言：-M 与 --emit-asm 互斥（ADR-0241 D2）
add_test(NAME golden_lang_cli_dependencies
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        "-DARGS=--syntax=tatum;--emit-asm;-M"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_cli_dependencies PROPERTIES
    PASS_REGULAR_EXPRESSION "--dependencies and --emit-asm are mutually exclusive")

# 执行期错误：同一作用域重复定义
add_test(NAME golden_lang_redefinition
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_redefinition.ttm
        "-DARGS=--syntax=tatum;--emit-asm"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_redefinition PROPERTIES
    PASS_REGULAR_EXPRESSION "redefinition of 'a'")

# 执行期错误：#break 不在循环内
add_test(NAME golden_lang_break_outside
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_break_outside.ttm
        "-DARGS=--syntax=tatum;--emit-asm"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_break_outside PROPERTIES
    PASS_REGULAR_EXPRESSION "#break outside loop")

# 宏展开链回溯：错误附注包含正在展开的宏
add_test(NAME golden_lang_trace
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_trace.ttm
        "-DARGS=--syntax=tatum;--emit-asm"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_trace PROPERTIES
    PASS_REGULAR_EXPRESSION "in expansion of #macro 'inner'")

# 汇编期错误：未定义符号
add_test(NAME golden_lang_asm_undefined
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_asm_undefined.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_asm_undefined PROPERTIES
    PASS_REGULAR_EXPRESSION "undefined symbol 'nowhere'")

# 汇编期错误：重复定义同一标签
add_test(NAME golden_lang_asm_duplicate
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_asm_duplicate.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_asm_duplicate PROPERTIES
    PASS_REGULAR_EXPRESSION "duplicate symbol 'x'")

# 汇编期错误：值超出 db 的取值范围
add_test(NAME golden_lang_asm_range
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_asm_range.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_asm_range PROPERTIES
    PASS_REGULAR_EXPRESSION "out of range for db")

# preproc 输出的反引号串必须能被 lang 接受（ADR-0069）：%defstr 回写的中间
# 文本一律是反引号形态，改前 lang 词法器根本不认（LX004），这条链一直没测。
add_test(NAME golden_str_defstr_pipeline
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/str_defstr.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/str_defstr.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)

# 端到端（preproc → lang）：字符常量折成数值后，按常量自身宽度写回、走字符串
# 字面量、走 %define 字符串宏三条路线必须产出同样的字节（ADR-0031 D7 /
# ADR-0051）。只跑前段的 golden 只能比文本，字节要真汇编一次才验得到。
add_test(NAME golden_assign_charconst_bytes
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/assign_charconst_bytes.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/assign_charconst_bytes.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)

# 上限的负向一侧：字符常量最多 64 位（8 字节），'abcdefghi' 是 72 位，必须
# 在 %assign 折叠时就拒收（EX006），不能静默取前 8 个字节。与上一条的 8 字符
# 满宽互为正负——同一条上限，一边能装进 dq、一边多一个字符就出界。
# 报错发生在 preproc，走单段驱动即可（不需要 lang）。
add_test(NAME golden_assign_charconst_too_long
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/assign_charconst_too_long.asm
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_assign_charconst_too_long PROPERTIES
    PASS_REGULAR_EXPRESSION "EX006.+character constant too long")

# 端到端（preproc → lang）：%assign 把 'ab' 折成 25185 之后 db 必须被拒收。
# 分段驱动不够——折叠发生在 preproc、值域检查发生在 lang，只有串起来才钉得住
# 「不静默截断」这条契约（ADR-0031 D2 / ADR-0051）。
add_test(NAME golden_assign_charconst_db
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/assign_charconst_db.asm
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_pipeline_fail.cmake)
set_tests_properties(golden_assign_charconst_db PROPERTIES
    PASS_REGULAR_EXPRESSION "value 25185 out of range for db")

# 收窄点两族（ADR-0068）：warn 档下 A 族越界报 AS241 并按字段宽度截断，
# 照常出产物。产物与 trunc / & 0xFF 同字节——这就是「收窄」的定义。
add_test(NAME golden_number_overflow_warn
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/number_overflow_warn.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/number_overflow_warn.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin;--number-overflow;warn"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)
set_tests_properties(golden_number_overflow_warn PROPERTIES
    PASS_REGULAR_EXPRESSION "AS241.+value 300 out of range for db")

# 同一份源在默认档仍拒收（ADR-0031 D2 不动）：正负两路共同钉住
# 「档位只改严厉度、不改语义」——warn 档多出来的只是 AS241 与产物。
add_test(NAME golden_number_overflow_error
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/number_overflow_warn.asm
        -DSTEM=number_overflow_error
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_pipeline_fail.cmake)
set_tests_properties(golden_number_overflow_error PROPERTIES
    PASS_REGULAR_EXPRESSION "AS023.+value 300 out of range for db")

# 折叠值与字面量走同一条 A 族通道：%assign 折出的 64 位常量装进 db/dw/dd 时，
# warn 档照样按字段宽度截断（ADR-0068 D2/D3）。这条把「字符常量 → 折叠 →
# 越界截断」串成闭环，证明 warn 档不区分值来自字面量还是宏折叠。
add_test(NAME golden_charconst_truncate
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/charconst_truncate.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/charconst_truncate.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin;--number-overflow;warn"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)
set_tests_properties(golden_charconst_truncate PROPERTIES
    PASS_REGULAR_EXPRESSION "AS241.+value 7523094288207667809 out of range for db")

# 同一份源的默认档：仍按 AS023 拒收（ADR-0031 D2 / ADR-0068 D4 不因来源放宽）。
# 与上一条配对，钉住「截断只由档位打开、不由值来源打开」。
add_test(NAME golden_charconst_truncate_error
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/charconst_truncate.asm
        -DSTEM=charconst_truncate_error
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_pipeline_fail.cmake)
set_tests_properties(golden_charconst_truncate_error PROPERTIES
    PASS_REGULAR_EXPRESSION "AS023.+value 7523094288207667809 out of range for db")

# times 与 $$（ADR-0073）：IBM PC 引导扇区必须恰好 512 字节、末两字节 55 AA。
# 填充量由 `times 510-($-$$) db 0` 反算，因此它与 nasm -f bin 逐字节一致。
add_test(NAME golden_times_mbr
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/times_mbr.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/times_mbr.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)

# 同一份扇区只把 2 字节指令换成 3 字节：产物仍 512、签名仍落 510。
# 这条是 ADR-0073 的核心收益——手算常量在这里会变 513 且不报错。
add_test(NAME golden_times_mbr_grow
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/times_mbr_grow.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/times_mbr_grow.hex
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -P ${GOLDEN_DIR}/run_pipeline.cmake)

# 计数是 critical expression：前向引用必须在布局期就拒绝（AS242 点名符号）。
add_test(NAME golden_times_forward_ref
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/times_forward_ref.asm
        "-DARGS2=--syntax=nasm;--no-preprocess;-f;bin"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_pipeline_fail.cmake)
set_tests_properties(golden_times_forward_ref PROPERTIES
    PASS_REGULAR_EXPRESSION "AS242.+later' is not defined yet")

# 汇编期错误：不支持的指令助记符
add_test(NAME golden_lang_asm_insn
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_asm_insn.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_asm_insn PROPERTIES
    PASS_REGULAR_EXPRESSION "unsupported instruction 'xtest'")

# ---------------- 多错误恢复（ADR-0039） ----------------
# 每层各一条：层内报全、层间不级联。EXPECT_ERRORS 数的是 `: error: ` 的
# 条数，所以「一条失败语句只报一条」是硬断言，恢复过程多吐一条就会失败。

# 词法：两处未结束字符串 + 一处非法字符 = 3
add_test(NAME golden_lang_multi_lex
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_multi_lex.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=3
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_multi_lex PROPERTIES
    PASS_REGULAR_EXPRESSION "unexpected character '@'")

# 语法：三条失败语句 = 3（同步过程不得产生次生诊断）
add_test(NAME golden_lang_multi_parse
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_multi_parse.ttm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=3
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_multi_parse PROPERTIES
    PASS_REGULAR_EXPRESSION "unknown directive 'bogus'")

# 执行：三处宏元数错误 = 3
add_test(NAME golden_lang_multi_exec
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_multi_exec.ttm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=3
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_multi_exec PROPERTIES
    PASS_REGULAR_EXPRESSION "expects 1..1 argument")

# 汇编：三个坏助记符（第一趟）+ 一个未定义符号（第二趟）= 4
add_test(NAME golden_lang_multi_asm
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_multi_asm.asm
        "-DARGS=--syntax=tatum"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=4
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_multi_asm PROPERTIES
    PASS_REGULAR_EXPRESSION "undefined symbol 'nowhere'")

# 错误上限：五处错误在 --max-errors 2 下只输出两条 + 一条终止说明
add_test(NAME golden_lang_max_errors
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_max_errors.asm
        "-DARGS=--syntax=tatum;--max-errors;2"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=3
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_max_errors PROPERTIES
    PASS_REGULAR_EXPRESSION "too many errors \\(limit 2\\), stopping")

# --max-errors 0 = 不限制：同一份文件五处错误全报
add_test(NAME golden_lang_max_errors_off
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_max_errors.asm
        "-DARGS=--syntax=tatum;--max-errors;0"
        -DEXPECT_RC=1
        -DEXPECT_ERRORS=5
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_max_errors_off PROPERTIES
    PASS_REGULAR_EXPRESSION "unsupported instruction 'bogus5'")

# --dump-tokens：词法后转储记号流（kind、原文、行列）
add_test(NAME golden_lang_dump_tokens
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_dump_tokens.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/lang_dump_tokens.dump
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/lang_dump_tokens.dump
        "-DARGS=--syntax=tatum;--dump-tokens"
        -P ${GOLDEN_DIR}/run_case.cmake)

# --emit-doc：lang 前端文档注释的三种渲染（TC-405 / ADR-0253）
foreach(fmt json markdown html)
    add_test(NAME golden_lang_doc_${fmt}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            "-DARGS=--syntax=tatum;--emit-doc;${fmt}"
            -DARGS_POST=${GOLDEN_DIR}/cases/lang_doc.ttm
            -DEXPECTED=${GOLDEN_DIR}/expected/lang_doc.${fmt}
            -DCAPTURE_STDOUT=1
            -P ${GOLDEN_DIR}/run_case.cmake)
endforeach()

# --emit-doc 的 #struct 文档条目（TC-467 / ADR-0277）
foreach(fmt json markdown html)
    add_test(NAME golden_lang_doc_struct_${fmt}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            "-DARGS=--syntax=tatum;--emit-doc;${fmt}"
            -DARGS_POST=${GOLDEN_DIR}/cases/lang_doc_struct.ttm
            -DEXPECTED=${GOLDEN_DIR}/expected/lang_doc_struct.${fmt}
            -DCAPTURE_STDOUT=1
            -P ${GOLDEN_DIR}/run_case.cmake)
endforeach()

# --emit-doc 失败路径：格式非法、前端不支持、与转储模式互斥
add_test(NAME golden_lang_doc_bad_format
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_doc.ttm
        "-DARGS=--syntax=tatum;--emit-doc;bogus"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_doc_bad_format PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid doc format")

add_test(NAME golden_lang_doc_wrong_frontend
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_doc.ttm
        "-DARGS=--syntax=masm;--emit-doc;html"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_doc_wrong_frontend PROPERTIES
    PASS_REGULAR_EXPRESSION "--emit-doc requires --syntax=tatum")

add_test(NAME golden_lang_doc_conflict
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_doc.ttm
        "-DARGS=--syntax=tatum;--emit-doc;html;--dump-tokens"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_doc_conflict PROPERTIES
    PASS_REGULAR_EXPRESSION "mutually exclusive")

# 词法错误时 --dump-tokens 仍输出已扫到的部分记号（stdout），再报错退出
add_test(NAME golden_lang_dump_tokens_err
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/lang_dump_tokens_err.asm
        "-DARGS=--syntax=tatum;--dump-tokens"
        -DEXPECT_STDOUT=${GOLDEN_DIR}/expected/lang_dump_tokens_err.dump
        -DEXPECT_RC=1
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_dump_tokens_err PROPERTIES
    PASS_REGULAR_EXPRESSION "invalid numeric literal")

# -E（停在展开）与 --dump-tokens（汇编期替代输出）互斥
add_test(NAME golden_lang_cli_dump_without_lang
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/lang_basic.ttm
        "-DARGS=--syntax=nasm;-E;--dump-tokens"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_lang_cli_dump_without_lang PROPERTIES
    PASS_REGULAR_EXPRESSION "and --dump-tokens are mutually exclusive")

# ---------------- 按码抑制（ADR-0057） ----------------
# 只对 warning/note 生效，被抑制即完全丢弃：stderr 为空、退出码不变。

# --suppress PP072：那条 %warning 不出现，退出码仍为 0
add_test(NAME golden_cli_suppress_warn
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/suppress_warn.asm
        -DARGS=--suppress=PP072
        -DEXPECT_RC=0
        -DEXPECT_ERRORS=0
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_suppress_warn PROPERTIES
    FAIL_REGULAR_EXPRESSION "warning")

# 对照组：不抑制时必须出现，证明上一条不是「本来就没输出」
add_test(NAME golden_cli_suppress_warn_keep
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/suppress_warn.asm
        -DEXPECT_RC=0
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_suppress_warn_keep PROPERTIES
    PASS_REGULAR_EXPRESSION "warning\\[PP072\\]: keep me")

# --show-suppressed（ADR-0059）：被抑制的诊断仍然丢弃，只在末尾补一条统计；
# 断言里同时要求「没有 warning 行」与「有 CL020 汇总」，两者缺一都不算过。
add_test(NAME golden_cli_show_suppressed
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/suppress_warn.asm
        "-DARGS=--suppress=PP072;--show-suppressed"
        -DEXPECT_RC=0
        -DEXPECT_ERRORS=0
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_show_suppressed PROPERTIES
    PASS_REGULAR_EXPRESSION "note\\[CL020\\]: suppressed 1 diagnostic: PP072 x1"
    FAIL_REGULAR_EXPRESSION "warning")

# 环境变量来源（第三来源）：TATUM_SUPPRESS 同样生效
add_test(NAME golden_cli_suppress_env
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/suppress_warn.asm
        -DEXPECT_RC=0
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_suppress_env PROPERTIES
    ENVIRONMENT "TATUM_SUPPRESS=PP072"
    FAIL_REGULAR_EXPRESSION "warning")

# error 码不可抑制：--suppress PP071 直接报 CL017 并退 2
add_test(NAME golden_cli_suppress_error
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/fail_cases/suppress_warn.asm
        "-DARGS=--suppress=PP072;--suppress=PP071"
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_fail.cmake)
set_tests_properties(golden_cli_suppress_error PROPERTIES
    PASS_REGULAR_EXPRESSION "error\\[CL017\\]: suppress 'PP071'")

# ---------------- 反汇编诊断（ADR-0058 / TC-082） ----------------
# 用例源只有 `db` 字节序列，由 run_disasm.cmake 现汇编成 flat binary 再反汇编，
# 分别比较 stdout 与 stderr（诊断是本卡的主角，不能只比 stdout）。

# 四类未识别：默认开、按类只报首条、末尾一行汇总；stdout 逐字节不变
add_test(NAME golden_disasm_unknown_bytes
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_unknown_bytes.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_unknown_bytes.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_unknown_bytes.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_unknown_bytes.bin
        "-DARGS=--disasm-bits;32"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# 同一份字节、同样的清单，但 stderr 为空：--suppress DS 关掉整个前缀
add_test(NAME golden_disasm_suppress_all
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_unknown_bytes.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_unknown_bytes.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_empty.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_suppress_all.bin
        "-DARGS=--disasm-bits;32;--suppress;DS"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# 只关 DS001：DS003 仍报，汇总里也不再有 DS001 的计数（抑制即丢弃）
add_test(NAME golden_disasm_suppress_one
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_unknown_bytes.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_unknown_bytes.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_suppress_one.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_suppress_one.bin
        "-DARGS=--disasm-bits;32;--suppress;DS001"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# 干净输入：没有任何诊断
add_test(NAME golden_disasm_clean
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_clean.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_clean.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_empty.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_clean.bin
        "-DARGS=--disasm-bits;32"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# DS002 与 DS004：截断与「合法但写不出」，第一条诊断在偏移 0（+0x0 必须渲染出来）
add_test(NAME golden_disasm_trunc_unencodable
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_trunc_unencodable.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_trunc_unencodable.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_trunc_unencodable.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_trunc_unencodable.bin
        "-DARGS=--disasm-bits;32"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# 配置文件里的 suppress 对 --disasm 也生效（ADR-0058 D5：三来源对齐）
add_test(NAME golden_disasm_suppress_config
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_unknown_bytes.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_unknown_bytes.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_empty.err
        -DWORKING_DIR=${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_ok
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_ok/disasm_suppress_config.bin
        "-DARGS=--disasm-bits;32"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# --show-suppressed 在反汇编路径上也要生效（ADR-0059 D5 的第二条出口）：
# DS 全部被抑制时 stderr 只剩这条统计（DS005 汇总也因「被抑制的类不计数」
# 而不发，所以只有 DS001/DS003 两条）
add_test(NAME golden_disasm_show_suppressed
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_unknown_bytes.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_unknown_bytes.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_show_suppressed.err
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_show_suppressed.bin
        "-DARGS=--disasm-bits;32;--suppress;DS;--show-suppressed"
        -P ${GOLDEN_DIR}/run_disasm.cmake)

# 配置文件非法：不静默跳过，直接 CL013 退 2（ADR-0058 D5 的代价）
add_test(NAME golden_disasm_bad_config
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/disasm_clean.asm
        -DEXPECTED_OUT=${GOLDEN_DIR}/expected/disasm_empty.out
        -DEXPECTED_ERR=${GOLDEN_DIR}/expected/disasm_bad_config.err
        -DWORKING_DIR=${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_bad
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_bad/disasm_bad_config.bin
        -DEXPECT_RC=2
        -P ${GOLDEN_DIR}/run_disasm.cmake)

file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_ok")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_ok/tatum.jsonc"
     "{ \"suppress\": [\"DS\"] }\n")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_bad")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/disasm_cfg_bad/tatum.jsonc"
     "{ bad json\n")

# ---------------- 源文件后缀契约（ADR-0259 / TC-410） ----------------
# `.ttm` + `--syntax=nasm|masm` 发 CL025 告警但照常编译（rc 0）；其余组合保持静默。

add_test(NAME golden_syntax_nasm_ttm_warn
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn_plain.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_nasm.bin
        "-DARGS=--syntax=nasm"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_syntax_nasm_ttm_warn PROPERTIES
    PASS_REGULAR_EXPRESSION "warning\\[CL025\\]")

add_test(NAME golden_syntax_masm_ttm_warn
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn_plain.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_masm.bin
        "-DARGS=--syntax=masm"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_syntax_masm_ttm_warn PROPERTIES
    PASS_REGULAR_EXPRESSION "warning\\[CL025\\]")

# 负向：asm86 方言、标准输入、默认方言、`.asm` 后缀均不得告警
add_test(NAME golden_syntax_asm86_ttm_silent
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn_plain.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_asm86.bin
        "-DARGS=--syntax=asm86"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_syntax_asm86_ttm_silent PROPERTIES
    FAIL_REGULAR_EXPRESSION "CL025")

add_test(NAME golden_syntax_nasm_stdin_silent
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn_plain.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_stdin.bin
        "-DARGS=--syntax=nasm"
        -DHEX=1
        -DUSE_STDIN=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_syntax_nasm_stdin_silent PROPERTIES
    FAIL_REGULAR_EXPRESSION "CL025")

add_test(NAME golden_ttm_default_silent
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn.ttm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_default.bin
        "-DARGS=--syntax=tatum"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_ttm_default_silent PROPERTIES
    FAIL_REGULAR_EXPRESSION "CL025")

add_test(NAME golden_syntax_nasm_asm_silent
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/syntax_ttm_warn.asm
        -DEXPECTED=${GOLDEN_DIR}/expected/syntax_ttm_warn.hex
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/syntax_ttm_warn_asm.bin
        "-DARGS=--syntax=nasm"
        -DHEX=1
        -P ${GOLDEN_DIR}/run_case.cmake)
set_tests_properties(golden_syntax_nasm_asm_silent PROPERTIES
    FAIL_REGULAR_EXPRESSION "CL025")
