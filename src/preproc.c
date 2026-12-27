#include "outfile.h"
#include "preproc_internal.h"

#include <stdarg.h>

/* preproc.c: PP 生命周期、公共入口、流/文件驱动、输出行与 %line 标记、诊断绑定。 */

static void pp_diag_trace(void *user);

void pp_set_output_format(PP *pp, const char *name) { pp->ofmt = name && name[0] ? name : "bin"; }

void pp_set_pass(PP *pp, int pass) { pp->pass = pass; }

/* MASM 方言预处理器开关（ADR-0231 D3）：状态惰性创建，关闭时不分配。 */
void pp_set_masm(PP *pp, int on) {
    pp->masm = on ? 1 : 0;
    if (pp->masm) {
        masm_state_init(pp);
    }
}

void pp_set_pragmas(PP *pp, TatumPragmas *pragmas) { pp->pragmas = pragmas; }

void pp_init(PP *pp, FILE *out) {
    pp->macros = ms_new();
    pp->mmacros = ms_new();
    pp->include_dirs = NULL;
    pp->n_include_dirs = 0;
    pp->prefix = '%';
    pp->n_comments = (int)lexer_default_comments(pp->comments);
    pp->comment_keep_priority = 0;
    pp->whitespace_preserve = 0;
    pp->empty_ws_drop = 0;
    pp->comment_nesting = 0;
    pp->max_depth = TATUM_DEFAULT_MAX_DEPTH;
    pp->max_include = TATUM_DEFAULT_MAX_INCLUDE;
    pp->max_rep = TATUM_DEFAULT_MAX_REP;
    pp->read_buffer = TATUM_DEFAULT_READ_BUFFER;
    pp->aliases_off = false;
    pp->sane_empty = false;
    pp->line_off = 0;
    pp->line_inc = 1;
    pp->line_file = NULL;
    pp->cur_path = NULL;
    pp->out = out;
    pp->out_mem = NULL;
    pp->include_depth = 0;
    pp->fatal = false;
    pp->line_changed = false;
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
    pp->conds = NULL;
    pp->n_cond = 0;
    pp->cap_cond = 0;
    pp->mframe = NULL;
    pp->rep = NULL;
    pp->trace = NULL;
    pp->macro_serial = 0;
    pp->line_markers = false;
    pp->have_last_marker = false;
    pp->last_marker_file = NULL;
    pp->last_marker_chain = NULL;
    pp->last_marker_defs = NULL;
    pp->last_marker_ats = NULL;
    pp->last_marker_line = 0;
    pp->listing = NULL;
    pp->src_line = 0;
    pp->src_file = NULL;
    pp->src_chain = NULL;
    /* 上下文栈（ADR-0079）：清零由下面统一做 */
    pp->list_cur_file = NULL;
    pp->ctx = NULL;
    pp->n_ctx = 0;
    pp->cap_ctx = 0;
    pp->ctx_serial = 0;
    /* 栈帧状态：默认模型与 NASM 一致（16 位栈、near 帧、参数从 +4 起）。
     * 单位字节，与 bits 无关（ADR-0079 D5）。 */
    pp->sf_stacksize = 2;
    pp->sf_argoff = 4;
    pp->sf_localoff = 0;
    pp->sf_ptr = "bp";
    pp->deps = NULL;
    pp->n_deps = 0;
    pp->cap_deps = 0;
    pp->cur_line = 0;
    pp->counter = 0;
    pp->bits = 16; /* NASM 的初始模式 */
    /* 标准宏族要报的构建期事实（ADR-0080 D5）：默认 bin / 只预处理 / .text。
     * 真正的值由前端用 pp_set_output_format()/pp_set_pass() 覆盖。 */
    pp->ofmt = "bin";
    pp->pass = 3;
    pp->sect = str_dup(".text");
    pp->pragmas = NULL;
    pp->loc = 0;
    memset(pp->use_loaded, 0, sizeof pp->use_loaded);
    pp->masm_loaded = false;
    pp->loading_package = false;
    /* MASM 方言预处理器（ADR-0231 D3）：默认关闭，状态惰性创建 */
    pp->masm = 0;
    pp->masm_state = NULL;
    /* 预定义宏（C 传统风格）：可 %undef 删除、可重定义（走重定义警告） */
    (void)ms_put(pp->macros, pp_builtin_new("__FILE__", BUILTIN_FILE));
    (void)ms_put(pp->macros, pp_builtin_new("__LINE__", BUILTIN_LINE));
    (void)ms_put(pp->macros, pp_builtin_new("__COUNTER__", BUILTIN_COUNTER));
    pp_register_stdmacs(pp);
    pp_register_pkg_builtins(pp);
    /* 宏体内诊断附带回溯链（PP 存活期间占用钩子） */
    diag_set_trace(pp_diag_trace, pp);
}

void pp_destroy(PP *pp) {
    diag_set_trace(NULL, NULL);
    ms_free(pp->macros);
    ms_free(pp->mmacros);
    pp->mmacros = NULL;
    free(pp->exp_stack);
    pp->exp_stack = NULL;
    pp->n_exp = 0;
    pp->cap_exp = 0;
    free(pp->conds);
    pp->conds = NULL;
    pp->n_cond = 0;
    pp->cap_cond = 0;
    free(pp->line_file);
    pp->line_file = NULL;
    free(pp->sect);
    pp->sect = NULL;
    pp->mframe = NULL;
    pp->rep = NULL;
    pp->trace = NULL;
    for (size_t i = 0; i < pp->n_ctx; i++) {
        ms_free(pp->ctx[i].locals);
        free(pp->ctx[i].name);
    }
    free(pp->ctx);
    pp->ctx = NULL;
    pp->n_ctx = 0;
    pp->cap_ctx = 0;
    for (size_t i = 0; i < pp->n_deps; i++) {
        free(pp->deps[i]);
    }
    free(pp->deps);
    pp->deps = NULL;
    pp->n_deps = 0;
    pp->cap_deps = 0;
    masm_free(pp); /* MASM 方言预处理器状态（ADR-0231 D3） */
    free(pp->last_marker_file);
    pp->last_marker_file = NULL;
    free(pp->last_marker_chain);
    pp->last_marker_chain = NULL;
    free(pp->last_marker_defs);
    pp->last_marker_defs = NULL;
    free(pp->last_marker_ats);
    pp->last_marker_ats = NULL;
    free(pp->src_file);
    pp->src_file = NULL;
    free(pp->src_chain);
    pp->src_chain = NULL;
    free(pp->list_cur_file);
    pp->list_cur_file = NULL;
}

void pp_set_include_dirs(PP *pp, const char *const *dirs, int n) {
    pp->include_dirs = dirs;
    pp->n_include_dirs = n;
}

/* 由 PP 的当前配置构造词法规则 */
static LexRules pp_rules(const PP *pp) {
    LexRules r;
    r.prefix = pp->prefix;
    r.comments = pp->comments;
    r.n_comments = pp->n_comments > 0 ? (size_t)pp->n_comments : 0;
    r.keep_priority = pp->comment_keep_priority != 0;
    r.block_nesting = pp->comment_nesting != 0;
    return r;
}

