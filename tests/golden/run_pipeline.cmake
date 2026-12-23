# 两段式流水线的成功用例驱动：先跑前段（ARGS1）产出中间文件，再以中间文件
# 为输入跑后段（ARGS2），要求两段退出码均为 0，然后把后段产物按字节内容
# （小写十六进制）与 EXPECTED 比较。
#
# 存在理由：文本预处理方言的流水线是串联的（`-E` 只展开文本，`--no-preprocess`
# 才求值并发射字节，ADR-0260）。只跑前段的 golden 比较的是**中间文本**，钉不住「折成 25185 之后
# 写出来的到底是哪几个字节」——ADR-0051 的数值语义与 ADR-0031 D7 的字符串
# 零填充都需要真汇编一次才验得到。与 run_pipeline_fail.cmake 互为正/负两路。
#
# 前段的 stderr 不作为失败依据：`%assign` 折叠字符常量会发 PP027 警告，
# 这是预期内的提示（ADR-0051 D2），不阻断构建。
#
# 必需：EXE、CASE、EXPECTED、ARGS2
# 可选：ARGS1（前段参数，默认 `--syntax=nasm -E`，即 NASM 方言展开文本）
if(NOT DEFINED CASE)
    message(FATAL_ERROR "CASE is required")
endif()
if(NOT DEFINED EXPECTED)
    message(FATAL_ERROR "EXPECTED is required")
endif()
if(NOT DEFINED ARGS1)
    set(ARGS1 "--syntax=nasm;-E")
endif()
if(NOT DEFINED ARGS2)
    message(FATAL_ERROR "ARGS2 is required")
endif()

# 可选：STEM（中间文件主干，默认取 CASE 的文件名）。同一份 CASE 被正/负两路
# 复用时必须显式区分——否则两条用例的中间 `.pp` 撞同一路径，`ctest -j` 下
# 一条会把另一条正在写的文件覆盖掉，报的是 `IO004: cannot write output file`
# 这种与语义无关的错（TC-103 附带，BUG-024）。
get_filename_component(_name "${CASE}" NAME_WE)
if(DEFINED STEM)
    set(_name "${STEM}")
endif()
set(_pp "${CMAKE_CURRENT_BINARY_DIR}/${_name}.pp")
if(NOT DEFINED OUT)
    set(OUT "${CMAKE_CURRENT_BINARY_DIR}/${_name}.bin")
endif()

execute_process(
    COMMAND "${EXE}" ${ARGS1} -o "${_pp}" "${CASE}"
    RESULT_VARIABLE rc1
    OUTPUT_VARIABLE out1
    ERROR_VARIABLE err1)
if(NOT rc1 EQUAL 0)
    message(FATAL_ERROR
        "preproc stage failed (rc=${rc1})\n${err1}")
endif()
if(NOT EXISTS "${_pp}")
    message(FATAL_ERROR "preproc stage produced no intermediate file: ${_pp}")
endif()

execute_process(
    COMMAND "${EXE}" ${ARGS2} -o "${OUT}" "${_pp}"
    RESULT_VARIABLE rc2
    OUTPUT_VARIABLE out2
    ERROR_VARIABLE err2)
if(NOT rc2 EQUAL 0)
    message(FATAL_ERROR
        "lang stage failed (rc=${rc2})\n${err2}")
endif()
if(NOT EXISTS "${OUT}")
    message(FATAL_ERROR "lang stage produced no output file: ${OUT}")
endif()

file(READ "${OUT}" hex_actual HEX)
file(READ "${EXPECTED}" hex_expected)
string(REGEX REPLACE "[ \t\r\n]+" "" hex_expected "${hex_expected}")
string(TOLOWER "${hex_expected}" hex_expected)
if(NOT hex_actual STREQUAL hex_expected)
    message(FATAL_ERROR
        "binary output mismatch for ${CASE}\n"
        "--- actual hex ---\n${hex_actual}\n"
        "--- expected hex ---\n${hex_expected}")
endif()

# 成功路径也把后段的 stderr 转给 ctest：warn 档（--number-overflow warn）
# 的产物与默认档的截断写法同字节，但「有没有真的发出 AS241」只能从
# stderr 看到，用例要能用 PASS_REGULAR_EXPRESSION 断言它。
message("${err2}")
