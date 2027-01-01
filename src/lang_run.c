/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_run.h"

#include "codeview.h"
#include "diag.h"
#include "dwarf.h"
#include "lang_asm.h"
#include "lang_doc.h"
#include "lang_exec.h"
#include "lang_lexer.h"
#include "lang_obj.h"
#include "lang_parser.h"
#include "lang_pool.h"
#include "outfile.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ADR-0098：trace 槽在 exec 阶段被 `exec_trace` 借用，清钩时一并清掉
 * lang_ir 里记的当前标记，避免下一轮诊断多出附注。 */
static void lang_trace_clear(void) {
    diag_set_trace(NULL, NULL);
    lang_srcmap_set_active(NULL);
    lang_exp_set_active(NULL, 0);
}

/* 诊断位置重映射（ADR-0095 D1/D4）：中间流每个输出行前都有一行 `%line`，
 * 所以 lang 阶段拿到的行号是**中间流行号**（约 2× 源行）。这里查一次位置
 * 表把 (file, line) 换成源坐标；宏体（`in_macro`）的列号在源里没有意义，
 * 直接抹掉——主位置落在调用行，与 NASM 的主位置一致。 */
static void lang_diag_remap(void *user, const char **file, int *line, int *col) {
    const LangSrcMap *m = (const LangSrcMap *)user;
    if (!m || m->n == 0 || !file || !*file || *line <= 0) {
        lang_srcmap_set_active(NULL);
        return;
    }
    const LangSrcMark *mk = lang_srcmap_find(m, *line);
    if (!mk || mk->src_line <= 0 || !mk->file) {
        lang_srcmap_set_active(NULL);
        return;
    }
    lang_srcmap_set_active(mk);
    *file = mk->file;
    *line = mk->src_line;
    if (mk->in_macro) {
        *col = 0;
    }
}

/* ADR-0098：pp 写出的 `#def` 三元组在这里变成用户可见的 PP105。
 * defs 是 inner→outer 存的，打印按 NASM 的 outer→inner 逆序。
 * ADR-0242 D2：未带 `%line` 宏元数据时改由原生展开链池产出 EX015/PP105。 */
static void lang_macro_defs_trace(void *user) {
    (void)user;
    lang_srdefs_trace();
    if (!lang_srcmap_active_has_macro()) {
        lang_exp_trace();
    }
}

/* ADR-0097 D1：`LX…` 在 lex 内发出，正式位置表要等 lex 结束才建。带
 * `%line` 的输入先用 quiet 试扫一遍建早表，让词法诊断也能查到源坐标；
 * 没有标记的输入完全跳过这一步。 */
static char lang_ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

static bool lang_ci_prefix(const char *p, const char *lit) {
    while (*lit) {
        if (lang_ascii_lower(*p++) != *lit++) {
            return false;
        }
    }
    return true;
}

static bool src_has_line_marker(const char *src) {
    if (!src) {
        return false;
    }
    for (const char *p = src; *p; p++) {
        if (*p == '%' && lang_ci_prefix(p + 1, "line")) {
            return true;
        }
    }
    return false;
}

static bool lang_srcmap_build_early(const char *name, const char *text, const LangLexOptions *lopt,
                                    LangPool *pool, LangSrcMap *early) {
    LangLexOptions qopt = *lopt;
    LangTokVec probe;

    qopt.quiet = true;
    lang_tokvec_init(&probe);
    (void)lang_lex(name, text, &qopt, pool, &probe);
    lang_srcmap_build(&probe, pool, early);
    lang_tokvec_free(&probe);
    return early->n != 0;
}

static bool read_all(FILE *in, const char *name, SBuf *out, unsigned long long max_input_bytes) {
    char buf[4096];
    size_t n;
    unsigned long long total = 0;

    while ((n = fread(buf, 1, sizeof buf, in)) > 0) {
        total += (unsigned long long)n;
        if (max_input_bytes > 0 && total > max_input_bytes) {
            diag_error_c("IO008", name, 0,
                         "input file exceeds --max-input-bytes limit (%llu bytes)",
                         max_input_bytes);
            return false;
        }
        sbuf_putn(out, buf, n);
    }
    if (ferror(in)) {
        diag_error_c("IO005", NULL, 0, "cannot read input file '%s'", name);
        return false;
    }
    return true;
}

