# 运行 tatum -M 处理 CASE，比较依赖输出。
# 必选：EXE、WORKING_DIR、CASE（相对 WORKING_DIR 的路径）、EXPECTED。
# 可选：ARGS（额外命令行参数，如 -I 目录）。
# 可选：DEPS_OUT（给出时以 -M -o 写依赖到该文件；否则依赖写入 stdout）。
# 可选：NORMALIZE（实际/期望输出中的该前缀替换为 <root>）。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()
# 这套依赖用例钉的是 %depend/%include 追踪（NASM 方言，ADR-0260）；ARGS 没点名
# 方言时补 --syntax=nasm。tatum 原生 #include 的 -M 由单元测试覆盖。
if(NOT ARGS MATCHES "--syntax")
    set(ARGS "--syntax=nasm;${ARGS}")
endif()
if(NOT DEFINED DEPS_OUT)
    set(DEPS_OUT "")
endif()
if(NOT DEFINED NORMALIZE)
    set(NORMALIZE "")
endif()

if(DEPS_OUT STREQUAL "")
    execute_process(
        COMMAND "${EXE}" -M ${ARGS} "${CASE}"
        WORKING_DIRECTORY "${WORKING_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
else()
    execute_process(
        COMMAND "${EXE}" -M ${ARGS} -o "${DEPS_OUT}" "${CASE}"
        WORKING_DIRECTORY "${WORKING_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
endif()

if(NOT rc EQUAL 0)
    message(FATAL_ERROR "tatum exited with ${rc}\n${stderr}")
endif()
if(NOT stderr STREQUAL "")
    message(FATAL_ERROR "unexpected stderr:\n${stderr}")
endif()

if(DEPS_OUT STREQUAL "")
    set(actual "${stdout}")
else()
    if(NOT stdout STREQUAL "")
        message(FATAL_ERROR "unexpected stdout with -o:\n${stdout}")
    endif()
    if(EXISTS "${DEPS_OUT}.tmp")
        message(FATAL_ERROR "temporary output left behind: ${DEPS_OUT}.tmp")
    endif()
    file(READ "${DEPS_OUT}" actual)
endif()

file(READ "${EXPECTED}" expected)
if(NOT NORMALIZE STREQUAL "")
    string(REPLACE "${NORMALIZE}" "<root>" actual "${actual}")
    string(REPLACE "${NORMALIZE}" "<root>" expected "${expected}")
endif()
string(REPLACE "\r\n" "\n" actual "${actual}")
string(REPLACE "\r\n" "\n" expected "${expected}")

if(NOT actual STREQUAL expected)
    message(FATAL_ERROR
        "dependency output mismatch for ${CASE}\n"
        "--- actual ---\n${actual}\n"
        "--- expected ---\n${expected}")
endif()
