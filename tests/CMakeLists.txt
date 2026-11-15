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

    # 词法 DFA 生成器一致性：tools/lexer-dfa.json 重新生成必须与
    # 已提交制品（lexer-dfa.js/corpus.json/lexer-dfa.svg/§2.5 表）一致，
    # 非法数据必须被干净拒绝。
    add_test(NAME lexer_dfa_gen
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/check_lexer_dfa.py)

    # 词法 DFA 语料差分：真 tatum（C 实现）与 lexer-dfa.js（δ 解释器）
    # 对语料逐见证比对记号转储（逐字节）与诊断；未找到 Node 时跳过。
    add_test(NAME lexer_dfa_diff
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/lexer_diff/diff_lexer_dfa.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(lexer_dfa_diff PROPERTIES SKIP_RETURN_CODE 77)

    # Python 黑盒单元测试：调用 tatum 可执行文件做断言式测试。
    # 交互运行时支持彩色输出并逐个显示测试状态；CTest 下 stdout 非 TTY
    # 自动关闭着色，这里显式 --no-color --quiet 保持日志干净简洁。
    add_test(NAME unit_python
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/unit_tests.py
                --no-color
                --quiet
                --tatum $<TARGET_FILE:tatum>)

    # 文档框架一致性：frontmatter 字段与取值、doc_id 唯一性、ADR 编号
    # 连续性与索引覆盖、相对链接有效性、00-index 登记完整性；并自检
    # 校验逻辑本身能检出注入的错误。
    add_test(NAME check_docs
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/check_docs.py
                --selftest)

    # 测试用例说明一致性：test-cases.cmake 必须覆盖全部注册的 CTest
    # 用例，且重新生成的 docs/test-cases.md 必须与已提交文档一致。
    add_test(NAME test_docs_sync
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/gen_test_docs.py --check)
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