static bool check_line_limits(const char *name, const char *text, size_t len,
                              unsigned long long max_line_bytes) {
    if (max_line_bytes == 0) {
        return true;
    }
    size_t line = 1;
    size_t start = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || text[i] == '\n') {
            size_t end = i;
            if (end > start && text[end - 1] == '\r') {
                end--;
            }
            if ((unsigned long long)(end - start) > max_line_bytes) {
                diag_error_c("IO009", name, (int)line,
                             "input line exceeds --max-line-bytes limit (%llu bytes)",
                             max_line_bytes);
                return false;
            }
            line++;
            start = i + 1;
        }
    }
    return true;
}

static void lang_dep_escape(const char *path, SBuf *out) {
    for (size_t i = 0; path[i]; i++) {
        char c = path[i];
        switch (c) {
        case '\\':
            sbuf_putc(out, '/');
            break;
        case ' ':
            sbuf_puts(out, "\\ ");
            break;
        case '#':
            sbuf_puts(out, "\\#");
            break;
        case '$':
            sbuf_puts(out, "$$");
            break;
        case ':':
            if (i == 1 &&
                ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z'))) {
                sbuf_putc(out, ':');
            } else {
                sbuf_puts(out, "\\:");
            }
            break;
        default:
            sbuf_putc(out, c);
            break;
        }
    }
}

static char *lang_dep_default_target(const char *input) {
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t len = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    SBuf b;
    sbuf_init(&b);
    sbuf_putn(&b, base, len);
    sbuf_puts(&b, ".o");
    return sbuf_steal(&b);
}

static void lang_build_dep_rule(const LangIr *ir, const char *target, SBuf *out) {
    lang_dep_escape(target, out);
    sbuf_putc(out, ':');
    for (size_t i = 0; i < ir->n_deps; i++) {
        sbuf_putc(out, ' ');
        lang_dep_escape(ir->deps[i], out);
    }
    sbuf_putc(out, '\n');
}

/* 两个入口共用的选项校验：失败时已报诊断并清掉 trace 槽。 */
static bool lang_run_bad_opts(const char *name, const char *input_name, const char *output,
                              const TatumOptions *opt) {
    if (opt && opt->output.emit_dependencies &&
        (opt->output.emit_asm || opt->output.dump_tokens || opt->output.list_file)) {
        lang_trace_clear();
        diag_error_c("CL006", NULL, 0,
                     "--dependencies cannot be combined with --emit-asm, --dump-tokens or --list");
        return true;
    }
    if (opt && opt->output.emit_dependencies && (!input_name || strcmp(name, "<stdin>") == 0) &&
        !output) {
        lang_trace_clear();
        diag_error_c("CL008", NULL, 0,
                     "dependency output requires an output file when reading from standard input");
        return true;
    }
    if (opt && opt->output.list_file && (opt->output.emit_asm || opt->output.dump_tokens)) {
        lang_trace_clear();
        diag_error_c("CL006", NULL, 0,
                     "--list cannot be combined with --emit-asm or "
                     "--dump-tokens");
        return true;
    }
    if (opt && opt->output.emit_doc >= 0 &&
        (opt->output.emit_asm || opt->output.dump_tokens || opt->output.list_file ||
         opt->output.emit_dependencies)) {
        lang_trace_clear();
        diag_error_c("CL006", NULL, 0,
                     "--emit-doc cannot be combined with --emit-asm, "
                     "--dump-tokens, --list or --dependencies");
        return true;
    }
    return false;
}

static void fill_lang_lex_options(LangLexOptions *lopt, const TatumOptions *opt) {
    lopt->meta_enabled = !(opt && opt->syntax != TATUM_SYNTAX_TATUM);
    lopt->nasm = (opt && opt->syntax == TATUM_SYNTAX_NASM);
    lopt->masm = (opt && opt->syntax == TATUM_SYNTAX_MASM);
    lopt->asm86 = (opt && (opt->syntax == TATUM_SYNTAX_ASM86 || lopt->masm));
}

