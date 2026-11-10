add_subdirectory(unit)
add_subdirectory(golden)

# 文档与 CPU 数据一致性：校验 docs/syntax-v0.1.md 中的 cpu 名称都能在
# tools/cpus.dat 中解析，且表中型号均已写入文档。检查只读、不依赖构建
# 产物；未找到 Python 解释器时跳过注册。
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME doc_cpu_names
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/check_doc_cpu_names.py)
else()
    message(STATUS "未找到 Python3：跳过 doc_cpu_names 测试")
endif()

# HTML 测试报告：运行全部测试并生成自包含报告。
#   cmake --build <build> --target test-report --config <cfg>
# 输出：tests/report/index.html
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.21)
    add_custom_target(test-report
        COMMAND ${CMAKE_COMMAND}
                -DCTEST=${CMAKE_CTEST_COMMAND}
                -DBUILD_DIR=${PROJECT_BINARY_DIR}
                -DCONFIG=$<CONFIG>
                -DJUNIT=${CMAKE_CURRENT_BINARY_DIR}/junit.xml
                -DTESTS_DIR=${CMAKE_CURRENT_SOURCE_DIR}
                -DREPORT=${CMAKE_CURRENT_SOURCE_DIR}/report/index.html
                -P ${CMAKE_CURRENT_SOURCE_DIR}/report/generate.cmake
        USES_TERMINAL
        VERBATIM)
else()
    message(STATUS "test-report 目标需要 CMake >= 3.21（当前 ${CMAKE_VERSION}），已跳过")
endif()
