/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/*
 * MASM B5 procedure model: PROC parameters, LOCAL, USES, PROTO, INVOKE.
 * Implements ADR-0231 B5 / TC-364.
 */
#include "lang_asm_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void masm_emit_raw(Asm *a, const uint8_t *buf, size_t len) {
    int sec = sec_current(a);
    if (a->pass == 1) {
        a->secs[sec].size += (uint64_t)len;
    } else if (len > 0) {
        if (a->asm86) {
            asm86_mark_init(&a->secs[sec], a->secs[sec].bytes.len);
        }
        sbuf_putn(&a->secs[sec].bytes, (const char *)buf, len);
    }
}

static MasmCallConv parse_callconv(const char *w) {
    if (strcasecmp(w, "c") == 0) {
        return MASM_CC_C;
    }
    if (strcasecmp(w, "stdcall") == 0) {
        return MASM_CC_STDCALL;
    }
    if (strcasecmp(w, "pascal") == 0) {
        return MASM_CC_PASCAL;
    }
    if (strcasecmp(w, "syscall") == 0) {
        return MASM_CC_SYSCALL;
    }
    if (strcasecmp(w, "basic") == 0) {
        return MASM_CC_BASIC;
    }
    if (strcasecmp(w, "fortran") == 0) {
        return MASM_CC_FORTRAN;
    }
    return MASM_CC_DEFAULT;
}

static MasmCallConv effective_cc(const Asm *a, MasmCallConv cc) {
    if (cc != MASM_CC_DEFAULT) {
        return cc;
    }
    return a->bits == 32 ? MASM_CC_STDCALL : MASM_CC_C;
}

static bool cc_is_ltr(MasmCallConv cc) {
    return cc == MASM_CC_PASCAL || cc == MASM_CC_BASIC || cc == MASM_CC_FORTRAN;
}

static bool cc_callee_cleans(MasmCallConv cc) {
    return cc == MASM_CC_STDCALL || cc == MASM_CC_PASCAL || cc == MASM_CC_BASIC ||
           cc == MASM_CC_FORTRAN;
}

static int64_t align_to_slot(const Asm *a, int64_t sz) {
    int64_t slot = a->bits == 64 ? 8 : (a->bits == 32 ? 4 : 2);
    if (sz <= 0) {
        return slot;
    }
    return ((sz + slot - 1) / slot) * slot;
}

/* Parse a MASM type specification slice (e.g., WORD, DWORD, PTR BYTE, Point). */
static bool parse_type_spec(Asm *a, const LangTok *v, size_t start, size_t end, int *elem_w,
                            int64_t *total_sz, const char **type_out) {
    int ptr_sz = a->bits == 32 ? 4 : (a->bits == 64 ? 8 : 2);
    if (start >= end) {
        *elem_w = ptr_sz;
        *total_sz = ptr_sz;
        if (type_out) {
            *type_out = NULL;
        }
        return true;
    }
    if (v[start].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS282", a->file, v[start].line, v[start].col, "expected type name");
        return false;
    }
    const char *w = v[start].text;
    if (strcasecmp(w, "ptr") == 0 || (start + 1 < end && v[start + 1].kind == LANG_TOK_IDENT &&
                                      strcasecmp(v[start + 1].text, "ptr") == 0)) {
        *elem_w = ptr_sz;
        *total_sz = ptr_sz;
        if (type_out) {
            *type_out = NULL;
        }
        return true;
    }
    int bw = 0;
    if (strcasecmp(w, "byte") == 0 || strcasecmp(w, "sbyte") == 0) {
        bw = 1;
    } else if (strcasecmp(w, "word") == 0 || strcasecmp(w, "sword") == 0) {
        bw = 2;
    } else if (strcasecmp(w, "dword") == 0 || strcasecmp(w, "sdword") == 0 ||
               strcasecmp(w, "real4") == 0) {
        bw = 4;
    } else if (strcasecmp(w, "fword") == 0) {
        bw = 6;
    } else if (strcasecmp(w, "qword") == 0 || strcasecmp(w, "real8") == 0) {
        bw = 8;
    } else if (strcasecmp(w, "tbyte") == 0 || strcasecmp(w, "real10") == 0) {
        bw = 10;
    } else if (strcasecmp(w, "oword") == 0) {
        bw = 16;
    }
    if (bw > 0) {
        *elem_w = bw;
        *total_sz = bw;
        if (type_out) {
            *type_out = NULL;
        }
        return true;
    }
    const MasmType *mt = masm_type_find(a, w);
    if (mt) {
        int64_t sz = masm_type_size(a, w);
        *elem_w = (int)sz;
        *total_sz = sz;
        if (type_out) {
            *type_out = lang_pool_intern(a->pool, w, strlen(w));
        }
        return true;
    }
    diag_error_c_at("AS012", a->file, v[start].line, v[start].col, "undefined type '%s'", w);
    return false;
}