static void fill_lang_asm_options(LangAsmOptions *aopt, const TatumOptions *opt,
                                  const TatumPragmas *pragmas) {
    /* 必须整体零初始化：结构体会长出新字段（如 spans），逐个赋值
     * 会让没写到的字段带着栈垃圾走进汇编器。 */
    memset(aopt, 0, sizeof *aopt);
    aopt->branch_relax = (opt && opt->asm_opt.branch_relax == TATUM_BRANCH_RELAX_NONE) ? 1 : 0;
    aopt->opt_level = opt ? opt->asm_opt.opt_level : 0;
    aopt->number_overflow =
        (opt && opt->asm_opt.number_overflow == TATUM_NUMBER_OVERFLOW_WARN) ? 1 : 0;
    /* `times` 的重复上限与 `%rep`/`#repeat` 同口径（ADR-0073 D4）；
     * 0 让汇编器取 TATUM_DEFAULT_MAX_REP。 */
    aopt->max_rep = opt ? opt->preproc.max_rep : 0;
    aopt->nasm = (opt && opt->syntax == TATUM_SYNTAX_NASM);
    aopt->masm = (opt && opt->syntax == TATUM_SYNTAX_MASM);
    aopt->asm86 = (opt && (opt->syntax == TATUM_SYNTAX_ASM86 || aopt->masm));
    /* 兼容档级别：0 无、1 ASM86 V1.0、2 ASM86 V2.0（ADR-0163）。 */
    aopt->compat_asm86 = (opt && (opt->asm_opt.compat == TATUM_COMPAT_ASM86 ||
                                  opt->asm_opt.compat == TATUM_COMPAT_ASM86_V2))
                             ? opt->asm_opt.compat
                             : 0;
    aopt->rom_size = opt ? (uint64_t)opt->asm_opt.rom_size : 0;
    aopt->rom_fill = opt ? opt->asm_opt.rom_fill : -1;
    aopt->rom_fill_set = opt ? opt->asm_opt.rom_fill_set : 0;
    aopt->rom_checksum = opt ? opt->asm_opt.rom_checksum : 0;
    /* `%pragma macho subsections_via_symbols`（ADR-0094）：头 flags 与
     * 跳转短形择优都由这一个开关控制。 */
    aopt->macho_subsections_via_symbols = pragmas && pragmas->macho_subsections_via_symbols;
    /* `incbin` 与 `%include` 共用 -I 搜索目录（ADR-0085 D4）。 */
    aopt->include_dirs = opt ? opt->preproc.include_dirs : NULL;
    aopt->n_include_dirs = opt ? opt->preproc.n_include_dirs : 0;
    switch (opt ? opt->output.format : TATUM_FORMAT_BIN) {
    case TATUM_FORMAT_ELF64:
        aopt->format = LANG_FMT_ELF64;
        break;
    case TATUM_FORMAT_WIN64:
        aopt->format = LANG_FMT_WIN64;
        break;
    case TATUM_FORMAT_MACHO64:
        aopt->format = LANG_FMT_MACHO64;
        break;
    case TATUM_FORMAT_ELF32:
        aopt->format = LANG_FMT_ELF32;
        break;
    case TATUM_FORMAT_WIN32:
        aopt->format = LANG_FMT_WIN32;
        break;
    case TATUM_FORMAT_MACHO32:
        aopt->format = LANG_FMT_MACHO32;
        break;
    case TATUM_FORMAT_OMF:
        aopt->format = LANG_FMT_OMF;
        break;
    case TATUM_FORMAT_BIN:
    default:
        aopt->format = LANG_FMT_BIN;
        break;
    }
}

int lang_run_stream(FILE *in, const char *input_name, const char *output, const TatumOptions *opt,
                    const TatumPragmas *pragmas) {
    const char *name = input_name ? input_name : "<stdin>";

    if (lang_run_bad_opts(name, input_name, output, opt)) {
        return 1;
    }

    unsigned long long max_in = opt ? opt->preproc.max_input_bytes : 0;
    unsigned long long max_ln = opt ? opt->preproc.max_line_bytes : 0;
    SBuf src;
    sbuf_init(&src);
    if (!read_all(in, name, &src, max_in)) {
        sbuf_free(&src);
        return 1;
    }
    if (!check_line_limits(name, src.data ? src.data : "", src.len, max_ln)) {
        sbuf_free(&src);
        return 1;
    }
    int rc = lang_run_text(input_name, src.data ? src.data : "", output, opt, pragmas);
    sbuf_free(&src);
    return rc;
}

