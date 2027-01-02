/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Headless C11 embedding API (Phase 1, ADR-0281 / TC-475).
 *
 * Thin adapter over the layered libraries (tatum_pipeline -> tatum_preproc +
 * tatum_asm -> tatum_util). Pure C11: in-memory assembly, disassembly and
 * offline flat-memory interpretation. Never writes to stderr on the API
 * contract (every call binds a non-NULL Diag sink). */

#include "tatum/tatum_embed.h"

#include "diag.h"
#include "exec.h"
#include "lang_cpu_tables.h"
#include "lang_disasm.h"
#include "lang_run.h"
#include "preproc_internal.h"
#include "strutil.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EMBED_SA_GLUE_(a, b) a##b
#define EMBED_SA_GLUE(a, b) EMBED_SA_GLUE_(a, b)
#define EMBED_STATIC_ASSERT(cond)                                                                  \
    typedef char EMBED_SA_GLUE(embed_static_assert_, __LINE__)[(cond) ? 1 : -1]

EMBED_STATIC_ASSERT(TATUM_EMBED_DISASM_OK == LANG_DISASM_OK);
EMBED_STATIC_ASSERT(TATUM_EMBED_DISASM_UNKNOWN == LANG_DISASM_UNKNOWN);
EMBED_STATIC_ASSERT(TATUM_EMBED_DISASM_TRUNCATED == LANG_DISASM_TRUNCATED);
EMBED_STATIC_ASSERT(TATUM_EMBED_DISASM_PREFIX_ONLY == LANG_DISASM_PREFIX_ONLY);
EMBED_STATIC_ASSERT(TATUM_EMBED_DISASM_UNENCODABLE == LANG_DISASM_UNENCODABLE);

EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_MAX_FIELDS == LANG_DISASM_ANAT_MAX_FIELDS);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_LEGACY_PREFIX == LANG_DISASM_ANAT_LEGACY_PREFIX);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_REX == LANG_DISASM_ANAT_REX);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_REX2 == LANG_DISASM_ANAT_REX2);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_VEX == LANG_DISASM_ANAT_VEX);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_EVEX == LANG_DISASM_ANAT_EVEX);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_XOP == LANG_DISASM_ANAT_XOP);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_OPCODE == LANG_DISASM_ANAT_OPCODE);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_MODRM == LANG_DISASM_ANAT_MODRM);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_SIB == LANG_DISASM_ANAT_SIB);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_DISP == LANG_DISASM_ANAT_DISP);
EMBED_STATIC_ASSERT(TATUM_EMBED_ANAT_IMM == LANG_DISASM_ANAT_IMM);

EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_OK == EXEC_OK);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_UNSUPPORTED == EXEC_ERR_UNSUPPORTED);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_TRUNCATED == EXEC_ERR_TRUNCATED);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_BITS == EXEC_ERR_BITS);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_HALTED == EXEC_ERR_HALTED);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_MEM_RANGE == EXEC_ERR_MEM_RANGE);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_UD == EXEC_ERR_UD);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_IRQ_MASKED == EXEC_ERR_IRQ_MASKED);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_FAULT == EXEC_ERR_FAULT);
EMBED_STATIC_ASSERT(TATUM_EMBED_EXEC_DIVIDE == EXEC_ERR_DIVIDE);
EMBED_STATIC_ASSERT(TATUM_EMBED_TRAP_INT == EXEC_TRAP_INT);
EMBED_STATIC_ASSERT(TATUM_EMBED_TRAP_SYSCALL == EXEC_TRAP_SYSCALL);

EMBED_STATIC_ASSERT(TATUM_EMBED_REG_AX == EXEC_AX);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_DI == EXEC_DI);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_CS == EXEC_CS);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_SS == EXEC_SS);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_IP == EXEC_IP);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_FLAGS == EXEC_FLAGS);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_R8 == EXEC_R8);
EMBED_STATIC_ASSERT(TATUM_EMBED_REG_R15 == EXEC_R15);

EMBED_STATIC_ASSERT(TATUM_EMBED_F_CF == EXEC_F_CF);
EMBED_STATIC_ASSERT(TATUM_EMBED_F_OF == EXEC_F_OF);

static char *dup_str(const char *s) {
    const char *src = s ? s : "";
    size_t n = strlen(src);
    char *p = (char *)malloc(n + 1);
    if (!p) {
        diag_oom();
        return NULL;
    }
    memcpy(p, src, n + 1);
    return p;
}