static MasmProto *proto_find(const Asm *a, const char *name) {
    for (size_t i = 0; i < a->n_masm_protos; i++) {
        if (asm_name_eq(a, a->masm_protos[i].name, name)) {
            return &a->masm_protos[i];
        }
    }
    return NULL;
}

static MasmProto *proto_upsert(Asm *a, const char *name) {
    MasmProto *p = proto_find(a, name);
    if (p) {
        return p;
    }
    if (a->n_masm_protos == a->cap_masm_protos) {
        size_t cap = a->cap_masm_protos ? a->cap_masm_protos * 2 : 16;
        a->masm_protos = (MasmProto *)xrealloc(a->masm_protos, cap * sizeof *a->masm_protos);
        a->cap_masm_protos = cap;
    }
    p = &a->masm_protos[a->n_masm_protos++];
    memset(p, 0, sizeof *p);
    p->name = lang_pool_intern(a->pool, name, strlen(name));
    return p;
}

static void frame_add_var(Asm *a, const char *name, const char *type, int64_t disp, int elem_w,
                          int64_t total_sz, bool is_param) {
    if (a->masm_frame.n_vars == a->masm_frame.cap_vars) {
        size_t cap = a->masm_frame.cap_vars ? a->masm_frame.cap_vars * 2 : 16;
        a->masm_frame.vars =
            (MasmFrameVar *)xrealloc(a->masm_frame.vars, cap * sizeof *a->masm_frame.vars);
        a->masm_frame.cap_vars = cap;
    }
    MasmFrameVar *v = &a->masm_frame.vars[a->masm_frame.n_vars++];
    v->name = lang_pool_intern(a->pool, name, strlen(name));
    v->type = type;
    v->disp = disp;
    v->elem_width = elem_w;
    v->total_size = total_sz;
    v->is_param = is_param;
}

const MasmFrameVar *masm_frame_var_find(const Asm *a, const char *name) {
    if (!a->masm || !a->masm_frame.active) {
        return NULL;
    }
    for (size_t i = 0; i < a->masm_frame.n_vars; i++) {
        if (asm_name_eq(a, a->masm_frame.vars[i].name, name)) {
            return &a->masm_frame.vars[i];
        }
    }
    return NULL;
}

static bool parse_param_list(Asm *a, const LangTok *v, size_t start, size_t n, bool require_name,
                             const char *names[32], const char *types[32], int elem_ws[32],
                             int64_t sizes[32], size_t *out_cnt) {
    size_t cnt = 0;
    size_t i = start;
    while (i < n) {
        size_t end = i;
        while (end < n && !is_punct(&v[end], ",")) {
            end++;
        }
        if (end == i) {
            diag_error_c_at("AS282", a->file, v[i].line, v[i].col, "empty parameter");
            return false;
        }
        if (cnt >= 32) {
            diag_error_c_at("AS282", a->file, v[i].line, v[i].col, "too many parameters");
            return false;
        }
        size_t colon = end;
        for (size_t k = i; k < end; k++) {
            if (is_punct(&v[k], ":")) {
                colon = k;
                break;
            }
        }
        const char *pname = NULL;
        size_t ty_start = i;
        if (colon < end) {
            if (colon > i) {
                if (v[i].kind != LANG_TOK_IDENT || colon != i + 1) {
                    diag_error_c_at("AS282", a->file, v[i].line, v[i].col,
                                    "invalid parameter name");
                    return false;
                }
                pname = v[i].text;
            }
            ty_start = colon + 1;
        } else {
            if (require_name) {
                if (v[i].kind != LANG_TOK_IDENT || i + 1 != end) {
                    diag_error_c_at("AS282", a->file, v[i].line, v[i].col,
                                    "invalid parameter name");
                    return false;
                }
                pname = v[i].text;
                ty_start = end; /* default width */
            }
        }
        int ew = 0;
        int64_t sz = 0;
        const char *ty = NULL;
        if (!parse_type_spec(a, v, ty_start, end, &ew, &sz, &ty)) {
            return false;
        }
        names[cnt] = pname;
        types[cnt] = ty;
        elem_ws[cnt] = ew;
        sizes[cnt] = sz;
        cnt++;
        i = (end < n) ? end + 1 : n;
    }
    *out_cnt = cnt;
    return true;
}

