# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.21)
project(tatum VERSION 0.1.0 LANGUAGES C)

# Product version identity (ADR-0312 / TC-532): the build stamp is generated at
# configure time (write-only-if-changed) and refreshed by tools/build.py before
# every build, so incremental builds never keep a stale identity. Included by
# src/version.c through the tatum_util public include path.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    set(TATUM_PYTHON "${Python3_EXECUTABLE}")
else()
    find_program(TATUM_PYTHON NAMES python3 python REQUIRED)
endif()
set(TATUM_VERSION_HEADER "${CMAKE_BINARY_DIR}/generated/tatum_version.h")
execute_process(
    COMMAND "${TATUM_PYTHON}" "${CMAKE_SOURCE_DIR}/tools/version.py" --header
            "${TATUM_VERSION_HEADER}"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    RESULT_VARIABLE TATUM_VERSION_RC
)
if(NOT TATUM_VERSION_RC EQUAL 0)
    message(FATAL_ERROR "tools/version.py --header failed (rc=${TATUM_VERSION_RC})")
endif()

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
    # 严格 C11（CMAKE_C_EXTENSIONS OFF）下 glibc 不暴露 POSIX 的 fileno
    # 与 XSI 的 realpath 声明（BUG-052 / TC-292）。_XOPEN_SOURCE=700
    # 会同时推导出 _POSIX_C_SOURCE=200809L 与 __USE_XOPEN_EXTENDED。
    # feature test macro 必须在编译器命令行定义才能早于所有系统头生效。
    add_compile_definitions(_XOPEN_SOURCE=700)
endif()

# 内存安全验证（ADR-0055 / TC-072、ADR-0067 / TC-099）：TATUM_SANITIZE 三个取值。
# =address 给全部目标加 AddressSanitizer。与发布构建的静态 CRT（/MT）可以共存
# ——已实测，见 ADR-0055 §1；因此这里**不动** CMAKE_MSVC_RUNTIME_LIBRARY。
# 运行时是动态 DLL（clang_rt.asan{,_dbg}_dynamic-x86_64.dll），缺了它进程
# 以 127 静默退出，故把 cl.exe 所在目录导出给测试侧注入 PATH。
set(TATUM_SANITIZE "OFF" CACHE STRING
    "Sanitizer 构建：OFF、address（MSVC / ADR-0055）、undefined（clang-cl trap / ADR-0067）或 undefined-report（clang-cl / ADR-0107）")
set_property(CACHE TATUM_SANITIZE PROPERTY STRINGS OFF address undefined undefined-report)
if(NOT TATUM_SANITIZE MATCHES "^(OFF|address|undefined|undefined-report)$")
    message(FATAL_ERROR
        "TATUM_SANITIZE 只支持 OFF / address / undefined / undefined-report，收到：${TATUM_SANITIZE}")
endif()

# 独立二进制（tatum / tatum-dbg / tatum-link / tatum-ar / tatum-nm / tatum-objdump / tatum-objcopy）的链接方式。
# 默认 ON：Linux 等非 MSVC、非 Apple 平台静态链接（macOS 不支持 -static）。
# sanitizer 树必须 OFF：ASan/UBSan 需要动态加载器，静态链接的 ASan 运行时在链接期
# 报 undefined reference to _DYNAMIC（ADR-0268 的 CI 作业实测）。
set(TATUM_STATIC_LINK "ON" CACHE STRING
    "独立二进制是否静态链接（非 MSVC、非 Apple 平台）：ON / OFF")
set_property(CACHE TATUM_STATIC_LINK PROPERTY STRINGS ON OFF)
if(NOT TATUM_STATIC_LINK MATCHES "^(ON|OFF)$")
    message(FATAL_ERROR
        "TATUM_STATIC_LINK 只支持 ON / OFF，收到：${TATUM_STATIC_LINK}")
endif()