static void copy_code(char dst[8], const char *src) {
    size_t i = 0;
    if (src) {
        for (; i + 1 < 8 && src[i]; i++) {
            dst[i] = src[i];
        }
    }
    dst[i] = '\0';
}

/* ---------------- Assembly ---------------- */

typedef struct {
    TatumEmbedDiag *items;
    size_t n_stored;
    size_t cap;
    size_t n_total;
    size_t n_errors;
    size_t max_store; /* 0 = unlimited */
    int preamble_lines;
    const char *default_file;
} DiagCollect;

static void collect_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
    DiagCollect *c = (DiagCollect *)user;
    c->n_total++;
    if (level == TATUM_DIAG_ERROR) {
        c->n_errors++;
    }
    if (c->max_store > 0 && c->n_stored >= c->max_store) {
        return;
    }
    if (c->n_stored == c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 16;
        TatumEmbedDiag *nv = (TatumEmbedDiag *)realloc(c->items, ncap * sizeof(*nv));
        if (!nv) {
            diag_oom();
            return;
        }
        c->items = nv;
        c->cap = ncap;
    }
    TatumEmbedDiag *d = &c->items[c->n_stored++];
    d->level = level;
    copy_code(d->code, code);
    d->file = dup_str((file && file[0]) ? file : c->default_file);
    d->line = line <= c->preamble_lines ? 0 : (line - c->preamble_lines);
    d->col = col > 0 ? col : 0;
    d->message = dup_str(message ? message : "");
}

void tatum_embed_asm_options_init(TatumEmbedAsmOptions *opt) {
    if (!opt) {
        return;
    }
    memset(opt, 0, sizeof(*opt));
    opt->struct_size = sizeof(*opt);
    opt->bits = 16;
    opt->syntax = TATUM_SYNTAX_TATUM;
}

static bool norm_asm_options(const TatumEmbedAsmOptions *in, TatumEmbedAsmOptions *out) {
    tatum_embed_asm_options_init(out);
    if (!in) {
        return true;
    }
    if (in->struct_size == 0) {
        *out = *in;
        out->struct_size = sizeof(*out);
        return true;
    }
    if (in->struct_size > sizeof(*out)) {
        return false;
    }
    memcpy(out, in, in->struct_size);
    out->struct_size = sizeof(*out);
    return true;
}

