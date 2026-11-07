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
    undef
    continuation
    include_rel
    if_basic
    if_nested
    ifdef
    ifidn
    iftypes
)

foreach(c ${GOLDEN_CASES})
    add_test(NAME golden_${c}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            -DCASE=${GOLDEN_DIR}/cases/${c}.tasm
            -DEXPECTED=${GOLDEN_DIR}/expected/${c}.asm
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/${c}.out
            -P ${GOLDEN_DIR}/run_case.cmake)
endforeach()

# %include 经 -I 搜索路径
add_test(NAME golden_include_path
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/include_path.tasm
        -DEXPECTED=${GOLDEN_DIR}/expected/include_path.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/include_path.out
        -DARGS=-I${GOLDEN_DIR}/cases/libdir
        -P ${GOLDEN_DIR}/run_case.cmake)

# 命令行 -D 预定义
add_test(NAME golden_cmdline_define
    COMMAND ${CMAKE_COMMAND}
        -DEXE=$<TARGET_FILE:tatum>
        -DCASE=${GOLDEN_DIR}/cases/cmdline_define.tasm
        -DEXPECTED=${GOLDEN_DIR}/expected/cmdline_define.asm
        -DOUT=${CMAKE_CURRENT_BINARY_DIR}/cmdline_define.out
        -DARGS=-DWITHDEF=123
        -P ${GOLDEN_DIR}/run_case.cmake)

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
)

foreach(spec ${GOLDEN_FAIL_CASES})
    string(REPLACE ":" ";" parts ${spec})
    list(GET parts 0 c)
    list(GET parts 1 re)
    add_test(NAME golden_${c}
        COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:tatum>
            -DCASE=${GOLDEN_DIR}/fail_cases/${c}.tasm
            -P ${GOLDEN_DIR}/run_fail.cmake)
    set_tests_properties(golden_${c} PROPERTIES
        PASS_REGULAR_EXPRESSION "${re}")
endforeach()
