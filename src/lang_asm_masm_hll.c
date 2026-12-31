/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * MASM Stage 4: HLL structured control flow (.IF/.WHILE/.REPEAT/.BREAK/.CONTINUE)
 * and OPTION switches. Implements ADR-0237 / TC-366.
 */
#include "lang_asm_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *hll_new_label(Asm *a) {
    char buf[32];
    snprintf(buf, sizeof buf, "@@HLL_%d", ++a->masm_hll_id);
    return lang_pool_intern(a->pool, buf, strlen(buf));
}

static bool hll_def_label(Asm *a, const char *lbl, int line, int col) {
    if (a->pass == 1) {
        return define_label(a, lbl, line, col);
    }
    return true;
}

static bool hll_emit_jump(Asm *a, const char *mn, const char *target, int line, int col) {
    LangTok toks[2] = {
        {LANG_TOK_IDENT, mn, line, col},
        {LANG_TOK_IDENT, target, line, col},
    };
    return asm_encode_synthetic(a, toks, 2, line, col);
}

static const char *inv_jcc(const char *jcc) {
    if (strcmp(jcc, "je") == 0)
        return "jne";
    if (strcmp(jcc, "jne") == 0)
        return "je";
    if (strcmp(jcc, "jl") == 0)
        return "jge";
    if (strcmp(jcc, "jge") == 0)
        return "jl";
    if (strcmp(jcc, "jle") == 0)
        return "jg";
    if (strcmp(jcc, "jg") == 0)
        return "jle";
    if (strcmp(jcc, "jb") == 0)
        return "jae";
    if (strcmp(jcc, "jae") == 0)
        return "jb";
    if (strcmp(jcc, "jbe") == 0)
        return "ja";
    if (strcmp(jcc, "ja") == 0)
        return "jbe";
    if (strcmp(jcc, "jz") == 0)
        return "jnz";
    if (strcmp(jcc, "jnz") == 0)
        return "jz";
    if (strcmp(jcc, "jc") == 0)
        return "jnc";
    if (strcmp(jcc, "jnc") == 0)
        return "jc";
    if (strcmp(jcc, "js") == 0)
        return "jns";
    if (strcmp(jcc, "jns") == 0)
        return "js";
    if (strcmp(jcc, "jo") == 0)
        return "jno";
    if (strcmp(jcc, "jno") == 0)
        return "jo";
    if (strcmp(jcc, "jp") == 0)
        return "jnp";
    if (strcmp(jcc, "jnp") == 0)
        return "jp";
    return jcc;
}

static const char *flag_pred_jcc(const LangTok *v, size_t start, size_t end) {
    if (start >= end || v[start].kind != LANG_TOK_IDENT) {
        return NULL;
    }
    bool has_q = (start + 2 == end && is_punct(&v[start + 1], "?"));
    if (!has_q && start + 1 != end) {
        return NULL;
    }
    const char *w = v[start].text;
    if (strcasecmp(w, "zero?") == 0 || (has_q && strcasecmp(w, "zero") == 0))
        return "jz";
    if (strcasecmp(w, "carry?") == 0 || (has_q && strcasecmp(w, "carry") == 0))
        return "jc";
    if (strcasecmp(w, "sign?") == 0 || (has_q && strcasecmp(w, "sign") == 0))
        return "js";
    if (strcasecmp(w, "overflow?") == 0 || (has_q && strcasecmp(w, "overflow") == 0))
        return "jo";
    if (strcasecmp(w, "parity?") == 0 || (has_q && strcasecmp(w, "parity") == 0))
        return "jp";
    return NULL;
}

