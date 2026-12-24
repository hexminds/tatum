foreach(t test_strutil test_lexer test_lang_pool test_lang_lexer test_lang_doc test_lang_parser test_lang_exec test_lang_symbol test_lang_asm test_expr test_macro test_expand test_diag test_directives test_lang_obj test_lang_omf test_lang_disasm test_theme test_lineedit test_console test_exec)
    add_executable(${t} ${t}.c)
    target_link_libraries(${t} PRIVATE tatum_core)
    add_test(NAME ${t} COMMAND ${t})
endforeach()

# 链接器单元测试（TC-308）：直接编译 src/link 下的非 main 源文件。
set(TATUM_LINK_TEST_SOURCES
    ${PROJECT_SOURCE_DIR}/src/link/link_coff.c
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
    ${PROJECT_SOURCE_DIR}/src/link/link_sha256.c)
foreach(t test_link_coff test_link_merge test_link_pe test_link_elf test_link_elf_dyn test_link_macho test_link_macho_dyn test_link_omf test_link_bin)
    add_executable(${t} ${t}.c ${TATUM_LINK_TEST_SOURCES})
    target_include_directories(${t} PRIVATE ${PROJECT_SOURCE_DIR}/src/link)
    target_link_libraries(${t} PRIVATE tatum_core)
    add_test(NAME ${t} COMMAND ${t})
endforeach()

# 归档工具（TC-321 / ADR-0226）：直接编译 src/ar 下的非 main 源文件。
set(TATUM_AR_TEST_SOURCES
    ${PROJECT_SOURCE_DIR}/src/ar/ar_omf.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_coff.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_elf.c
    ${PROJECT_SOURCE_DIR}/src/ar/ar_lib.c)
foreach(t test_ar_lib)
    add_executable(${t} ${t}.c ${TATUM_AR_TEST_SOURCES})
    target_include_directories(${t} PRIVATE ${PROJECT_SOURCE_DIR}/src/ar)
    target_link_libraries(${t} PRIVATE tatum_core)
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

# NASM 测试套件移植的宏/预处理器用例（CTest 分类标签 macro）
add_subdirectory(nasm_macros)
