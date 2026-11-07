# 运行 tatum 处理 CASE，输出与 EXPECTED 比较（行尾归一化后按文本比较）。
# 可选：ARGS（额外命令行参数，如 -I 目录或 -D 定义）。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()

execute_process(
    COMMAND "${EXE}" ${ARGS} -o "${OUT}" "${CASE}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)

if(NOT rc EQUAL 0)
    message(FATAL_ERROR "tatum exited with ${rc}\n${stderr}")
endif()

file(READ "${OUT}" actual)
file(READ "${EXPECTED}" expected)
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")

if(NOT actual STREQUAL expected)
    message(FATAL_ERROR
        "output mismatch for ${CASE}\n"
        "--- actual ---\n${actual}\n"
        "--- expected ---\n${expected}")
endif()