# =undefined / =undefined-report：未定义行为检查（ADR-0067 / ADR-0107）。
# 与 =address 是两条独立的路：MSVC 没有 UBSan；官方 LLVM Windows 包里的
# `clang_rt.ubsan_standalone` 按动态 CRT 编译并引用 MSVC 私有的 `__coe_win`
# 符号，既不能与静态 CRT 链接、符号也不随包发布（ADR-0067 §2.5 实测）。
# 两种 clang-cl 模式共用同一组插桩，只换「命中时怎么办」：
#   undefined        → trap：编译期插 `ud1`，零运行时、没有诊断文字；
#   undefined-report → 自定义 handler：排除 .drectve 请求的官方运行时，
#                      由 tests/ubsan/ubsan_report.c 打印 文件:行:列 后 abort。
if(TATUM_SANITIZE STREQUAL "undefined" OR TATUM_SANITIZE STREQUAL "undefined-report")
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "TATUM_SANITIZE=${TATUM_SANITIZE} 只在 clang-cl 上可用"
            "（ADR-0067 / ADR-0107）：MSVC 不提供 UBSan，当前编译器 ID 是 "
            "${CMAKE_C_COMPILER_ID}。")
    endif()
    add_compile_options(-fsanitize=undefined)
    if(TATUM_SANITIZE STREQUAL "undefined")
        add_compile_options(-fsanitize-trap=undefined)
        message(STATUS "UBSan 已启用（trap 模式：UB → ud1 非法指令，无运行时）")
    else()
        # 编译产物的 .drectve 会请求 clang_rt.ubsan_standalone；它在本机链不上
        # （缺 getenv / __coe_win / Sym*，见 ADR-0107 §2）。排除后由自定义
        # handler 顶上所有 __ubsan_handle_* 符号，仍不需要第三方运行时。
        # 注意：clang-cl + Ninja 下 CMake 直接调 lld-link，`-Wl,` 前缀会被
        # 当作未知参数忽略（实测），必须传 lld-link 原生的 /NODEFAULTLIB:。
        add_link_options("/NODEFAULTLIB:clang_rt.ubsan_standalone-x86_64.lib")
        message(STATUS
            "UBSan 已启用（report 模式：handler 打印源码行，官方运行时已排除）")
    endif()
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

# 覆盖率引导 fuzz（ADR-0105 / TC-145）：TATUM_FUZZ=ON 时核心库只编进覆盖率
# 插桩（`-fsanitize=fuzzer-no-link`），harness 用 `-fsanitize=fuzzer` 链
# libFuzzer 运行时。**默认 OFF**：默认树（MSVC）与 CI 上这条路径完全不存在，
# 产物与改动前一致。
#
# 不复用 TATUM_SANITIZE：那个选项的取值（OFF|address|undefined|
# undefined-report）已被 ADR-0055 D1、ADR-0067 与 ADR-0107 排满，塞进来的
# 取值会让几条既有语义互相干扰。
set(TATUM_FUZZ "OFF" CACHE STRING
    "覆盖率引导 fuzz（ADR-0105）：OFF，或 ON（只接 clang-cl）")
set_property(CACHE TATUM_FUZZ PROPERTY STRINGS OFF ON)
if(NOT TATUM_FUZZ MATCHES "^(OFF|ON)$")
    message(FATAL_ERROR "TATUM_FUZZ 只支持 OFF / ON，收到：${TATUM_FUZZ}")
endif()
if(TATUM_FUZZ STREQUAL "ON")
    if(NOT CMAKE_C_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR
            "TATUM_FUZZ=ON 只在 clang-cl 上可用（ADR-0105 D5）：libFuzzer 的"
            "插桩与运行时都是 clang 的；当前编译器 ID 是 ${CMAKE_C_COMPILER_ID}。")
    endif()
    if(TATUM_SANITIZE STREQUAL "undefined" OR TATUM_SANITIZE STREQUAL "undefined-report")
        message(FATAL_ERROR
            "TATUM_FUZZ 不能与 TATUM_SANITIZE=${TATUM_SANITIZE} 同开：UBSan 树"
            "不链 sancov 运行时，与 libFuzzer 的链接方式冲突（ADR-0107 D6）。")
    endif()
    # 覆盖率插桩：核心库只插桩（fuzzer-no-link，见 src/CMakeLists.txt），
    # 运行时由 harness 提供。**不叠 ASan**：本机 LLVM 23 只发布动态 ASan
    # （clang_rt.asan_dynamic-*.dll，要求 /MD），而同版本的 libFuzzer 运行时
    # 自带静态 CRT 对象，两者一起链会在 libFuzzer 内部报假的内存越界
    # （实测：空输入即触发 `_asan_wrap_strlen` 的 global-buffer-overflow）。
    # 内存安全仍由 MSVC ASan 树（build-asan）+ `fuzz_smoke` 负责，见 ADR-0105 §7。
    # 链接放回 clang-cl 驱动：CMake 对 MSVC 风格工具链默认走
    # `cmake -E vs_link_exe` → lld-link，这条路上 `-fsanitize=*` 到不了驱动。
    # 只保留对象、目标与库：`<LINK_FLAGS>` 里是 `/machine:x64`、
    # `/subsystem:console` 这类链接器开关，clang-cl 驱动会把它们当输入文件。
    # /FORCE:MULTIPLE：桩与本机的 clang_rt.ubsan_standalone 定义了同名符号，
    # 必须让桩的版本胜出，否则 -runs>=3 必现 "Failed to munmap"（TC-149）。
    # Windows 专用桩以静态库加入；libFuzzer/ubsan 缺的 Sym* 与
    # QueryVirtualMemoryInformation 分别由 dbghelp.lib / ntdll.lib 补上。
    if(WIN32)
        add_library(tatum_fuzz_shims STATIC tests/fuzz/win_sanitizer_shims.c)
        link_libraries(tatum_fuzz_shims dbghelp ntdll)
        set(CMAKE_C_LINK_EXECUTABLE
            "<CMAKE_C_COMPILER> <OBJECTS> -o <TARGET> -fsanitize=fuzzer /link /FORCE:MULTIPLE <LINK_LIBRARIES>")
    else()
        set(CMAKE_C_LINK_EXECUTABLE
            "<CMAKE_C_COMPILER> <OBJECTS> -o <TARGET> -fsanitize=fuzzer <LINK_LIBRARIES>")
    endif()

    get_filename_component(_tatum_fuzz_bin "${CMAKE_C_COMPILER}" DIRECTORY)
    file(GLOB TATUM_FUZZ_RUNTIME_DIRS
        "${_tatum_fuzz_bin}/../lib/clang/*/lib/windows")
    if(NOT TATUM_FUZZ_RUNTIME_DIRS)
        message(FATAL_ERROR
            "找不到 clang 运行时目录（期望 <llvm>/lib/clang/<ver>/lib/windows）；"
            "TATUM_FUZZ=ON 需要 clang_rt.fuzzer-*.lib。")
    endif()
    list(GET TATUM_FUZZ_RUNTIME_DIRS 0 TATUM_FUZZ_RUNTIME_DIR)
    message(STATUS
        "libFuzzer 已启用（ASan + 覆盖率插桩）；运行时目录 ${TATUM_FUZZ_RUNTIME_DIR}")