int tatum_embed_assemble(const char *src, const TatumEmbedAsmOptions *opt,
                         TatumEmbedAsmResult *out) {
    if (!out) {
        return -1;
    }
    memset(out, 0, sizeof(*out));
    if (!src) {
        return -1;
    }

    TatumEmbedAsmOptions o;
    if (!norm_asm_options(opt, &o)) {
        return -1;
    }
    int bits = o.bits == 0 ? 16 : o.bits;
    if (bits != 16 && bits != 32 && bits != 64) {
        return -1;
    }
    if (o.syntax < TATUM_SYNTAX_TATUM || o.syntax > TATUM_SYNTAX_MASM) {
        return -1;
    }

    /* Validate cpu_profile via CPU/ISA lookup before formatting into the
     * preamble: canonical d->name only, no caller-controlled text injection. */
    const CpuDef *cpu_def = NULL;
    if (o.cpu_profile && !cpu_name_eq(o.cpu_profile, "all")) {
        cpu_def = cpu_lookup(o.cpu_profile);
        if (!cpu_def) {
            cpu_def = cpu_isa_lookup(o.cpu_profile);
        }
        if (!cpu_def) {
            return -1;
        }
    }

    SBuf pre;
    SBuf full_src;
    sbuf_init(&pre);
    sbuf_init(&full_src);
    sbuf_printf(&pre, "bits %d\norg %llu\n", bits, (unsigned long long)o.org);
    int preamble_lines = 2;
    if (cpu_def) {
        sbuf_puts(&pre, "cpu ");
        sbuf_puts(&pre, cpu_def->name);
        sbuf_putc(&pre, '\n');
        preamble_lines = 3;
    }
    sbuf_putn(&full_src, pre.data ? pre.data : "", pre.len);
    sbuf_puts(&full_src, src);
    sbuf_free(&pre);

    const char *input_name = (o.input_name && o.input_name[0]) ? o.input_name : "<embed>";

    TatumOptions topt;
    tatum_options_init(&topt);
    topt.syntax = o.syntax;
    topt.mode = TATUM_MODE_ASSEMBLE;
    topt.output.format = TATUM_FORMAT_BIN;

    DiagCollect ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.preamble_lines = preamble_lines;
    ctx.default_file = input_name;
    ctx.max_store = o.max_diags == 0 ? (size_t)TATUM_DEFAULT_MAX_ERRORS
                                     : (o.max_diags < 0 ? 0 : (size_t)o.max_diags);

    Diag d;
    diag_init(&d, collect_sink, &ctx);
    d.max_errors = 0; /* unlimited inside Diag so n_diags_total stays exact */
    Diag *prev_diag = diag_bind(&d);

    SBuf bytes;
    sbuf_init(&bytes);
    LangRunMappedSpan *mapped = NULL;
    size_t n_mapped = 0;
    bool ok = false;

    if (o.syntax == TATUM_SYNTAX_TATUM) {
        ok = lang_run_image_opts(input_name, full_src.data ? full_src.data : "", &topt, NULL,
                                 preamble_lines, &bytes, &mapped, &n_mapped, NULL);
    } else {
        TatumOptions pp_opt = topt;
        pp_opt.mode = TATUM_MODE_PREPROCESS;
        pp_opt.preproc.emit_line_markers = 1;
        pp_opt.output.list_file = NULL;
        pp_opt.output.emit_dependencies = 0;
        pp_opt.output.emit_asm = 0;
        pp_opt.output.dump_tokens = 0;

        TatumPragmas pragmas;
        memset(&pragmas, 0, sizeof(pragmas));
        SBuf mid;
        sbuf_init(&mid);
        int prc = preproc_run_mem_into(full_src.data ? full_src.data : "", input_name, &mid,
                                       &pp_opt, 2, &pragmas);
        if (prc == 0) {
            ok = lang_run_image_opts(input_name, mid.data ? mid.data : "", &topt, &pragmas,
                                     preamble_lines, &bytes, &mapped, &n_mapped, NULL);
        }
        for (size_t i = 0; i < pragmas.n_deps; i++) {
            free(pragmas.deps[i]);
        }
        free(pragmas.deps);
        sbuf_free(&mid);
    }

    diag_unbind(prev_diag);
    sbuf_free(&full_src);

    /* Transfer diagnostic array ownership. */
    if (ctx.n_stored == 0) {
        free(ctx.items);
        out->diags = NULL;
    } else {
        out->diags = ctx.items;
    }
    out->n_diags = ctx.n_stored;
    out->n_diags_total = ctx.n_total;

    /* Convert spans to public flat-offset form. */
    if (n_mapped > 0) {
        TatumEmbedSpan *ts = (TatumEmbedSpan *)malloc(n_mapped * sizeof(*ts));
        if (!ts) {
            diag_oom();
        } else {
            for (size_t i = 0; i < n_mapped; i++) {
                ts[i].line = mapped[i].line;
                ts[i].addr = mapped[i].addr;
                ts[i].len = mapped[i].len;
                ts[i].byte_offset = mapped[i].byte_offset;
            }
            out->spans = ts;
            out->n_spans = n_mapped;
        }
    }
    free(mapped);

    if (ok && bytes.len > 0) {
        out->n_bytes = bytes.len;
        out->bytes = (uint8_t *)sbuf_steal(&bytes);
    }
    sbuf_free(&bytes);

    return (ok && ctx.n_errors == 0) ? 0 : 1;
}

void tatum_embed_asm_result_free(TatumEmbedAsmResult *result) {
    if (!result) {
        return;
    }
    free(result->bytes);
    free(result->spans);
    if (result->diags) {
        for (size_t i = 0; i < result->n_diags; i++) {
            free(result->diags[i].file);
            free(result->diags[i].message);
        }
    }
    free(result->diags);
    memset(result, 0, sizeof(*result));
}

/* ---------------- Disassembly ---------------- */

int tatum_embed_disasm_one(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                           TatumEmbedInsn *out) {
    if (!buf || !out || (bits != 16 && bits != 32 && bits != 64) || avail == 0) {
        return 0;
    }
    LangDisasmInsn raw;
    memset(&raw, 0, sizeof(raw));
    int n = lang_disasm_one(buf, avail, bits, base, &raw);
    memset(out, 0, sizeof(*out));
    memcpy(out->text, raw.text, sizeof(out->text));
    out->text[sizeof(out->text) - 1] = '\0';
    out->len = raw.len;
    out->known = raw.known;
    out->reason = raw.reason;
    out->rip_rel = raw.rip_rel;
    return n;
}