/* 对完整记录做词法分析；quiet 不产生诊断 */
bool pp_lex(const PP *pp, const char *file, int line, const char *text, bool quiet, TokVec *out) {
    LexRules r = pp_rules(pp);
    return lex_text(&r, file, line, text, quiet, out, NULL);
}

/* ADR-0098：定义处附注按 NASM 的「外层→内层」顺序输出，而帧链是
 * inner→outer，所以递归到链尾再往回发。只有多行宏帧带定义坐标。 */
static void pp_defs_trace_rev(const TraceFrame *f) {
    if (!f) {
        return;
    }
    pp_defs_trace_rev(f->prev);
    if (!f->single && f->iteration <= 0 && f->def_file && f->def_line > 0) {
        diag_note_c_at("PP105", f->def_file, f->def_line, 0, "from macro '%s' defined here",
                       f->name);
    }
}

/* 诊断回溯钩子：宏展开/执行体中发生错误/警告时，由内向外逐帧输出
 * 调用链。多行宏、单行宏展开与 %rep 迭代都建立帧。 */
static void pp_diag_trace(void *user) {
    PP *pp = (PP *)user;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration > 0) {
            diag_note_c_at("PP074", f->file, f->line, f->col,
                           "in %%rep body (iteration %d) from here", f->iteration);
        } else if (f->single) {
            diag_note_c_at("PP073", f->file, f->line, f->col, "in macro '%s' expanded from here",
                           f->name);
        } else {
            diag_note_c_at("PP073", f->file, f->line, f->col, "in macro '%s' invoked from here",
                           f->name);
        }
    }
    pp_defs_trace_rev(pp->trace);
}

static bool exec_line(PP *pp, Src *src, const char *file, int line_no, int def_line,
                      const char *text, bool in_macro_body, int depth);

bool exec_source(PP *pp, Src *src, bool in_macro_body, int depth) {
    for (;;) {
        /* %fatal 立即终止全部处理 */
        if (pp->fatal) {
            break;
        }
        /* %exitrep/%exitmacro 立即结束所属行源 */
        if (pp->rep && pp->rep->exit) {
            break;
        }
        if (macro_exiting(pp)) {
            break;
        }
        /* MASM 的 EXITM：结束所属宏/重复块（ADR-0231 D3） */
        if (pp->masm && masm_exiting(pp)) {
            break;
        }
        int line_no = 0;
        char *text = NULL;
        if (!src_next(src, &line_no, &text)) {
            break;
        }
        /* `%line` 的报告偏移只作用于文件源（宏体行沿用定义处行号） */
        int shown = line_no;
        if (src->fp) {
            shown += pp->line_off;
        }
        pp->cur_path = src->file;
        int def_line = src->def_line_nums && src->ip > 0 ? src->def_line_nums[src->ip - 1] : shown;
        /* ADR-0098：宏体每行的报告坐标同时喂给 PP105 与 `%line` 后缀。
         * 用定义时快照的 %line 偏移——调用点之后再改 %line 不应改写
         * 「定义处」（NASM 3.02 实测）。 */
        if (src->def_line_nums && src->ip > 0) {
            TraceFrame *tf = active_macro_trace(pp);
            if (tf) {
                tf->def_line = def_line + tf->def_off;
            }
        }
        exec_line(pp, src, pp->line_file ? pp->line_file : src->file, shown, def_line, text,
                  in_macro_body, depth);
        if (src->fp) {
            pp->line_off += pp->line_inc - 1;
        }
        free(text);
    }
    return true;
}

/* 展开链（ADR-0064 D1/D2、ADR-0106 D2）：沿回溯帧**由内向外**，每帧一个
 * 引号字段。普通宏帧写宏名，多轮帧（`name` 为 NULL、`iteration > 0`）写
 * `"@<轮次>/<总轮数>"`；总数未知时只写 `"@<轮次>"`（ADR-0106 D2 的旧形态，
 * 手写标记与将来的循环构造走这一支）。
 * `@` 不是标识符字符，与宏名不会撞。超过 MARK_CHAIN_MAX 层写 `"..."`——
 * 递归宏可到 `--max-depth` 层，不截断会让标记行与清单行线性膨胀。
 * 顶层语句（无回溯帧）得到空串。 */
#define MARK_CHAIN_MAX 8

static void marker_chain_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration <= 0 && !f->name) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            sbuf_puts(out, " \"...\"");
            return;
        }
        if (n++) {
            sbuf_putc(out, ' ');
        }
        if (f->iteration > 0) {
            if (f->iter_total > 0) {
                sbuf_printf(out, "\"@%d/%d\"", f->iteration, f->iter_total);
            } else {
                sbuf_printf(out, "\"@%d\"", f->iteration);
            }
        } else {
            sbuf_printf(out, "\"%s\"", f->name);
        }
    }
}

/* ADR-0106 D1：链上每一层宏的**调用点**，写成 `"#at" "<文件>" "<行>"`。
 * 遍历条件必须与上面 marker_chain_text() 的**宏名分支逐字相同**
 * （`iteration > 0 || !name` 跳过），这样第 k 个 `#at` 严格对应链里第 k 个
 * 宏名——`lang_srcmark_parse()` 靠这个顺序配对，标记里不再重复写宏名。
 * `TraceFrame.file/line` 就是调用点：宏体各行的 line_no 都等于调用点行号
 * （见 invoke_multiline 的 src_init_lines(..., line, file)），所以宏体内再
 * 调宏时内层帧记的也是「外层调用点」，与源文件对得上。
 * 与 `#def` 一样不写截断标记：到上限停止追加，避免 lang 侧把它当宏名。 */
static void marker_at_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->iteration > 0 || !f->name) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            return;
        }
        n++;
        sbuf_printf(out, " \"#at\" \"%s\" \"%d\"", f->file ? f->file : "<unknown>",
                    f->line > 0 ? f->line : 1);
    }
}

/* ADR-0098：把当前输出行涉及的多行宏帧定义坐标附在链字段之后。
 * 顺序仍是 inner→outer（lang 侧打印附注时逆序），每个宏帧四个引号字段。
 * 这里不写截断标记——链字段已有 `"..."`，再写一个非三元组只会让
 * `lang_srcmark_parse()` 把它当宏名；到上限直接停止追加即可。 */
static void marker_defs_text(const PP *pp, SBuf *out) {
    size_t n = 0;
    for (const TraceFrame *f = pp->trace; f; f = f->prev) {
        if (f->single || f->iteration > 0 || !f->def_file || f->def_line <= 0) {
            continue;
        }
        if (n == MARK_CHAIN_MAX) {
            return;
        }
        n++;
        sbuf_printf(out, " \"#def\" \"%s\" \"%s\" \"%d\"", f->name, f->def_file, f->def_line);
    }
}

/* --line-markers：输出行的源位置变化时先写出 %line 标记。
 * 展开链跟在位置之后（ADR-0064 D1）：`%line 7 "a.asm" "m" "@2" "outer"`
 * （标记里是裸宏名，`%` 由清单渲染时补）。
 * 去重键是「文件 + 行 + 整条链」（ADR-0064 D3）——同一 `%rep` 的两轮在
 * 文件、行、宏名上完全相同，只有链里的 `@1`/`@2` 不同，键不收链就会把
 * 第二轮算成第一轮；同一行调用两个宏同理。 */
