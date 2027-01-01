/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cli_internal.h"

#include "compat.h"
#include "diag.h"
#include "disasm_cmd.h"
#include "explain_cmd.h"
#include "isa_audit.h"
#include "outfile.h"
#include "tatum/tatum.h"
#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cli_run.c：反汇编执行、模式归一化、输出名派生与运行分派（TC-265）。 */

static void cli_diag_sink(void *user, int level, const char *code, const char *file, int line,
                          int col, const char *message) {
    CliDiagCtx *ctx = (CliDiagCtx *)user;
    diag_render_default(stderr, ctx ? ctx->theme : NULL, ctx ? ctx->enabled : 0, level, code, file,
                        line, col, message);
}

/* 格式名回写：诊断里复用，避免各处三目表达式漏掉新格式 */
/* 派生产物名的后缀（ADR-0072 D2）：与 format 一一对应，未知格式回落 .bin */
static const char *format_suffix(int format) {
    switch (format) {
    case TATUM_FORMAT_ELF64:
    case TATUM_FORMAT_ELF32:
    case TATUM_FORMAT_MACHO64:
    case TATUM_FORMAT_MACHO32:
        return ".o";
    case TATUM_FORMAT_WIN64:
    case TATUM_FORMAT_WIN32:
        return ".obj";
    case TATUM_FORMAT_BIN:
    default:
        return ".bin";
    }
}

/* 无 -o 时按输入名派生产物名（ADR-0072 D2）：取 basename、去掉最后一个
 * 扩展名（点在首位时保留，`.asm` 这种纯隐藏文件名不剥），拼格式后缀，
 * 落在当前目录。返回堆内存，调用方负责 free。 */
static char *derive_output_name(const char *input, int format) {
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t stem = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    const char *suffix = format_suffix(format);
    char *name = malloc(stem + strlen(suffix) + 1);
    if (!name) {
        return NULL;
    }
    memcpy(name, base, stem);
    strcpy(name + stem, suffix);
    return name;
}

/* .ttm 后缀判定（ADR-0259 D2）：取 basename 后看是否以 .ttm 结尾，大小写
 * 不敏感；标准输入 '-' 没有文件名，恒为假。 */
static bool has_ttm_extension(const char *input) {
    if (!input || input[0] == '\0' || strcmp(input, "-") == 0) {
        return false;
    }
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    if (!dot || dot == base) {
        return false;
    }
    return strcasecmp(dot, ".ttm") == 0;
}