bool masm_proc_begin(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *h = &s->v[body];
    size_t i = body + 2;
    int far = 0;
    MasmCallConv cc = MASM_CC_DEFAULT;

    bool is_frame = false;
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT && strcasecmp(s->v[i].text, "frame") == 0) {
        is_frame = true;
        i++;
    }
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT) {
        if (strcasecmp(s->v[i].text, "far") == 0) {
            far = 1;
            i++;
        } else if (strcasecmp(s->v[i].text, "near") == 0) {
            far = 0;
            i++;
        }
    }
    if (!is_frame && i < s->n && s->v[i].kind == LANG_TOK_IDENT &&
        strcasecmp(s->v[i].text, "frame") == 0) {
        is_frame = true;
        i++;
    }
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT) {
        MasmCallConv parsed = parse_callconv(s->v[i].text);
        if (parsed != MASM_CC_DEFAULT) {
            cc = parsed;
            i++;
        }
    }

    const char *uses_regs[16];
    size_t n_uses = 0;
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT && strcasecmp(s->v[i].text, "uses") == 0) {
        i++;
        while (i < s->n && !is_punct(&s->v[i], ",")) {
            if (s->v[i].kind != LANG_TOK_IDENT || !reg_lookup(s->v[i].text)) {
                diag_error_c_at("AS282", a->file, s->v[i].line, s->v[i].col,
                                "USES requires register names");
                return false;
            }
            if (n_uses >= 16) {
                diag_error_c_at("AS282", a->file, s->v[i].line, s->v[i].col,
                                "too many USES registers");
                return false;
            }
            uses_regs[n_uses++] = lang_pool_intern(a->pool, s->v[i].text, strlen(s->v[i].text));
            i++;
        }
    }

    if (i < s->n && is_punct(&s->v[i], ",")) {
        i++;
    } else if (i < s->n && !a->masm) {
        diag_error_c_at("AS260", a->file, s->v[i].line, s->v[i].col,
                        "unsupported PROC distance '%s'", s->v[i].text);
        return false;
    }

    const char *pnames[32];
    const char *ptypes[32];
    int pelem[32];
    int64_t psizes[32];
    size_t n_params = 0;
    if (i < s->n) {
        if (!a->masm) {
            diag_error_c_at("AS260", a->file, s->v[i].line, s->v[i].col,
                            "unsupported PROC distance '%s'", s->v[i].text);
            return false;
        }
        if (!parse_param_list(a, s->v, i, s->n, true, pnames, ptypes, pelem, psizes, &n_params)) {
            return false;
        }
    }

    a->proc_epoch++;
    if (!asm86_def_label(a, h->text, h->line, h->col, 0)) {
        return false;
    }
    if (a->proc_depth < (int)(sizeof a->proc / sizeof a->proc[0])) {
        a->proc[a->proc_depth].name = lang_pool_intern(a->pool, h->text, strlen(h->text));
        a->proc[a->proc_depth].far = far;
        a->proc_depth++;
    }

    if (a->masm) {
        MasmCallConv eff = effective_cc(a, cc);
        int64_t slot = a->bits == 64 ? 8 : (a->bits == 32 ? 4 : 2);
        int64_t ret_sz = far ? (a->bits == 32 ? 8 : 4) : slot;
        int64_t base_off = slot + ret_sz; /* saved bp/ebp/rbp + retaddr */

        a->masm_frame.active = true;
        a->masm_frame.far = far;
        a->masm_frame.cc = (int)eff;
        a->masm_frame.n_uses = n_uses;
        for (size_t k = 0; k < n_uses; k++) {
            a->masm_frame.uses_regs[k] = uses_regs[k];
        }
        a->masm_frame.n_vars = 0;
        a->masm_frame.local_bytes = 0;
        a->masm_frame.prologue_emitted = false;
        a->masm_frame.has_frame = (n_params > 0 || n_uses > 0);
        a->masm_frame.is_seh_frame = is_frame;
        a->masm_frame.seh_prolog_done = false;
        a->masm_frame.seh_has_pdata = false;
        a->masm_frame.seh_code_sec = sec_current(a);
        a->masm_frame.seh_begin_off =
            (uint32_t)(a->pass == 2 ? a->secs[a->masm_frame.seh_code_sec].bytes.len
                                    : a->secs[a->masm_frame.seh_code_sec].size);
        a->masm_frame.seh_frame_reg = 0;
        a->masm_frame.seh_frame_off = 0;
        a->masm_frame.n_seh_codes = 0;

        int64_t total_pbytes = 0;
        if (cc_is_ltr(eff)) {
            for (size_t k = n_params; k-- > 0;) {
                int64_t al = align_to_slot(a, psizes[k]);
                frame_add_var(a, pnames[k], ptypes[k], base_off + total_pbytes, pelem[k], al, true);
                total_pbytes += al;
            }
        } else {
            for (size_t k = 0; k < n_params; k++) {
                int64_t al = align_to_slot(a, psizes[k]);
                frame_add_var(a, pnames[k], ptypes[k], base_off + total_pbytes, pelem[k], al, true);
                total_pbytes += al;
            }
        }
        a->masm_frame.param_bytes = total_pbytes;

        MasmProto *pr = proto_upsert(a, h->text);
        pr->far = far;
        pr->cc = (int)eff;
        pr->n_params = n_params;
        pr->param_bytes = total_pbytes;
        for (size_t k = 0; k < n_params; k++) {
            pr->param_widths[k] = pelem[k];
        }
    }

    a->seen_stmt = true;
    return true;
}