static bool hll_emit_atom(Asm *a, const LangTok *v, size_t start, size_t end, const char *target,
                          bool jump_if_true, int line, int col) {
    while (start < end && is_punct(&v[start], "!")) {
        jump_if_true = !jump_if_true;
        start++;
    }
    if (start >= end) {
        diag_error_c_at("AS282", a->file, line, col, "empty HLL condition");
        return false;
    }
    if (is_punct(&v[start], "(") && is_punct(&v[end - 1], ")")) {
        int d = 0;
        bool wraps = true;
        for (size_t k = start; k < end - 1; k++) {
            if (is_punct(&v[k], "("))
                d++;
            else if (is_punct(&v[k], ")")) {
                d--;
                if (d == 0) {
                    wraps = false;
                    break;
                }
            }
        }
        if (wraps) {
            return hll_emit_atom(a, v, start + 1, end - 1, target, jump_if_true, line, col);
        }
    }

    const char *fj = flag_pred_jcc(v, start, end);
    if (fj) {
        return hll_emit_jump(a, jump_if_true ? fj : inv_jcc(fj), target, line, col);
    }

    size_t op_idx = end;
    const char *jcc = NULL;
    bool is_bit = false;
    int depth = 0;
    for (size_t k = start; k < end; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "["))
            depth++;
        else if (is_punct(&v[k], ")") || is_punct(&v[k], "]"))
            depth--;
        else if (depth == 0 && v[k].kind == LANG_TOK_PUNCT) {
            const char *op = v[k].text;
            if (strcmp(op, "==") == 0) {
                op_idx = k;
                jcc = "je";
                break;
            }
            if (strcmp(op, "!=") == 0) {
                op_idx = k;
                jcc = "jne";
                break;
            }
            if (strcmp(op, "<") == 0) {
                op_idx = k;
                jcc = "jl";
                break;
            }
            if (strcmp(op, "<=") == 0) {
                op_idx = k;
                jcc = "jle";
                break;
            }
            if (strcmp(op, ">") == 0) {
                op_idx = k;
                jcc = "jg";
                break;
            }
            if (strcmp(op, ">=") == 0) {
                op_idx = k;
                jcc = "jge";
                break;
            }
            if (strcmp(op, "&") == 0) {
                op_idx = k;
                jcc = "jnz";
                is_bit = true;
                break;
            }
        }
    }

    if (jcc) {
        if (op_idx == start || op_idx + 1 >= end) {
            diag_error_c_at("AS282", a->file, v[op_idx].line, v[op_idx].col,
                            "invalid HLL comparison");
            return false;
        }
        LangTok cmp_toks[64];
        size_t nt = 0;
        cmp_toks[nt++] = (LangTok){LANG_TOK_IDENT, is_bit ? "test" : "cmp", line, col};
        for (size_t k = start; k < op_idx && nt < 62; k++)
            cmp_toks[nt++] = v[k];
        cmp_toks[nt++] = (LangTok){LANG_TOK_PUNCT, ",", line, col};
        for (size_t k = op_idx + 1; k < end && nt < 64; k++)
            cmp_toks[nt++] = v[k];
        if (!asm_encode_synthetic(a, cmp_toks, nt, line, col)) {
            return false;
        }
        return hll_emit_jump(a, jump_if_true ? jcc : inv_jcc(jcc), target, line, col);
    }

    LangTok tst_toks[64];
    size_t nt = 0;
    tst_toks[nt++] = (LangTok){LANG_TOK_IDENT, "test", line, col};
    for (size_t k = start; k < end && nt < 31; k++)
        tst_toks[nt++] = v[k];
    tst_toks[nt++] = (LangTok){LANG_TOK_PUNCT, ",", line, col};
    for (size_t k = start; k < end && nt < 64; k++)
        tst_toks[nt++] = v[k];
    if (!asm_encode_synthetic(a, tst_toks, nt, line, col)) {
        return false;
    }
    return hll_emit_jump(a, jump_if_true ? "jnz" : "jz", target, line, col);
}

static bool hll_emit_cond(Asm *a, const LangTok *v, size_t start, size_t end, const char *target,
                          bool jump_if_true, int line, int col) {
    int depth = 0;
    for (size_t k = start; k < end; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "["))
            depth++;
        else if (is_punct(&v[k], ")") || is_punct(&v[k], "]"))
            depth--;
        else if (depth == 0 && is_punct(&v[k], "||")) {
            if (jump_if_true) {
                return hll_emit_cond(a, v, start, k, target, true, line, col) &&
                       hll_emit_cond(a, v, k + 1, end, target, true, line, col);
            } else {
                const char *ok_lbl = hll_new_label(a);
                return hll_emit_cond(a, v, start, k, ok_lbl, true, line, col) &&
                       hll_emit_cond(a, v, k + 1, end, target, false, line, col) &&
                       hll_def_label(a, ok_lbl, line, col);
            }
        }
    }
    depth = 0;
    for (size_t k = start; k < end; k++) {
        if (is_punct(&v[k], "(") || is_punct(&v[k], "["))
            depth++;
        else if (is_punct(&v[k], ")") || is_punct(&v[k], "]"))
            depth--;
        else if (depth == 0 && is_punct(&v[k], "&&")) {
            if (!jump_if_true) {
                return hll_emit_cond(a, v, start, k, target, false, line, col) &&
                       hll_emit_cond(a, v, k + 1, end, target, false, line, col);
            } else {
                const char *fail_lbl = hll_new_label(a);
                return hll_emit_cond(a, v, start, k, fail_lbl, false, line, col) &&
                       hll_emit_cond(a, v, k + 1, end, target, true, line, col) &&
                       hll_def_label(a, fail_lbl, line, col);
            }
        }
    }
    return hll_emit_atom(a, v, start, end, target, jump_if_true, line, col);
}

