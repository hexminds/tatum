# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# 单元测试 → 分层库映射（TC-423）。列表保持原有注册顺序不变，避免 CTest
# 用例顺序波动；条目格式为 <test>:<lib>，按测试目标所属模块归到对应分层库：
# 工具层 tatum_util、汇编流水线 tatum_asm、文本预处理器 tatum_preproc。
# 例外：test_diag 虽是 diag（util 层）单测，却端到端驱动 tatum_run_stream
# 上报诊断（tatum_preproc），故归到预处理器层。
# <test>:<lib> 的冒号形式沿用 gen_test_docs.py 识别 foreach 用例名的约定
# （取冒号前的名字部分）。
foreach(t test_strutil:tatum_util test_lexer:tatum_preproc test_lang_pool:tatum_util test_lang_lexer:tatum_asm test_lang_doc:tatum_asm test_lang_parser:tatum_asm test_lang_exec:tatum_asm test_lang_symbol:tatum_asm test_lang_asm_data:tatum_asm test_lang_asm_expr:tatum_asm test_lang_asm_symbol:tatum_asm test_lang_asm_reloc:tatum_asm test_lang_asm_cfi:tatum_asm test_expr:tatum_preproc test_macro:tatum_preproc test_expand:tatum_preproc test_diag:tatum_pipeline test_directives:tatum_preproc test_lang_obj:tatum_asm test_lang_omf:tatum_asm test_lang_disasm:tatum_asm test_theme:tatum_util test_lineedit:tatum_util test_console:tatum_util test_exec:tatum_asm test_exec_irq_modes:tatum_asm test_tatum_embed:tatum_embed)
    string(REPLACE ":" ";" _parts "${t}")
    list(GET _parts 0 name)
    list(GET _parts 1 lib)
    add_executable(${name} ${name}.c)
    target_link_libraries(${name} PRIVATE ${lib})
    add_test(NAME ${name} COMMAND ${name})
endforeach()

# 链接器单元测试（TC-308）：直接编译 src/link 下的非 main 源文件。
set(TATUM_LINK_TEST_SOURCES
    ${PROJECT_SOURCE_DIR}/src/link/link_coff.c
    ${PROJECT_SOURCE_DIR}/src/link/link_codeview.c
    ${PROJECT_SOURCE_DIR}/src/link/link_image.c
    ${PROJECT_SOURCE_DIR}/src/link/link_merge.c
    ${PROJECT_SOURCE_DIR}/src/link/link_import.c
    ${PROJECT_SOURCE_DIR}/src/link/link_pe.c
    ${PROJECT_SOURCE_DIR}/src/link/link_elf.c
    ${PROJECT_SOURCE_DIR}/src/link/link_elf_dyn.c
    ${PROJECT_SOURCE_DIR}/src/link/link_elf_out.c
    ${PROJECT_SOURCE_DIR}/src/link/link_macho.c
    ${PROJECT_SOURCE_DIR}/src/link/link_macho_dyn.c
    ${PROJECT_SOURCE_DIR}/src/link/link_macho_out.c
    ${PROJECT_SOURCE_DIR}/src/link/link_omf.c
    ${PROJECT_SOURCE_DIR}/src/link/link_lib.c
    ${PROJECT_SOURCE_DIR}/src/link/link_mz.c
    ${PROJECT_SOURCE_DIR}/src/link/link_bin.c
    ${PROJECT_SOURCE_DIR}/src/link/link_sha256.c
    ${PROJECT_SOURCE_DIR}/src/link/link_script.c
    ${PROJECT_SOURCE_DIR}/src/link/link_export.c
    ${PROJECT_SOURCE_DIR}/src/link/link_ehframe.c)
foreach(t test_link_coff test_link_merge test_link_pe test_link_elf test_link_elf_dyn test_link_macho test_link_macho_dyn test_link_omf test_link_bin test_link_script test_link_export)
    add_executable(${t} ${t}.c ${TATUM_LINK_TEST_SOURCES})
    target_include_directories(${t} PRIVATE ${PROJECT_SOURCE_DIR}/src/link)
    target_link_libraries(${t} PRIVATE tatum_util)
    add_test(NAME ${t} COMMAND ${t})
endforeach()

# 归档工具（TC-321 / ADR-0226）：直接编译 src/ar 下的非 main 源文件。
set(TATUM_AR_TEST_SOURCES
    ${PROJECT_SOURCE_DIR}/src/ar/ar_omf.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_coff.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_elf.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_macho.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_lib.c)
foreach(t test_ar_lib)
    add_executable(${t} ${t}.c ${TATUM_AR_TEST_SOURCES})
    target_include_directories(${t} PRIVATE ${PROJECT_SOURCE_DIR}/src/ar)
    target_link_libraries(${t} PRIVATE tatum_util)
    add_test(NAME ${t} COMMAND ${t})
endforeach()

# 命令行解析模块（独立于核心库，直接编译 opts.c）
add_executable(test_opts test_opts.c ${PROJECT_SOURCE_DIR}/src/opts.c)
target_include_directories(test_opts PRIVATE ${PROJECT_SOURCE_DIR}/src)
add_test(NAME test_opts COMMAND test_opts)

# 配置解析模块（独立于核心库，直接编译 config.c 与其共享的 JSONC 原语）。
# config.c 走 fopen_utf8（compat.c，ADR-0252）打开 UTF-8 路径，故一并编译
# compat.c；其 Windows 侧 CommandLineToArgvW 依赖 shell32。
add_executable(test_config test_config.c ${PROJECT_SOURCE_DIR}/src/config.c
                                 ${PROJECT_SOURCE_DIR}/src/jsonc.c
                                 ${PROJECT_SOURCE_DIR}/src/compat.c)
target_include_directories(test_config PRIVATE ${PROJECT_SOURCE_DIR}/src
                                                ${PROJECT_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(test_config PRIVATE shell32)
endif()
add_test(NAME test_config COMMAND test_config)

# Isolated deterministic PC chipset/peripheral bus unit tests (ADR-0324 M5a + M5b)
add_executable(test_emu test_emu.c)
target_link_libraries(test_emu PRIVATE tatum_emu tatum_asm)
add_test(NAME test_emu COMMAND test_emu)

add_executable(test_emu_m5b test_emu_m5b.c)
target_link_libraries(test_emu_m5b PRIVATE tatum_emu tatum_asm)
add_test(NAME test_emu_m5b COMMAND test_emu_m5b)

add_executable(test_emu_apic test_emu_apic.c)
target_link_libraries(test_emu_apic PRIVATE tatum_emu tatum_asm)
add_test(NAME test_emu_apic COMMAND test_emu_apic)

add_executable(test_emu_apic_io test_emu_apic_io.c)
target_link_libraries(test_emu_apic_io PRIVATE tatum_emu tatum_asm)
add_test(NAME test_emu_apic_io COMMAND test_emu_apic_io)

# NASM 测试套件移植的宏/预处理器用例（CTest 分类标签 macro）
add_subdirectory(nasm_macros)
