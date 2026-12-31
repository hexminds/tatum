/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* pipeline.c: top-level dialect/mode orchestration and public tatum_run_* API (TC-442).
 *
 * Bridges tatum_preproc (text expansion) and tatum_asm (language/assembler pipeline)
 * so tatum_preproc has zero dependency on tatum_asm. */

#include "tatum/tatum.h"

#include "compat.h"
#include "diag.h"
#include "lang_asm.h"
#include "lang_run.h"
#include "outfile.h"
#include "pragma.h"
#include "preproc_internal.h"
#include "strutil.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void tatum_options_init(TatumOptions *opt) {
    if (!opt) {
        return;
    }
    memset(opt, 0, sizeof *opt);
    opt->struct_size = sizeof(TatumOptions);
    opt->output.emit_doc = -1;
}

/* Validate and normalize caller-supplied TatumOptions (ADR-0269 / TC-444).
 * Returns false on forward-version mismatch (struct_size > sizeof(TatumOptions)). */
static bool normalize_options(const TatumOptions *opt, TatumOptions *out) {
    tatum_options_init(out);
    if (!opt) {
        return true;
    }
    if (opt->struct_size == 0) {
        *out = *opt;
        out->struct_size = sizeof(TatumOptions);
        return true;
    }
    if (opt->struct_size > sizeof(TatumOptions)) {
        return false;
    }
    memcpy(out, opt, opt->struct_size);
    out->struct_size = sizeof(TatumOptions);
    return true;
}

static int run_stream(FILE *in, const char *input_name, const char *output,
                      const TatumOptions *opt) {
    return preproc_run_stream_into(in, input_name, output, NULL, NULL, opt, 3, NULL,
                                   lang_incbin_resolve);
}

/* Two-stage pipeline (ADR-0071 D3): preprocess into memory SBuf, then assemble. */
static int run_pipeline(FILE *in, const char *input_name, const char *output,
                        const TatumOptions *opt) {
    TatumOptions pp_opt = *opt;
    pp_opt.mode = TATUM_MODE_PREPROCESS;
    pp_opt.preproc.emit_line_markers = 1;
    pp_opt.output.list_file = NULL;
    pp_opt.output.emit_dependencies = 0;
    pp_opt.output.emit_asm = 0;
    pp_opt.output.dump_tokens = 0;

    TatumPragmas pragmas = {0};

    SBuf mid;
    sbuf_init(&mid);
    int rc = preproc_run_stream_into(in, input_name, NULL, NULL, &mid, &pp_opt, 2, &pragmas,
                                     lang_incbin_resolve);
    if (rc != 0) {
        sbuf_free(&mid);
        return rc;
    }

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

static Diag *bind_diag(const TatumOptions *opt, Diag *d) {
    int max_errors = opt ? opt->diag.max_errors : 0;
    DiagSuppressStatus bad = DIAG_SUPPRESS_OK;
    const char *bad_spec = NULL;
    DiagWarnStatus bad_warn = DIAG_WARN_OK;
    const char *bad_warn_spec = NULL;

    diag_init(d, opt ? (DiagSink)opt->diag.sink : NULL, opt ? opt->diag.user : NULL);

    if (opt && opt->diag.suppress) {
        for (int i = 0; i < opt->diag.n_suppress; i++) {
            DiagSuppressStatus st = diag_add_suppress(d, opt->diag.suppress[i]);
            if (st != DIAG_SUPPRESS_OK && bad == DIAG_SUPPRESS_OK) {
                bad = st;
                bad_spec = opt->diag.suppress[i];
            }
        }
    }

    if (opt && opt->diag.warn_error) {
        diag_set_warn_error_all(d, 1);
    }
    if (opt && opt->diag.warn_error_specs) {
        for (int i = 0; i < opt->diag.n_warn_error_specs; i++) {
            const char *spec = opt->diag.warn_error_specs[i];
            int demote = spec && spec[0] == '-';
            DiagWarnStatus st = diag_add_warn_op(d, demote ? spec + 1 : spec, demote ? 0 : 1);
            if (st != DIAG_WARN_OK && bad_warn == DIAG_WARN_OK) {
                bad_warn = st;
                bad_warn_spec = spec;
            }
        }
    }

    Diag *prev;
    bool lang_path =
        !opt || opt->syntax == TATUM_SYNTAX_TATUM || opt->mode != TATUM_MODE_PREPROCESS;
    if (!lang_path) {
        prev = diag_bind(d);
    } else {
        if (max_errors == 0) {
            max_errors = TATUM_DEFAULT_MAX_ERRORS;
        } else if (max_errors < 0) {
            max_errors = 0;
        }
        diag_set_max_errors(d, max_errors);
        prev = diag_bind(d);
    }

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

static void finish_diag(Diag *prev, const TatumOptions *opt) {
    if (opt && opt->diag.show_suppressed) {
        diag_report_suppressed();
    }
    diag_unbind(prev);
}

/* ADR-0260 D5: select execution path by mode + syntax. */
static int dispatch_run(FILE *in, const char *input_name, const char *output,
                        const TatumOptions *opt) {
    int mode = opt ? opt->mode : TATUM_MODE_ASSEMBLE;
    int syntax = opt ? opt->syntax : TATUM_SYNTAX_TATUM;
    if (syntax == TATUM_SYNTAX_TATUM) {
        if (mode == TATUM_MODE_PREPROCESS) {
            TatumOptions eopt = *opt;
            eopt.output.emit_asm = 1;
            return lang_run_stream(in, input_name, output, &eopt, NULL);
        }
        return lang_run_stream(in, input_name, output, opt, NULL);
    }
    if (mode == TATUM_MODE_PREPROCESS) {
        return run_stream(in, input_name, output, opt);
    }
    if (mode == TATUM_MODE_ASSEMBLE_NO_PREPROC) {
        return lang_run_stream(in, input_name, output, opt, NULL);
    }
    if (opt && opt->output.emit_dependencies) {
        return run_stream(in, input_name, output, opt);
    }
    return run_pipeline(in, input_name, output, opt);
}

int tatum_run_file(const char *input, const char *output, const TatumOptions *opt) {
    TatumOptions norm;
    if (!normalize_options(opt, &norm)) {
        diag_error_c("CL011", NULL, 0, "unsupported TatumOptions struct_size %zu (expected <= %zu)",
                     opt->struct_size, sizeof(TatumOptions));
        return 1;
    }
    Diag diag;
    Diag *prev = bind_diag(&norm, &diag);
    if (input && output && outfile_same(input, output)) {
        diag_error_c("CL010", NULL, 0, "input and output are the same file '%s'", output);
        finish_diag(prev, &norm);
        return 1;
    }
    FILE *in = fopen_utf8(input, "r");
    if (!in) {
        diag_error_c("IO006", NULL, 0, "cannot open input file '%s'", input);
        finish_diag(prev, &norm);
        return 1;
    }
    int rc = dispatch_run(in, input, output, &norm);
    fclose(in);
    finish_diag(prev, &norm);
    return rc;
}

int tatum_run_stream(FILE *input, const char *input_name, const char *output,
                     const TatumOptions *opt) {
    TatumOptions norm;
    if (!normalize_options(opt, &norm)) {
        diag_error_c("CL011", NULL, 0, "unsupported TatumOptions struct_size %zu (expected <= %zu)",
                     opt->struct_size, sizeof(TatumOptions));
        return 1;
    }
    Diag diag;
    Diag *prev = bind_diag(&norm, &diag);
    const char *name = input_name ? input_name : "<stdin>";
    int rc = dispatch_run(input, name, output, &norm);
    finish_diag(prev, &norm);
    return rc;
}