/* 记录「当前输出行来自哪儿」。清单（-l）与 %line 共用这份状态。
 * 与 marker 的关键差别是**不去重**：清单要每一条语句的来源，而 %rep 同一行
 * 的两轮在文件/行/链上完全相同，去重会把第二轮吞掉（ADR-0070 D3）。 */
static void set_output_src(PP *pp, const char *file, int line) {
    const char *f = file ? file : "<unknown>";
    pp->src_line = line;
    if (!pp->src_file || strcmp(pp->src_file, f) != 0) {
        free(pp->src_file);
        pp->src_file = str_dup(f);
    }
    SBuf chain;
    sbuf_init(&chain);
    marker_chain_text(pp, &chain);
    const char *chain_text = chain.data ? chain.data : "";
    if (!pp->src_chain || strcmp(pp->src_chain, chain_text) != 0) {
        free(pp->src_chain);
        pp->src_chain = str_dup(chain_text);
    }
    sbuf_free(&chain);
}

/* 清单的一行（ADR-0070 D2）：行号 + 展开后语句原样；有展开链时行尾追加
 * `; <链>`。语句文本已经按 --whitespace / --empty-ws 渲染完，这里不二次
 * 规范化（D6）。空行不进清单——清单列的是「语句」，与 lang 侧一致。 */
static void listing_line(PP *pp, const char *text) {
    if (!pp->listing || !text || !text[0]) {
        return;
    }
    /* 文件切换要显式标出来：%include 之后行号从 1 重新开始，只有行号列
     * 会分不清是哪份文件（与 lang 清单打 `; section` 同一个道理）。 */
    const char *f = pp->src_file ? pp->src_file : "<unknown>";
    if (!pp->list_cur_file || strcmp(pp->list_cur_file, f) != 0) {
        sbuf_printf(pp->listing, "; file %s\n", f);
        free(pp->list_cur_file);
        pp->list_cur_file = str_dup(f);
    }
    sbuf_printf(pp->listing, "%5d  %s", pp->src_line, text ? text : "");
    if (pp->src_chain && pp->src_chain[0]) {
        sbuf_printf(pp->listing, "  ; %s", pp->src_chain);
    }
    sbuf_putc(pp->listing, '\n');
}

/* 跟踪 `bits N` / `[bits N]`：`%selbits()` 要靠它选参数（ADR-0077 D7）。
 * 只看语句头两个记号——真正的合法性由汇编器判，预处理器只记状态。 */
static void track_bits(PP *pp, const TokVec *tv) {
    size_t i = 0;
    bool bracket = false;
    if (i < tv->n && tv->v[i].kind == TK_PUNCT && strcmp(tv->v[i].text, "[") == 0) {
        bracket = true;
        i++;
    }
    if (i + 1 >= tv->n) {
        return;
    }
    if (tv->v[i].kind != TK_IDENT || strcasecmp(tv->v[i].text, "bits") != 0) {
        return;
    }
    const Tok *n = &tv->v[i + 1];
    if (n->kind != TK_NUMBER) {
        return;
    }
    long v = strtol(n->text, NULL, 0);
    if (v != 16 && v != 32 && v != 64) {
        return;
    }
    if (bracket) {
        if (i + 2 >= tv->n || tv->v[i + 2].kind != TK_PUNCT ||
            strcmp(tv->v[i + 2].text, "]") != 0) {
            return;
        }
    }
    pp->bits = (int)v;
}

/* 跟踪裸 `section NAME [属性]`：`__?SECT?__` 报的是整段——NASM 的
 * `section` 宏用贪婪的 `1+`，实测 `section .text align=16` 得到的是
 * `[section .text align=16]` 而不是只有名字。
 * **方括号形式 `[section x]` 不更新**：NASM 那边它就是汇编指令、不走宏，
 * 这里照抄这条怪癖（ADR-0080 D5）。 */
static void track_section(PP *pp, const TokVec *tv) {
    size_t i = tv_first_significant(tv);
    if (i >= tv->n) {
        return;
    }
    if (tv->v[i].kind != TK_IDENT || strcasecmp(tv->v[i].text, "section") != 0) {
        return;
    }
    TokVec rest;
    tv_init(&rest);
    for (size_t k = i + 1; k < tv->n; k++) {
        if (tok_is_comment(&tv->v[k])) {
            break;
        }
        tv_push(&rest, tok_clone(&tv->v[k]));
    }
    if (rest.n == 0) {
        tv_free(&rest);
        return;
    }
    rest.v[0].sp_before = 0; /* 去掉 `section` 后面的那个空格 */
    rest.v[0].sp_count = 0;
    SBuf b;
    sbuf_init(&b);
    pp_render(&rest, pp->prefix, &b);
    free(pp->sect);
    pp->sect = sbuf_steal(&b);
    tv_free(&rest);
}

/* 统一输出出口（ADR-0071 D3）：pp->out 非空写文件——`%use` 包执行期间会
 * 临时把它指向丢弃用的临时流；为 NULL 时写内存出口 out_mem，两段流水线
 * 的中间结果不再经过临时文件。 */
static void pp_out_text(PP *pp, const char *text, size_t n) {
    if (pp->out) {
        (void)fwrite(text, 1, n, pp->out);
    } else {
        sbuf_putn(pp->out_mem, text, n);
    }
}

static void pp_out_putc(PP *pp, char c) {
    if (pp->out) {
        (void)fputc(c, pp->out);
    } else {
        sbuf_putc(pp->out_mem, c);
    }
}

/* SBuf 只有 printf 变体，这里按需把变参格式化一次：栈缓冲够用就直接拼，
 * 超长（很长的展开链或文件名）才回退到堆缓冲。 */
static void pp_out_printf(PP *pp, const char *fmt, ...) {
    char stack_buf[512];
    va_list ap;
    va_list ap2;
    int n;

    va_start(ap, fmt);
    if (pp->out) {
        vfprintf(pp->out, fmt, ap);
        va_end(ap);
        return;
    }
    va_copy(ap2, ap);
    n = vsnprintf(stack_buf, sizeof stack_buf, fmt, ap);
    if (n > 0) {
        if ((size_t)n < sizeof stack_buf) {
            sbuf_putn(pp->out_mem, stack_buf, (size_t)n);
        } else {
            char *heap = (char *)malloc((size_t)n + 1);
            if (!heap) {
                diag_oom();
            }
            (void)vsnprintf(heap, (size_t)n + 1, fmt, ap2);
            sbuf_putn(pp->out_mem, heap, (size_t)n);
            free(heap);
        }
    }
    va_end(ap2);
    va_end(ap);
}

/* 写一条输出语句，并在开清单时同步记一行。 */
static void pp_write_line(PP *pp, const char *text) {
    pp_out_text(pp, text, strlen(text));
    listing_line(pp, text);
    pp_out_putc(pp, '\n');
}

static void mark_output_line(PP *pp, const char *file, int line);

/* 带行标记写出一行：MASM 的「标签 + 宏调用」（`lbl: name args`）要把标签
 * 先单独成行输出，再展开宏（ADR-0231 D3）。 */
void pp_emit_line(PP *pp, const char *file, int line, const char *text) {
    mark_output_line(pp, file, line);
    pp_write_line(pp, text ? text : "");
}