bool masm_proc_local(Asm *a, const LangIrStmt *s, size_t body) {
    if (!a->masm || !a->masm_frame.active) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col, "LOCAL requires PROC");
        return false;
    }
    if (a->masm_frame.prologue_emitted) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "LOCAL must precede executable statements");
        return false;
    }
    size_t i = body + 1;
    if (i >= s->n) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "LOCAL requires variable declaration");
        return false;
    }
    while (i < s->n) {
        size_t end = i;
        while (end < s->n && !is_punct(&s->v[end], ",")) {
            end++;
        }
        if (end == i || s->v[i].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS282", a->file, s->v[i].line, s->v[i].col, "invalid LOCAL variable");
            return false;
        }
        const char *vname = s->v[i].text;
        size_t k = i + 1;
        int64_t count = 1;
        if (k < end && is_punct(&s->v[k], "[")) {
            size_t rb = k + 1;
            while (rb < end && !is_punct(&s->v[rb], "]")) {
                rb++;
            }
            if (rb >= end || rb == k + 1) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "invalid LOCAL array bound");
                return false;
            }
            LangExpr *ce = NULL;
            if (!asm_parse_expr(a, s->v + k + 1, rb - (k + 1), &ce)) {
                return false;
            }
            bool okc = asm_eval(a, ce, &count, REF_ACC_ADDR);
            lang_expr_free(ce);
            if (!okc || count <= 0) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "LOCAL array count must be positive");
                return false;
            }
            k = rb + 1;
        }
        size_t ty_start = end;
        if (k < end) {
            if (!is_punct(&s->v[k], ":")) {
                diag_error_c_at("AS282", a->file, s->v[k].line, s->v[k].col,
                                "expected ':' in LOCAL");
                return false;
            }
            ty_start = k + 1;
        }
        int ew = 0;
        int64_t sz = 0;
        const char *ty = NULL;
        if (!parse_type_spec(a, s->v, ty_start, end, &ew, &sz, &ty)) {
            return false;
        }
        int64_t total = sz * count;
        int64_t al = align_to_slot(a, total);
        a->masm_frame.local_bytes += al;
        a->masm_frame.has_frame = true;
        frame_add_var(a, vname, ty, -a->masm_frame.local_bytes, ew, al, false);
        i = (end < s->n) ? end + 1 : s->n;
    }
    a->seen_stmt = true;
    return true;
}

bool masm_ensure_prologue(Asm *a) {
    if (!a->masm || !a->masm_frame.active || !a->masm_frame.has_frame ||
        a->masm_frame.prologue_emitted) {
        return true;
    }
    a->masm_frame.prologue_emitted = true;
    /* push bp/ebp/rbp (55); mov bp,sp / mov ebp,esp (89 E5) or mov rbp,rsp (48 89 E5) */
    if (a->bits == 64) {
        const uint8_t pro64[4] = {0x55, 0x48, 0x89, 0xE5};
        masm_emit_raw(a, pro64, sizeof pro64);
    } else {
        const uint8_t pro[3] = {0x55, 0x89, 0xE5};
        masm_emit_raw(a, pro, sizeof pro);
    }

    if (a->masm_frame.local_bytes > 0) {
        int64_t lb = a->masm_frame.local_bytes;
        if (a->bits == 64) {
            if (lb <= 127) {
                uint8_t sub_b[4] = {0x48, 0x83, 0xEC, (uint8_t)lb};
                masm_emit_raw(a, sub_b, sizeof sub_b);
            } else {
                uint8_t sub_d[7] = {0x48,
                                    0x81,
                                    0xEC,
                                    (uint8_t)(lb & 0xFF),
                                    (uint8_t)((lb >> 8) & 0xFF),
                                    (uint8_t)((lb >> 16) & 0xFF),
                                    (uint8_t)((lb >> 24) & 0xFF)};
                masm_emit_raw(a, sub_d, sizeof sub_d);
            }
        } else if (lb <= 127) {
            uint8_t sub_b[3] = {0x83, 0xEC, (uint8_t)lb};
            masm_emit_raw(a, sub_b, sizeof sub_b);
        } else if (a->bits == 32) {
            uint8_t sub_d[6] = {0x81,
                                0xEC,
                                (uint8_t)(lb & 0xFF),
                                (uint8_t)((lb >> 8) & 0xFF),
                                (uint8_t)((lb >> 16) & 0xFF),
                                (uint8_t)((lb >> 24) & 0xFF)};
            masm_emit_raw(a, sub_d, sizeof sub_d);
        } else {
            uint8_t sub_w[4] = {0x81, 0xEC, (uint8_t)(lb & 0xFF), (uint8_t)((lb >> 8) & 0xFF)};
            masm_emit_raw(a, sub_w, sizeof sub_w);
        }
    }

    for (size_t k = 0; k < a->masm_frame.n_uses; k++) {
        const RegDef *r = reg_lookup(a->masm_frame.uses_regs[k]);
        if (r && r->code < 8) {
            uint8_t op = (uint8_t)(0x50 + r->code);
            masm_emit_raw(a, &op, 1);
        } else if (a->bits == 64 && r && r->code >= 8 && r->code < 16) {
            uint8_t op[2] = {0x41, (uint8_t)(0x50 + (r->code - 8))};
            masm_emit_raw(a, op, sizeof op);
        }
    }
    return true;
}