int tatum_embed_disasm_anatomy(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                               TatumEmbedAnatomy *out) {
    if (!out) {
        return 0;
    }
    memset(out, 0, sizeof(*out));
    if (!buf || (bits != 16 && bits != 32 && bits != 64) || avail == 0) {
        return 0;
    }
    LangDisasmInsn raw;
    LangDisasmAnat anat;
    memset(&raw, 0, sizeof(raw));
    memset(&anat, 0, sizeof(anat));
    int n = lang_disasm_one_anatomy(buf, avail, bits, base, &raw, &anat);
    memcpy(out->text, raw.text, sizeof(out->text));
    out->text[sizeof(out->text) - 1] = '\0';
    out->len = raw.len;
    out->known = raw.known;
    out->reason = raw.reason;
    out->rip_rel = raw.rip_rel;
    out->n_fields = anat.n_fields;
    for (int i = 0; i < anat.n_fields && i < TATUM_EMBED_ANAT_MAX_FIELDS; i++) {
        out->fields[i].kind = anat.fields[i].kind;
        out->fields[i].offset = anat.fields[i].offset;
        out->fields[i].len = anat.fields[i].len;
    }
    return n;
}

/* ---------------- CPU execution ---------------- */

struct TatumEmbedCpu {
    ExecCpu cpu;
    uint8_t *mem;
    size_t mem_size;
    uint64_t initial_sp;
    int initial_sp_set;
};

void tatum_embed_cpu_config_init(TatumEmbedCpuConfig *cfg) {
    if (!cfg) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->struct_size = sizeof(*cfg);
    cfg->bits = 16;
    cfg->a20_enabled = 1;
}

static bool norm_cpu_config(const TatumEmbedCpuConfig *in, TatumEmbedCpuConfig *out) {
    tatum_embed_cpu_config_init(out);
    if (!in) {
        return true;
    }
    if (in->struct_size == 0) {
        *out = *in;
        out->struct_size = sizeof(*out);
        return true;
    }
    if (in->struct_size > sizeof(*out)) {
        return false;
    }
    memcpy(out, in, in->struct_size);
    out->struct_size = sizeof(*out);
    /* Phase 2 appended fields (ADR-0284 D3): older callers' trailing bytes
     * read as zero, regardless of config_init defaults. */
    size_t tail = offsetof(TatumEmbedCpuConfig, cpu_profile);
    if (in->struct_size > tail) {
        tail = in->struct_size;
    }
    if (tail < sizeof(*out)) {
        memset((char *)out + tail, 0, sizeof(*out) - tail);
    }
    return true;
}

static uint64_t mode_mask(int bits) {
    return bits == 16 ? 0xFFFFULL : (bits == 32 ? 0xFFFFFFFFULL : 0xFFFFFFFFFFFFFFFFULL);
}

static int cpu_reg_slot(int reg) {
    if (reg >= 0 && reg < 8) {
        return reg; /* AX..DI -> gpr[0..7] */
    }
    if (reg >= TATUM_EMBED_REG_R8 && reg <= TATUM_EMBED_REG_R15) {
        return reg - TATUM_EMBED_REG_R8 + 8; /* R8..R15 -> gpr[8..15] */
    }
    return -1;
}

int tatum_embed_cpu_reg_get(const TatumEmbedCpu *h, int reg, int high_byte, uint64_t *out) {
    if (!h || !out) {
        return -1;
    }
    int slot = cpu_reg_slot(reg);
    if (slot >= 0) {
        uint64_t v = h->cpu.gpr[slot];
        *out = high_byte ? ((v >> 8) & 0xFFULL) : (v & mode_mask(h->cpu.bits));
        return 0;
    }
    if (reg >= TATUM_EMBED_REG_CS && reg <= TATUM_EMBED_REG_SS) {
        *out = h->cpu.seg[reg - TATUM_EMBED_REG_CS];
        return 0;
    }
    if (reg == TATUM_EMBED_REG_IP) {
        *out = h->cpu.ip & mode_mask(h->cpu.bits);
        return 0;
    }
    if (reg == TATUM_EMBED_REG_FLAGS) {
        *out = h->cpu.flags & 0xFFFFu;
        return 0;
    }
    return -1;
}