endif()

# UBSan report 模式（ADR-0107 / TC-148）：handler 自己实现，不链官方运行时。
# link_libraries() 是目录作用域，必须放在 add_subdirectory 之前，这样本树里
# 定义的所有可执行文件（tatum、tatum-dbg、单测与 probe）都能解析到 handler。
# handler 自身用 -fno-sanitize=undefined 编译，避免自举。
if(TATUM_SANITIZE STREQUAL "undefined-report")
    add_library(tatum_ubsan_report STATIC tests/ubsan/ubsan_report.c)
    target_compile_options(tatum_ubsan_report PRIVATE -fno-sanitize=undefined)
    link_libraries(tatum_ubsan_report)

    # 人工探针：故意触发一次溢出，验证报告里的行号与检查类型。
    add_executable(ubsan_probe tests/ubsan/probe.c)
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

# 安装器：四个命令行工具都是单文件可执行，install() 规则让
#   cmake --install build-release --prefix <dir>
# 把它们装进 <dir>/bin/；CPack 再用同一套 install() 规则产出跨平台归档
# （TGZ / ZIP），供「下载后解压即可用」的分发。两者都是 CMake 自带，
# 不引入第三方运行时或额外工具链（technology-selection.md §5 的
# 「打包/安装器」由「暂不引入」转为已引入）。
#
# if(TARGET tatum) 守卫：TATUM_FUZZ=ON 时 src/CMakeLists.txt 提前 return()，
# 这些可执行目标不存在，install(TARGETS ...) 会在配置期报错。
include(GNUInstallDirs)
if(TARGET tatum)
    install(TARGETS tatum tatum-dbg tatum-link tatum-ar tatum-objdump tatum-objcopy
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

set(CPACK_PACKAGE_NAME "tatum")
set(CPACK_PACKAGE_VENDOR "hexminds")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY
    "x86 assembler toolchain (tatum, tatum-dbg, tatum-link, tatum-ar, tatum-objdump, tatum-objcopy)")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
set(CPACK_GENERATOR "TGZ;ZIP")
include(CPack)

# Auto-configure local git hooks (TC-412) so every clone on Windows, Linux, or
# macOS gets .githooks/pre-commit activated on first CMake configure without
# adding external dependencies (INV-05, INV-08). Uses EXISTS on .git so both
# standard clones and git worktrees (where .git is a file) work. Never
# overwrites an existing custom core.hooksPath; skipped in CI or when opted out.
option(TATUM_INSTALL_GIT_HOOKS
    "Configure local git core.hooksPath to .githooks during CMake configure" ON)
if(TATUM_INSTALL_GIT_HOOKS
   AND NOT DEFINED ENV{CI}
   AND EXISTS "${PROJECT_SOURCE_DIR}/.git")
    find_package(Git QUIET)
    if(Git_FOUND)
        execute_process(
            COMMAND "${GIT_EXECUTABLE}" config --local --get core.hooksPath
            WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
            OUTPUT_VARIABLE _tatum_hooks_path
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(_tatum_hooks_path STREQUAL "")
            execute_process(
                COMMAND "${GIT_EXECUTABLE}" config --local core.hooksPath .githooks
                WORKING_DIRECTORY "${PROJECT_SOURCE_DIR}"
                RESULT_VARIABLE _tatum_hooks_rc
            )
            if(_tatum_hooks_rc EQUAL 0)
                message(STATUS "Configured git core.hooksPath = .githooks")
            endif()
        elseif(NOT _tatum_hooks_path STREQUAL ".githooks")
            message(STATUS
                "git core.hooksPath is already set to '${_tatum_hooks_path}'; "
                "leaving unchanged (expected '.githooks')")
        endif()
    endif()
endif()