bool masm_proc_endp(Asm *a, const LangIrStmt *s) {
    (void)s;
    if (a->masm && a->masm_frame.active) {
        masm_ensure_prologue(a);
        if (a->pass == 2 && a->format == LANG_FMT_WIN64 && a->masm_frame.seh_has_pdata) {
            int ln = (s && s->n > 0) ? s->v[0].line : 0;
            int cl = (s && s->n > 0) ? s->v[0].col : 0;
            uint32_t end_off = (uint32_t)a->secs[a->masm_frame.seh_code_sec].bytes.len;
            reloc_add(a, a->masm_frame.seh_pdata_sec, a->masm_frame.seh_pdata_off + 0,
                      LANG_R_COFF_ADDR32NB, "", a->masm_frame.seh_code_sec,
                      (int64_t)a->masm_frame.seh_begin_off, ln, cl);
            reloc_add(a, a->masm_frame.seh_pdata_sec, a->masm_frame.seh_pdata_off + 4,
                      LANG_R_COFF_ADDR32NB, "", a->masm_frame.seh_code_sec, (int64_t)end_off, ln,
                      cl);
            reloc_add(a, a->masm_frame.seh_pdata_sec, a->masm_frame.seh_pdata_off + 8,
                      LANG_R_COFF_ADDR32NB, "", a->masm_frame.seh_xdata_sec,
                      (int64_t)a->masm_frame.seh_xdata_off, ln, cl);
            a->masm_frame.seh_has_pdata = false;
        }
        a->masm_frame.active = false;
        a->masm_frame.has_frame = false;
        a->masm_frame.prologue_emitted = false;
        a->masm_frame.n_vars = 0;
        a->masm_frame.n_uses = 0;
    }
    if (a->proc_depth > 0) {
        a->proc_depth--;
    }
    a->proc_epoch++;
    a->seen_stmt = true;
    return true;
}

bool masm_proc_ret(Asm *a, const LangIrStmt *s, size_t body) {
    if (!a->masm || !a->masm_frame.active || !a->masm_frame.has_frame) {
        return false;
    }
    masm_ensure_prologue(a);

    int64_t pop_bytes = 0;
    if (body + 1 < s->n) {
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return true;
        }
        bool eok = asm_eval(a, e, &pop_bytes, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!eok) {
            return true;
        }
    } else if (cc_callee_cleans((MasmCallConv)a->masm_frame.cc)) {
        pop_bytes = a->masm_frame.param_bytes;
    }

    for (size_t k = a->masm_frame.n_uses; k-- > 0;) {
        const RegDef *r = reg_lookup(a->masm_frame.uses_regs[k]);
        if (r && r->code < 8) {
            uint8_t op = (uint8_t)(0x58 + r->code);
            masm_emit_raw(a, &op, 1);
        } else if (a->bits == 64 && r && r->code >= 8 && r->code < 16) {
            uint8_t op[2] = {0x41, (uint8_t)(0x58 + (r->code - 8))};
            masm_emit_raw(a, op, sizeof op);
        }
    }

    /* mov sp, bp / mov esp, ebp (89 EC) or mov rsp, rbp (48 89 EC); pop bp/ebp/rbp (5D) */
    if (a->bits == 64) {
        const uint8_t epi64[4] = {0x48, 0x89, 0xEC, 0x5D};
        masm_emit_raw(a, epi64, sizeof epi64);
    } else {
        const uint8_t epi[3] = {0x89, 0xEC, 0x5D};
        masm_emit_raw(a, epi, sizeof epi);
    }

    if (pop_bytes > 0) {
        uint8_t ret_imm[3] = {(uint8_t)(a->masm_frame.far ? 0xCA : 0xC2),
                              (uint8_t)(pop_bytes & 0xFF), (uint8_t)((pop_bytes >> 8) & 0xFF)};
        masm_emit_raw(a, ret_imm, sizeof ret_imm);
    } else {
        uint8_t ret_op = (uint8_t)(a->masm_frame.far ? 0xCB : 0xC3);
        masm_emit_raw(a, &ret_op, 1);
    }
    a->seen_stmt = true;
    return true;
}