static void mark_output_line(PP *pp, const char *file, int line) {
    if (!pp->line_markers && !pp->listing) {
        return;
    }
    set_output_src(pp, file, line);
    if (!pp->line_markers) {
        return;
    }
    SBuf defs;
    sbuf_init(&defs);
    marker_defs_text(pp, &defs);
    const char *defs_text = defs.data ? defs.data : "";
    const char *last_defs = pp->last_marker_defs ? pp->last_marker_defs : "";
    /* 调用点附注（ADR-0106 D1）也进去重键：同一行两次调用同一个单行宏时
     * 链完全相同，只有 `#at` 不同——不收它就会把第二处吞掉。 */
    SBuf ats;
    sbuf_init(&ats);
    marker_at_text(pp, &ats);
    const char *ats_text = ats.data ? ats.data : "";
    const char *last_ats = pp->last_marker_ats ? pp->last_marker_ats : "";
    if (pp->have_last_marker && pp->last_marker_line == pp->src_line && pp->last_marker_file &&
        strcmp(pp->last_marker_file, pp->src_file) == 0 && pp->last_marker_chain && pp->src_chain &&
        strcmp(pp->last_marker_chain, pp->src_chain) == 0 && strcmp(last_defs, defs_text) == 0 &&
        strcmp(last_ats, ats_text) == 0) {
        sbuf_free(&defs);
        sbuf_free(&ats);
        return;
    }
    bool have_chain = pp->src_chain && pp->src_chain[0];
    if (have_chain || defs_text[0] != '\0' || ats_text[0] != '\0') {
        pp_out_printf(pp, "%%line %d \"%s\" %s%s%s\n", pp->src_line, pp->src_file,
                      have_chain ? pp->src_chain : "", ats_text, defs_text);
    } else {
        pp_out_printf(pp, "%%line %d \"%s\"\n", pp->src_line, pp->src_file);
    }
    free(pp->last_marker_file);
    pp->last_marker_file = str_dup(pp->src_file ? pp->src_file : "");
    free(pp->last_marker_chain);
    pp->last_marker_chain = str_dup(pp->src_chain ? pp->src_chain : "");
    free(pp->last_marker_defs);
    pp->last_marker_defs = str_dup(defs_text);
    free(pp->last_marker_ats);
    pp->last_marker_ats = str_dup(ats_text);
    sbuf_free(&defs);
    sbuf_free(&ats);
    pp->have_last_marker = true;
    pp->last_marker_line = pp->src_line;
}

