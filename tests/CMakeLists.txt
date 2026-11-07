add_subdirectory(unit)
add_subdirectory(golden)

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
