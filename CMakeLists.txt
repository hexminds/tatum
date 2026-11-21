cmake_minimum_required(VERSION 3.16)
project(tatum VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/W4 /utf-8)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
    # 静态链接 C 运行库：生成不依赖 VC++ 可再发行组件的独立二进制
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

# 内存安全验证（ADR-0055 / TC-072、ADR-0067 / TC-099）：TATUM_SANITIZE 三个取值。
# =address 给全部目标加 AddressSanitizer。与发布构建的静态 CRT（/MT）可以共存
# ——已实测，见 ADR-0055 §1；因此这里**不动** CMAKE_MSVC_RUNTIME_LIBRARY。
# 运行时是动态 DLL（clang_rt.asan{,_dbg}_dynamic-x86_64.dll），缺了它进程
# 以 127 静默退出，故把 cl.exe 所在目录导出给测试侧注入 PATH。
set(TATUM_SANITIZE "OFF" CACHE STRING
    "Sanitizer 构建：OFF、address（MSVC / ADR-0055）或 undefined（clang-cl / ADR-0067）")
set_property(CACHE TATUM_SANITIZE PROPERTY STRINGS OFF address undefined)
if(NOT TATUM_SANITIZE MATCHES "^(OFF|address|undefined)$")
    message(FATAL_ERROR
        "TATUM_SANITIZE 只支持 OFF / address / undefined，收到：${TATUM_SANITIZE}")
endif()

# =undefined：未定义行为检查（ADR-0067）。与 =address 是两条独立的路：
# MSVC 没有 UBSan；官方 LLVM Windows 包里的 `clang_rt.ubsan_standalone` 是
# 按动态 CRT 编译并引用 MSVC 私有的 `__coe_win` 符号，既不能与静态 CRT 链接、
# 符号也不随包发布（§1 实测）——所以走 **trap 模式**：不链运行时，编译期在
# 每个检查点插 `ud1`，命中即非法指令。代价是没有诊断文字（拿不到源码行），
# 收益是零运行时、与 `/MT` 共存、拿到故障地址后可用 `llvm-symbolizer` 反查。
if(TATUM_SANITIZE STREQUAL "undefined")
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "TATUM_SANITIZE=undefined 只在 clang-cl 上可用（ADR-0067）："
            "MSVC 不提供 UBSan，当前编译器 ID 是 ${CMAKE_C_COMPILER_ID}。")
    endif()
    add_compile_options(-fsanitize=undefined -fsanitize-trap=undefined)
    message(STATUS "UBSan 已启用（trap 模式：UB → ud1 非法指令，无运行时）")
endif()

if(TATUM_SANITIZE STREQUAL "address")
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "MSVC")
        message(FATAL_ERROR
            "TATUM_SANITIZE=address 只在 MSVC 上验证过（ADR-0055 D1）；"
            "换工具链须先重跑 §1 的三条实测。")
    endif()
    # /Oy- 是 MSVC ASan 的硬要求（省略帧指针会让栈报告失真）；
    # /INCREMENTAL:NO 避开增量链接与 ASan 插桩的已知冲突；
    # /DEBUG 必须显式加——Release 默认不带 PDB 时链接器会报 LNK4302
    # 「请将 /DEBUG 添加到链接命令行，以便更好地报告 ASAN 错误」。
    add_compile_options(/fsanitize=address /Zi /Oy-)
    add_link_options(/INCREMENTAL:NO /DEBUG)
    get_filename_component(TATUM_SANITIZER_RUNTIME_DIR "${CMAKE_C_COMPILER}" PATH)
    message(STATUS "ASan 已启用；运行时 DLL 目录 ${TATUM_SANITIZER_RUNTIME_DIR}")
endif()

enable_testing()

add_subdirectory(src)
add_subdirectory(tests)

# src/lang_cpu_tables.h 由 tools/gen_cpu_tables.py 生成，已纳入源码树，
# 正常构建不依赖 Python。修改生成器数据后运行：
#   cmake --build build --target gen-cpu-tables
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_custom_target(gen-cpu-tables
        COMMAND ${Python3_EXECUTABLE}
                ${PROJECT_SOURCE_DIR}/tools/gen_cpu_tables.py
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        COMMENT "Generating src/lang_cpu_tables.h"
        VERBATIM)
endif()
