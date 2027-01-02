# Copyright (c) 2026 Hexminds Technology Co., Ltd.
# SPDX-License-Identifier: Apache-2.0

# 覆盖率引导 fuzz（ADR-0105 / TC-145）：本树只产 harness。其余测试都链分层库
# （tatum_preproc / tatum_asm / tatum_util，见 src/CMakeLists.txt，TC-423），
# 而核心库只插桩不链 sancov 运行时，注册上去必然链接失败——所以整份列表在
# fuzz 树里直接返回，CTest 里只有 fuzz_short 一条。
if(TATUM_FUZZ STREQUAL "ON")
    add_executable(fuzz_tatum fuzz/fuzz_tatum.c)
    target_link_libraries(fuzz_tatum PRIVATE tatum_pipeline)
    # 与核心库的 `fuzzer-no-link` 配套：本目标额外链 libFuzzer 运行时
    # （它自带 main）。注意不能与 fuzzer-no-link 同时出现在同一命令行。
    # 由 clang-cl 驱动链接（见顶层 CMakeLists 里对 CMAKE_C_LINK_EXECUTABLE
    # 的覆写），所以 `-fsanitize=fuzzer` 会自己带上 libFuzzer 运行时与 main。
    target_compile_options(fuzz_tatum PRIVATE -fsanitize=fuzzer)
    target_link_options(fuzz_tatum PRIVATE -fsanitize=fuzzer)

    # 短跑：2 万轮、单轮 10 s 上限。长跑手动：
    #   fuzz_tatum -max_total_time=86400 -dict=tests/fuzz/tatum.dict tests/fuzz/corpus
    # 种子是只读输入，而 fuzz 会往第一个语料目录里生长（实测 2 万轮长出
    # 1415 个新单元）。所以复制到构建目录，CTest 用可写那份，仓库里的
    # corpus 保持不变；崩溃产物也落在构建目录。
    file(COPY "${CMAKE_CURRENT_SOURCE_DIR}/fuzz/corpus"
         DESTINATION "${CMAKE_CURRENT_BINARY_DIR}/fuzz")

    add_test(NAME fuzz_short
        COMMAND fuzz_tatum
                -runs=20000
                -max_len=65536
                -timeout=10
                -print_final_stats=1
                -dict=${CMAKE_CURRENT_SOURCE_DIR}/fuzz/tatum.dict
                ${CMAKE_CURRENT_BINARY_DIR}/fuzz/corpus)
    if(TATUM_FUZZ_RUNTIME_DIR)
        set_tests_properties(fuzz_short PROPERTIES
            ENVIRONMENT "PATH=${TATUM_FUZZ_RUNTIME_DIR}\;$ENV{PATH}")
    endif()
    return()
