# 运行 tatum 处理 CASE，输出与 EXPECTED 比较（行尾归一化后按文本比较）。
# 可选：ARGS（额外命令行参数，如 -I 目录或 -D 定义）。ARGS 未点名方言或
#        执行模式时，本脚本补 --syntax=nasm -E（这套用例比较的是 NASM 方言
#        的 % 预处理文本；tatum 原生用例须显式给 --syntax=tatum）。
# 可选：ARGS_POST（置于操作数之后的参数，用于验证 GNU 排列语义）。
# 可选：USE_STDIN（非空时以 "-" 作为输入，CASE 内容经标准输入传入）。
# 可选：NORMALIZE（路径前缀，实际/期望输出中的该前缀替换为 <root>）。
# 可选：PREEXISTING（非空时先写入目标输出文件，验证替换已存在文件的路径）。
# 可选：ENV_NAME/ENV_VALUE（运行前把环境变量设为指定值，用于 %ifenv 用例）。
# 可选：WORKING_DIR（进程工作目录，用于验证默认配置文件查找；默认 "."）。
# 可选：CAPTURE_STDOUT（非空时不传 -o 与输入文件，直接比较可执行文件的
#       标准输出，用于 --show-config 等只打印配置的用例）。
# 可选：HEX（非空时按字节内容的小写十六进制比较，用于 flat binary 等
#       二进制输出；EXPECTED 保存十六进制文本，其中的空白被忽略）。
# 可选：COMPARE（比较该文件而不是 OUT；用于 -l 清单等由其他选项写出的
#       副产物文件）。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()
# 本套 golden 比较的是**NASM 方言的 % 预处理文本**（ADR-0260：宏系统绑定到
# --syntax）。ARGS 里没点名方言或执行模式时显式补 `--syntax=nasm -E`；点名了
# 就完全交给用例（--syntax / -E / --no-preprocess / --emit-asm / --dump-tokens /
# --disasm / --emit-doc）。`tests/gen_test_report.py` 复现的也是这一条，两处
# 判据必须同改。
if(NOT ARGS MATCHES "--syntax|--no-preprocess|--preprocess|--emit-asm|--dump-tokens|--disasm|--emit-doc|-M|--dependencies|(^| )-E( |$)")
    if(ARGS STREQUAL "")
        set(ARGS "--syntax=nasm;-E")
    else()
        set(ARGS "--syntax=nasm;-E;${ARGS}")
    endif()
endif()
if(NOT DEFINED HEX)
    set(HEX "")
endif()
if(NOT DEFINED COMPARE)
    set(COMPARE "")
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
if(NOT DEFINED WORKING_DIR)
    set(WORKING_DIR ".")
endif()
if(NOT ENV_NAME STREQUAL "")
    set(ENV{${ENV_NAME}} "${ENV_VALUE}")
endif()
if(DEFINED PREEXISTING AND NOT PREEXISTING STREQUAL "")
    file(WRITE "${OUT}" "stale\n")
endif()

if(DEFINED CAPTURE_STDOUT AND NOT CAPTURE_STDOUT STREQUAL "")
    execute_process(
        COMMAND "${EXE}" ${ARGS} ${ARGS_POST}
        WORKING_DIRECTORY "${WORKING_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
    if(NOT rc EQUAL 0)
        message(FATAL_ERROR "tatum exited with ${rc}\n${stderr}")
    endif()
    set(actual "${stdout}")
    file(READ "${EXPECTED}" expected)
else()
    if(USE_STDIN)
        execute_process(
            COMMAND "${EXE}" ${ARGS} -o "${OUT}" - ${ARGS_POST}
            WORKING_DIRECTORY "${WORKING_DIR}"
            INPUT_FILE "${CASE}"
            RESULT_VARIABLE rc
            OUTPUT_VARIABLE stdout
            ERROR_VARIABLE stderr)
    else()
        execute_process(
            COMMAND "${EXE}" ${ARGS} -o "${OUT}" "${CASE}" ${ARGS_POST}
            WORKING_DIRECTORY "${WORKING_DIR}"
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

    if(NOT COMPARE STREQUAL "")
        set(CHECK_FILE "${COMPARE}")
    else()
        set(CHECK_FILE "${OUT}")
    endif()

    if(NOT HEX STREQUAL "")
        # 二进制输出：按小写十六进制比较，避免文本读取处理 NUL 字节
        file(READ "${CHECK_FILE}" hex_actual HEX)
        file(READ "${EXPECTED}" hex_expected)
        string(REGEX REPLACE "[ \t\r\n]+" "" hex_expected "${hex_expected}")
        string(TOLOWER "${hex_expected}" hex_expected)
        if(NOT hex_actual STREQUAL hex_expected)
            message(FATAL_ERROR
                "binary output mismatch for ${CASE}\n"
                "--- actual hex ---\n${hex_actual}\n"
                "--- expected hex ---\n${hex_expected}")
        endif()
        if(NOT stderr STREQUAL "")
            message("${stderr}")
        endif()
        return()
    endif()

    file(READ "${CHECK_FILE}" actual)
    file(READ "${EXPECTED}" expected)
endif()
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

# 成功路径把 stderr 转给 ctest：CL025 这类 warn 档诊断只在 stderr 出现，
# 用例要能用 PASS/FAIL_REGULAR_EXPRESSION 断言它（与 run_pipeline.cmake 同款）。
if(NOT stderr STREQUAL "")
    message("${stderr}")
endif()