bool masm_proto_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    const LangTok *h = &s->v[body];
    size_t i = body + 2;
    int far = 0;
    MasmCallConv cc = MASM_CC_DEFAULT;

    bool is_frame = false;
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT && strcasecmp(s->v[i].text, "frame") == 0) {
        is_frame = true;
        i++;
    }
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT) {
        if (strcasecmp(s->v[i].text, "far") == 0) {
            far = 1;
            i++;
        } else if (strcasecmp(s->v[i].text, "near") == 0) {
            far = 0;
            i++;
        }
    }
    if (!is_frame && i < s->n && s->v[i].kind == LANG_TOK_IDENT &&
        strcasecmp(s->v[i].text, "frame") == 0) {
        is_frame = true;
        i++;
    }
    if (i < s->n && s->v[i].kind == LANG_TOK_IDENT) {
        MasmCallConv parsed = parse_callconv(s->v[i].text);
        if (parsed != MASM_CC_DEFAULT) {
            cc = parsed;
            i++;
        }
    }
    if (i < s->n && is_punct(&s->v[i], ",")) {
        i++;
    }

    const char *pnames[32];
    const char *ptypes[32];
    int pelem[32];
    int64_t psizes[32];
    size_t n_params = 0;
    if (i < s->n) {
        if (!parse_param_list(a, s->v, i, s->n, false, pnames, ptypes, pelem, psizes, &n_params)) {
            return false;
        }
    }

    MasmCallConv eff = effective_cc(a, cc);
    int64_t total_pbytes = 0;
    for (size_t k = 0; k < n_params; k++) {
        total_pbytes += align_to_slot(a, psizes[k]);
    }
    MasmProto *pr = proto_upsert(a, h->text);
    pr->far = far;
    pr->cc = (int)eff;
    pr->n_params = n_params;
    pr->param_bytes = total_pbytes;
    for (size_t k = 0; k < n_params; k++) {
        pr->param_widths[k] = pelem[k];
    }
    a->seen_stmt = true;
    return true;
}

static bool invoke_push_arg(Asm *a, const LangTok *v, size_t start, size_t end, int line, int col) {
    if (start < end && v[start].kind == LANG_TOK_IDENT && strcasecmp(v[start].text, "addr") == 0) {
        if (start + 1 >= end) {
            diag_error_c_at("AS282", a->file, v[start].line, v[start].col,
                            "ADDR requires an operand");
            return false;
        }
        const char *reg = a->bits == 32 ? "eax" : "ax";
        LangTok lea_toks[36];
        size_t nt = 0;
        lea_toks[nt++] = (LangTok){LANG_TOK_IDENT, "lea", line, col};
        lea_toks[nt++] = (LangTok){LANG_TOK_IDENT, reg, line, col};
        lea_toks[nt++] = (LangTok){LANG_TOK_PUNCT, ",", line, col};
        for (size_t k = start + 1; k < end && nt < 36; k++) {
            lea_toks[nt++] = v[k];
        }
        if (!asm_encode_synthetic(a, lea_toks, nt, line, col)) {
            return false;
        }
        LangTok push_toks[2] = {
            {LANG_TOK_IDENT, "push", line, col},
            {LANG_TOK_IDENT, reg, line, col},
        };
        return asm_encode_synthetic(a, push_toks, 2, line, col);
    }

    LangTok push_toks[36];
    size_t nt = 0;
    push_toks[nt++] = (LangTok){LANG_TOK_IDENT, "push", line, col};
    for (size_t k = start; k < end && nt < 36; k++) {
        push_toks[nt++] = v[k];
    }
    return asm_encode_synthetic(a, push_toks, nt, line, col);
}

bool masm_invoke_stmt(Asm *a, const LangIrStmt *s, size_t body) {
    masm_ensure_prologue(a);
    size_t i = body + 1;
    if (i >= s->n || s->v[i].kind != LANG_TOK_IDENT) {
        diag_error_c_at("AS282", a->file, s->v[body].line, s->v[body].col,
                        "INVOKE requires a procedure target");
        return false;
    }
    const LangTok *target = &s->v[i];
    const MasmProto *pr = proto_find(a, target->text);

    size_t arg_starts[32];
    size_t arg_ends[32];
    size_t n_args = 0;
    size_t p = i + 1;
    if (p < s->n) {
        if (!is_punct(&s->v[p], ",")) {
            diag_error_c_at("AS282", a->file, s->v[p].line, s->v[p].col,
                            "expected ',' after INVOKE target");
            return false;
        }
        p++;
        while (p < s->n) {
            size_t end = p;
            while (end < s->n && !is_punct(&s->v[end], ",")) {
                end++;
            }
            if (end == p || n_args >= 32) {
                diag_error_c_at("AS282", a->file, s->v[p].line, s->v[p].col,
                                "invalid INVOKE argument");
                return false;
            }
            arg_starts[n_args] = p;
            arg_ends[n_args] = end;
            n_args++;
            p = (end < s->n) ? end + 1 : s->n;
        }
    }

    if (pr && n_args != pr->n_params) {
        diag_error_c_at("AS282", a->file, target->line, target->col,
                        "INVOKE argument count mismatch");
        return false;
    }

    MasmCallConv cc = pr ? (MasmCallConv)pr->cc : effective_cc(a, MASM_CC_DEFAULT);
    if (cc_is_ltr(cc)) {
        for (size_t k = 0; k < n_args; k++) {
            if (!invoke_push_arg(a, s->v, arg_starts[k], arg_ends[k], s->line, s->col)) {
                return false;
            }
        }
    } else {
        for (size_t k = n_args; k-- > 0;) {
            if (!invoke_push_arg(a, s->v, arg_starts[k], arg_ends[k], s->line, s->col)) {
                return false;
            }
        }
    }

    LangTok call_toks[2] = {
        {LANG_TOK_IDENT, "call", s->line, s->col},
        *target,
    };
    if (!asm_encode_synthetic(a, call_toks, 2, s->line, s->col)) {
        return false;
    }

    int64_t clean_bytes = pr ? pr->param_bytes : (int64_t)(n_args * (a->bits == 32 ? 4 : 2));
    if (!cc_callee_cleans(cc) && clean_bytes > 0) {
        char numbuf[32];
        snprintf(numbuf, sizeof numbuf, "%lld", (long long)clean_bytes);
        LangTok add_toks[4] = {
            {LANG_TOK_IDENT, "add", s->line, s->col},
            {LANG_TOK_IDENT, a->bits == 32 ? "esp" : "sp", s->line, s->col},
            {LANG_TOK_PUNCT, ",", s->line, s->col},
            {LANG_TOK_NUMBER, numbuf, s->line, s->col},
        };
        if (!asm_encode_synthetic(a, add_toks, 4, s->line, s->col)) {
            return false;
        }
    }

    a->seen_stmt = true;
    return true;
}

