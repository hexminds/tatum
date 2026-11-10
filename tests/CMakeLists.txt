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

    # 指令表生成器一致性：重新生成必须与已提交头文件一致，且非法
    # 数据行必须被干净拒绝。检查只读（在临时目录生成）。
    add_test(NAME insn_tables_gen
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/check_insn_tables.py)

    # Python 黑盒单元测试：调用 tatum 可执行文件做断言式测试。
    # 交互运行时支持彩色输出并逐个显示测试状态；CTest 下 stdout 非 TTY
    # 自动关闭着色，这里显式 --no-color --quiet 保持日志干净简洁。
    add_test(NAME unit_python
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/unit_tests.py
                --no-color
                --quiet
                --tatum $<TARGET_FILE:tatum>)
else()
    message(STATUS "未找到 Python3：跳过 doc_cpu_names / unit_python 测试")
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