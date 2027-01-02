# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# Layered static libraries (TC-423): the build graph mirrors the one-way dependency
# direction that docs/high-level-design.md §1 declares. tatum_util is the leaf layer;
# the assembler pipeline sits on it, and the text preprocessor sits on the assembler
# (preproc → lang_run, see "preproc → {…, lang_run}" in the design doc). A change
# inside the assembler therefore rebuilds neither the linker, the archiver nor
# tatum-nm: those link only tatum_util.
add_library(tatum_util STATIC
    alloc.c
    compat.c
    strutil.c
    objfmt/objfmt.c
    diag.c
    theme.c
    jsonc.c
    lineedit.c
    lineedit_input.c
    console.c
    quote.c
    lang_pool.c
    lang_cpu_tables.c
    lang_vocab.c
    lang_insn_tables.c
    outfile.c
    version.c
)
# version.c includes the generated tatum_version.h (ADR-0312 / TC-532).
set_source_files_properties(version.c PROPERTIES OBJECT_DEPENDS "${TATUM_VERSION_HEADER}")
target_include_directories(tatum_util PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_SOURCE_DIR}/include
    ${CMAKE_BINARY_DIR}/generated
)
# lang_wide_float.c 用 floor()（TC-281）；MSVC 把 math 并入 CRT，GCC/Clang
# 下静态链接必须显式链 libm，否则 tatum / tatum-dbg 与单测都报符号未定义
# （BUG-052 / TC-292）。Windows 侧不需要，也不应引入这个依赖。
if(NOT MSVC)
    target_link_libraries(tatum_util PUBLIC m)
endif()

# compat.c 在 Windows 下用 CommandLineToArgvW（shell32）取宽命令行转 UTF-8
# （ADR-0252）；kernel32 已随 CRT 引入，shell32 需显式链接。
if(WIN32)
    target_link_libraries(tatum_util PUBLIC shell32)
endif()

# 汇编流水线：语言前端、汇编器、编码器、反汇编器、解释器与目标文件写出。
# 仅依赖 tatum_util；不含文本预处理器（lexer/macro/expr/preproc_*）。
add_library(tatum_asm STATIC
    lang_lexer.c
    lang_doc.c
    lang_ast.c
    lang_parser.c
    lang_ir.c
    lang_eval.c
    lang_symbol.c
    lang_asm.c
    lang_asm_parse.c
    lang_asm_mem.c
    lang_asm_eval.c
    lang_asm_encode.c
    lang_asm_mem_encode.c
    lang_asm_encode_legacy.c
    lang_asm_names.c
    lang_asm_data.c
    lang_wide_float.c
    lang_float_expr.c
    lang_asm_symbol.c
    lang_asm_directive.c
    lang_asm_masm_proc.c
    lang_asm_masm_hll.c
    lang_asm_cfi.c
    lang_asm_output.c
    lang_disasm.c
    lang_disasm_decode.c
    lang_disasm_render.c
    lang_exec.c
    lang_exec_value.c
    lang_exec_expr.c
    lang_exec_macro.c
    lang_exec_struct.c
    lang_run.c
    lang_obj.c
    lang_obj_elf.c
    lang_obj_coff.c
    lang_obj_macho.c
    lang_obj_omf.c
    dwarf.c
    codeview.c
    exec.c
    exec_core.c
    exec_decode.c
    exec_alu.c
    exec_string.c
    exec_sys.c
    exec_pm.c
    exec_page.c
    exec_lm.c
    isa_audit.c
)
target_link_libraries(tatum_asm PUBLIC tatum_util)

# 文本预处理器族：文法扫描、宏表、表达式求值与各方言的预处理指令。
# 仅依赖 tatum_util（TC-442 切断对 tatum_asm 的反向依赖）。
add_library(tatum_preproc STATIC
    lexer.c
    macro.c
    expr.c
    preproc.c
    preproc_expand.c
    preproc_cond.c
    preproc_macro.c
    preproc_directive.c
    preproc_string.c
    preproc_func.c
    preproc_source.c
    preproc_render.c
    preproc_stdmac.c
    preproc_dep.c
    preproc_masm.c
)
target_link_libraries(tatum_preproc PUBLIC tatum_util)

# 顶层流水线编排层（TC-442）：桥接 tatum_preproc 与 tatum_asm，提供公共
# tatum_run_file / tatum_run_stream 入口。
add_library(tatum_pipeline STATIC
    pipeline.c
)
target_link_libraries(tatum_pipeline PUBLIC tatum_preproc tatum_asm)

