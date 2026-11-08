# 运行 tatum 处理 CASE，输出与 EXPECTED 比较（行尾归一化后按文本比较）。
# 可选：ARGS（额外命令行参数，如 -I 目录或 -D 定义）。
# 可选：ARGS_POST（置于操作数之后的参数，用于验证 GNU 排列语义）。
# 可选：USE_STDIN（非空时以 "-" 作为输入，CASE 内容经标准输入传入）。
# 可选：NORMALIZE（路径前缀，实际/期望输出中的该前缀替换为 <root>）。
# 可选：PREEXISTING（非空时先写入目标输出文件，验证替换已存在文件的路径）。
# 可选：ENV_NAME/ENV_VALUE（运行前把环境变量设为指定值，用于 %ifenv 用例）。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()
if(NOT DEFINED ARGS_POST)
    set(ARGS_POST "")
endif()
if(NOT DEFINED USE_STDIN)
    set(USE_STDIN "")
endif()
if(NOT DEFINED NORMALIZE)
    set(NORMALIZE "")
endif()
if(NOT DEFINED ENV_NAME)
    set(ENV_NAME "")
endif()
if(NOT DEFINED ENV_VALUE)
    set(ENV_VALUE "")
endif()
if(NOT ENV_NAME STREQUAL "")
    set(ENV{${ENV_NAME}} "${ENV_VALUE}")
endif()
if(DEFINED PREEXISTING AND NOT PREEXISTING STREQUAL "")
    file(WRITE "${OUT}" "stale\n")
endif()

if(USE_STDIN)
    execute_process(
        COMMAND "${EXE}" ${ARGS} -o "${OUT}" - ${ARGS_POST}
        INPUT_FILE "${CASE}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
else()
    execute_process(
        COMMAND "${EXE}" ${ARGS} -o "${OUT}" "${CASE}" ${ARGS_POST}
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
endif()

if(NOT rc EQUAL 0)
    message(FATAL_ERROR "tatum exited with ${rc}\n${stderr}")
endif()

if(EXISTS "${OUT}.tmp")
    message(FATAL_ERROR "temporary output left behind: ${OUT}.tmp")
endif()

file(READ "${OUT}" actual)
file(READ "${EXPECTED}" expected)
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")

if(NOT NORMALIZE STREQUAL "")
    string(REPLACE "${NORMALIZE}" "<root>" actual "${actual}")
    string(REPLACE "${NORMALIZE}" "<root>" expected "${expected}")
endif()

if(NOT actual STREQUAL expected)
    message(FATAL_ERROR
        "output mismatch for ${CASE}\n"
        "--- actual ---\n${actual}\n"
        "--- expected ---\n${expected}")
endif()
