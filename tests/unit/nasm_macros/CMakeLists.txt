# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

add_executable(test_nasm_macros test_nasm_macros.c)
target_link_libraries(test_nasm_macros PRIVATE tatum_preproc)
target_include_directories(test_nasm_macros PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/..)
add_test(NAME macro_nasm_macros COMMAND test_nasm_macros)
set_tests_properties(macro_nasm_macros PROPERTIES LABELS "macro")
