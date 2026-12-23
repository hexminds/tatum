# 两段式流水线的失败用例驱动：先跑前段（ARGS1）产出中间文件，再以中间文件
# 为输入跑后段（ARGS2），要求后段失败且退出码为 EXPECT_RC，并且**不留产物**。
# 后段的 stderr 打到 stdout，供 ctest 的 PASS_REGULAR_EXPRESSION 匹配。
#
# 存在理由：文本预处理方言的流水线是串联的（`-E` 只展开文本，`--no-preprocess`
# 才做值域与编码检查，ADR-0260）。只用单段驱动时，「折叠后的值在下游被拒收」这条契约没法端到端
# 钉住——中间的 `.pp` 文本既可能被下游接受、也可能被拒绝，只有真跑一遍才
# 知道。ADR-0031 D2 的「db 不做静默截断」就是这类契约。
#
# 必需：EXE、CASE、ARGS2（后段参数，含 --syntax=nasm --no-preprocess）
# 可选：ARGS1（前段参数，默认 `--syntax=nasm -E`）、EXPECT_RC（默认 1）
if(NOT DEFINED CASE)
    message(FATAL_ERROR "CASE is required")
endif()
if(NOT DEFINED ARGS1)
    set(ARGS1 "--syntax=nasm;-E")
endif()
if(NOT DEFINED ARGS2)
    message(FATAL_ERROR "ARGS2 is required")
endif()
if(NOT DEFINED EXPECT_RC)
    set(EXPECT_RC 1)
endif()

# 可选：STEM（中间文件主干，默认取 CASE 的文件名）。同一份 CASE 被正/负两路
# 复用时必须显式区分，理由见 run_pipeline.cmake 同位置注释（BUG-024）。
get_filename_component(_name "${CASE}" NAME_WE)
if(DEFINED STEM)
    set(_name "${STEM}")
endif()
set(_pp "${CMAKE_CURRENT_BINARY_DIR}/${_name}.pp")
set(_out "${CMAKE_CURRENT_BINARY_DIR}/${_name}.out")

execute_process(
    COMMAND "${EXE}" ${ARGS1} -o "${_pp}" "${CASE}"
    RESULT_VARIABLE rc1
    OUTPUT_VARIABLE out1
    ERROR_VARIABLE err1)
if(NOT rc1 EQUAL 0)
    message(FATAL_ERROR
        "preproc stage failed (rc=${rc1}); the case must preprocess cleanly\n${err1}")
endif()
if(NOT EXISTS "${_pp}")
    message(FATAL_ERROR "preproc stage produced no intermediate file: ${_pp}")
endif()

execute_process(
    COMMAND "${EXE}" ${ARGS2} -o "${_out}" "${_pp}"
    RESULT_VARIABLE rc2
    OUTPUT_VARIABLE out2
    ERROR_VARIABLE err2)
if(rc2 EQUAL 0)
    message(FATAL_ERROR
        "lang stage accepted the preprocessed input but must reject it "
        "(left output at ${_out})")
endif()
if(NOT rc2 EQUAL EXPECT_RC)
    message(FATAL_ERROR "expected exit code ${EXPECT_RC}, got ${rc2}\n${err2}")
endif()
# 失败运行不得留下产物：半个目标文件比没有更坏。
if(EXISTS "${_out}")
    message(FATAL_ERROR "failing run left an output file: ${_out}")
endif()

# 把 stderr 转给 ctest 的正则匹配。理由同 run_fail.cmake：`cmake -E echo`
# 要把整段输出当作单个命令行参数，长诊断会撞 Windows 命令行上限。
message("${err2}")