int tatum_embed_cpu_reg_set(TatumEmbedCpu *h, int reg, int high_byte, uint64_t value) {
    if (!h) {
        return -1;
    }
    int slot = cpu_reg_slot(reg);
    if (slot >= 0) {
        if (high_byte) {
            h->cpu.gpr[slot] = (h->cpu.gpr[slot] & ~0xFF00ULL) | ((value & 0xFFULL) << 8);
        } else {
            h->cpu.gpr[slot] = value & mode_mask(h->cpu.bits);
        }
        return 0;
    }
    if (reg >= TATUM_EMBED_REG_CS && reg <= TATUM_EMBED_REG_SS) {
        h->cpu.seg[reg - TATUM_EMBED_REG_CS] = (uint16_t)(value & 0xFFFFu);
        return 0;
    }
    if (reg == TATUM_EMBED_REG_IP) {
        h->cpu.ip = value & mode_mask(h->cpu.bits);
        return 0;
    }
    if (reg == TATUM_EMBED_REG_FLAGS) {
        h->cpu.flags = (uint16_t)(value & 0xFFFFu);
        return 0;
    }
    return -1;
}

TatumEmbedCpu *tatum_embed_cpu_create(const TatumEmbedCpuConfig *cfg) {
    TatumEmbedCpuConfig c;
    if (!norm_cpu_config(cfg, &c)) {
        return NULL;
    }
    int bits = c.bits == 0 ? 16 : c.bits;
    size_t mem_size = c.mem_size == 0 ? (size_t)TATUM_EMBED_DEFAULT_MEM_SIZE : c.mem_size;
    if ((bits != 16 && bits != 32 && bits != 64) || mem_size < (size_t)EXEC_MEM_SIZE) {
        return NULL;
    }
    const CpuDef *profile = NULL;
    if (c.cpu_profile && !cpu_name_eq(c.cpu_profile, "all")) {
        profile = cpu_lookup(c.cpu_profile);
        if (!profile) {
            profile = cpu_isa_lookup(c.cpu_profile);
        }
        if (!profile || profile->max_bits < (unsigned)bits) {
            return NULL;
        }
    }
    if ((c.segmented != 0 && c.segmented != 1) || (c.segmented != 0 && bits != 16)) {
        return NULL;
    }

    TatumEmbedCpu *h = (TatumEmbedCpu *)calloc(1, sizeof(*h));
    uint8_t *mem = (uint8_t *)calloc(mem_size, 1);
    if (!h || !mem) {
        free(h);
        free(mem);
        diag_oom();
        return NULL;
    }
    if (!exec_init_mem(&h->cpu, bits, c.org, mem, mem_size)) {
        free(h);
        free(mem);
        return NULL;
    }
    h->mem = mem;
    h->mem_size = mem_size;
    h->initial_sp = c.initial_sp;
    h->initial_sp_set = c.initial_sp_set != 0;
    h->cpu.profile = profile;
    h->cpu.segmented = c.segmented != 0;
    h->cpu.a20_enabled = c.a20_enabled != 0;
    if (h->initial_sp_set) {
        (void)tatum_embed_cpu_reg_set(h, TATUM_EMBED_REG_SP, 0, h->initial_sp);
    }
    return h;
}

void tatum_embed_cpu_free(TatumEmbedCpu *cpu) {
    if (!cpu) {
        return;
    }
    free(cpu->mem);
    free(cpu);
}

int tatum_embed_cpu_reset(TatumEmbedCpu *cpu, uint64_t org) {
    if (!cpu) {
        return -1;
    }
    ExecMemWriteFn cb = cpu->cpu.on_mem_write;
    void *cb_user = cpu->cpu.on_mem_write_user;
    ExecPortInFn port_in = cpu->cpu.on_port_in;
    ExecPortOutFn port_out = cpu->cpu.on_port_out;
    void *port_user = cpu->cpu.on_port_user;
    ExecTrapFn trap = cpu->cpu.on_trap;
    void *trap_user = cpu->cpu.on_trap_user;
    const CpuDef *profile = cpu->cpu.profile;
    bool segmented = cpu->cpu.segmented;
    bool a20_enabled = cpu->cpu.a20_enabled;
    if (!exec_init_mem(&cpu->cpu, cpu->cpu.bits, org, cpu->mem, cpu->mem_size)) {
        return -1;
    }
    exec_set_mem_write_cb(&cpu->cpu, cb, cb_user);
    exec_set_port_cb(&cpu->cpu, port_in, port_out, port_user);
    exec_set_trap_cb(&cpu->cpu, trap, trap_user);
    cpu->cpu.profile = profile;
    cpu->cpu.segmented = segmented;
    cpu->cpu.a20_enabled = a20_enabled;
    if (cpu->initial_sp_set) {
        (void)tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, cpu->initial_sp);
    }
    return 0;
}