/* 内存入口：两段流水线的第二段直接把预处理结果交过来，不再经过临时文件
 * 与 `read_all`。文本只在本次调用期间借用，调用方负责释放。 */
int lang_run_text(const char *input_name, const char *text, const char *output,
                  const TatumOptions *opt, const TatumPragmas *pragmas) {
    const char *name = input_name ? input_name : "<stdin>";

    diag_reset();
    diag_set_trace(lang_macro_defs_trace, NULL);
    lang_srcmap_set_active(NULL);
    lang_exp_set_active(NULL, 0);

    if (lang_run_bad_opts(name, input_name, output, opt)) {
        return 1;
    }

    /* 文本驻留池：晚于所有借用者（记号、AST、IR、汇编器）释放（ADR-0037） */
    LangPool *pool = lang_pool_new();

    LangTokVec toks;
    lang_tokvec_init(&toks);
    LangLexOptions lopt;
    lang_lex_options_init(&lopt);
    fill_lang_lex_options(&lopt, opt);

    /* ADR-0253 D2: documentation spans are collected only in doc mode. */
    LangDocVec docs;
    lang_docvec_init(&docs);
    if (opt && opt->output.emit_doc >= 0) {
        lopt.docs = &docs;
    }

    /* 早表只活到正式 lex 结束（ADR-0097 D2）：试扫用的记号数组随即释放，
     * 表里的文件/链字符串仍借用 pool，因此 pool 留到最后释放。 */
    LangSrcMap early = {0};
    bool have_early = false;
    if (src_has_line_marker(text)) {
        have_early = lang_srcmap_build_early(name, text, &lopt, pool, &early);
        if (have_early) {
            diag_set_remap(lang_diag_remap, &early);
        }
    }
    bool ok = lang_lex(name, text ? text : "", &lopt, pool, &toks);
    diag_set_remap(NULL, NULL); /* 早表窗口结束，后续诊断查正式表 */
    if (have_early) {
        lang_srcmap_clear(&early);
    }
    if (opt && opt->output.dump_tokens) {
        /* 调试转储：词法后立即输出记号流（词法失败也转储已扫到的部分），
         * 不继续解析与汇编 */
        SBuf d;
        sbuf_init(&d);
        lang_lex_dump_tokens(&toks, &d);
        bool wok = outfile_write_text(output, d.data ? d.data : "", d.len);
        sbuf_free(&d);
        lang_trace_clear();
        lang_tokvec_free(&toks);
        lang_docvec_free(&docs);
        lang_pool_free(pool);
        return (ok && wok) ? 0 : 1;
    }
    if (!ok) {
        lang_trace_clear();
        lang_tokvec_free(&toks);
        lang_docvec_free(&docs);
        lang_pool_free(pool);
        return 1;
    }

    /* 位置表必须在 parse 之前建好（ADR-0095 D2）：`PA…` 诊断发生在 parse
     * 阶段，表晚一步就查不到，行号会退回中间流行号。 */
    LangIr ir;
    lang_ir_init(&ir);
    lang_srcmap_build(&toks, pool, &ir.srcmap);
    diag_set_remap(lang_diag_remap, &ir.srcmap);

    LangModule mod;
    ok = lang_parse(name, &toks, &mod); /* 记号数组移交 mod（ADR-0038） */
    lang_tokvec_free(&toks);            /* 空操作，保留以明示生命周期 */
    if (!ok) {
        diag_set_remap(NULL, NULL); /* 出口清钩子（ADR-0095 D1） */
        lang_trace_clear();         /* ADR-0098：附注钩子也要清 */
        lang_module_free(&mod);
        lang_ir_free(&ir);
        lang_docvec_free(&docs);
        lang_pool_free(pool);
        return 1;
    }

    if (opt && opt->output.emit_doc >= 0) {
        LangDocModel model;
        SBuf rendered;
        bool built = lang_doc_build(name, &docs, &mod, pool, &model);
        sbuf_init(&rendered);
        if (opt->output.emit_doc == TATUM_DOC_JSON) {
            lang_doc_render_json(&model, &rendered);
        } else if (opt->output.emit_doc == TATUM_DOC_MARKDOWN) {
            lang_doc_render_markdown(&model, &rendered);
        } else {
            lang_doc_render_html(&model, &rendered);
        }
        bool wok = outfile_write_text(output, rendered.data ? rendered.data : "", rendered.len);
        sbuf_free(&rendered);
        lang_doc_model_free(&model);
        diag_set_remap(NULL, NULL);
        lang_trace_clear();
        lang_docvec_free(&docs);
        lang_module_free(&mod);
        lang_ir_free(&ir);
        lang_pool_free(pool);
        return (built && wok) ? 0 : 1;
    }

    ok = lang_exec(name, &mod, opt, pool, &ir);
    /* Merge preprocessor-stage dependencies forwarded by run_pipeline (-MD, ADR-0267). */
    if (ok && pragmas && pragmas->n_deps > 0) {
        for (size_t i = 0; i < pragmas->n_deps; i++) {
            if (pragmas->deps[i]) {
                lang_ir_add_dep(&ir,
                                lang_pool_intern(pool, pragmas->deps[i], strlen(pragmas->deps[i])));
            }
        }
    }
    /* exec 借走并清过 trace 槽；汇编阶段的诊断还要发附注。 */
    diag_set_trace(lang_macro_defs_trace, NULL);

    if (ok && opt && opt->output.emit_dependencies) {
        /* ADR-0241 D2 / ADR-0266 / ADR-0267: emit Makefile dependency rule and skip assembly. */
        lang_ir_collect_incbin_deps(&ir, name, opt->preproc.include_dirs,
                                    opt->preproc.n_include_dirs, pool);
        char *def_target = NULL;
        const char *target = opt->output.dep_target ? opt->output.dep_target : output;
        if (!target) {
            def_target = lang_dep_default_target(name);
            target = def_target;
        }
        SBuf rule;
        sbuf_init(&rule);
        lang_build_dep_rule(&ir, target, &rule);
        ok = outfile_write_text(opt->output.dep_file, rule.data ? rule.data : "", rule.len);
        sbuf_free(&rule);
        free(def_target);
    } else if (ok && opt && opt->output.emit_asm) {
        /* 诊断转储：规范化语句 IR 文本 */
        SBuf rendered;
        sbuf_init(&rendered);
        lang_ir_render(&ir, &rendered);
        ok = outfile_write_text(output, rendered.data ? rendered.data : "", rendered.len);
        sbuf_free(&rendered);
    } else if (ok) {
        /* 默认：汇编为目标对象，按格式写出（bin / elf64 / win64 / macho64） */
        LangObj obj;
        lang_obj_init(&obj);
        LangAsmOptions aopt;
        SBuf listing;
        SBuf map;
        const char *map_path = NULL;
        LangAsmSpans spans;
        const char *list_file = opt ? opt->output.list_file : NULL;
        /* ADR-0099/0101：-g 对六种对象格式生效，bin 在 CLI 已拒（CL006）。 */
        bool want_debug = opt && opt->output.debug_info && opt->output.format != TATUM_FORMAT_BIN;
        sbuf_init(&listing);
        sbuf_init(&map);
        memset(&spans, 0, sizeof spans);
        fill_lang_asm_options(&aopt, opt, pragmas);
        aopt.listing = list_file ? &listing : NULL;
        /* `[map]`（ADR-0212）：汇编器只收集文本与路径，写文件在这里做。 */
        aopt.map = &map;
        aopt.map_path_out = &map_path;
        aopt.output_name = output ? output : "-";
        /* ADR-0099：DWARF 行表要逐语句地址，与 `-l` 清单同源，复用
         * spans 收集（只在 -g 时打开，避免普通路径多分配字节副本）。 */
        aopt.spans = want_debug ? &spans : NULL;
        aopt.deps_ir = (opt && opt->output.emit_dep_file) ? &ir : NULL;
        ok = lang_asm_assemble(name, &ir, &aopt, pool, &obj);
        if (ok && want_debug) {
            bool dbg64 = (aopt.format == LANG_FMT_ELF64 || aopt.format == LANG_FMT_WIN64 ||
                          aopt.format == LANG_FMT_MACHO64);
            switch (aopt.format) {
            case LANG_FMT_ELF32:
            case LANG_FMT_ELF64:
                ok = dwarf_emit_elf(&obj, &spans, &ir, name, dbg64);
                break;
            case LANG_FMT_MACHO32:
            case LANG_FMT_MACHO64:
                ok = dwarf_emit_macho(&obj, &spans, &ir, name, dbg64);
                break;
            case LANG_FMT_WIN32:
            case LANG_FMT_WIN64:
                ok = codeview_emit_win(&obj, &spans, &ir, name, dbg64);
                break;
            default:
                break;
            }
        }
        if (ok) {
            SBuf out;
            sbuf_init(&out);
            switch (aopt.format) {
            case LANG_FMT_ELF64:
                ok = lang_obj_write_elf64(&obj, &out);
                break;
            case LANG_FMT_WIN64:
                ok = lang_obj_write_win64(&obj, &out);
                break;
            case LANG_FMT_MACHO64:
                ok = lang_obj_write_macho64(&obj, &out);
                break;
            case LANG_FMT_ELF32:
                ok = lang_obj_write_elf32(&obj, &out);
                break;
            case LANG_FMT_WIN32:
                ok = lang_obj_write_win32(&obj, &out);
                break;
            case LANG_FMT_MACHO32:
                ok = lang_obj_write_macho32(&obj, &out);
                break;
            case LANG_FMT_OMF:
                ok = lang_obj_write_omf(&obj, &out);
                break;
            case LANG_FMT_BIN:
            default:
                lang_obj_write_bin(&obj, &out);
                break;
            }
            if (ok) {
                ok = outfile_write_binary(output, out.data ? out.data : "", out.len);
            }
            sbuf_free(&out);
        }
        if (ok && list_file) {
            /* "-" 表示标准输出（outfile_write_text 的 NULL 约定） */
            const char *dst = strcmp(list_file, "-") == 0 ? NULL : list_file;
            ok = outfile_write_text(dst, listing.data ? listing.data : "", listing.len);
        }
        if (ok && map.len > 0) {
            /* 无文件名时 map_path == NULL，写到 stdout；目标也是 stdout 时
             * 映射排在目标与清单之后（ADR-0212 D4）。 */
            ok = outfile_write_text(map_path, map.data ? map.data : "", map.len);
        }
        if (ok && opt && opt->output.emit_dep_file) {
            /* ADR-0267: atomically emit .d file after assembly succeeds. */
            char *def_target = NULL;
            const char *target = opt->output.dep_target ? opt->output.dep_target : output;
            if (!target) {
                def_target = lang_dep_default_target(name);
                target = def_target;
            }
            char *derived_dep = NULL;
            const char *dep_dst = opt->output.dep_file;
            if (!dep_dst && output) {
                size_t olen = strlen(output);
                derived_dep = (char *)malloc(olen + 3);
                if (!derived_dep) {
                    diag_oom();
                }
                memcpy(derived_dep, output, olen);
                derived_dep[olen] = '.';
                derived_dep[olen + 1] = 'd';
                derived_dep[olen + 2] = '\0';
                dep_dst = derived_dep;
            }
            SBuf rule;
            sbuf_init(&rule);
            lang_build_dep_rule(&ir, target, &rule);
            ok = outfile_write_text(dep_dst, rule.data ? rule.data : "", rule.len);
            sbuf_free(&rule);
            free(derived_dep);
            free(def_target);
        }
        sbuf_free(&listing);
        sbuf_free(&map);
        lang_asm_spans_free(&spans);
        lang_obj_free(&obj);
    }

    diag_set_remap(NULL, NULL); /* 出口清钩子：CL/IO 一类诊断不该被映射 */
    lang_trace_clear();
    lang_ir_free(&ir);
    lang_module_free(&mod);
    lang_docvec_free(&docs);
    lang_pool_free(pool); /* 最后一个借用者释放后才回收文本 */
    return ok ? 0 : 1;
}

