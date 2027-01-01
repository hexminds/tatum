/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Minimum-ISA audit report (TC-531 / ADR-0311).
 *
 * Collector: hooked into the assembler's pass 2 only — one record per
 * emitting statement from the definitive encode round (relaxation rounds
 * re-encode; pass 2 re-encodes every statement exactly once). A data-row win
 * records the gate union the cpu gate actually enforces (form feat | def
 * feat, ADR-0311 D2); every hand-written encoder family lands in the
 * no-data-row bucket with no ISA keys attributed (undecided-bucket rule).
 *
 * Aggregation: ISA union -> subset-minimal covering [cpu] profiles via the
 * generated closures (pure superset query) -> --target-cpu violations in
 * source order. The report block layout is a public contract (INV-07),
 * Golden-pinned by tests/cli/audit_e2e.py.
 *
 * Aggregation and report rendering live here (tatum_asm layer); the CLI
 * driver that mirrors tatum_embed_assemble's in-memory pipeline lives in
 * isa_audit_cmd.c (tatum executable layer). */

#include "isa_audit.h"

#include "diag.h"
#include "lang_lexer.h"
#include "lang_run.h"
#include "preproc_internal.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

/* ---------------- collector ---------------- */

typedef struct {
    CpuFeat gate;   /* gated bucket: form|def union; hand bucket: zero */
    int hand;       /* 1 = no-data-row bucket */
    const char *mn; /* strdup'd */
    char *text;     /* strdup'd rebuilt statement text (may be truncated) */
    int line;
    int col;
} IsaAuditRec;

struct IsaAuditCollector {
    IsaAuditRec *v;
    size_t n, cap;
    CpuFeat pend_gate;
    int pend_set;
};

IsaAuditCollector *isa_audit_new(void) {
    return (IsaAuditCollector *)calloc(1, sizeof(IsaAuditCollector));
}

void isa_audit_free(IsaAuditCollector *c) {
    if (!c) {
        return;
    }
    for (size_t i = 0; i < c->n; i++) {
        free((void *)c->v[i].mn);
        free(c->v[i].text);
    }
    free(c->v);
    free(c);
}

void isa_audit_begin(IsaAuditCollector *c) {
    if (!c) {
        return;
    }
    c->pend_gate = cpu_feat_zero();
    c->pend_set = 0;
}

void isa_audit_note_gate(IsaAuditCollector *c, CpuFeat form_feat, CpuFeat def_feat) {
    if (!c) {
        return;
    }
    for (unsigned i = 0; i < CPU_FEAT_WORDS; i++) {
        c->pend_gate.w[i] |= form_feat.w[i] | def_feat.w[i];
    }
    c->pend_set = 1;
}

/* Max length of one rebuilt statement text; longer statements are truncated
 * deterministically with an ellipsis marker. */
#define AUDIT_TEXT_CAP 200

static void tok_join(SBuf *b, const LangTok *v, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const char *x = v[i].text ? v[i].text : "";
        char c0 = x[0];
        bool glue = (c0 == ',' || c0 == ']' || c0 == ':');
        if (i > 0 && !glue) {
            char prev = v[i - 1].text ? v[i - 1].text[0] : '\0';
            if (prev != '[' && prev != ':') {
                sbuf_putc(b, ' ');
            }
        }
        sbuf_puts(b, x);
        if (b->len > (size_t)AUDIT_TEXT_CAP) {
            break;
        }
    }
}

void isa_audit_commit(IsaAuditCollector *c, const char *mn, int line, int col, const LangTok *v,
                      size_t n) {
    if (!c) {
        return;
    }
    SBuf b;
    sbuf_init(&b);
    tok_join(&b, v, n);
    size_t tlen = b.len > (size_t)AUDIT_TEXT_CAP ? (size_t)AUDIT_TEXT_CAP : b.len;

    if (c->n == c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 64;
        IsaAuditRec *nv = (IsaAuditRec *)realloc(c->v, ncap * sizeof(*nv));
        if (!nv) {
            diag_oom();
            sbuf_free(&b);
            return;
        }
        c->v = nv;
        c->cap = ncap;
    }
    IsaAuditRec *r = &c->v[c->n++];
    memset(r, 0, sizeof(*r));
    r->gate = c->pend_set ? c->pend_gate : cpu_feat_zero();
    r->hand = c->pend_set ? 0 : 1;
    r->mn = strdup(mn ? mn : "");
    r->text = (char *)malloc(tlen + 1);
    if (r->text) {
        memcpy(r->text, b.data ? b.data : "", tlen);
        r->text[tlen] = '\0';
    }
    r->line = line;
    r->col = col;
    sbuf_free(&b);
    if (!r->mn || !r->text) {
        diag_oom();
    }
}

/* ---------------- aggregation helpers ---------------- */

/* Append the display names of all bits set in f, ascending, comma-separated. */
static void feat_names_join(SBuf *b, CpuFeat f) {
    bool first = true;
    for (unsigned bit = 0; bit < CPU_FEAT_BITS; bit++) {
        if (!(f.w[bit / 64] & (1ull << (bit % 64)))) {
            continue;
        }
        const char *name = cpu_feat_name_at(bit);
        if (!name) {
            continue;
        }
        if (!first) {
            sbuf_puts(b, ", ");
        }
        sbuf_puts(b, name);
        first = false;
    }
}