int tatum_embed_cpu_load_image(TatumEmbedCpu *cpu, const uint8_t *bytes, size_t len) {
    if (!cpu || (!bytes && len > 0)) {
        return -1;
    }
    uint64_t base = cpu->cpu.image_start;
    if (base > (uint64_t)cpu->mem_size || (uint64_t)len > (uint64_t)cpu->mem_size - base) {
        return -1;
    }
    exec_load_image(&cpu->cpu, bytes, len);
    if (cpu->cpu.image_len != (uint64_t)len) {
        return -1; /* unreachable after pre-check */
    }
    cpu->cpu.ip = base & mode_mask(cpu->cpu.bits);
    cpu->cpu.halted = false;
    return 0;
}

int tatum_embed_cpu_step(TatumEmbedCpu *cpu) {
    if (!cpu) {
        return TATUM_EMBED_EXEC_UNSUPPORTED;
    }
    return (int)exec_step(&cpu->cpu);
}

const char *tatum_embed_exec_result_message(int result) {
    return exec_result_message((ExecResult)result);
}

int tatum_embed_cpu_flag_get(const TatumEmbedCpu *cpu, int bit) {
    if (!cpu || bit < 0 || bit >= 16) {
        return -1;
    }
    return (cpu->cpu.flags >> bit) & 1u;
}

int tatum_embed_cpu_flag_set(TatumEmbedCpu *cpu, int bit, int value) {
    if (!cpu || bit < 0 || bit >= 16) {
        return -1;
    }
    uint16_t mask = (uint16_t)(1u << bit);
    cpu->cpu.flags =
        value ? (uint16_t)(cpu->cpu.flags | mask) : (uint16_t)(cpu->cpu.flags & (uint16_t)~mask);
    return 0;
}

int tatum_embed_cpu_mem_read(const TatumEmbedCpu *cpu, uint64_t addr, uint8_t *dst, size_t len) {
    if (!cpu || (!dst && len > 0)) {
        return -1;
    }
    if (addr > (uint64_t)cpu->mem_size || (uint64_t)len > (uint64_t)cpu->mem_size - addr) {
        return -1;
    }
    if (len > 0) {
        memcpy(dst, cpu->mem + addr, len);
    }
    return 0;
}

int tatum_embed_cpu_mem_write(TatumEmbedCpu *cpu, uint64_t addr, const uint8_t *src, size_t len) {
    if (!cpu || (!src && len > 0)) {
        return -1;
    }
    if (addr > (uint64_t)cpu->mem_size || (uint64_t)len > (uint64_t)cpu->mem_size - addr) {
        return -1;
    }
    if (len > 0) {
        memcpy(cpu->mem + addr, src, len);
    }
    return 0;
}

int tatum_embed_cpu_halted(const TatumEmbedCpu *cpu) {
    return cpu ? (cpu->cpu.halted ? 1 : 0) : -1;
}

int tatum_embed_cpu_set_a20(TatumEmbedCpu *cpu, int enabled) {
    if (!cpu) {
        return -1;
    }
    cpu->cpu.a20_enabled = enabled != 0;
    return 0;
}

int tatum_embed_cpu_a20(const TatumEmbedCpu *cpu) {
    if (!cpu) {
        return -1;
    }
    return cpu->cpu.a20_enabled ? 1 : 0;
}

size_t tatum_embed_cpu_mem_size(const TatumEmbedCpu *cpu) { return cpu ? cpu->mem_size : 0; }

void tatum_embed_cpu_set_mem_write_cb(TatumEmbedCpu *cpu, TatumEmbedMemWriteFn fn, void *user) {
    if (!cpu) {
        return;
    }
    exec_set_mem_write_cb(&cpu->cpu, (ExecMemWriteFn)fn, user);
}