void lang_run_image_init(LangRunImage *img) {
    sbuf_init(&img->bytes);
    img->spans.v = NULL;
    img->spans.n = 0;
    img->spans.cap = 0;
}

void lang_run_image_free(LangRunImage *img) {
    sbuf_free(&img->bytes);
    lang_asm_spans_free(&img->spans);
}

/* 与 lang_run_stream 同一条 lex→parse→exec→assemble 链，只是两端都在内存里：
 * 不读文件、不写文件、只按 flat binary 语义装配。生命周期顺序与
 * lang_run_stream 一致——池晚于所有借用者释放（ADR-0037）。 */
bool lang_run_image(const char *name, const char *src, LangRunImage *img) {
    diag_reset();
    diag_set_trace(lang_macro_defs_trace, NULL);
    lang_srcmap_set_active(NULL);
    lang_exp_set_active(NULL, 0);

    LangPool *pool = lang_pool_new();

    LangTokVec toks;
    lang_tokvec_init(&toks);
    LangLexOptions lopt;
    lang_lex_options_init(&lopt);

    LangSrcMap early = {0};
    bool have_early = false;
    if (src_has_line_marker(src)) {
        have_early = lang_srcmap_build_early(name, src ? src : "", &lopt, pool, &early);
        if (have_early) {
            diag_set_remap(lang_diag_remap, &early);
        }
    }
    bool ok = lang_lex(name, src ? src : "", &lopt, pool, &toks);
    diag_set_remap(NULL, NULL);
    if (have_early) {
        lang_srcmap_clear(&early);
    }
    if (!ok) {
        lang_trace_clear();
        lang_tokvec_free(&toks);
        lang_pool_free(pool);
        return false;
    }

    /* 与 lang_run_stream 同款：表先行、钩子装上，parse 阶段的诊断才查得到表
     * （ADR-0095 D2）。 */
    LangIr ir;
    lang_ir_init(&ir);
    lang_srcmap_build(&toks, pool, &ir.srcmap);
    diag_set_remap(lang_diag_remap, &ir.srcmap);

    LangModule mod;
    ok = lang_parse(name, &toks, &mod); /* 记号数组移交 mod（ADR-0038） */
    lang_tokvec_free(&toks);
    if (!ok) {
        diag_set_remap(NULL, NULL);
        lang_trace_clear();
        lang_module_free(&mod);
        lang_ir_free(&ir);
        lang_pool_free(pool);
        return false;
    }

    ok = lang_exec(name, &mod, NULL, pool, &ir);
    diag_set_trace(lang_macro_defs_trace, NULL); /* exec 借走并清过 trace 槽 */
    if (ok) {
        LangObj obj;
        LangAsmOptions aopt;
        lang_obj_init(&obj);
        memset(&aopt, 0, sizeof aopt);
        aopt.format = LANG_FMT_BIN;
        aopt.spans = &img->spans;
        ok = lang_asm_assemble(name, &ir, &aopt, pool, &obj);
        if (ok) {
            lang_obj_write_bin(&obj, &img->bytes);
        }
        lang_obj_free(&obj);
        if (!ok) {
            lang_asm_spans_free(&img->spans); /* 失败不留半份结果 */
        }
    }

    diag_set_remap(NULL, NULL);
    lang_trace_clear();
    lang_ir_free(&ir);
    lang_module_free(&mod);
    lang_pool_free(pool);
    return ok;
}