static bool exec_line(PP *pp, Src *src, const char *file, int line_no, int def_line,
                      const char *text, bool in_macro_body, int depth) {
    TokVec tv;

    /* __LINE__ 预定义宏取当前执行的逻辑行号：宏体行沿用调用点行号 */
    pp->cur_line = line_no;

    /* 非活动区：只识别条件指令以跟踪嵌套，其余内容一律忽略且不报错 */
    if (!pp_active(pp) || (pp->masm && !masm_active(pp))) {
        /* MASM 方言：只跟踪 IF/ELSE/ENDIF 的嵌套，其余行静默丢弃
         * （ADR-0231 D3）。文本层不需要词法分析。 */
        if (pp->masm) {
            masm_skip_line(pp, file, line_no, text);
            return true;
        }
        if (!pp_lex(pp, file, line_no, text, true, &tv)) {
            return true;
        }
        tag_def_line(&tv, def_line);
        /* 条件指令即使位于假分支也需代入宏参数：前面的 %if 为假后，
         * 后续 %elif 的条件仍要按本次调用的实参求值。 */
        size_t sig = tv_first_significant(&tv);
        CondKind kind;
        CondArg arg;
        if (sig < tv.n && tv.v[sig].kind == TK_MREF && cond_lookup(tv.v[sig].text, &kind, &arg)) {
            if (sig > 0) {
                tv_remove(&tv, 0, sig);
            }
            if (in_macro_body) {
                TokVec sub;
                bool ok = body_substitute(pp->mframe, &tv, file, line_no, &sub);
                tv_free(&tv);
                if (!ok) {
                    tv_free(&sub);
                    return true;
                }
                tv = sub;
            }
        }
        pp_cond_directive(pp, file, &tv);
        tv_free(&tv);
        return true;
    }

    if (!pp_lex(pp, file, line_no, text, false, &tv)) {
        return true; /* 诊断已报告，跳过本行 */
    }
    tag_def_line(&tv, def_line);

    pp->line_changed = false;

    /* MASM 方言预处理器（ADR-0231 D3）：先做文本层的形参代入与伪指令分派，
     * 未消费的行以代入后的文本重新词法分析，继续走通用渲染路径。 */
    if (pp->masm) {
        char *subst = NULL;
        MasmResult mr = masm_line(pp, src, file, line_no, text, depth, &subst);
        if (mr == MASM_HANDLED) {
            free(subst);
            tv_free(&tv);
            return true;
        }
        if (subst) {
            tv_free(&tv);
            if (!pp_lex(pp, file, line_no, subst, false, &tv)) {
                free(subst);
                return true;
            }
            tag_def_line(&tv, def_line);
            pp->line_changed = true;
            free(subst);
        }
    }

    if (in_macro_body) {
        TokVec sub;
        bool ok = body_substitute(pp->mframe, &tv, file, line_no, &sub);
        tv_free(&tv);
        if (!ok) {
            tv_free(&sub);
            return true;
        }
        tv = sub;
        pp->line_changed = true;
    }

    if (!strip_dnl(pp, &tv)) {
        tv_free(&tv);
        return true;
    }

    size_t sig = tv_first_significant(&tv);

    if (tv.n == 0) {
        /* 空行/纯空白行：文件行原样输出；宏体行输出空行。
         * MASM 的代入可能把整行消掉，此时不能再写原文（ADR-0231 D3）。 */
        mark_output_line(pp, file, line_no);
        if (!in_macro_body && !pp->line_changed) {
            pp_out_text(pp, text, strlen(text));
        }
        pp_out_putc(pp, '\n');
        tv_free(&tv);
        return true;
    }

    /* 行首标签链后的多行宏调用：label1: label2: ... MACRO args
     * 每个标签按调用点单独成行输出，宏体随后展开；标签链仅限行首连续
     * 的 `IDENT:`（可接受 `::`）。 */
    if (sig < tv.n && tv.v[sig].kind == TK_IDENT && !tv.v[sig].no_expand) {
        size_t k = sig;
        bool have_label = false;
        for (;;) {
            if (k >= tv.n || tv.v[k].kind != TK_IDENT) {
                break;
            }
            if (k + 1 >= tv.n || tv.v[k + 1].kind != TK_PUNCT ||
                strcmp(tv.v[k + 1].text, ":") != 0) {
                break;
            }
            size_t next = k + 2;
            /* 接受 :: 形式 */
            if (next < tv.n && tv.v[next].kind == TK_PUNCT && strcmp(tv.v[next].text, ":") == 0) {
                next++;
            }
            k = next;
            have_label = true;
        }
        if (have_label && k < tv.n && tv.v[k].kind == TK_IDENT && !tv.v[k].no_expand &&
            has_multi_macro(pp, tv.v[k].text)) {
            mark_output_line(pp, file, line_no);
            size_t start = 0;
            size_t p = sig;
            while (p < k) {
                size_t end = p + 2;
                if (end < tv.n && tv.v[end].kind == TK_PUNCT && strcmp(tv.v[end].text, ":") == 0) {
                    end++;
                }
                TokVec seg;
                tv_slice(&tv, start, end, &seg);
                /* 后续标签单独成行时从第 1 列开始 */
                if (start > 0 && seg.n > 0) {
                    seg.v[0].sp_before = false;
                }
                SBuf r;
                sbuf_init(&r);
                if (pp->whitespace_preserve) {
                    pp_render_preserve(&seg, pp->prefix, &r);
                } else {
                    pp_render(&seg, pp->prefix, &r);
                }
                if (r.data) {
                    pp_write_line(pp, r.data);
                } else {
                    pp_write_line(pp, "");
                }
                sbuf_free(&r);
                tv_free(&seg);
                start = end;
                p = end;
            }

            TokVec rest;
            tv_slice(&tv, k, tv.n, &rest);
            tv_strip_comments(&rest);
            invoke_multiline(pp, file, line_no, &rest, tv.v[k].text, depth);
            tv_free(&rest);
            tv_free(&tv);
            return true;
        }
    }

    if (sig < tv.n && tv.v[sig].kind == TK_MREF && !mref_is_ctx_name(tv.v[sig].text)) {
        /* 指令行：注释对语义透明（指令行本身无输出）。
         * 行首是 `%$name`/`%$$name` 时不是指令，落到下面的展开路径
         * （ADR-0079 D2），否则 `%$val equ 7` 会被当成未知指令吞掉。 */
        if (sig > 0) {
            tv_remove(&tv, 0, sig);
        }
        tv_strip_comments(&tv);
        const char *dn = tv.v[0].text;
        if (strcasecmp(dn, "macro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, false, false);
        } else if (strcasecmp(dn, "imacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, true, false);
        } else if (strcasecmp(dn, "rmacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, false, true);
        } else if (strcasecmp(dn, "irmacro") == 0) {
            handle_macro_def(pp, src, file, line_no, &tv, true, true);
        } else if (strcasecmp(dn, "rep") == 0) {
            handle_rep(pp, src, file, line_no, &tv, in_macro_body, depth);
        } else {
            pp_directive_depth(pp, file, &tv, depth);
        }
        tv_free(&tv);
        return true;
    }

    if (sig < tv.n && tv.v[sig].kind == TK_IDENT && !tv.v[sig].no_expand) {
        const char *name = tv.v[sig].text;
        if (has_multi_macro(pp, name)) {
            if (sig > 0) {
                tv_remove(&tv, 0, sig);
            }
            tv_strip_comments(&tv);
            invoke_multiline(pp, file, line_no, &tv, name, depth);
            tv_free(&tv);
            return true;
        }
    }

    if (pp_expand(pp, file, &tv, depth)) {
        masm_rewrite(pp, &tv);
        pp_track_location(pp, &tv);
        track_bits(pp, &tv);
        track_section(pp, &tv);
        mark_output_line(pp, file, line_no);
        if (!pp->line_changed && !in_macro_body && !tv_has_discarded_comment(&tv)) {
            pp_write_line(pp, text); /* 快速路径：字节级恒等 */
        } else {
            SBuf r;
            sbuf_init(&r);
            if (pp->whitespace_preserve) {
                pp_render_preserve(&tv, pp->prefix, &r);
            } else {
                pp_render(&tv, pp->prefix, &r);
            }
            pp_write_line(pp, r.data ? r.data : "");
            sbuf_free(&r);
        }
    }
    tv_free(&tv);
    return true;
}

/* 执行一个已打开的输入流（文件或标准输入），不负责关闭 */
static void pp_do_stream(PP *pp, FILE *fp, const char *name) {
    size_t base = pp->n_cond;
    size_t mbase = masm_cond_depth(pp);
    /* `%line` 的作用域是本文件：进来清零，出去把调用方的状态还回去
     * （`%include` 就是这样嵌套的，ADR-0078 D6） */
    int save_off = pp->line_off;
    int save_inc = pp->line_inc;
    char *save_file = pp->line_file;
    const char *save_path = pp->cur_path;
    pp->line_off = 0;
    pp->line_inc = 1;
    pp->line_file = NULL;
    pp->cur_path = name;
    Src src;
    LexRules rules = pp_rules(pp);
    src_init_file(&src, fp, name, &rules, pp->read_buffer);
    exec_source(pp, &src, false, 0);
    src_destroy(&src);
    free(pp->line_file);
    pp->line_off = save_off;
    pp->line_inc = save_inc;
    pp->line_file = save_file;
    pp->cur_path = save_path;
    /* 条件块不得跨文件：本文件未闭合的 %if 在此报错并弹出；
     * %fatal 已终止处理时静默丢弃并保留栈一致。 */
    if (pp->fatal) {
        pp->n_cond = base;
    } else {
        cond_check_base(pp, base);
    }
    /* MASM 的条件块同样不得跨文件（ADR-0231 D3） */
    if (pp->masm) {
        masm_cond_check_base(pp, mbase);
    }
}

bool pp_do_file(PP *pp, const char *path) {
    FILE *fp = fopen_utf8(path, "r");
    if (!fp) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", path);
        return false;
    }
    dep_add(pp, path);
    pp_do_stream(pp, fp, path);
    fclose(fp);
    return true;
}

bool pp_process_file(PP *pp, const char *path) {
    pp->include_depth = 0;
    if (!pp_do_file(pp, path)) {
        return false;
    }
    return diag_error_count() == 0;
}

bool pp_process_stream(PP *pp, FILE *fp, const char *name) {
    pp->include_depth = 0;
    pp_do_stream(pp, fp, name);
    return diag_error_count() == 0;
}

/* ================================================================
 * 命令行 -D 预定义
 * ================================================================ */

/* -D 宏名合法性：首字符遵循 lexer 的标识符起始规则，后续字符额外允许
 * ? 与 ~（与 lexer 的 is_id_char 保持一致）。 */
static bool is_ident_name(const char *s) {
    if (!*s) {
        return false;
    }
    char c = s[0];
    bool start_ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' || c == '.' ||
                    c == '@' || c == '$' || c == '#';
    if (!start_ok) {
        return false;
    }
    for (const char *p = s + 1; *p; p++) {
        c = *p;
        bool okc = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                   c == '_' || c == '.' || c == '?' || c == '@' || c == '$' || c == '~' || c == '#';
        if (!okc) {
            return false;
        }
    }
    return true;
}

bool pp_define_cmdline(PP *pp, const char *def) {
    const char *eq = strchr(def, '=');
    char *name = eq ? str_dup_n(def, (size_t)(eq - def)) : str_dup(def);
    const char *value = eq ? eq + 1 : "1";

    if (!is_ident_name(name)) {
        diag_error_c("CL002", NULL, 0, "invalid macro name '%s' in -D option", name);
        free(name);
        return false;
    }

    Macro *m = macro_new(name, MK_LAZY, false, 0);
    if (!pp_lex(pp, "<command-line>", 0, value, false, &m->body)) {
        macro_free(m);
        free(name);
        return false;
    }
    tv_strip_comments(&m->body);
    ms_put(pp->macros, m);
    free(name);
    return true;
}

/* 打开输出并初始化预处理器；input_name 只影响诊断与 %include 搜索。
 *
 * `sink` / `sink_mem` 至多一个非 NULL：前者往调用方给的流写，后者把预处理
 * 结果攒进内存 SBuf。两者都跳过「临时文件 + 成功后替换」的落盘逻辑与
 * `-M` 分支——调用方负责回收。这条路径只用于「预处理结果喂给下一段」：
 * 用户可见的产物一律走 `output`。 */
/* Scan expanded NASM text for `incbin "<path>"` directives and add resolved paths
 * to pp->deps so `tatum --syntax=nasm -M` tracks binary assets (ADR-0266). */
static void preproc_collect_incbin_deps(PP *pp, const char *src_file, const char *text,
                                        const char *const *incdirs, int n_incdirs) {
    if (!text) {
        return;
    }
    const char *p = text;
    while (*p) {
        const char *line_end = strchr(p, '\n');
        const char *q = p;
        while (*q == ' ' || *q == '\t') {
            q++;
        }
        /* Skip optional label: */
        const char *id_start = q;
        while ((*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') ||
               *q == '_' || *q == '.' || *q == '$' || *q == '?' || *q == '@') {
            q++;
        }
        if (q > id_start && *q == ':') {
            q++;
            while (*q == ' ' || *q == '\t') {
                q++;
            }
        } else {
            q = id_start;
        }
        /* Match `incbin` keyword followed by whitespace and a quoted string. */
        if (strncasecmp(q, "incbin", 6) == 0 && (q[6] == ' ' || q[6] == '\t')) {
            q += 6;
            while (*q == ' ' || *q == '\t') {
                q++;
            }
            if (*q == '"' || *q == '\'') {
                char quote = *q++;
                const char *s = q;
                while (*q && *q != quote && *q != '\n' && *q != '\r') {
                    if (*q == '\\' && q[1]) {
                        q += 2;
                    } else {
                        q++;
                    }
                }
                if (*q == quote && q > s) {
                    size_t n = (size_t)(q - s);
                    char *raw = (char *)malloc(n + 1);
                    if (!raw) {
                        diag_oom();
                    }
                    memcpy(raw, s, n);
                    raw[n] = '\0';
                    char *resolved = lang_incbin_resolve(src_file, raw, incdirs, n_incdirs);
                    if (resolved) {
                        dep_add(pp, resolved);
                        free(resolved);
                    }
                    free(raw);
                }
            }
        }
        p = line_end ? line_end + 1 : p + strlen(p);
    }
}

static int run_stream_into(FILE *in, const char *input_name, const char *output, FILE *sink,
                           SBuf *sink_mem, const TatumOptions *opt, int pass,
                           TatumPragmas *pragmas) {
    diag_reset();

    bool emit_deps = !sink && !sink_mem && opt && opt->emit_dependencies != 0;
    bool collect_md_deps = sink_mem != NULL && pragmas != NULL && opt && opt->emit_dep_file != 0;
    if (emit_deps && !output && !(opt && opt->dep_target) &&
        (!input_name || strcmp(input_name, "<stdin>") == 0)) {
        diag_error_c("CL007", NULL, 0,
                     "dependency output requires an output file "
                     "when reading from standard input");
        return 1;
    }

    FILE *out = sink;
    char *temp_path = NULL;
    SBuf dep_buf;
    sbuf_init(&dep_buf);
    bool capture_dep_mem = emit_deps && opt && opt->syntax == TATUM_SYNTAX_NASM;
    if (!sink && !sink_mem) {
        out = stdout;
        if (capture_dep_mem) {
            out = NULL;
        } else if (emit_deps) {
            /* -M：预处理文本仅用于触发依赖收集，写入临时流后丢弃 */
            out = tatum_tmpfile();
            if (!out) {
                diag_error_c("IO007", NULL, 0, "cannot create temporary file");
                return 1;
            }
        } else if (output) {
            temp_path = outfile_temp_path(output);
            out = fopen_utf8(temp_path, "w");
            if (!out) {
                diag_error_c("IO003", NULL, 0, "cannot open output file '%s'", output);
                free(temp_path);
                return 1;
            }
        }
    }

    PP pp;
    pp_init(&pp, out);
    pp.out_mem = capture_dep_mem ? &dep_buf : sink_mem;
    /* 标准宏族要报的构建期事实（ADR-0080 D1）：格式名与趟号。趟号由调用方
     * 给定——只预处理是 3，`asm` 流水线的第一段也按**终趟** 2 报，这样
     * `db __?PASS?__` 的字节与 NASM 的终趟一致。 */
    pp_set_output_format(&pp, opt ? tatum_format_name(opt->format) : "bin");
    pp_set_pass(&pp, pass);
    /* MASM 方言：预处理层按 MASM 的宏/条件/重复块语法处理
     * （ADR-0231 D3）。其它方言保持 NASM 语义。 */
    pp_set_masm(&pp,
                opt && (opt->syntax == TATUM_SYNTAX_MASM || opt->syntax == TATUM_SYNTAX_ASM86));
    /* 会改产物的 `%pragma` 状态（ADR-0094 D6）：两段流水线里由第一段写、
     * 第二段读；只预处理时调用方传 NULL。 */
    pp_set_pragmas(&pp, pragmas);
    /* 预处理清单（ADR-0070）：先攒在内存里，成功后一次写出——预处理失败
     * 不留半个清单，也就没有清理临时文件的路径（D5）。 */
    const char *list_file = opt ? opt->list_file : NULL;
    SBuf listing;
    sbuf_init(&listing);
    if (list_file) {
        pp.listing = &listing;
        sbuf_printf(&listing, "; tatum preprocessed listing for %s\n",
                    input_name && input_name[0] ? input_name : "<stdin>");
        sbuf_puts(&listing, "; text preprocessor\n");
    }
    if (opt) {
        if (opt->prefix) {
            pp.prefix = opt->prefix;
        }
        if (opt->comments && opt->n_comments > 0) {
            int n = opt->n_comments;
            if (n > TATUM_MAX_COMMENTS) {
                n = TATUM_MAX_COMMENTS;
            }
            for (int i = 0; i < n; i++) {
                pp.comments[i] = opt->comments[i];
            }
            pp.n_comments = n;
        } else if (opt->comment) {
            /* 仅改写首条行注释规则（库调用方的兼容入口） */
            int idx = -1;
            for (int i = 0; i < pp.n_comments; i++) {
                if (!pp.comments[i].is_block) {
                    idx = i;
                    break;
                }
            }
            if (idx < 0 && pp.n_comments < TATUM_MAX_COMMENTS) {
                idx = pp.n_comments++;
                memset(&pp.comments[idx], 0, sizeof pp.comments[idx]);
                pp.comments[idx].is_block = 0;
                pp.comments[idx].keep = 1;
            }
            if (idx >= 0) {
                pp.comments[idx].start[0] = opt->comment;
                pp.comments[idx].start[1] = '\0';
            }
        }
        pp.comment_keep_priority = opt->comment_keep_priority;
        pp.whitespace_preserve = opt->whitespace_preserve;
        pp.empty_ws_drop = opt->empty_ws_drop;
        pp.comment_nesting = opt->comment_nesting;
        pp.read_buffer = opt->read_buffer; /* 0 保持按行路径 */
        if (opt->max_depth > 0) {
            pp.max_depth = opt->max_depth;
        }
        if (opt->max_include > 0) {
            pp.max_include = opt->max_include;
        }
        if (opt->max_rep > 0) {
            pp.max_rep = opt->max_rep;
        }
        pp_set_include_dirs(&pp, opt->include_dirs, opt->n_include_dirs);
        pp.line_markers = opt->emit_line_markers != 0;
        for (int i = 0; i < opt->n_defines; i++) {
            pp_define_cmdline(&pp, opt->defines[i]);
        }
    }

    if ((emit_deps || collect_md_deps) && input_name && strcmp(input_name, "<stdin>") != 0) {
        /* 主输入文件本身也是依赖项；%include 另由 pp_do_file 记录 */
        dep_add(&pp, input_name);
    }
    bool ok = pp_process_stream(&pp, in, input_name);

    if (capture_dep_mem && ok) {
        preproc_collect_incbin_deps(&pp, input_name, dep_buf.data, opt ? opt->include_dirs : NULL,
                                    opt ? opt->n_include_dirs : 0);
    }
    sbuf_free(&dep_buf);

    if (collect_md_deps && ok) {
        pragmas->deps = pp.deps;
        pragmas->n_deps = pp.n_deps;
        pp.deps = NULL;
        pp.n_deps = 0;
        pp.cap_deps = 0;
    }

    /* 依赖规则必须在 pp_destroy 之前生成（依赖列表属于 PP） */
    SBuf rule;
    sbuf_init(&rule);
    if (emit_deps && ok) {
        const char *target_override = (opt && opt->dep_target) ? opt->dep_target : output;
        if (target_override) {
            build_dep_rule(&pp, target_override, &rule);
        } else {
            char *target = dep_default_target(input_name);
            build_dep_rule(&pp, target, &rule);
            free(target);
        }
    }

    pp_destroy(&pp);

    if (emit_deps) {
        if (out) {
            (void)fclose(out); /* 预处理结果丢弃 */
        }
        const char *dep_dst = (opt && opt->dep_file) ? opt->dep_file : output;
        if (ok) {
            if (dep_dst) {
                temp_path = outfile_temp_path(dep_dst);
                FILE *df = fopen_utf8(temp_path, "w");
                if (!df) {
                    diag_error_c("IO003", NULL, 0, "cannot open output file '%s'", dep_dst);
                    ok = false;
                } else {
                    if (rule.len > 0 && fwrite(rule.data, 1, rule.len, df) != rule.len) {
                        diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", dep_dst);
                        ok = false;
                    }
                    if (fclose(df) != 0) {
                        diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", dep_dst);
                        ok = false;
                    }
                    if (ok && !outfile_commit(temp_path, dep_dst)) {
                        diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", dep_dst);
                        ok = false;
                    }
                }
                if (!ok) {
                    remove(temp_path);
                }
                free(temp_path);
            } else if ((rule.len > 0 && fwrite(rule.data, 1, rule.len, stdout) != rule.len) ||
                       fflush(stdout) != 0) {
                diag_error_c("IO002", NULL, 0, "cannot write to standard output");
                ok = false;
            }
        }
        sbuf_free(&rule);
        sbuf_free(&listing);
        return ok ? 0 : 1;
    }
    sbuf_free(&rule);

    /* 中间流：不关闭（调用方还要读它），只确认写成功。清单与依赖在流水线
     * 里恒关，`listing` 因此不会非空。 */
    if (sink) {
        bool wrote = !ferror(out) && fflush(out) == 0;
        if (!wrote) {
            diag_error_c("IO004", NULL, 0, "cannot write preprocessed intermediate for '%s'",
                         input_name ? input_name : "<stdin>");
        }
        sbuf_free(&listing);
        return (ok && wrote) ? 0 : 1;
    }

    /* 内存中间结果：SBuf 写入不失败（失败时 diag_oom 直接退出），只回传
     * 预处理本身的成败。 */
    if (sink_mem) {
        sbuf_free(&listing);
        return ok ? 0 : 1;
    }

    if (output) {
        if (ferror(out)) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        if (fclose(out) != 0) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        /* 成功后才替换目标文件；失败时保留原有输出 */
        if (ok && !outfile_commit(temp_path, output)) {
            diag_error_c("IO004", NULL, 0, "cannot write output file '%s'", output);
            ok = false;
        }
        if (!ok) {
            remove(temp_path);
        }
        free(temp_path);
    } else if (fflush(out) != 0) {
        diag_error_c("IO002", NULL, 0, "cannot write to standard output");
        ok = false;
    }

    /* 清单在产物落盘成功之后才写（ADR-0070 D5）；"-" 走标准输出。 */
    if (ok && list_file) {
        const char *dst = strcmp(list_file, "-") == 0 ? NULL : list_file;
        if (!outfile_write_text(dst, listing.data ? listing.data : "", listing.len)) {
            ok = false;
        }
    }
    sbuf_free(&listing);
    return ok ? 0 : 1;
}

/* 传统前端的常规入口：产物与清单按 output / list_file 落盘，行为与引入
 * 流水线之前完全一致。 */
static int run_stream(FILE *in, const char *input_name, const char *output,
                      const TatumOptions *opt) {
    return run_stream_into(in, input_name, output, NULL, NULL, opt, 3, NULL);
}

/* 两段串联（ADR-0071 D3）：预处理写进内存 SBuf，再交给 lang 阶段。
 * 中间结果不落盘、也不经过临时文件；第一段失败立即返回，不级联到汇编
 * 阶段（ADR-0039 D2）。 */
static int run_pipeline(FILE *in, const char *input_name, const char *output,
                        const TatumOptions *opt) {
    /* 第一段：只做预处理。行标记恒开（ADR-0071 D4）——汇编清单与符号表的
     * 行号要回指源文件；清单属于汇编阶段，这里必须清空。 */
    TatumOptions pp_opt = *opt;
    pp_opt.mode = TATUM_MODE_PREPROCESS;
    pp_opt.emit_line_markers = 1;
    pp_opt.list_file = NULL;
    pp_opt.emit_dependencies = 0;
    pp_opt.emit_asm = 0;
    pp_opt.dump_tokens = 0;

    /* 第一段写、第二段读的 `%pragma` 状态（ADR-0094 D6）；两个阶段在同一个
     * 进程里，结构体放在栈上就够，不需要全局。 */
    TatumPragmas pragmas = {0};

    SBuf mid;
    sbuf_init(&mid);
    int rc = run_stream_into(in, input_name, NULL, NULL, &mid, &pp_opt, 2, &pragmas);
    if (rc != 0) {
        sbuf_free(&mid);
        return rc;
    }

    /* 第二段：输入名仍是源文件——诊断与清单表头都按用户的视角写。 */
    TatumOptions ln_opt = *opt;
    ln_opt.mode = TATUM_MODE_ASSEMBLE;
    rc = lang_run_text(input_name, mid.data ? mid.data : "", output, &ln_opt, &pragmas);
    for (size_t i = 0; i < pragmas.n_deps; i++) {
        free(pragmas.deps[i]);
    }
    free(pragmas.deps);
    sbuf_free(&mid);
    return rc;
}

/* 按调用方配置创建并绑定诊断上下文；返回之前绑定的上下文。
 * 错误上限（ADR-0039 D6）：0 = 内置默认，-1 = 不限制，N > 0 = 上限。
 *
 * 上限只作用于 lang 前端。`%` 前端是逐行扫、逐行报，行循环不查
 * `diag_over_limit()`；若在这里给它设上限，达到上限后只是「不再打印」而
 * 处理还在继续，与终止说明 `stopping` 不符（ADR-0039 §5 把「% 前端接入
 * 上限」列为复审触发条件，本次不做）。 */
static Diag *bind_diag(const TatumOptions *opt, Diag *d) {
    int max_errors = opt ? opt->max_errors : 0;
    DiagSuppressStatus bad = DIAG_SUPPRESS_OK;
    const char *bad_spec = NULL;
    DiagWarnStatus bad_warn = DIAG_WARN_OK;
    const char *bad_warn_spec = NULL;

    diag_init(d, opt ? (DiagSink)opt->diag_sink : NULL, opt ? opt->diag_user : NULL);

    /* 抑制表（ADR-0057）：先收进 Diag，非法规格等 bind 之后再报，
     * 否则诊断会落到 fallback sink 上。 */
    if (opt && opt->suppress) {
        for (int i = 0; i < opt->n_suppress; i++) {
            DiagSuppressStatus st = diag_add_suppress(d, opt->suppress[i]);
            if (st != DIAG_SUPPRESS_OK && bad == DIAG_SUPPRESS_OK) {
                bad = st;
                bad_spec = opt->suppress[i];
            }
        }
    }

    /* 警告提升（ADR-0100 D5）：库调用方给非法规格时报 CL023，但不阻断
     * 运行；与抑制规格的既有口径一致。 */
    if (opt && opt->warn_error) {
        diag_set_warn_error_all(d, 1);
    }
    if (opt && opt->warn_error_specs) {
        for (int i = 0; i < opt->n_warn_error_specs; i++) {
            const char *spec = opt->warn_error_specs[i];
            int demote = spec && spec[0] == '-';
            DiagWarnStatus st = diag_add_warn_op(d, demote ? spec + 1 : spec, demote ? 0 : 1);
            if (st != DIAG_WARN_OK && bad_warn == DIAG_WARN_OK) {
                bad_warn = st;
                bad_warn_spec = spec;
            }
        }
    }

    Diag *prev;
    /* 纯文本预处理路径（syntax != tatum 且 mode == PREPROCESS）逐行
     * 扫描、不设错误上限；其余路径（tatum 或 pipeline/--no-preprocess 的
     * lang 段）都要设上限（ADR-0039 D6 / ADR-0260 D5）。 */
    bool lang_path =
        !opt || opt->syntax == TATUM_SYNTAX_TATUM || opt->mode != TATUM_MODE_PREPROCESS;
    if (!lang_path) {
        prev = diag_bind(d);
    } else {
        if (max_errors == 0) {
            max_errors = TATUM_DEFAULT_MAX_ERRORS;
        } else if (max_errors < 0) {
            max_errors = 0; /* 不限制 */
        }
        diag_set_max_errors(d, max_errors);
        prev = diag_bind(d);
    }

    /* 库调用方给的规格非法：报错但继续（错误计数令退出码为 1）。 */
    if (bad == DIAG_SUPPRESS_IS_ERROR) {
        diag_error_c("CL017", NULL, 0, "suppress '%s': error codes cannot be suppressed", bad_spec);
    } else if (bad == DIAG_SUPPRESS_FULL) {
        diag_error_c("CL019", NULL, 0, "too many suppress specs (limit %d)", DIAG_MAX_SUPPRESS);
    } else if (bad != DIAG_SUPPRESS_OK) {
        diag_error_c("CL018", NULL, 0, "invalid suppress spec '%s'", bad_spec);
    }
    if (bad_warn == DIAG_WARN_FULL) {
        diag_error_c("CL023", NULL, 0, "too many warning specs (limit %d)",
                     (int)TATUM_MAX_SUPPRESS);
    } else if (bad_warn != DIAG_WARN_OK) {
        diag_error_c("CL023", NULL, 0,
                     "invalid warning spec '%s' (expected a warning code or prefix)",
                     bad_warn_spec ? bad_warn_spec : "");
    }
    return prev;
}

/* 收尾：按需输出抑制统计（ADR-0059 D5），再解绑。汇总必须发生在解绑
 * 之前——它读的是本次运行绑定的那个 Diag 上的计数。 */
static void finish_diag(Diag *prev, const TatumOptions *opt) {
    if (opt && opt->show_suppressed) {
        diag_report_suppressed();
    }
    diag_unbind(prev);
}

/* ADR-0260 D5：按 mode + syntax 选择执行路径。四套方言对称支持 -E/-M/
 * --no-preprocess，宏系统与流水线完全绑定到 --syntax 单轴。 */
static int dispatch_run(FILE *in, const char *input_name, const char *output,
                        const TatumOptions *opt) {
    int mode = opt ? opt->mode : TATUM_MODE_ASSEMBLE;
    int syntax = opt ? opt->syntax : TATUM_SYNTAX_TATUM;
    if (syntax == TATUM_SYNTAX_TATUM) {
        /* 原生 tatum：宏在 lang 前端内部完成；-E 走卫生展开后把 IR 渲染
         * 成纯汇编文本（复用 --emit-asm 的渲染路径，ADR-0260 D3）。 */
        if (mode == TATUM_MODE_PREPROCESS) {
            TatumOptions eopt = *opt;
            eopt.emit_asm = 1;
            return lang_run_stream(in, input_name, output, &eopt, NULL);
        }
        return lang_run_stream(in, input_name, output, opt, NULL);
    }
    /* NASM / MASM / ASM86：文本预处理 + lang 汇编的两段流水线。 */
    if (mode == TATUM_MODE_PREPROCESS) {
        return run_stream(in, input_name, output, opt);
    }
    if (mode == TATUM_MODE_ASSEMBLE_NO_PREPROC) {
        return lang_run_stream(in, input_name, output, opt, NULL);
    }
    if (opt && opt->emit_dependencies) {
        return run_stream(in, input_name, output, opt);
    }
    return run_pipeline(in, input_name, output, opt);
}

int tatum_run_file(const char *input, const char *output, const TatumOptions *opt) {
    Diag diag;
    Diag *prev = bind_diag(opt, &diag);
    if (input && output && outfile_same(input, output)) {
        diag_error_c("CL010", NULL, 0, "input and output are the same file '%s'", output);
        finish_diag(prev, opt);
        return 1;
    }
    FILE *in = fopen_utf8(input, "r");
    if (!in) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", input);
        finish_diag(prev, opt);
        return 1;
    }
    int rc = dispatch_run(in, input, output, opt);
    fclose(in);
    finish_diag(prev, opt);
    return rc;
}

int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt) {
    Diag diag;
    Diag *prev = bind_diag(opt, &diag);
    const char *name = input_name ? input_name : "<stdin>";
    int rc = dispatch_run(input, name, output, opt);
    finish_diag(prev, opt);
    return rc;
}
