# 运行 tatum 处理 CASE，预期非零退出码；stderr 打印到 stdout
# 供 ctest PASS_REGULAR_EXPRESSION 匹配。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()

execute_process(
    COMMAND "${EXE}" ${ARGS} "${CASE}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)

if(rc EQUAL 0)
    message(FATAL_ERROR "expected failure but tatum exited 0")
endif()

execute_process(COMMAND "${CMAKE_COMMAND}" -E echo "${stderr}")