void tatum_embed_cpu_set_port_cb(TatumEmbedCpu *cpu, TatumEmbedPortInFn in_fn,
                                 TatumEmbedPortOutFn out_fn, void *user) {
    if (!cpu) {
        return;
    }
    exec_set_port_cb(&cpu->cpu, (ExecPortInFn)in_fn, (ExecPortOutFn)out_fn, user);
}

void tatum_embed_cpu_set_trap_cb(TatumEmbedCpu *cpu, TatumEmbedTrapFn fn, void *user) {
    if (!cpu) {
        return;
    }
    exec_set_trap_cb(&cpu->cpu, (ExecTrapFn)fn, user);
}

int tatum_embed_cpu_inject_irq(TatumEmbedCpu *cpu, int vector) {
    if (!cpu) {
        return -1;
    }
    return exec_inject_irq(&cpu->cpu, vector);
}

uint64_t tatum_embed_cpu_insn_count(const TatumEmbedCpu *cpu) {
    return cpu ? exec_insn_count(&cpu->cpu) : 0;
}

uint64_t tatum_embed_cpu_cycle_count(const TatumEmbedCpu *cpu) {
    return cpu ? exec_cycle_count(&cpu->cpu) : 0;
}

static bool state_span(size_t struct_size, size_t *n) {
    if (struct_size == 0) {
        *n = sizeof(TatumEmbedCpuState);
        return true;
    }
    if (struct_size > sizeof(TatumEmbedCpuState)) {
        return false;
    }
    *n = struct_size;
    return true;
}

void tatum_embed_cpu_state_init(TatumEmbedCpuState *state) {
    if (!state) {
        return;
    }
    memset(state, 0, sizeof(*state));
    state->struct_size = sizeof(*state);
}

int tatum_embed_cpu_get_state(const TatumEmbedCpu *cpu, TatumEmbedCpuState *state) {
    size_t n = 0, req;
    TatumEmbedCpuState full;
    if (!cpu || !state) {
        return -1;
    }
    req = state->struct_size;
    if (!state_span(req, &n)) {
        return -1;
    }
    memset(&full, 0, sizeof full);
    full.struct_size = sizeof full;
    full.bits = cpu->cpu.bits;
    full.ip = cpu->cpu.ip;
    full.flags = (uint16_t)(cpu->cpu.flags & 0xFFFFu);
    memcpy(full.gpr, cpu->cpu.gpr, sizeof full.gpr);
    memcpy(full.seg, cpu->cpu.seg, sizeof full.seg);
    full.halted = cpu->cpu.halted ? 1 : 0;
    full.insn_count = cpu->cpu.insn_count;
    full.cycle_count = cpu->cpu.cycle_count;
    full.fs_base = cpu->cpu.fs_base;
    full.gs_base = cpu->cpu.gs_base;
    memcpy(state, &full, n);
    if (req != 0 && n >= sizeof(size_t)) {
        state->struct_size = req; /* keep caller's smaller prefix size */
    }
    return 0;
}

int tatum_embed_cpu_set_state(TatumEmbedCpu *cpu, const TatumEmbedCpuState *state) {
    size_t n = 0;
    TatumEmbedCpuState full;
    if (!cpu || !state) {
        return -1;
    }
    if (cpu->cpu.in_step) {
        return -1;
    }
    if (!state_span(state->struct_size, &n)) {
        return -1;
    }
    memset(&full, 0, sizeof full);
    memcpy(&full, state, n);
    if (full.bits != cpu->cpu.bits) {
        return -1;
    }
    if (full.halted != 0 && full.halted != 1) {
        return -1;
    }
    cpu->cpu.ip = full.ip & mode_mask(cpu->cpu.bits);
    cpu->cpu.flags = (uint16_t)(full.flags & 0xFFFFu);
    memcpy(cpu->cpu.gpr, full.gpr, sizeof full.gpr);
    memcpy(cpu->cpu.seg, full.seg, sizeof full.seg);
    cpu->cpu.halted = full.halted != 0;
    cpu->cpu.insn_count = full.insn_count;
    cpu->cpu.cycle_count = full.cycle_count;
    cpu->cpu.fs_base = full.fs_base;
    cpu->cpu.gs_base = full.gs_base;
    return 0;
}
