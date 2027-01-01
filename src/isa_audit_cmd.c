/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* `--report-isa` CLI driver (TC-531 / ADR-0311).
 *
 * Mirrors tatum_embed_assemble's in-memory pipeline (optional text
 * preprocessor for nasm/masm/asm86, then lang_run_image_opts) without
 * touching the public embedding API (ADR-0311 §3). Report-only: never
 * writes an output file. The collector, aggregation and report rendering
 * live in isa_audit.c (tatum_asm layer). */

#include "isa_audit.h"

#include "diag.h"
#include "lang_run.h"
#include "preproc_internal.h"
#include "strutil.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const TatumTheme *theme;
    int enabled;
} AuditDiagCtx;

static void audit_diag_sink(void *user, int level, const char *code, const char *file, int line,
                            int col, const char *message) {
    AuditDiagCtx *ctx = (AuditDiagCtx *)user;
    diag_render_default(stderr, ctx ? ctx->theme : NULL, ctx ? ctx->enabled : 0, level, code, file,
                        line, col, message);
}

/* Read the whole input into a NUL-terminated buffer ('-' = stdin). Returns
 * NULL on I/O failure or when the caller's max_input_bytes cap is exceeded
 * (diagnostic already reported). Same codes and wording as the assemble-mode
 * reader (lang_run.c) so error paths stay consistent across modes. */
static char *read_input(const char *input, const TatumOptions *opt, size_t *out_len) {
    FILE *f = strcmp(input, "-") == 0 ? stdin : fopen(input, "rb");
    if (!f) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", input);
        return NULL;
    }
    size_t cap = 1 << 16, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) {
        diag_oom();
        if (f != stdin) {
            fclose(f);
        }
        return NULL;
    }
    for (;;) {
        if (len + 4096 + 1 > cap) {
            cap *= 2;
            char *nb = (char *)realloc(buf, cap);
            if (!nb) {
                diag_oom();
                free(buf);
                if (f != stdin) {
                    fclose(f);
                }
                return NULL;
            }
            buf = nb;
        }
        size_t got = fread(buf + len, 1, 4096, f);
        len += got;
        if (opt && opt->preproc.max_input_bytes > 0 &&
            (unsigned long long)len > opt->preproc.max_input_bytes) {
            diag_error_c("IO008", input, 0,
                         "input file exceeds --max-input-bytes limit (%llu bytes)",
                         opt->preproc.max_input_bytes);
            free(buf);
            if (f != stdin) {
                fclose(f);
            }
            return NULL;
        }
        if (got < 4096) {
            break;
        }
    }
    if (ferror(f)) {
        diag_error_c("IO005", NULL, 0, "cannot read input file '%s'", input);
        free(buf);
        if (f != stdin) {
            fclose(f);
        }
        return NULL;
    }
    if (f != stdin) {
        fclose(f);
    }
    buf[len] = '\0';
    *out_len = len;
    return buf;
}

int isa_audit_run(const char *input, const char *target_cpu, const TatumOptions *opt,
                  const TatumTheme *theme, int color_err, FILE *out) {
    if (!input || !opt || !out) {
        return 2;
    }
    const CpuDef *target = NULL;
    if (target_cpu) {
        target = cpu_lookup(target_cpu);
        if (!target) {
            diag_tool_error_c("CL031", "unknown --target-cpu '%s'", target_cpu);
            return 2;
        }
    }

    AuditDiagCtx dctx = {theme, color_err};
    Diag d;
    diag_init(&d, audit_diag_sink, &dctx);
    Diag *prev_diag = diag_bind(&d);
    int errs0 = diag_error_count();

    size_t src_len = 0;
    char *src = read_input(input, opt, &src_len);
    if (!src) {
        diag_unbind(prev_diag);
        return 2;
    }
    const char *src_name = strcmp(input, "-") == 0 ? "<stdin>" : input;

    /* Audit assembly is in-memory flat-binary (lang_run_image_opts pins
     * TATUM_FORMAT_BIN); no output file, listing or dependencies are ever
     * written (ADR-0311 D1). */
    TatumOptions topt = *opt;
    topt.mode = TATUM_MODE_ASSEMBLE;
    topt.output.format = TATUM_FORMAT_BIN;
    topt.output.list_file = NULL;
    topt.output.emit_dependencies = 0;
    topt.output.emit_dep_file = 0;
    topt.output.dep_file = NULL;
    topt.output.dep_target = NULL;
    topt.output.emit_asm = 0;
    topt.output.dump_tokens = 0;
    topt.output.emit_doc = -1;

    IsaAuditCollector *coll = isa_audit_new();
    SBuf bytes;
    sbuf_init(&bytes);
    LangRunMappedSpan *mapped = NULL;
    size_t n_mapped = 0;
    bool ok = false;

    if (topt.syntax == TATUM_SYNTAX_TATUM) {
        ok = lang_run_image_opts(src_name, src, &topt, NULL, 0, &bytes, &mapped, &n_mapped, coll);
    } else {
        TatumOptions pp_opt = topt;
        pp_opt.mode = TATUM_MODE_PREPROCESS;
        pp_opt.preproc.emit_line_markers = 1;
        TatumPragmas pragmas;
        memset(&pragmas, 0, sizeof(pragmas));
        SBuf mid;
        sbuf_init(&mid);
        int prc = preproc_run_mem_into(src, src_name, &mid, &pp_opt, 0, &pragmas);
        if (prc == 0) {
            ok = lang_run_image_opts(src_name, mid.data ? mid.data : "", &topt, &pragmas, 0, &bytes,
                                     &mapped, &n_mapped, coll);
        }
        for (size_t i = 0; i < pragmas.n_deps; i++) {
            free(pragmas.deps[i]);
        }
        free(pragmas.deps);
        sbuf_free(&mid);
    }

    diag_unbind(prev_diag);
    free(mapped);
    sbuf_free(&bytes);
    free(src);

    int rc;
    if (ok && diag_error_count() == errs0) {
        isa_audit_render(out, coll, strcmp(input, "-") == 0 ? "<stdin>" : input, target);
        rc = 0;
    } else {
        rc = 2;
    }
    isa_audit_free(coll);
    return rc;
}
