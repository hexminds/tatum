# 默认调用（不给 -o、不给 --frontend）的产物：文件名由输入名派生、内容按字节比。
# 参数：EXE、CASE（绝对路径）、EXPECTED（十六进制文本）、OUT_DIR（产物落点，
#       每用例一个独立目录，避免 ctest -j 下互抢同一个派生名——BUG-024 的教训）。
#
# 判据（ADR-0072 D1/D2）：
#   1. 退出码 0；
#   2. OUT_DIR 下出现 <CASE 的 basename 去掉扩展名>.bin；
#   3. 该文件字节与 EXPECTED 一致。
# 输入用绝对路径、进程 cwd 是 OUT_DIR，因此第 2 条同时钉住「派生到 cwd」
# 而不是「派生到输入所在目录」。
if(NOT DEFINED OUT_DIR)
    message(FATAL_ERROR "OUT_DIR 未指定")
endif()
file(MAKE_DIRECTORY "${OUT_DIR}")

get_filename_component(stem "${CASE}" NAME_WE)
set(derived "${OUT_DIR}/${stem}.bin")
file(REMOVE "${derived}")

execute_process(
    COMMAND "${EXE}" "${CASE}"
    WORKING_DIRECTORY "${OUT_DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE stdout
    ERROR_VARIABLE stderr)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "tatum exited with ${rc}\nstdout:\n${stdout}\nstderr:\n${stderr}")
endif()

if(NOT EXISTS "${derived}")
    file(GLOB produced "${OUT_DIR}/*")
    message(FATAL_ERROR "没有派生产物 ${derived}\n目录内容:\n${produced}")
endif()

file(READ "${derived}" actual_hex HEX)
string(TOLOWER "${actual_hex}" actual_hex)
file(READ "${EXPECTED}" expected_hex)
string(REGEX REPLACE "[ \t\r\n]+" "" expected_hex "${expected_hex}")
string(TOLOWER "${expected_hex}" expected_hex)
if(NOT actual_hex STREQUAL expected_hex)
    message(FATAL_ERROR "字节不匹配：期望 ${expected_hex}\n实际 ${actual_hex}")
endif()

message("derived ok: ${derived}")