# Headless C11 embedding API (ADR-0281 / TC-475): thin adapter over the
# layered pipeline/assembler libraries. Public interface exposes only
# include/; internal src/ headers are private to the adapter.
add_library(tatum_embed STATIC
    tatum_embed.c
)
target_link_libraries(tatum_embed PUBLIC tatum_pipeline)
target_include_directories(tatum_embed
    PUBLIC ${PROJECT_SOURCE_DIR}/include
    PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}
)

# Isolated deterministic PC chipset/peripheral bus (ADR-0324 M5a + M5b):
# strictly one-way dependency on tatum_asm (for ExecCpu hook attachment);
# tatum_asm, tatum_pipeline, tatum_embed, and all CLI binaries stay untouched.
add_library(tatum_emu STATIC
    emu/emu_bus.c
    emu/emu_pic8259.c
    emu/emu_pit8254.c
    emu/emu_uart16550.c
    emu/emu_rtc146818.c
    emu/emu_ps2_8042.c
    emu/emu_vga.c
    emu/emu_pci.c
    emu/emu_ide.c
    emu/emu_apic_local.c
    emu/emu_apic_io.c
)
target_link_libraries(tatum_emu PUBLIC tatum_asm)
target_include_directories(tatum_emu PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

# 覆盖率引导 fuzz（ADR-0105 D5）：核心库只插桩、不链 libFuzzer 运行时——运行时
# 由 tests/fuzz 的 harness 提供。此树下 tatum / tatum-dbg 不构建：它们链同一个
# 库却拿不到 sancov 运行时，链接必然失败，留着只会误导。
if(TATUM_FUZZ STREQUAL "ON")
    target_compile_options(tatum_util PRIVATE -fsanitize=fuzzer-no-link)
    target_compile_options(tatum_asm PRIVATE -fsanitize=fuzzer-no-link)
    target_compile_options(tatum_preproc PRIVATE -fsanitize=fuzzer-no-link)
    target_compile_options(tatum_pipeline PRIVATE -fsanitize=fuzzer-no-link)
    return()
endif()

add_executable(tatum main.c cli.c cli_args.c cli_config.c cli_run.c opts.c config.c disasm_cmd.c
                      disasm_container.c disasm_symbols.c explain_cmd.c isa_audit_cmd.c)
# explain_cmd.c（TC-527 / ADR-0310）经 tatum_embed 的内存汇编入口复用嵌入 API
# 的同一条管线，因此 tatum 额外链接 tatum_embed 适配库。
# isa_audit_cmd.c（TC-531 / ADR-0311）走同一条内存汇编通路（lang_run_image_opts），
# 不经嵌入 API 公共面。
target_link_libraries(tatum PRIVATE tatum_pipeline tatum_embed)

# 独立二进制：非 MSVC 平台静态链接（macOS 不支持 -static）；TATUM_STATIC_LINK=OFF
# （sanitizer 树：ASan/UBSan 需要动态加载器）保持系统默认。
if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum PRIVATE -static)
endif()

# Flat output to build/<tree>/bin/ (cross-repo handoff 2026-12-23): no <Config>/
# subdirectory under either Ninja single-config presets or multi-config
# generators. Cross-repo standard location: build/release/bin/tatum[.exe].
set_target_properties(tatum PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# 交互式汇编前端（ADR-0052）：独立的可执行目标，只管命令态与「A 模式」的
# 逐行回显；与 tatum 共用 tatum_asm 与同一套 GNU 风格选项解析（opts.c），
# 但选项表完全独立——`tatum` 的 CLI 契约不因它而变化（INV-07）。
add_executable(tatum-dbg dbg.c opts.c)
target_link_libraries(tatum-dbg PRIVATE tatum_asm)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-dbg PRIVATE -static)
endif()

set_target_properties(tatum-dbg PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# 链接器（ADR-0219 / TC-308）：独立的可执行目标，复用 tatum_util 与 opts.c；
# `tatum` / `tatum-dbg` 的 CLI 与产物不因它而变化（INV-07）。
add_executable(tatum-link
    link/link_main.c
    link/link_coff.c
    link/link_codeview.c
    link/link_image.c
    link/link_merge.c
    link/link_import.c
    link/link_pe.c
    link/link_elf.c
    link/link_elf_dyn.c
    link/link_elf_out.c
    link/link_ehframe.c
    link/link_macho.c
    link/link_macho_dyn.c
    link/link_macho_out.c
    link/link_omf.c
    link/link_lib.c
    link/link_mz.c
    link/link_bin.c
    link/link_kex.c
    link/link_sha256.c
    link/link_script.c
    link/link_export.c
    opts.c)
target_link_libraries(tatum-link PRIVATE tatum_util)
target_include_directories(tatum-link PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/link)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-link PRIVATE -static)
endif()

