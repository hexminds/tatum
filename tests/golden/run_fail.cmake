# 运行 tatum 处理 CASE，预期失败；stderr 打印到 stdout
# 供 ctest PASS_REGULAR_EXPRESSION 匹配。
# 可选：ARGS（额外命令行参数，按 CMake 列表给出）。
# 可选：EXPECT_RC（精确退出码；未设置时只要求非零）。
# 可选：EXPECT_ERRORS（stderr 里 `: error[CODE]: ` 的条数；用于多错误恢复，
#       注意 `too many errors (limit N), stopping` 也计入）。
# 可选：COPY_CASE（先把 CASE 复制到该路径，再以该副本作为输入）。
# 可选：ORIGINAL（与失败后的输入文件比较，验证源文件未被修改）。
# 可选：EXPECT_STDOUT（期望的标准输出文件；设置时先比较 stdout）。
# 可选：USE_STDIN（非空时以 "-" 作为输入，CASE 内容经标准输入传入）。
# 可选：EXPECT_EMPTY_STDOUT（非空时要求标准输出为空）。
# 可选：WORKING_DIR（进程工作目录，用于验证默认配置文件查找；默认 "."）。
# 可选：NO_CASE（非空时不追加输入文件参数，用于「缺输入文件」这类用例）。
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()
# 本套负向用例绝大多数钉的是 NASM 方言 % 预处理阶段的诊断（ADR-0260）。
# ARGS 里没点名方言或执行模式时补 `--syntax=nasm -E`，点名了就交给用例。
# 与 run_case.cmake 同一判据，`tests/gen_test_report.py` 复现的也是这一条，
# 两处必须同改。
if(NOT ARGS MATCHES "--syntax|--no-preprocess|--preprocess|--emit-asm|--dump-tokens|--disasm|--emit-doc|-M|--dependencies|(^| )-E( |$)")
    if(ARGS STREQUAL "")
        set(ARGS "--syntax=nasm;-E")
    else()
        set(ARGS "--syntax=nasm;-E;${ARGS}")
    endif()
endif()
if(NOT DEFINED NO_CASE)
    set(NO_CASE "")
endif()
if(NOT DEFINED USE_STDIN)
    set(USE_STDIN "")
endif()
if(NOT DEFINED EXPECT_EMPTY_STDOUT)
    set(EXPECT_EMPTY_STDOUT "")
endif()
if(NOT DEFINED EXPECT_STDOUT)
    set(EXPECT_STDOUT "")
endif()
if(NOT DEFINED EXPECT_RC)
    set(EXPECT_RC "")
endif()
if(NOT DEFINED EXPECT_ERRORS)
    set(EXPECT_ERRORS "")
endif()
if(NOT DEFINED COPY_CASE)
    set(COPY_CASE "")
endif()
if(NOT DEFINED ORIGINAL)
    set(ORIGINAL "")
endif()
if(NOT DEFINED WORKING_DIR)
    set(WORKING_DIR ".")
endif()

if(NOT COPY_CASE STREQUAL "")
    configure_file("${CASE}" "${COPY_CASE}" COPYONLY)
    set(CASE "${COPY_CASE}")
endif()

if(USE_STDIN)
    execute_process(
        COMMAND "${EXE}" ${ARGS} -
        WORKING_DIRECTORY "${WORKING_DIR}"
        INPUT_FILE "${CASE}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
elseif(NO_CASE)
    execute_process(
        COMMAND "${EXE}" ${ARGS}
        WORKING_DIRECTORY "${WORKING_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
else()
    execute_process(
        COMMAND "${EXE}" ${ARGS} "${CASE}"
        WORKING_DIRECTORY "${WORKING_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr)
endif()

if(EXPECT_RC STREQUAL "")
    if(rc EQUAL 0)
        message(FATAL_ERROR "expected failure but tatum exited 0")
    endif()
elseif(NOT rc EQUAL EXPECT_RC)
    message(FATAL_ERROR "expected exit code ${EXPECT_RC}, got ${rc}\n${stderr}")
endif()

if(NOT EXPECT_ERRORS STREQUAL "")
    string(REPLACE "\r\n" "\n" err_norm "${stderr}")
    # 码是必需契约（ADR-0056 D9）：诊断恒为 `: error[CL005]: `。收紧后任何
    # 退回无码形态的回归都会在这里判红（TC-080）。
    string(REGEX MATCHALL ": error\\[[A-Z][A-Z][0-9][0-9][0-9]\\]: " hits
           "${err_norm}")
    list(LENGTH hits n_errors)
    if(NOT n_errors EQUAL EXPECT_ERRORS)
        message(FATAL_ERROR
            "expected ${EXPECT_ERRORS} error(s), got ${n_errors}\n${stderr}")
    endif()
endif()

if(NOT EXPECT_STDOUT STREQUAL "")
    file(READ "${EXPECT_STDOUT}" want)
    string(REPLACE "\r\n" "\n" want "${want}")
    string(REPLACE "\r\n" "\n" got "${stdout}")
    if(NOT "${got}" STREQUAL "${want}")
        message(FATAL_ERROR
            "stdout mismatch\nexpected:\n${want}\ngot:\n${got}")
    endif()
endif()

if(NOT EXPECT_EMPTY_STDOUT STREQUAL "" AND NOT stdout STREQUAL "")
    message(FATAL_ERROR "expected empty stdout, got:\n${stdout}")
endif()

if(NOT ORIGINAL STREQUAL "")
    file(READ "${ORIGINAL}" before)
    file(READ "${CASE}" after)
    if(NOT before STREQUAL after)
        message(FATAL_ERROR "input file '${CASE}' was modified by failing run")
    endif()
endif()

# 把 stderr 转给 ctest 的 PASS/FAIL_REGULAR_EXPRESSION 匹配。
# 用 message() 而不是 `cmake -E echo`：后者要把整段输出当成**一个命令行参数**
# 再传给子进程，递归宏用例的 257 行回溯链已经到 25 KB，加上诊断码后越过
# Windows 的命令行长度上限，execute_process 静默失败、输出为空，失败信息
# 只剩「正则没找到」——2026-11-21 的 TC-077 在这里红过一次。
message("${stderr}")