int cli_run(CliArgs *a) {
    TatumConfig *cfg = &a->cfg;

    /* --explain / --explain-bytes 的执行点（TC-527 / ADR-0310）：与 --disasm
     * 一样在配置合并之后（主题/抑制已就绪），互斥校验已在 cli_validate_args
     * 做过。 */
    if (a->explain_text || a->explain_bytes) {
        return explain_run(a->explain_text, a->explain_bytes, a->syntax, a->disasm_bits,
                           a->disasm_base, stdout, &a->theme, a->color_out ? 1 : 0,
                           a->color_err ? 1 : 0);
    }

    /* --disasm 的执行点（ADR-0058 D5）：配置已经合并、校验过，抑制表
     * 三来源齐了。它压过 --show-config actual（选项冲突已在前面挡住）。 */
    if (a->disasm) {
        const char *sup[TATUM_MAX_SUPPRESS];
        for (int i = 0; i < cfg->n_suppress; i++) {
            sup[i] = cfg->suppress[i];
        }
        int flat_mode = a->disasm_flat || a->disasm_bits_explicit || a->disasm_base_explicit;
        return disasm_run_auto_limited(a->input, flat_mode, a->disasm_symbols ? 1 : 0,
                                       a->disasm_bits, a->disasm_base, stdout, sup, cfg->n_suppress,
                                       a->show_suppressed ? 1 : 0, &a->theme, a->color_out ? 1 : 0,
                                       a->color_err ? 1 : 0, cfg->max_input_bytes);
    }

    /* 执行模式归一化（ADR-0260 D4）：-E 与 --no-preprocess 是两种互斥的显式
     * 模式，其余情况回落默认汇编。归一化放在所有「会不会汇编」的判定之前，
     * 后面的校验只看 mode。 */
    int mode = TATUM_MODE_ASSEMBLE;
    if (a->preprocess_only && a->no_preprocess) {
        diag_tool_error_c("CL006", "--preprocess (-E) and --no-preprocess are mutually "
                                   "exclusive");
        usage(stderr);
        return 2;
    }
    if (a->preprocess_only) {
        mode = TATUM_MODE_PREPROCESS;
    } else if (a->no_preprocess) {
        mode = TATUM_MODE_ASSEMBLE_NO_PREPROC;
    }
    /* --no-preprocess 只对文本预处理方言有意义（tatum 没有可跳过的独立文本
     * 预处理层，ADR-0260 D4）。 */
    if (a->no_preprocess && a->syntax == TATUM_SYNTAX_TATUM) {
        diag_tool_error_c("CL007", "--no-preprocess requires --syntax=nasm|masm|asm86 "
                                   "(tatum has no separate text preprocessor)");
        usage(stderr);
        return 2;
    }

    /* 默认汇编时没给 -o 就派生产物名（ADR-0072 D2/D3）：名字只由输入名与
     * 格式决定，落在当前目录，可写进 Makefile。三类例外不派生——只出文本
     * （-E）、替代汇编（--emit-asm / --dump-tokens）、与前端无关
     * （--disasm / --show-config）：它们本来就该写 stdout 或不写文件。
     * 派生放在所有 -o/-l 冲突判定之前，下游只看见最终产物路径。 */
    if (!a->output && !a->output_stdout && !a->disasm && !a->emit_asm && !a->dump_tokens &&
        a->emit_doc < 0 && !a->dependencies && !a->show_config && !a->report_isa &&
        mode != TATUM_MODE_PREPROCESS) {
        if (!a->input || strcmp(a->input, "-") == 0) {
            diag_tool_error_c("CL021", "cannot derive an output file name from standard "
                                       "input; use -o");
            usage(stderr);
            return 2;
        }
        a->derived_output = derive_output_name(a->input, a->format);
        if (!a->derived_output) {
            diag_tool_error_c("CL014", "cannot derive an output file name from '%s'", a->input);
            return 2;
        }
        a->output = a->derived_output;
    }

    /* 阶段选项校验：--emit-asm/--dump-tokens 是汇编阶段的替代输出，不能与
     * -E（停在宏/展开）联用（ADR-0260 D4）。 */
    if (mode == TATUM_MODE_PREPROCESS && a->emit_asm) {
        diag_tool_error_c("CL006", "--preprocess (-E) and --emit-asm are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (mode == TATUM_MODE_PREPROCESS && a->dump_tokens) {
        diag_tool_error_c("CL006", "--preprocess (-E) and --dump-tokens are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (a->emit_doc >= 0 && a->syntax != TATUM_SYNTAX_TATUM) {
        diag_tool_error_c("CL007", "--emit-doc requires --syntax=tatum");
        usage(stderr);
        return 2;
    }
    if (a->emit_doc >= 0 && (a->emit_asm || a->dump_tokens || a->preprocess_only ||
                             a->no_preprocess || a->list_file || a->dependencies)) {
        diag_tool_error_c("CL006", "--emit-doc is mutually exclusive with "
                                   "--emit-asm/--dump-tokens/-E/--no-preprocess/--list/"
                                   "--dependencies");
        usage(stderr);
        return 2;
    }
    if (a->emit_doc >= 0 && a->format != TATUM_FORMAT_BIN) {
        diag_tool_error_c("CL006", "--format=%s and --emit-doc are mutually exclusive",
                          tatum_format_name(a->format));
        usage(stderr);
        return 2;
    }
    if (a->list_file && a->emit_asm) {
        diag_tool_error_c("CL006", "--list and --emit-asm are mutually exclusive");
        usage(stderr);
        return 2;
    }
    /* tatum 的 -E 走 IR 渲染，没有文本预处理器清单可列（ADR-0260 D4）。 */
    if (a->list_file && a->preprocess_only && a->syntax == TATUM_SYNTAX_TATUM) {
        diag_tool_error_c("CL006", "--list and --preprocess (-E) are mutually exclusive "
                                   "under --syntax=tatum");
        usage(stderr);
        return 2;
    }
    /* -M 的语义是「出依赖规则、丢弃预处理结果」，没有可列的语句（ADR-0070 D4） */
    if (a->list_file && a->dependencies) {
        diag_tool_error_c("CL006", "--list and --dependencies are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (a->list_file && a->dump_tokens) {
        diag_tool_error_c("CL006", "--list and --dump-tokens are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (a->list_file && a->list_file[0] == '\0') {
        diag_tool_error_c("CL008", "empty list file name");
        usage(stderr);
        return 2;
    }
    /* 清单与二进制输出不能落在同一处：先写二进制再写清单会覆盖它 */
    if (a->list_file && strcmp(a->list_file, "-") == 0 && !a->output) {
        diag_tool_error_c("CL010", "listing and output cannot both go to stdout");
        usage(stderr);
        return 2;
    }
    if (a->list_file && a->output && outfile_same_path(a->list_file, a->output)) {
        diag_tool_error_c("CL010", "--list and --output must be different files");
        usage(stderr);
        return 2;
    }
    /* -g 只在会真正写对象的前端生效（ADR-0099 D1/D5、ADR-0101 D4）。
     * 复用 CL006 而非新增诊断码：这些都是「选项组合无意义」的用法错误。
     * bin 恒拒；六种对象格式均可（ADR-0101：ELF/Mach-O=DWARF，win=CodeView）。 */
    if (cfg->debug_info) {
        if (mode == TATUM_MODE_PREPROCESS || a->emit_asm || a->dump_tokens || a->dependencies) {
            diag_tool_error_c("CL006", "--debug-info requires an assembling mode");
            usage(stderr);
            return 2;
        }
        if (a->format == TATUM_FORMAT_BIN) {
            diag_tool_error_c("CL006", "--debug-info requires an object format (not bin)");
            usage(stderr);
            return 2;
        }
    }
    if (a->format != TATUM_FORMAT_BIN && mode == TATUM_MODE_PREPROCESS) {
        diag_tool_error_c("CL006", "--format=%s and --preprocess (-E) are mutually exclusive",
                          tatum_format_name(a->format));
        usage(stderr);
        return 2;
    }
    /* ASM86 绝对段与 ROM 映像只定义在 bin 输出上（ADR-0162 D4）；
     * MASM B6 开放 bin/omf/win32/win64（ADR-0236 D4）。 */
    if (a->syntax == TATUM_SYNTAX_ASM86 && a->format != TATUM_FORMAT_BIN) {
        diag_tool_error_c("CL006", "--syntax=asm86 requires -f bin");
        usage(stderr);
        return 2;
    }
    if (a->syntax == TATUM_SYNTAX_MASM && a->format != TATUM_FORMAT_BIN &&
        a->format != TATUM_FORMAT_OMF && a->format != TATUM_FORMAT_WIN32 &&
        a->format != TATUM_FORMAT_WIN64) {
        diag_tool_error_c("CL006", "--syntax=masm requires -f bin, omf, win32, or win64");
        usage(stderr);
        return 2;
    }
    if (a->compat != TATUM_COMPAT_NONE && a->syntax != TATUM_SYNTAX_ASM86 &&
        a->syntax != TATUM_SYNTAX_MASM) {
        diag_tool_error_c("CL006", "--compat=%s requires --syntax=asm86|masm",
                          a->compat == TATUM_COMPAT_ASM86_V2 ? "asm86-v2"
                          : a->compat == TATUM_COMPAT_ASM86  ? "asm86"
                                                             : "?");
        usage(stderr);
        return 2;
    }
    if ((a->rom_size != 0 || a->rom_fill >= 0 || a->rom_checksum) &&
        ((a->syntax != TATUM_SYNTAX_ASM86 && a->syntax != TATUM_SYNTAX_MASM) ||
         a->format != TATUM_FORMAT_BIN)) {
        diag_tool_error_c("CL006", "--rom-* requires --syntax=asm86|masm and -f bin");
        usage(stderr);
        return 2;
    }
    /* .ttm 源点用 NASM/MASM 方言几乎必是误配（ADR-0259 D2）：tatum 原生源
     * 用 '#' 指令，--syntax=nasm|masm 会改变指令方言；告警但不阻止编译，
     * 退出码不变。 */
    if (has_ttm_extension(a->input) &&
        (a->syntax == TATUM_SYNTAX_NASM || a->syntax == TATUM_SYNTAX_MASM)) {
        diag_warn_c("CL025", a->input, -1,
                    "'.ttm' source with --syntax=%s: tatum '#' directives may not "
                    "assemble under a NASM/MASM dialect",
                    a->syntax == TATUM_SYNTAX_NASM ? "nasm" : "masm");
    }
    if (a->format != TATUM_FORMAT_BIN && a->emit_asm) {
        diag_tool_error_c("CL006", "--format=%s and --emit-asm are mutually exclusive",
                          tatum_format_name(a->format));
        usage(stderr);
        return 2;
    }
    if (a->dependencies && a->emit_asm) {
        diag_tool_error_c("CL006", "--dependencies and --emit-asm are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (a->dependencies && a->dump_tokens) {
        diag_tool_error_c("CL006", "--dependencies and --dump-tokens are mutually exclusive");
        usage(stderr);
        return 2;
    }
    /* -M 依赖预处理阶段的 include 追踪，既不能在展开后停下、也不能跳过
     * （ADR-0260 D4）；-f 非 bin 意味着要写对象，与「出依赖规则」矛盾。 */
    if (a->dependencies && a->preprocess_only) {
        diag_tool_error_c("CL006", "--dependencies (-M) and --preprocess (-E) are mutually "
                                   "exclusive");
        usage(stderr);
        return 2;
    }
    if (a->dependencies && a->no_preprocess) {
        diag_tool_error_c("CL006", "--dependencies (-M) and --no-preprocess are mutually "
                                   "exclusive");
        usage(stderr);
        return 2;
    }
    if (a->dependencies && a->format != TATUM_FORMAT_BIN) {
        diag_tool_error_c("CL006",
                          "--dependencies (-M) and --format=%s are mutually "
                          "exclusive",
                          tatum_format_name(a->format));
        usage(stderr);
        return 2;
    }
    if ((a->dep_file || a->dep_target) && !a->dependencies && !a->emit_dep_file) {
        diag_tool_error_c("CL006", "-MF and -MT require -M or -MD");
        usage(stderr);
        return 2;
    }
    if (a->dependencies && a->emit_dep_file) {
        diag_tool_error_c("CL006", "-M and -MD are mutually exclusive");
        usage(stderr);
        return 2;
    }
    if (a->emit_dep_file && (a->preprocess_only || a->no_preprocess || a->emit_asm ||
                             a->dump_tokens || a->emit_doc >= 0)) {
        diag_tool_error_c("CL006", "-MD cannot be combined with -E, --no-preprocess, --emit-asm, "
                                   "--dump-tokens or --emit-doc");
        usage(stderr);
        return 2;
    }
    if (a->emit_dep_file && !a->output && !a->dep_file) {
        diag_tool_error_c("CL008", "-MD requires -MF when writing output to standard output");
        usage(stderr);
        return 2;
    }
    if (a->dep_file && a->output && outfile_same_path(a->dep_file, a->output)) {
        diag_tool_error_c("CL006", "-MF and -o cannot refer to the same file '%s'", a->dep_file);
        usage(stderr);
        return 2;
    }
    if (a->dep_file && a->list_file && outfile_same_path(a->dep_file, a->list_file)) {
        diag_tool_error_c("CL006", "-MF and -l cannot refer to the same file '%s'", a->dep_file);
        usage(stderr);
        return 2;
    }

    TatumOptions opt;
    tatum_options_init(&opt);
    opt.mode = mode;
    opt.syntax = a->syntax;
    opt.preproc.include_dirs = a->incdirs;
    opt.preproc.n_include_dirs = a->n_incdirs;
    opt.preproc.defines = a->defines;
    opt.preproc.n_defines = a->n_defines;
    opt.preproc.emit_line_markers = a->line_markers ? 1 : 0;
    opt.preproc.prefix = cfg->directive_prefix;
    opt.preproc.comment = 0; /* 注释规则统一经 comments 传递 */
    opt.preproc.comments = cfg->comments;
    opt.preproc.n_comments = cfg->n_comments;
    opt.preproc.comment_keep_priority = cfg->comment_keep_priority;
    opt.preproc.whitespace_preserve = cfg->whitespace_preserve;
    opt.preproc.empty_ws_drop = cfg->empty_ws_drop;
    opt.preproc.comment_nesting = cfg->comment_nesting;
    opt.preproc.max_depth = cfg->max_depth;
    opt.preproc.max_include = cfg->max_include;
    opt.preproc.max_rep = cfg->max_rep;
    opt.preproc.read_buffer = cfg->read_buffer;
    opt.preproc.max_input_bytes = cfg->max_input_bytes;
    opt.preproc.max_line_bytes = cfg->max_line_bytes;
    opt.asm_opt.branch_relax = cfg->branch_relax;
    opt.asm_opt.opt_level = a->opt_level;
    opt.asm_opt.number_overflow = cfg->number_overflow;
    opt.asm_opt.compat = a->compat;
    opt.asm_opt.rom_size = a->rom_size;
    opt.asm_opt.rom_fill = a->rom_fill;
    opt.asm_opt.rom_fill_set = a->rom_fill >= 0 ? 1 : 0;
    opt.asm_opt.rom_checksum = a->rom_checksum;
    opt.output.format = a->format;
    opt.output.debug_info = cfg->debug_info;
    opt.output.emit_asm = a->emit_asm ? 1 : 0;
    opt.output.dump_tokens = a->dump_tokens ? 1 : 0;
    opt.output.emit_doc = a->emit_doc;
    opt.output.emit_dependencies = a->dependencies ? 1 : 0;
    opt.output.emit_dep_file = a->emit_dep_file ? 1 : 0;
    opt.output.dep_file = a->dep_file;
    opt.output.dep_target = a->dep_target;
    opt.output.list_file = a->list_file;
    opt.diag.max_errors = a->max_errors;
    const char *suppress_ptrs[TATUM_MAX_SUPPRESS];
    for (int i = 0; i < cfg->n_suppress; i++) {
        suppress_ptrs[i] = cfg->suppress[i];
    }
    opt.diag.suppress = suppress_ptrs;
    opt.diag.n_suppress = cfg->n_suppress;
    opt.diag.warn_error = a->warn_cli.all > 0 ? 1 : 0;
    const char *warn_ptrs[TATUM_MAX_SUPPRESS];
    for (int i = 0; i < a->warn_cli.n_specs; i++) {
        warn_ptrs[i] = a->warn_cli.specs[i];
    }
    opt.diag.warn_error_specs = warn_ptrs;
    opt.diag.n_warn_error_specs = a->warn_cli.n_specs;
    opt.diag.show_suppressed = a->show_suppressed ? 1 : 0;
    opt.diag.sink = cli_diag_sink;
    opt.diag.user = &a->diag_ctx;

    /* --report-isa 的执行点（TC-531 / ADR-0311）：选项校验（cli_args）与
     * 配置合并之后，走与嵌入 API 相同的内存汇编通路，报告写 stdout，
     * 不写任何输出文件。 */
    if (a->report_isa) {
        return isa_audit_run(a->input, a->target_cpu, &opt, &a->theme, a->color_err ? 1 : 0,
                             stdout);
    }

    if (strcmp(a->input, "-") == 0) {
        return tatum_run_stream(stdin, "<stdin>", a->output, &opt);
    }
    return tatum_run_file(a->input, a->output, &opt);
}