set_target_properties(tatum-link PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# 归档工具（ADR-0226 / TC-321）：把 16/32 位 OMF 打成 Microsoft Library，
# 供 tatum-link -l 直接消费；`tatum`/`tatum-dbg`/`tatum-link` 不受影响。
add_executable(tatum-ar
    ar/ar_main.c
    ar/ar_lib.c
    ar/ar_omf.c
    ar/ar_coff.c
    ar/ar_elf.c
    ar/ar_macho.c
    opts.c)
target_link_libraries(tatum-ar PRIVATE tatum_util)
target_include_directories(tatum-ar PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/ar)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-ar PRIVATE -static)
endif()

set_target_properties(tatum-ar PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# 符号检查工具（ADR-0262 / TC-416）：独立的只读可执行目标，复用
# link_elf.c 读路径列印 ELF64/ELF32 重定位目标文件的符号表；
# 只链共享对象镜像原语（link_image.c），不链链接策略 link_merge.c 与
# PE 写出 link_pe.c（TC-420）。
# `tatum`/`tatum-dbg`/`tatum-link`/`tatum-ar` 不受影响（INV-07）。
add_executable(tatum-nm
    nm/nm_main.c
    nm/nm_elf.c
    nm/nm_coff.c
    nm/nm_macho.c
    nm/nm_omf.c
    nm/nm_archive.c
    ar/ar_lib.c
    link/link_elf.c
    link/link_image.c
    link/link_script.c
    opts.c)
target_link_libraries(tatum-nm PRIVATE tatum_util)
target_include_directories(tatum-nm PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/nm
    ${CMAKE_CURRENT_SOURCE_DIR}/link)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-nm PRIVATE -static)
endif()

set_target_properties(tatum-nm PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# 目标文件转储工具（ADR-0314 D2 / TC-537，M1 只含 objdump）：只读检查器，
# 不写文件。读取器与无损模型在 objtools/，指令解码复用 tatum_asm 的
# lang_disasm，因此 `-d` 与 `tatum --disasm` 输出必须逐字节一致；链接
# tatum_asm 是本工具对卡片「只链 tatum_util」的唯一偏离（记录在卡末偏离项）。
add_executable(tatum-objdump
    objtools/objdump_main.c
    objtools/objdump_report.c
    objtools/objld.c
    objtools/objld_elf.c
    objtools/objld_coff.c
    objtools/objld_macho.c
    objtools/objld_omf.c
    objtools/objld_bin.c
    objtools/tobj.c
    opts.c)
target_link_libraries(tatum-objdump PRIVATE tatum_asm)
target_include_directories(tatum-objdump PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/objtools)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-objdump PRIVATE -static)
endif()

set_target_properties(tatum-objdump PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")

# Object rewriting tool (ADR-0314 D2 / TC-540, TC-541, TC-542, TC-543:
# ELF32/64, PE/COFF, Mach-O 32/64, OMF, flat binary, srec, ihex).
add_executable(tatum-objcopy
    objtools/objcopy_main.c
    objtools/objld.c
    objtools/objld_elf.c
    objtools/objld_coff.c
    objtools/objld_macho.c
    objtools/objld_omf.c
    objtools/objld_bin.c
    objtools/objst_elf.c
    objtools/objst_coff.c
    objtools/objst_macho.c
    objtools/objst_omf.c
    objtools/objst_bin.c
    objtools/objst_srec.c
    objtools/objst_ihex.c
    objtools/tobj.c
    opts.c)
target_link_libraries(tatum-objcopy PRIVATE tatum_util)
target_include_directories(tatum-objcopy PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/objtools)

if(NOT MSVC AND NOT APPLE AND TATUM_STATIC_LINK)
    target_link_options(tatum-objcopy PRIVATE -static)
endif()

set_target_properties(tatum-objcopy PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_DEBUG "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELEASE "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO "${CMAKE_BINARY_DIR}/bin"
    RUNTIME_OUTPUT_DIRECTORY_MINSIZEREL "${CMAKE_BINARY_DIR}/bin")