/* 带选项的纯内存装配核心（ADR-0281）：不写文件、不写 stdout。
 * audit 非 NULL 时挂 `--report-isa` 收集器（TC-531 / ADR-0311）。 */
bool lang_run_image_opts(const char *name, const char *text, const TatumOptions *opt,
                         const TatumPragmas *pragmas, int preamble_lines, SBuf *bytes_out,
                         LangRunMappedSpan **spans_out, size_t *n_spans_out,
                         struct IsaAuditCollector *audit) {
    if (spans_out) {
        *spans_out = NULL;
    }
    if (n_spans_out) {
        *n_spans_out = 0;
    }
    if (!bytes_out || !spans_out || !n_spans_out) {
        return false;
    }

    const char *src_name = name ? name : "<embed>";
    const char *src_text = text ? text : "";
    TatumOptions local_opt;
    if (opt) {
        local_opt = *opt;
    } else {
        memset(&local_opt, 0, sizeof local_opt);
        local_opt.output.emit_doc = -1;
    }
    local_opt.mode = TATUM_MODE_ASSEMBLE;
    local_opt.output.format = TATUM_FORMAT_BIN;
    local_opt.output.emit_doc = -1;
    local_opt.output.list_file = NULL;
    local_opt.output.emit_dependencies = 0;
    local_opt.output.emit_dep_file = 0;
    local_opt.output.emit_asm = 0;
    local_opt.output.dump_tokens = 0;

    diag_reset();
    diag_set_trace(lang_macro_defs_trace, NULL);
    lang_srcmap_set_active(NULL);
    lang_exp_set_active(NULL, 0);

    LangPool *pool = lang_pool_new();
    LangTokVec toks;
    lang_tokvec_init(&toks);
    LangLexOptions lopt;
    lang_lex_options_init(&lopt);
    fill_lang_lex_options(&lopt, &local_opt);

    LangSrcMap early = {0};
    bool have_early = false;
    if (src_has_line_marker(src_text)) {
        have_early = lang_srcmap_build_early(src_name, src_text, &lopt, pool, &early);
        if (have_early) {
            diag_set_remap(lang_diag_remap, &early);
        }
    }
    bool ok = lang_lex(src_name, src_text, &lopt, pool, &toks);
    diag_set_remap(NULL, NULL);
    if (have_early) {
        lang_srcmap_clear(&early);
    }
    if (!ok) {
        lang_trace_clear();
        lang_tokvec_free(&toks);
        lang_pool_free(pool);
        return false;
    }

    LangIr ir;
    lang_ir_init(&ir);
    lang_srcmap_build(&toks, pool, &ir.srcmap);
    diag_set_remap(lang_diag_remap, &ir.srcmap);

    LangModule mod;
    ok = lang_parse(src_name, &toks, &mod);
    lang_tokvec_free(&toks);
    if (ok) {
        ok = lang_exec(src_name, &mod, &local_opt, pool, &ir);
    }

    LangObj obj;
    lang_obj_init(&obj);
    LangAsmSpans spans;
    memset(&spans, 0, sizeof spans);
    SBuf map;
    sbuf_init(&map);
    const char *map_path = NULL;
    size_t *sec_out_off = NULL;
    LangRunMappedSpan *mapped = NULL;

    if (ok) {
        LangAsmOptions aopt;
        fill_lang_asm_options(&aopt, &local_opt, pragmas);
        aopt.format = LANG_FMT_BIN;
        aopt.listing = NULL;
        aopt.map = &map;
        aopt.map_path_out = &map_path;
        aopt.output_name = src_name;
        aopt.spans = &spans;
        aopt.deps_ir = NULL;
        aopt.audit = audit;
        ok = lang_asm_assemble(src_name, &ir, &aopt, pool, &obj);
    }
    if (ok) {
        if (obj.n_secs > 0) {
            sec_out_off = (size_t *)malloc(obj.n_secs * sizeof(size_t));
            if (!sec_out_off) {
                diag_oom();
            }
        }
        lang_obj_write_bin_offsets(&obj, bytes_out, sec_out_off);

        if (spans.n > 0) {
            mapped = (LangRunMappedSpan *)malloc(spans.n * sizeof(LangRunMappedSpan));
            if (!mapped) {
                diag_oom();
            }
        }
        size_t n_mapped = 0;
        for (size_t i = 0; i < spans.n; i++) {
            const LangAsmSpan *sp = &spans.v[i];
            const LangSrcMark *mk = lang_srcmap_find(&ir.srcmap, sp->line);
            int raw_line = mk ? mk->src_line : sp->line;
            if (raw_line <= preamble_lines) {
                continue; /* generated preamble line */
            }
            LangRunMappedSpan m;
            m.line = raw_line - preamble_lines;
            m.addr = sp->addr;
            m.len = sp->len;
            if (sp->len > 0 && sp->sec >= 0 && (size_t)sp->sec < obj.n_secs && sec_out_off &&
                sec_out_off[sp->sec] != (size_t)-1) {
                m.byte_offset = sec_out_off[sp->sec] + (size_t)sp->sec_off;
            } else {
                m.byte_offset = 0;
            }
            mapped[n_mapped++] = m;
        }
        *spans_out = mapped;
        *n_spans_out = n_mapped;
        mapped = NULL; /* ownership transferred */
    }

    free(mapped);
    free(sec_out_off);
    sbuf_free(&map);
    lang_asm_spans_free(&spans);
    lang_obj_free(&obj);
    diag_set_remap(NULL, NULL);
    lang_trace_clear();
    lang_ir_free(&ir);
    lang_module_free(&mod);
    lang_pool_free(pool);
    if (!ok) {
        bytes_out->len = 0;
        if (bytes_out->data) {
            bytes_out->data[0] = '\0';
        }
    }
    return ok;
}
