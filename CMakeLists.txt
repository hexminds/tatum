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