bool masm_hll_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled) {
    *handled = false;
    const LangTok *h = &s->v[body];
    const char *w = h->text;
    if (h->kind != LANG_TOK_IDENT || w[0] != '.') {
        return true;
    }

    if (strcasecmp(w, ".if") == 0) {
        *handled = true;
        if (a->n_masm_hll >= 32) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "HLL nesting too deep");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[a->n_masm_hll++];
        memset(f, 0, sizeof *f);
        f->kind = 0;
        f->lbl_next = hll_new_label(a);
        f->lbl_end = hll_new_label(a);
        a->seen_stmt = true;
        return hll_emit_cond(a, s->v, body + 1, s->n, f->lbl_next, false, s->line, s->col);
    }
    if (strcasecmp(w, ".elseif") == 0) {
        *handled = true;
        if (a->n_masm_hll == 0 || a->masm_hll[a->n_masm_hll - 1].kind != 0 ||
            a->masm_hll[a->n_masm_hll - 1].seen_else) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".ELSEIF without .IF");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[a->n_masm_hll - 1];
        if (!hll_emit_jump(a, "jmp", f->lbl_end, s->line, s->col) ||
            !hll_def_label(a, f->lbl_next, h->line, h->col)) {
            return false;
        }
        f->lbl_next = hll_new_label(a);
        a->seen_stmt = true;
        return hll_emit_cond(a, s->v, body + 1, s->n, f->lbl_next, false, s->line, s->col);
    }
    if (strcasecmp(w, ".else") == 0) {
        *handled = true;
        if (a->n_masm_hll == 0 || a->masm_hll[a->n_masm_hll - 1].kind != 0 ||
            a->masm_hll[a->n_masm_hll - 1].seen_else) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".ELSE without .IF");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[a->n_masm_hll - 1];
        f->seen_else = true;
        a->seen_stmt = true;
        return hll_emit_jump(a, "jmp", f->lbl_end, s->line, s->col) &&
               hll_def_label(a, f->lbl_next, h->line, h->col);
    }
    if (strcasecmp(w, ".endif") == 0) {
        *handled = true;
        if (a->n_masm_hll == 0 || a->masm_hll[a->n_masm_hll - 1].kind != 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".ENDIF without .IF");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[--a->n_masm_hll];
        a->seen_stmt = true;
        if (!f->seen_else && !hll_def_label(a, f->lbl_next, h->line, h->col)) {
            return false;
        }
        return hll_def_label(a, f->lbl_end, h->line, h->col);
    }
    if (strcasecmp(w, ".while") == 0) {
        *handled = true;
        if (a->n_masm_hll >= 32) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "HLL nesting too deep");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[a->n_masm_hll++];
        memset(f, 0, sizeof *f);
        f->kind = 1;
        f->lbl_start = hll_new_label(a);
        f->lbl_cont = f->lbl_start;
        f->lbl_end = hll_new_label(a);
        a->seen_stmt = true;
        return hll_def_label(a, f->lbl_start, h->line, h->col) &&
               hll_emit_cond(a, s->v, body + 1, s->n, f->lbl_end, false, s->line, s->col);
    }
    if (strcasecmp(w, ".endw") == 0) {
        *handled = true;
        if (a->n_masm_hll == 0 || a->masm_hll[a->n_masm_hll - 1].kind != 1) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".ENDW without .WHILE");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[--a->n_masm_hll];
        a->seen_stmt = true;
        return hll_emit_jump(a, "jmp", f->lbl_start, s->line, s->col) &&
               hll_def_label(a, f->lbl_end, h->line, h->col);
    }
    if (strcasecmp(w, ".repeat") == 0) {
        *handled = true;
        if (a->n_masm_hll >= 32) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "HLL nesting too deep");
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[a->n_masm_hll++];
        memset(f, 0, sizeof *f);
        f->kind = 2;
        f->lbl_start = hll_new_label(a);
        f->lbl_cont = hll_new_label(a);
        f->lbl_end = hll_new_label(a);
        a->seen_stmt = true;
        return hll_def_label(a, f->lbl_start, h->line, h->col);
    }
    if (strcasecmp(w, ".until") == 0 || strcasecmp(w, ".untilcxz") == 0) {
        *handled = true;
        if (a->n_masm_hll == 0 || a->masm_hll[a->n_masm_hll - 1].kind != 2) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "%s without .REPEAT", w);
            return false;
        }
        MasmHllFrame *f = &a->masm_hll[--a->n_masm_hll];
        a->seen_stmt = true;
        if (!hll_def_label(a, f->lbl_cont, h->line, h->col)) {
            return false;
        }
        if (strcasecmp(w, ".untilcxz") == 0) {
            if (!hll_emit_jump(a, "loop", f->lbl_start, s->line, s->col)) {
                return false;
            }
        } else {
            if (!hll_emit_cond(a, s->v, body + 1, s->n, f->lbl_start, false, s->line, s->col)) {
                return false;
            }
        }
        return hll_def_label(a, f->lbl_end, h->line, h->col);
    }
    if (strcasecmp(w, ".break") == 0 || strcasecmp(w, ".continue") == 0) {
        *handled = true;
        bool is_brk = strcasecmp(w, ".break") == 0;
        const MasmHllFrame *loop = NULL;
        for (int k = a->n_masm_hll - 1; k >= 0; k--) {
            if (a->masm_hll[k].kind == 1 || a->masm_hll[k].kind == 2) {
                loop = &a->masm_hll[k];
                break;
            }
        }
        if (!loop) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "%s outside loop", w);
            return false;
        }
        const char *tgt = is_brk ? loop->lbl_end : loop->lbl_cont;
        a->seen_stmt = true;
        if (body + 1 < s->n && s->v[body + 1].kind == LANG_TOK_IDENT &&
            strcasecmp(s->v[body + 1].text, ".if") == 0) {
            return hll_emit_cond(a, s->v, body + 2, s->n, tgt, true, s->line, s->col);
        }
        return hll_emit_jump(a, "jmp", tgt, s->line, s->col);
    }
    return true;
}