bool masm_seh_stmt(Asm *a, const LangIrStmt *s, size_t body, bool *handled) {
    *handled = false;
    const LangTok *h = &s->v[body];
    const char *w = h->text;
    if (h->kind != LANG_TOK_IDENT || w[0] != '.') {
        return true;
    }
    bool is_pushreg = strcasecmp(w, ".pushreg") == 0;
    bool is_alloc = strcasecmp(w, ".allocstack") == 0;
    bool is_save = strcasecmp(w, ".savereg") == 0;
    bool is_setframe = strcasecmp(w, ".setframe") == 0;
    bool is_endprolog = strcasecmp(w, ".endprolog") == 0;
    if (!is_pushreg && !is_alloc && !is_save && !is_setframe && !is_endprolog) {
        return true;
    }
    *handled = true;
    if (!a->masm || !a->masm_frame.active || !a->masm_frame.is_seh_frame) {
        diag_error_c_at("AS282", a->file, h->line, h->col, "%s requires PROC FRAME", w);
        return false;
    }
    uint32_t cur_code_off = (uint32_t)(a->pass == 2 ? a->secs[a->masm_frame.seh_code_sec].bytes.len
                                                    : a->secs[a->masm_frame.seh_code_sec].size);
    uint32_t prolog_diff = cur_code_off >= a->masm_frame.seh_begin_off
                               ? (cur_code_off - a->masm_frame.seh_begin_off)
                               : 0;
    uint8_t prolog_off = prolog_diff > 255 ? 255 : (uint8_t)prolog_diff;

    if (is_pushreg) {
        if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".PUSHREG requires a register");
            return false;
        }
        const RegDef *r = reg_lookup(s->v[body + 1].text);
        if (!r || r->width != 8) {
            diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                            ".PUSHREG requires a 64-bit register");
            return false;
        }
        if (a->masm_frame.n_seh_codes + 2 <= sizeof a->masm_frame.seh_codes) {
            a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
            a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                (uint8_t)((r->code << 4) | 0); /* UWOP_PUSH_NONVOL = 0 */
        }
    } else if (is_alloc) {
        if (body + 1 >= s->n) {
            diag_error_c_at("AS282", a->file, h->line, h->col, ".ALLOCSTACK requires a size");
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
            return false;
        }
        int64_t sz = 0;
        bool oks = asm_eval(a, e, &sz, REF_ACC_ADDR);
        lang_expr_free(e);
        if (!oks || sz <= 0 || (sz & 7) != 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col,
                            ".ALLOCSTACK size must be a positive multiple of 8");
            return false;
        }
        if (sz <= 128) {
            if (a->masm_frame.n_seh_codes + 2 <= sizeof a->masm_frame.seh_codes) {
                uint8_t info = (uint8_t)((sz / 8) - 1);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                    (uint8_t)((info << 4) | 2); /* UWOP_ALLOC_SMALL = 2 */
            }
        } else if ((uint64_t)sz / 8 <= 0xFFFFull) {
            if (a->masm_frame.n_seh_codes + 4 <= sizeof a->masm_frame.seh_codes) {
                uint16_t units = (uint16_t)(sz / 8);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                    1; /* UWOP_ALLOC_LARGE, info=0 */
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(units & 0xFF);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(units >> 8);
            }
        } else if ((uint64_t)sz <= 0xFFFFFFFFull) {
            if (a->masm_frame.n_seh_codes + 6 <= sizeof a->masm_frame.seh_codes) {
                uint32_t u32 = (uint32_t)sz;
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                    (uint8_t)((1 << 4) | 1); /* UWOP_ALLOC_LARGE, info=1 */
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(u32 & 0xFF);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)((u32 >> 8) & 0xFF);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                    (uint8_t)((u32 >> 16) & 0xFF);
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                    (uint8_t)((u32 >> 24) & 0xFF);
            }
        }
    } else if (is_save || is_setframe) {
        size_t comma = body + 2;
        if (body + 3 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT ||
            s->v[comma].kind != LANG_TOK_PUNCT || strcmp(s->v[comma].text, ",") != 0) {
            diag_error_c_at("AS282", a->file, h->line, h->col, "%s requires <reg>, <offset>", w);
            return false;
        }
        const RegDef *r = reg_lookup(s->v[body + 1].text);
        if (!r || r->width != 8) {
            diag_error_c_at("AS282", a->file, s->v[body + 1].line, s->v[body + 1].col,
                            "%s requires a 64-bit register", w);
            return false;
        }
        LangExpr *e = NULL;
        if (!asm_parse_expr(a, s->v + comma + 1, s->n - comma - 1, &e)) {
            return false;
        }
        int64_t off = 0;
        bool oks = asm_eval(a, e, &off, REF_ACC_ADDR);
        lang_expr_free(e);
        if (is_save) {
            if (!oks || off < 0 || (off & 7) != 0) {
                diag_error_c_at("AS282", a->file, h->line, h->col,
                                ".SAVEREG offset must be a non-negative multiple of 8");
                return false;
            }
            if ((uint64_t)off / 8 <= 0xFFFFull) {
                if (a->masm_frame.n_seh_codes + 4 <= sizeof a->masm_frame.seh_codes) {
                    uint16_t units = (uint16_t)(off / 8);
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                        (uint8_t)((r->code << 4) | 4); /* UWOP_SAVE_NONVOL = 4 */
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(units & 0xFF);
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(units >> 8);
                }
            } else if ((uint64_t)off <= 0xFFFFFFFFull) {
                if (a->masm_frame.n_seh_codes + 6 <= sizeof a->masm_frame.seh_codes) {
                    uint32_t u32 = (uint32_t)off;
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                        (uint8_t)((r->code << 4) | 5); /* UWOP_SAVE_NONVOL_FAR = 5 */
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = (uint8_t)(u32 & 0xFF);
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                        (uint8_t)((u32 >> 8) & 0xFF);
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                        (uint8_t)((u32 >> 16) & 0xFF);
                    a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] =
                        (uint8_t)((u32 >> 24) & 0xFF);
                }
            }
        } else {
            if (!oks || off < 0 || off > 240 || (off & 15) != 0) {
                diag_error_c_at("AS282", a->file, h->line, h->col,
                                ".SETFRAME offset must be 0..240 and a multiple of 16");
                return false;
            }
            a->masm_frame.seh_frame_reg = (uint8_t)(r->code & 0x0F);
            a->masm_frame.seh_frame_off = (uint8_t)((off / 16) & 0x0F);
            if (a->masm_frame.n_seh_codes + 2 <= sizeof a->masm_frame.seh_codes) {
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = prolog_off;
                a->masm_frame.seh_codes[a->masm_frame.n_seh_codes++] = 3; /* UWOP_SET_FPREG = 3 */
            }
        }
    } else if (is_endprolog) {
        a->masm_frame.seh_prolog_done = true;
        if (a->format == LANG_FMT_WIN64) {
            int saved = a->cur;
            uint8_t prolog_len = prolog_off;
            int xsec = sec_ensure(a, ".xdata");
            a->cur = xsec;
            uint32_t xoff = (uint32_t)(a->pass == 2 ? a->secs[xsec].bytes.len : a->secs[xsec].size);
            uint8_t ncodes = (uint8_t)(a->masm_frame.n_seh_codes / 2);
            uint8_t frame_byte =
                (uint8_t)((a->masm_frame.seh_frame_off << 4) | a->masm_frame.seh_frame_reg);
            uint8_t hdr[4] = {1, prolog_len, ncodes, frame_byte};
            masm_emit_raw(a, hdr, 4);
            if (a->masm_frame.n_seh_codes > 0) {
                masm_emit_raw(a, a->masm_frame.seh_codes, a->masm_frame.n_seh_codes);
            }
            if ((ncodes & 1) != 0) {
                uint8_t pad[2] = {0, 0};
                masm_emit_raw(a, pad, 2);
            }
            int psec = sec_ensure(a, ".pdata");
            a->cur = psec;
            uint32_t poff = (uint32_t)(a->pass == 2 ? a->secs[psec].bytes.len : a->secs[psec].size);
            uint8_t rf[12] = {0};
            masm_emit_raw(a, rf, sizeof rf);
            a->masm_frame.seh_xdata_sec = xsec;
            a->masm_frame.seh_xdata_off = xoff;
            a->masm_frame.seh_pdata_sec = psec;
            a->masm_frame.seh_pdata_off = poff;
            a->masm_frame.seh_has_pdata = true;
            a->cur = saved;
        }
    }
    a->seen_stmt = true;
    return true;
}