static bool feat_strict_subset(CpuFeat small, CpuFeat big) {
    return cpu_feat_contains(big, small) && !cpu_feat_contains(small, big);
}

/* Subset-minimal covering profiles: candidates are models whose closure
 * contains `need`; drop candidates dominated by a strictly smaller closure;
 * keep one representative per distinct closure (first table row) and sort
 * the names ascending. Returns a malloc'd comma-joined string ("none" when
 * no candidate), owned by the caller. */
static char *min_profiles(CpuFeat need) {
    size_t n_models = cpu_model_count();
    const CpuDef **keep = (const CpuDef **)malloc((n_models ? n_models : 1) * sizeof(*keep));
    if (!keep) {
        diag_oom();
        return NULL;
    }
    size_t n_keep = 0;
    for (size_t i = 0; i < n_models; i++) {
        const CpuDef *m = cpu_model_at(i);
        if (!cpu_feat_contains(m->feat, need)) {
            continue;
        }
        bool dominated = false;
        for (size_t j = 0; j < n_models && !dominated; j++) {
            const CpuDef *o = cpu_model_at(j);
            if (o == m || !cpu_feat_contains(o->feat, need)) {
                continue;
            }
            if (feat_strict_subset(o->feat, m->feat)) {
                dominated = true;
            }
        }
        if (!dominated) {
            keep[n_keep++] = m;
        }
    }
    /* One representative per distinct closure: the first table row wins. */
    const CpuDef **rep = (const CpuDef **)malloc((n_keep ? n_keep : 1) * sizeof(*rep));
    size_t n_rep = 0;
    if (rep) {
        for (size_t i = 0; i < n_keep; i++) {
            bool seen = false;
            for (size_t j = 0; j < n_rep; j++) {
                if (cpu_feat_eq(keep[i]->feat, rep[j]->feat)) {
                    seen = true;
                    break;
                }
            }
            if (!seen) {
                rep[n_rep++] = keep[i];
            }
        }
    }
    /* Selection sort by name — n_rep is small (a handful of rows). */
    for (size_t i = 0; i + 1 < n_rep; i++) {
        size_t best = i;
        for (size_t j = i + 1; j < n_rep; j++) {
            if (strcmp(rep[j]->name, rep[best]->name) < 0) {
                best = j;
            }
        }
        const CpuDef *t = rep[i];
        rep[i] = rep[best];
        rep[best] = t;
    }
    SBuf b;
    sbuf_init(&b);
    if (n_rep == 0) {
        sbuf_puts(&b, "none");
    } else {
        for (size_t i = 0; i < n_rep; i++) {
            if (i > 0) {
                sbuf_puts(&b, ", ");
            }
            sbuf_puts(&b, rep[i]->name);
        }
    }
    free(keep);
    free(rep);
    char *out = (char *)malloc(b.len + 1);
    if (out && b.data) {
        memcpy(out, b.data, b.len);
    }
    if (out) {
        out[b.len] = '\0';
    }
    sbuf_free(&b);
    if (!out) {
        diag_oom();
    }
    return out;
}

/* ---------------- report ---------------- */

void isa_audit_render(FILE *out, const IsaAuditCollector *c, const char *source_name,
                      const CpuDef *target) {
    size_t gated = 0, hand = 0;
    CpuFeat uni = cpu_feat_zero();
    for (size_t i = 0; i < c->n; i++) {
        if (c->v[i].hand) {
            hand++;
        } else {
            gated++;
            for (unsigned w = 0; w < CPU_FEAT_WORDS; w++) {
                uni.w[w] |= c->v[i].gate.w[w];
            }
        }
    }
    fprintf(out, "%-13s%s\n", "source:", source_name);
    fprintf(out, "%-13s%zu gated, %zu no-data-row\n", "statements:", gated, hand);

    SBuf b;
    sbuf_init(&b);
    if (cpu_feat_is_zero(uni)) {
        sbuf_puts(&b, "none");
    } else {
        feat_names_join(&b, uni);
    }
    fprintf(out, "%-13s%s\n", "isa:", b.data ? b.data : "");
    sbuf_free(&b);

    char *mins = min_profiles(uni);
    fprintf(out, "%-13s%s\n", "min-profile:", mins ? mins : "");
    free(mins);

    if (!target) {
        return;
    }
    size_t violations = 0;
    for (size_t i = 0; i < c->n; i++) {
        if (!c->v[i].hand && !cpu_feat_contains(target->feat, c->v[i].gate)) {
            violations++;
        }
    }
    fprintf(out, "%-13s%s (%zu violations)\n", "target:", target->name, violations);
    for (size_t i = 0; i < c->n; i++) {
        const IsaAuditRec *r = &c->v[i];
        if (r->hand || cpu_feat_contains(target->feat, r->gate)) {
            continue;
        }
        CpuFeat missing = r->gate;
        for (unsigned w = 0; w < CPU_FEAT_WORDS; w++) {
            missing.w[w] &= ~target->feat.w[w];
        }
        sbuf_init(&b);
        feat_names_join(&b, missing);
        fprintf(out, "%-13sline %d: %s — requires %s\n", "violation:", r->line,
                r->text && r->text[0] ? r->text : r->mn, b.data ? b.data : "");
        sbuf_free(&b);
    }
}