bool masm_option_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    size_t i = body + 1;
    if (i >= s->n || s->v[i].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "OPTION requires an option name");
        return false;
    }
    const char *opt = s->v[i].text;
    if (strcasecmp(opt, "casemap") == 0 && i + 2 < s->n && is_punct(&s->v[i + 1], ":")) {
        const char *val = s->v[i + 2].text;
        if (strcasecmp(val, "none") == 0)
            a->masm_casemap = 1;
        else if (strcasecmp(val, "notpublic") == 0)
            a->masm_casemap = 2;
        else if (strcasecmp(val, "all") == 0)
            a->masm_casemap = 0;
        else {
            diag_error_c_at("AS282", a->file, s->v[i + 2].line, s->v[i + 2].col,
                            "unsupported OPTION CASEMAP '%s'", val);
            return false;
        }
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(opt, "dotname") == 0) {
        a->masm_dotname = true;
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(opt, "nodotname") == 0) {
        a->masm_dotname = false;
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(opt, "expr32") == 0) {
        a->masm_expr32 = true;
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(opt, "expr16") == 0) {
        a->masm_expr32 = false;
        a->seen_stmt = true;
        return true;
    }
    if (strcasecmp(opt, "proc") == 0 && i + 2 < s->n && is_punct(&s->v[i + 1], ":")) {
        const char *val = s->v[i + 2].text;
        if (strcasecmp(val, "private") == 0)
            a->masm_proc_vis = 1;
        else if (strcasecmp(val, "public") == 0)
            a->masm_proc_vis = 0;
        else if (strcasecmp(val, "export") == 0)
            a->masm_proc_vis = 2;
        else {
            diag_error_c_at("AS282", a->file, s->v[i + 2].line, s->v[i + 2].col,
                            "unsupported OPTION PROC '%s'", val);
            return false;
        }
        a->seen_stmt = true;
        return true;
    }
    diag_error_c_at("AS282", a->file, s->v[i].line, s->v[i].col, "unsupported OPTION '%s'", opt);
    return false;
}
