# 反汇编用例（ADR-0058）：CASE 里只有 `db 0x66, 0x8E, …` 这样的字节序列，
# 本脚本先把它汇编成 flat binary，再拿 `--disasm` 反汇编，最后分别比较
# stdout、stderr 与退出码。
#
# 为什么不直接提交 .bin：仓库的 `.gitattributes` 是 `* text=auto eol=lf`，
# 二进制会在签出时被改写；用 db 源现生成既避开这个问题，也顺带验证了
# 「汇编 → 反汇编」这一对出口真的能对上。
#
# 可选：ARGS（反汇编参数，按 CMake 列表给出，如 --disasm-bits;32）
# 可选：EXPECT_RC（默认 0）
# 可选：WORKING_DIR（运行目录；同时也决定生成的 binary 落在哪；默认 OUT 所在目录）
if(NOT DEFINED ARGS)
    set(ARGS "")
endif()
if(NOT DEFINED EXPECT_RC)
    set(EXPECT_RC 0)
endif()
if(NOT DEFINED WORKING_DIR)
    get_filename_component(WORKING_DIR "${OUT}" DIRECTORY)
endif()

get_filename_component(bin_name "${OUT}" NAME)
get_filename_component(case_abs "${CASE}" ABSOLUTE)

# 1) 生成 flat binary。--no-config 让这一步不受运行目录里 tatum.jsonc 的影响
#    （用例要验证的正是「配置文件如何影响反汇编」，不能连生成都被它带跑）。
execute_process(
    COMMAND "${EXE}" --no-config --frontend lang -f bin -o "${bin_name}" "${case_abs}"
    WORKING_DIRECTORY "${WORKING_DIR}"
    RESULT_VARIABLE rc_build
    OUTPUT_VARIABLE out_build
    ERROR_VARIABLE err_build)
if(NOT rc_build EQUAL 0)
    message(FATAL_ERROR
        "failed to build the flat binary for ${CASE} (rc=${rc_build})\n${err_build}")
endif()

# 2) 反汇编
execute_process(
    COMMAND "${EXE}" --disasm "${bin_name}" ${ARGS}
    WORKING_DIRECTORY "${WORKING_DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)

if(NOT rc EQUAL EXPECT_RC)
    message(FATAL_ERROR "expected exit code ${EXPECT_RC}, got ${rc}\n${stderr}")
endif()

# 3) 比较 stdout / stderr（行尾归一化后逐字节比较）
file(READ "${EXPECTED_OUT}" want_out)
string(REPLACE "\r\n" "\n" want_out "${want_out}")
string(REPLACE "\r\n" "\n" got_out "${stdout}")
if(NOT got_out STREQUAL want_out)
    message(FATAL_ERROR
        "stdout mismatch for ${CASE}\n--- actual ---\n${got_out}\n--- expected ---\n${want_out}")
endif()

file(READ "${EXPECTED_ERR}" want_err)
string(REPLACE "\r\n" "\n" want_err "${want_err}")
string(REPLACE "\r\n" "\n" got_err "${stderr}")
# 诊断里的坐标带输入文件名，而文件名随用例（OUT）而变：统一归一化成 <bin>，
# 这样同一份期望能被多个用例共用，也不用把路径写进 golden。
string(REPLACE "${bin_name}" "<bin>" got_err "${got_err}")
if(NOT got_err STREQUAL want_err)
    message(FATAL_ERROR
        "stderr mismatch for ${CASE}\n--- actual ---\n${got_err}\n--- expected ---\n${want_err}")
endif()