endif()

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

    # NASM 未实现助记符保留表一致性（TC-273）：重新计算 NASM 与 tatum
    # 指令表的差集，必须与已提交的 tools/nasm_unimplemented.dat 和
    # src/lang_asm_reserved.h 一致。NASM 源是外部文件，缺失时以 77 退出
    # 按跳过处理；tatum 表改了而生成物没重生成时失败。
    add_test(NAME nasm_unimplemented_gen
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/../tools/gen_nasm_unimplemented.py
                --check)
    set_tests_properties(nasm_unimplemented_gen PROPERTIES SKIP_RETURN_CODE 77)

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

    # 网页演示器无头冒烟（TC-304）：用本机 Chrome/Edge 的 CDP 打开
    # docs/web/index.html，驱动页面自带的全部交互示例，断言 UI 记号流/
    # 诊断/步数与页内 TATUM_LEXER_DFA.simulate() 一致。脚本自身在
    # Node < 22（无内建 WebSocket）或找不到浏览器时以 77 退出；Node 本身
    # 缺失时仍需注册用例（用例说明文档要求注册集合与数据文件双向一致），
    # 用 Python 打印跳过原因并以 77 退出。
    find_program(TATUM_DEMO_NODE NAMES node nodejs)
    if(TATUM_DEMO_NODE)
        set(TATUM_DEMO_SMOKE_CMD
            ${TATUM_DEMO_NODE}
            ${CMAKE_CURRENT_SOURCE_DIR}/../website/scripts/demo-smoke.mjs)
    else()
        message(STATUS "未找到 Node：web_demo_smoke 注册为跳过")
        set(TATUM_DEMO_SMOKE_CMD
            ${Python3_EXECUTABLE} -c
            "import sys; print('web_demo_smoke: node not found, skipping'); sys.exit(77)")
    endif()
    add_test(NAME web_demo_smoke COMMAND ${TATUM_DEMO_SMOKE_CMD})
    set_tests_properties(web_demo_smoke PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)

    # tatum-link PE32+ 端到端（TC-308）：Windows 上汇编 → 链接 → 运行，
    # 断言退出码与导入表；非 Windows 以 77 跳过。
    add_test(NAME link_pe64_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/pe64_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(link_pe64_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link PE UEFI subsystem end-to-end (TC-499 / ADR-0299): win64 COFF
    # linked with --subsystem efi_application/efi_boot_service_driver/
    # efi_runtime_driver and no -l, checking PE32+ header fields, zero import
    # directories, RELOCS_STRIPPED and the --reloc DIR64 table on every host.
    add_test(NAME uefi_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/uefi_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(uefi_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link ELF64 端到端（TC-309）：Linux 上汇编 → 静态/动态链接 → 运行，
    # 断言退出码与 ELF 结构；非 Linux 以 77 跳过。
    add_test(NAME elf64_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/elf64_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(elf64_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link Mach-O 64 端到端（TC-310）：所有宿主做结构 Golden，macOS
    # 追加静态与 libSystem 动态的运行断言；非 macOS 以 77 跳过。
    add_test(NAME macho64_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/macho64_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(macho64_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link -g native Mach-O symbol table (TC-521 / ADR-0306).
    add_test(NAME macho_symtab_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/macho_symtab_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(macho_symtab_e2e PROPERTIES TIMEOUT 120)

    # tatum-link 32 位三格式端到端（TC-311 / ADR-0222）。
    # PE32：Windows 上汇编 → 链接 → 运行；非 Windows 结构检查后 77 跳过。
    add_test(NAME link_pe32_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/pe32_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(link_pe32_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # ELF32：所有宿主结构检查；Linux 追加静态运行，动态仅在 i386 glibc
    # 与解释器存在时运行；非 Linux 以 77 跳过。
    add_test(NAME elf32_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/elf32_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(elf32_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Mach-O 32：现代 macOS 无 i386 运行时，所有宿主只做结构 Golden。
    add_test(NAME macho32_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/macho32_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(macho32_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link 16 位 DOS OMF/MZ 端到端（TC-312 / ADR-0223）：所有宿主做
    # 结构 Golden（OMF 记录序列与校验和、MZ 头与回填、.COM 前缀）；找到
    # NASM 时追加 nasm -f obj 互操作，缺失时只跳过互操作子项。
    add_test(NAME dos_omf_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/dos_omf_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(dos_omf_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum -f omf 32 位 writer（TC-319 / ADR-0224）：逐记录校验 OMF-386
    # 形状，并与 nasm -f obj 做语义对拍；NASM 缺失时只跑结构 Golden。
    add_test(NAME omf32_writer
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/omf32_writer.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(omf32_writer PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link 32 位 OMF → PE32（TC-320 / ADR-0225）：所有宿主做结构
    # Golden（PE32 头/节表/导入/IAT 桩、静态库、NASM 互操作），Windows
    # 追加 kernel32 真实导入与运行退出码断言。
    add_test(NAME omf32_link
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/omf32_link.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(omf32_link PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 180)

    # tatum-ar 归档端到端（TC-321 / ADR-0226）：16/32 位 OMF 打包后由
    # tatum-link -l 拉取，与直接传多个 .obj 的链接结果逐字节比较；核对
    # 归档结构、t/x、长名表、可复现性与 AR 负例。
    add_test(NAME ar_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/ar_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>
                --ar $<TARGET_FILE:tatum-ar>)
    set_tests_properties(ar_e2e PROPERTIES TIMEOUT 120)

    # tatum-link 平二进制输出端到端（TC-392 / ADR-0246）：所有宿主做结构/字节
    # Golden——ELF64 低/高半核基址、--section-first 顶置 Multiboot2 magic、
    # .bss 省略与负例门禁（-l/--dynamic-linker/--subsystem/--lma-base/Mach-O/
    # OMF 报 LK009 退出码 2，缺失 --section-first 节报 LK009 退出码 1）。
    add_test(NAME bin_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/bin_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(bin_e2e PROPERTIES TIMEOUT 120)

    # Linker script and --keep-section end-to-end (TC-463 / ADR-0279):
    # static ELF64/ELF32 and flat-binary layouts from declarative scripts,
    # VMA/LMA split, symbol assignments, boundary symbols and diagnostics.
    add_test(NAME link_script_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/script_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(link_script_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # PE ASLR / DLL exports and ELF64 PIE / -shared end-to-end (TC-464 / ADR-0280):
    # structural checks on every host plus host-loader checks (Windows DLL,
    # Linux static PIE).
    add_test(NAME reloc_export_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/reloc_export_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(reloc_export_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Data import end-to-end (TC-466 / ADR-0283 Slice A): PE __imp_ IAT slots,
    # ELF64 GOT + GLOB_DAT and Mach-O __got pointer slots; structural checks on
    # every host, PE run on Windows, ELF64 run on Linux.
    add_test(NAME data_import_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/data_import_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(data_import_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # ELF64 local-exec TLS end-to-end (TC-466 / ADR-0283 Slice B): SHF_TLS and
    # STT_TLS emission, wrt ..tpoff / R_X86_64_TPOFF32, PT_TLS and TPOFF32
    # values, AS256/AS020/LK008/LK035 negatives.
    add_test(NAME tls_local_exec_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/tls_local_exec_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(tls_local_exec_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # ELF .eh_frame 端到端（TC-465 / ADR-0282 Slice A）：tatum -f elf64/elf32
    # 汇编带 .cfi_* 的两个对象，tatum-link 合并后解析产物——CIE 去重为一条、
    # FDE 的 CIE 指针可解析、initial_location/address_range 对齐 .text 真实
    # 地址与长度、重复链接逐字节一致、畸形 .eh_frame 原样保留。
    add_test(NAME eh_frame_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/eh_frame_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(eh_frame_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-link -g 调试透传端到端（TC-465 / ADR-0282 Slice B）：静态 ELF32 的
    # .symtab/.debug_*（含入口 VMA 回填）、PE32+/PE32 的 .debug$S/.debug$T
    # （SECREL/SECTION 已回填、CodeView 子节头合法）、无 -g 时无调试节，以及
    # Mach-O / 二进制 / 动态 -l / --target=kex 的 LK009 负例。
    add_test(NAME debug_passthrough_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/debug_passthrough_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(debug_passthrough_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # COFF COMDAT 端到端（TC-462 / ADR-0278 D2）：tatum -f win64 汇编带
    # comdat=/leader=/assoc= 声明的对象，交给 tatum-link 核对选择规则 1-6
    # （nodup→LK004、any→保留第一份、same_size/exact 不匹配→LK004、
    # largest→保留较大者、assoc→随主节丢弃）与 PE 镜像字节。
    add_test(NAME link_coff_comdat_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/link/coff_comdat_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>)
    set_tests_properties(link_coff_comdat_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-nm ELF64 符号表列印端到端（TC-416 / ADR-0262）：用 tatum -f elf64
    # 汇编夹具后由 tatum-nm 列印符号表，逐字节比对 GNU nm 兼容布局与 -n/-g/
    # -u/-S 旗标子集，并断言缺失输入的退出码 1 + stderr 诊断。
    add_test(NAME nm_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/nm/nm_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --nm $<TARGET_FILE:tatum-nm>)
    set_tests_properties(nm_e2e PROPERTIES TIMEOUT 120)

    # MASM 方言预处理器端到端（TC-328 / ADR-0231 B3）：8 个正例逐字节比对
    # 手工推导的产物（宏/默认值/VARARG/LOCAL/`&`/条件/重复块/文本等价/
    # INCLUDE），8 个负例断言 AS286–AS288。
    add_test(NAME masm_pp_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/masm/masm_pp_e2e.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(masm_pp_e2e PROPERTIES TIMEOUT 120)

    # 8086 形式级对拍：tatum 与 NASM 3.02 在 bits 16 + cpu 8086 下逐用例
    # 比字节，按脚本内的期望标签判定（same/bytes/len/tatum_err/...）。
    # 「已知缺口」就是脚本里 EXPECT 表的那些项；缺口修掉后要同步改标签，
    # 否则本用例会失败——这是刻意的防漂移设计。未找到 NASM 时跳过。
    add_test(NAME nasm_diff_8086
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/nasm_diff.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(nasm_diff_8086 PROPERTIES SKIP_RETURN_CODE 77)

    # NASM 方言逐条对照（ADR-0074 §5.1）：同一段 NASM 写法分别交给
    # nasm 与 tatum --syntax=nasm，判据是产物逐字节相同。脚本内 EXPECT 表
    # 登记了已知缺口（struc/default rel/[es:di]/incbin），缺口补上后必须
    # 同步改标签，否则本用例失败——与 nasm_diff_8086 同一套防漂移设计。
    add_test(NAME nasm_syntax_matrix
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/nasm_syntax_matrix.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(nasm_syntax_matrix PROPERTIES SKIP_RETURN_CODE 77)

    # NASM 宏/预处理器逐条对照（ADR-0074 §5.1 的宏层）：130 条用例按 NASM
    # 3.02 手册第 5/6/7 章组织，判据同样是产物逐字节相同。EXPECT 表登记了
    # 缺口的类别与原因（gap:/diff:），缺口补上后必须同步改标签，否则本用例
    # 失败——防漂移的设计与上面两条一致。取证脚本
    # tools/probes/nasm_macro_compat.py 复用同一张用例表（只报实际、不判定）。
    add_test(NAME nasm_macro_matrix
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/nasm_macro_matrix.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(nasm_macro_matrix PROPERTIES SKIP_RETURN_CODE 77)

    # 原生 #struct 的布局对拍（ADR-0276）：同一份记录布局分别用原生
    # `#struct`、NASM `struc` 与 MASM `STRUCT` 表达，逐字段比较偏移与大小。
    # NASM 的 struc 不填充（与原生 packed 同口径），MASM 按成员自然对齐
    # （与原生默认布局同口径）；MASM 那一腿需要 ML64_EXE，缺失即跳过。
    add_test(NAME nasm_struct_layout
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/nasm_struct_layout.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(nasm_struct_layout PROPERTIES SKIP_RETURN_CODE 77)

    # 语料端到端（ADR-0074 §5.2）：入库的 NASM 语料（libjpeg-turbo SIMD，
    # 71 个可独立汇编的文件）直接交给 tatum --syntax=nasm，按 SHF_ALLOC
    # PROGBITS 节字节与 nasm 比。NASM 自己也编不过的片段文件不进分母；
    # 仍挂着的缺口登记在脚本的 KNOWN_GAP 里（当前只剩 struc 一族）。
    add_test(NAME nasm_corpus_syntax
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/../tools/e2e/nasm_syntax_corpus.py
                --tatum $<TARGET_FILE:tatum> --jobs 4)
    set_tests_properties(nasm_corpus_syntax PROPERTIES
        SKIP_RETURN_CODE 77 TIMEOUT 900)

    # 8086 解码回读：用 iced-x86 把 tatum 的产物按 16 位反汇编，核对
    # 「解码长度之和 == 代码长度」「一条指令」「助记符一致」「源码里写的
    # 通用寄存器出现在解码结果里」。与 nasm_diff_8086 分工：一个比字节，
    # 一个用第三方解码器判责（NASM 自身有缺陷，见 BUG-015）。
    add_test(NAME iced_check_8086
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/iced_check.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(iced_check_8086 PROPERTIES SKIP_RETURN_CODE 77)

    # Optional Bochs black-box differential harness (ADR-0324 M1 / TC-554):
    # compares 16-bit execution state between tatum-dbg and a local Bochs
    # binary. Exits 77 (SKIP) when Bochs or its BIOS images are absent.
    add_test(NAME bochs_diff
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_bochs/bochs_diff.py
                --tatum $<TARGET_FILE:tatum>
                --tatum-dbg $<TARGET_FILE:tatum-dbg>)
    set_tests_properties(bochs_diff PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # COFF（win64）结构对拍：NASM 的 .obj 里写 TimeDateStamp 与记录绝对路径
    # 的 .file 符号，同一份源两次汇编字节就不同，逐字节比较不成立
    # （ADR-0045 D5）。改比结构：节字节、重定位四元组、全局符号集合。
    add_test(NAME win64_coff_struct
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/coff_struct.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(win64_coff_struct PROPERTIES SKIP_RETURN_CODE 77)

    # Mach-O（macho64）结构对拍：tatum 按节 align 上抬偏移并在文件里填零，
    # NASM 的 macho64 把 align 一律写 0 且节间不留缝隙；重定位顺序也刻意
    # 不同（tatum 按 addr 升序）。因此只比节内字节/大小/flags、重定位集合
    # 与（换算成节内偏移的）符号 —— ADR-0047 D6。
    add_test(NAME macho64_struct
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/macho_struct.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(macho64_struct PROPERTIES SKIP_RETURN_CODE 77)

    # 32 位三格式（elf32/win32/macho32）结构对拍：ELF32 的 REL 没有显式加数、
    # NASM 的 macho32 把 pc 相对位移写进字段、win32 干脆不支持 8/16 位重定位
    # —— 逐字节比必然假红。做法是屏蔽被重定位的字段后比节字节，并把重定位
    # 归约成 (节名, 字段偏移, 语义类型, 目标) 比集合（ADR-0048 D8）。
    add_test(NAME obj32_struct
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/compare_nasm/obj32_struct.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(obj32_struct PROPERTIES SKIP_RETURN_CODE 77)

    # Python 黑盒单元测试：调用 tatum 可执行文件做断言式测试。
    # 交互运行时支持彩色输出并逐个显示测试状态；CTest 下 stdout 非 TTY
    # 自动关闭着色，这里显式 --no-color --quiet 保持日志干净简洁。
    # `--jobs N` 把 505 条黑盒用例切成 N 份并行跑（默认 4，串行用 1）。
    # 用例之间没有共享可变状态：内联用例各自建临时目录，golden 用例的临时
    # 文件名带随机后缀；分片子进程关闭临时文件清扫，避免删掉兄弟分片正在
    # 使用的临时文件。
    set(TATUM_UNIT_PYTHON_JOBS 4 CACHE STRING
        "Number of parallel shards for the unit_python CTest case (1 = serial)")
    add_test(NAME unit_python
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/unit_tests.py
                --no-color
                --quiet
                --jobs ${TATUM_UNIT_PYTHON_JOBS}
                --tatum $<TARGET_FILE:tatum>)

    # 交互式汇编前端（tatum-dbg）的黑盒测试：管道送入命令序列，逐行比对
    # banner、汇编回显、转储、错误回滚与退出码（ADR-0052、TC-061）。
    add_test(NAME unit_dbg
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/unit_tests_dbg.py
                --exe $<TARGET_FILE:tatum-dbg>)

    # 反汇编出口的黑盒测试：`tatum --disasm` 的命令行契约，以及 golden
    # 用例的逐语句往返（ADR-0053、TC-063）。
    add_test(NAME unit_disasm
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/unit_tests_disasm.py
                --exe $<TARGET_FILE:tatum>)

    # 变异 fuzz 冒烟（ADR-0055 / TC-072）：确定性随机变异种子语料喂给 tatum，
    # 只判三件事——退出码属于 {0,1,2}、stderr 没有 sanitizer 报告、没有超时。
    # 常规树守「不许崩、不许卡」；ASan 树（-DTATUM_SANITIZE=address）另加
    # 内存安全判据。轮数刻意取小（120），长跑在 ASan 树上手动加 --iterations。
    add_test(NAME fuzz_smoke
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/fuzz/fuzz_smoke.py
                --tatum $<TARGET_FILE:tatum>
                --failures-dir ${PROJECT_BINARY_DIR}/fuzz-failures)
    if(TATUM_SANITIZER_RUNTIME_DIR)
        # 分号在 CMake 列表里是分隔符，必须写成 \; 才作为 PATH 的分隔符传下去。
        set_tests_properties(fuzz_smoke PROPERTIES
            ENVIRONMENT
            "PATH=${TATUM_SANITIZER_RUNTIME_DIR}\;$ENV{PATH}")
    endif()

    # 文档框架一致性：frontmatter 字段与取值、doc_id 唯一性、ADR 编号
    # 连续性与索引覆盖、相对链接有效性、index 登记完整性；并自检
    # 校验逻辑本身能检出注入的错误。
    add_test(NAME check_docs
        COMMAND ${Python3_EXECUTABLE}
                ${PROJECT_SOURCE_DIR}/tools/check_docs.py
                --selftest)

    # 中文镜像版本对齐（TC-417）：docs/zh-Hans 镜像 frontmatter 的 version /
    # last_reviewed 必须与英文源一致；落后的已知条目记入基线，超前永远判错。
    add_test(NAME mirror_parity
        COMMAND ${Python3_EXECUTABLE}
                ${PROJECT_SOURCE_DIR}/tools/check_docs.py
                --mirror-parity)

    # 测试用例说明一致性：test-cases.cmake 必须覆盖全部注册的 CTest
    # 用例，且重新生成的 docs/test-cases.md 必须与已提交文档一致。
    add_test(NAME test_docs_sync
        COMMAND ${Python3_EXECUTABLE}
                ${PROJECT_SOURCE_DIR}/tools/gen_test_docs.py --check)

    # 诊断码表一致性（ADR-0056 D6）：diag_codes.def 的格式/唯一性/无空洞、
    # 源码里出现的码都已登记、已登记的码都有调用点、同码级别唯一，
    # 且 docs/diagnostics.md 与数据源同步。
    add_test(NAME diag_codes_check
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/gen_diag_codes.py --check)

    # Container-format auto-detection in --disasm (TC-517 / ADR-0304):
    # Mach-O 64, ELF64, and PE/COFF object code sections at 64-bit width,
    # plus --disasm-flat escape hatch and explicit --disasm-bits override.
    add_test(NAME container_formats_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/disasm/container_formats.py
                --tatum $<TARGET_FILE:tatum>
                --tatum-link $<TARGET_FILE:tatum-link>)
    set_tests_properties(container_formats_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Opt-in symbol label rows in --disasm (TC-520 / ADR-0305):
    # Mach-O / ELF / COFF symbol tables, default-output identity, flat escape,
    # malformed symbol tables, and otool -tV comparison on macOS.
    add_test(NAME disasm_symbols_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/disasm/symbol_labels.py
                --tatum $<TARGET_FILE:tatum>
                --tatum-link $<TARGET_FILE:tatum-link>
                --real-macho $<TARGET_FILE:tatum>)
    set_tests_properties(disasm_symbols_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Single-instruction encoding anatomy + CPU gate report (TC-527 / ADR-0310):
    # --explain text mode through the in-memory pipeline, --explain-bytes hex
    # decoding with --disasm-bits, pinned report blocks, and the failure contract.
    add_test(NAME explain_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/cli/explain_e2e.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(explain_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Minimum-ISA audit report (TC-531 / ADR-0311): --report-isa over the
    # in-memory pipeline, --target-cpu violation rows, pinned report blocks,
    # and the failure contract.
    add_test(NAME audit_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/cli/audit_e2e.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(audit_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # Toolchain version identity (TC-532 / ADR-0312): `<tool> <X.Y.Z>[+g<rev12>]
    # [.dirty]` for all five binaries, --help identity first line, and
    # tools/version.py --check / --print / --header write-only-if-changed.
    add_test(NAME version_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/cli/version_e2e.py
                --tatum $<TARGET_FILE:tatum>)
    set_tests_properties(version_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-objdump object inspector end-to-end (TC-537 / ADR-0314 M1):
    # ELF64/32, PE/COFF object + image, Mach-O 64/32, OMF 16/32, flat binary
    # and archives; all D2 actions, determinism, --disasm parity and OD001..OD012.
    add_test(NAME objdump_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/objtools/objdump_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --link $<TARGET_FILE:tatum-link>
                --ar $<TARGET_FILE:tatum-ar>
                --objdump $<TARGET_FILE:tatum-objdump>)
    set_tests_properties(objdump_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)

    # tatum-objcopy object rewriter end-to-end (TC-540 / ADR-0314 M2):
    # ELF64/32 byte-identical round-trip, ELF <-> flat binary conversion,
    # section selection/attribute/payload edits, stripping and OC diagnostics.
    add_test(NAME objcopy_e2e
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/objtools/objcopy_e2e.py
                --tatum $<TARGET_FILE:tatum>
                --objdump $<TARGET_FILE:tatum-objdump>
                --objcopy $<TARGET_FILE:tatum-objcopy>
                --ar $<TARGET_FILE:tatum-ar>)
    set_tests_properties(objcopy_e2e PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 120)
else()
    message(STATUS "未找到 Python3：跳过 doc_cpu_names / unit_python 测试")
endif()

# HTML 测试报告：运行全部测试并生成自包含报告。
#   cmake --build --preset <debug|release> --target test-report
# 实现是 tests/gen_test_report.py（2026-11-20 由 report/generate.cmake 改写，
# 版式模板留在 tests/report/template.html）；也可脱离 CMake 直接运行。
# 输出：tests/report/index.html 与 tests/report/cases/
if(Python3_Interpreter_FOUND)
    add_custom_target(test-report
        COMMAND ${Python3_EXECUTABLE}
                ${CMAKE_CURRENT_SOURCE_DIR}/gen_test_report.py
                --ctest ${CMAKE_CTEST_COMMAND}
                --build-dir ${PROJECT_BINARY_DIR}
                --junit ${CMAKE_CURRENT_BINARY_DIR}/junit.xml
                --report ${CMAKE_CURRENT_SOURCE_DIR}/report/index.html
        USES_TERMINAL
        VERBATIM)
else()
    message(STATUS "未找到 Python3：跳过 test-report 目标")
endif()
