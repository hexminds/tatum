/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Unit tests for the headless C11 embedding API Phase 1 (ADR-0281 / TC-475).
 *
 * Expected byte encodings follow Intel SDM Vol.2 opcode tables and NASM 3.02
 * bin output. Execution register and flag expectations derive from SDM Vol.2
 * Operation / Flags Affected sections. */

#include "test.h"

#include "diag.h"
#include "lang_disasm.h"
#include "tatum/tatum_embed.h"

#include <stdio.h>
#include <string.h>

/* ---------------- helpers ---------------- */

static int sentinel_hits;
static void sentinel_sink(void *user, int level, const char *code, const char *file, int line,
                          int col, const char *message) {
    (void)user;
    (void)level;
    (void)code;
    (void)file;
    (void)line;
    (void)col;
    (void)message;
    sentinel_hits++;
}

static const TatumEmbedDiag *find_code(const TatumEmbedAsmResult *r, const char *code) {
    for (size_t i = 0; i < r->n_diags; i++) {
        if (strcmp(r->diags[i].code, code) == 0) {
            return &r->diags[i];
        }
    }
    return NULL;
}

static const TatumEmbedSpan *span_on_line(const TatumEmbedAsmResult *r, int line, uint32_t len) {
    for (size_t i = 0; i < r->n_spans; i++) {
        if (r->spans[i].line == line && r->spans[i].len == len) {
            return &r->spans[i];
        }
    }
    return NULL;
}

/* ---------------- assembly ---------------- */

static void asm_basic_tatum_spans_and_options(void) {
    TatumEmbedAsmOptions opt;
    TatumEmbedAsmResult r;
    tatum_embed_asm_options_init(&opt);
    CHECK(opt.struct_size == sizeof(opt));
    CHECK(opt.bits == 16);
    CHECK(opt.syntax == TATUM_SYNTAX_TATUM);
    opt.org = 0x7C00;
    const char *src = "nop\nmov ax, 0x1234\ninc ax\nhlt\n";
    int rc = tatum_embed_assemble(src, &opt, &r);
    CHECK_I64(rc, 0);
    /* 90 (NOP) | B8 34 12 (MOV AX,1234h) | 40 (INC AX) | F4 (HLT) */
    static const uint8_t want[] = {0x90, 0xB8, 0x34, 0x12, 0x40, 0xF4};
    CHECK_I64(r.n_bytes, sizeof(want));
    CHECK(r.n_bytes == sizeof(want) && memcmp(r.bytes, want, sizeof(want)) == 0);
    CHECK_I64(r.n_spans, 4);
    if (r.n_spans == 4) {
        CHECK_I64(r.spans[0].line, 1);
        CHECK_I64(r.spans[0].addr, 0x7C00);
        CHECK_I64(r.spans[0].byte_offset, 0);
        CHECK_I64(r.spans[1].line, 2);
        CHECK_I64(r.spans[1].addr, 0x7C01);
        CHECK_I64(r.spans[1].byte_offset, 1);
        CHECK_I64(r.spans[2].line, 3);
        CHECK_I64(r.spans[2].addr, 0x7C04);
        CHECK_I64(r.spans[2].byte_offset, 4);
        CHECK_I64(r.spans[3].line, 4);
        CHECK_I64(r.spans[3].addr, 0x7C05);
        CHECK_I64(r.spans[3].byte_offset, 5);
    }
    CHECK_I64(r.n_diags_total, 0);
    CHECK_I64(r.n_diags, 0);
    tatum_embed_asm_result_free(&r);
    CHECK(r.bytes == NULL && r.spans == NULL && r.diags == NULL);
    tatum_embed_asm_result_free(&r); /* idempotent */
}

static void asm_dialects_nasm_masm_asm86(void) {
    TatumEmbedAsmOptions opt;
    tatum_embed_asm_options_init(&opt);
    opt.syntax = TATUM_SYNTAX_NASM;
    opt.bits = 32;
    opt.org = 0x1000;
    TatumEmbedAsmResult r;
    const char *nasm_src = "%define VAL 5\nmov eax, VAL\n";
    int rc = tatum_embed_assemble(nasm_src, &opt, &r);
    CHECK_I64(rc, 0);
    static const uint8_t mov5[] = {0xB8, 0x05, 0x00, 0x00, 0x00};
    CHECK_I64(r.n_bytes, sizeof(mov5));
    CHECK(r.n_bytes == sizeof(mov5) && memcmp(r.bytes, mov5, sizeof(mov5)) == 0);
    const TatumEmbedSpan *sp = span_on_line(&r, 2, 5);
    CHECK(sp != NULL); /* macro line maps back to caller line 2 */
    if (sp) {
        CHECK_I64(sp->byte_offset, 0);
        CHECK_I64(sp->addr, 0x1000);
    }
    tatum_embed_asm_result_free(&r);

    /* NASM bin_section_align: align=16 inserts inter-section zero padding;
     * span.byte_offset must still point at the exact emitted byte. */
    opt.bits = 16;
    opt.org = 0x100;
    const char *sec_src = "section .text\n"
                          "mov al, 1\n"
                          "section .data align=16\n"
                          "db 0xAA\n";
    rc = tatum_embed_assemble(sec_src, &opt, &r);
    CHECK_I64(rc, 0);
    sp = span_on_line(&r, 4, 1);
    CHECK(sp != NULL);
    if (sp) {
        CHECK(sp->byte_offset < r.n_bytes);
        if (sp->byte_offset < r.n_bytes) {
            CHECK_I64(r.bytes[sp->byte_offset], 0xAA);
        }
        CHECK_I64(sp->byte_offset, 16); /* .text 2B + 14B zero pad -> 0xAA at byte 16 */
        CHECK(sp->byte_offset >= 3);
    }
    tatum_embed_asm_result_free(&r);

    for (int i = 0; i < 2; i++) {
        int syntax = i == 0 ? TATUM_SYNTAX_MASM : TATUM_SYNTAX_ASM86;
        tatum_embed_asm_options_init(&opt);
        opt.syntax = syntax;
        opt.bits = 16;
        opt.org = 0x100;
        rc = tatum_embed_assemble("mov ax, 5\n", &opt, &r);
        CHECK_I64(rc, 0);
        static const uint8_t b805[] = {0xB8, 0x05, 0x00};
        /* masm/asm86 fill the org gap (0..0x100) with zeros in bin output,
         * matching `tatum --syntax=<dialect> -f bin` byte-for-byte (INV-01). */
        CHECK_I64(r.n_bytes, 0x100 + 3);
        CHECK(r.n_bytes == 0x100 + 3 && memcmp(r.bytes + 0x100, b805, 3) == 0);
        CHECK(r.bytes[0] == 0x00 && r.bytes[0xFF] == 0x00);
        const TatumEmbedSpan *msp = span_on_line(&r, 1, 3);
        CHECK(msp != NULL && msp->byte_offset == 0x100);
        tatum_embed_asm_result_free(&r);
    }
}

static void asm_cpu_profile_and_injection_guard(void) {
    TatumEmbedAsmOptions opt;
    TatumEmbedAsmResult r;
    tatum_embed_asm_options_init(&opt);
    opt.syntax = TATUM_SYNTAX_NASM;
    opt.bits = 32;
    opt.cpu_profile = "386";
    int rc = tatum_embed_assemble("mov eax, 1\n", &opt, &r);
    CHECK_I64(rc, 0);
    CHECK(r.n_bytes == 5 && r.bytes[0] == 0xB8);
    tatum_embed_asm_result_free(&r);

    /* cpu 8086 after bits 32 is in our preamble (line K), so AS095 maps to 0. */
    opt.cpu_profile = "8086";
    rc = tatum_embed_assemble("mov eax, 1\n", &opt, &r);
    CHECK_I64(rc, 1);
    const TatumEmbedDiag *d = find_code(&r, "AS095");
    CHECK(d != NULL);
    if (d) {
        CHECK_I64(d->line, 0);
        CHECK(d->file != NULL);
    }
    tatum_embed_asm_result_free(&r);

    /* User-source cpu directive error keeps caller line 1. */
    opt.cpu_profile = NULL;
    rc = tatum_embed_assemble("cpu 8086\nmov eax, 1\n", &opt, &r);
    CHECK_I64(rc, 1);
    d = find_code(&r, "AS095");
    CHECK(d != NULL && d->line == 1);
    tatum_embed_asm_result_free(&r);

    /* Injection attempts and unknown CPU names are rejected with -1. */
    opt.cpu_profile = "8086\nmov ax, 1";
    rc = tatum_embed_assemble("nop\n", &opt, &r);
    CHECK_I64(rc, -1);
    CHECK_I64(r.n_diags, 0);
    CHECK(r.bytes == NULL && r.spans == NULL && r.diags == NULL);
    tatum_embed_asm_result_free(&r);

    opt.cpu_profile = "definitely-not-a-cpu";
    CHECK_I64(tatum_embed_assemble("nop\n", &opt, &r), -1);
    tatum_embed_asm_result_free(&r);
}

static void asm_diagnostics_structured_and_context_isolated(void) {
    TatumEmbedAsmOptions opt;
    TatumEmbedAsmResult r;
    tatum_embed_asm_options_init(&opt);
    opt.syntax = TATUM_SYNTAX_NASM;
    opt.bits = 16;
    opt.max_diags = 2;

    Diag sentinel;
    Diag probe;
    sentinel_hits = 0;
    diag_init(&sentinel, sentinel_sink, NULL);
    Diag *prev = diag_bind(&sentinel);

    int rc = tatum_embed_assemble("mov ax, nonexistent_symbol_xyz\n", &opt, &r);
    CHECK_I64(rc, 1);
    CHECK(r.n_diags >= 1);
    CHECK(r.n_diags <= 2);
    CHECK(r.n_diags_total >= r.n_diags);
    if (r.n_diags > 0) {
        CHECK(r.diags[0].file != NULL);
        CHECK(r.diags[0].code[0] != '\0');
        CHECK(r.diags[0].level == TATUM_DIAG_ERROR);
        CHECK(r.diags[0].line >= 0);
        CHECK(r.diags[0].message != NULL && strlen(r.diags[0].message) > 0);
    }
    CHECK_I64(sentinel_hits, 0);

    diag_init(&probe, NULL, NULL);
    Diag *after = diag_bind(&probe);
    CHECK(after == &sentinel); /* caller's binding was restored */
    diag_unbind(prev);

    tatum_embed_asm_result_free(&r);

    tatum_embed_asm_options_init(&opt);
    opt.bits = 24;
    CHECK_I64(tatum_embed_assemble("nop\n", &opt, &r), -1);
    CHECK(r.bytes == NULL && r.diags == NULL && r.n_diags == 0);
    tatum_embed_asm_options_init(&opt);
    opt.syntax = 99;
    CHECK_I64(tatum_embed_assemble("nop\n", &opt, &r), -1);
    tatum_embed_asm_options_init(&opt);
    opt.struct_size = sizeof(opt) + 8;
    CHECK_I64(tatum_embed_assemble("nop\n", &opt, &r), -1);
    CHECK_I64(tatum_embed_assemble(NULL, &opt, &r), -1);
    tatum_embed_asm_result_free(NULL); /* NULL-safe */

    /* max_diags < 0 means unlimited and options max_diags = 0 uses default 20. */
    tatum_embed_asm_options_init(&opt);
    opt.max_diags = -1;
    CHECK_I64(tatum_embed_assemble("cpu nope_a\ncpu nope_b\ncpu nope_c\n", &opt, &r), 1);
    CHECK(r.n_diags >= 1);
    CHECK(r.n_diags_total >= r.n_diags);
    tatum_embed_asm_result_free(&r);
}

/* ---------------- disassembly ---------------- */

static void disasm_wrapper_matches_core_and_rejects_bad_bits(void) {
    static const uint8_t code[] = {0x90};
    LangDisasmInsn raw;
    TatumEmbedInsn ins;
    int raw_len = lang_disasm_one(code, sizeof(code), 16, 0x7C00, &raw);
    int emb_len = tatum_embed_disasm_one(code, sizeof(code), 16, 0x7C00, &ins);
    CHECK_I64(raw_len, 1);
    CHECK_I64(emb_len, raw_len);
    CHECK_I64(ins.len, raw.len);
    CHECK_I64(ins.known, raw.known);
    CHECK_I64(ins.reason, raw.reason);
    CHECK_I64(ins.rip_rel, raw.rip_rel);
    CHECK_STR(ins.text, raw.text);

    static const uint8_t lea_rip[] = {0x48, 0x8D, 0x05, 0x05, 0x00, 0x00, 0x00};
    lang_disasm_one(lea_rip, sizeof(lea_rip), 64, 0x1000, &raw);
    emb_len = tatum_embed_disasm_one(lea_rip, sizeof(lea_rip), 64, 0x1000, &ins);
    CHECK_I64(emb_len, 7);
    CHECK_I64(ins.len, raw.len);
    CHECK_I64(ins.rip_rel, 1);
    CHECK_STR(ins.text, raw.text);

    CHECK_I64(tatum_embed_disasm_one(code, 0, 16, 0, &ins), 0);
    CHECK_I64(tatum_embed_disasm_one(code, sizeof(code), 15, 0, &ins), 0);
    CHECK_I64(tatum_embed_disasm_one(NULL, sizeof(code), 16, 0, &ins), 0);
    CHECK_I64(tatum_embed_disasm_one(code, sizeof(code), 16, 0, NULL), 0);
}

static void check_anatomy_fields(const TatumEmbedAnatomy *an, const TatumEmbedAnatField *want,
                                 int n_want) {
    CHECK_I64(an->n_fields, n_want);
    int expect_off = 0;
    for (int i = 0; i < an->n_fields && i < n_want; i++) {
        CHECK_I64(an->fields[i].kind, want[i].kind);
        CHECK_I64(an->fields[i].offset, want[i].offset);
        CHECK_I64(an->fields[i].len, want[i].len);
        CHECK_I64(an->fields[i].offset, expect_off);
        CHECK(an->fields[i].len > 0);
        expect_off += an->fields[i].len;
    }
    CHECK_I64(expect_off, an->len);
}

static void disasm_anatomy_public_contract(void) {
    TatumEmbedAnatomy an;
    TatumEmbedInsn ins;
    memset(&an, 0xAA, sizeof an);
    CHECK_I64(tatum_embed_disasm_anatomy(NULL, 1, 16, 0, &an), 0);
    CHECK_I64(an.len, 0);
    CHECK_I64(an.known, 0);
    CHECK_I64(an.n_fields, 0);
    CHECK_I64(an.text[0], 0);

    static const uint8_t one[] = {0x90};
    memset(&an, 0xAA, sizeof an);
    CHECK_I64(tatum_embed_disasm_anatomy(one, sizeof(one), 15, 0, &an), 0);
    CHECK_I64(an.len, 0);
    CHECK_I64(an.n_fields, 0);
    memset(&an, 0xAA, sizeof an);
    CHECK_I64(tatum_embed_disasm_anatomy(one, 0, 16, 0, &an), 0);
    CHECK_I64(an.len, 0);
    CHECK_I64(an.n_fields, 0);
    CHECK_I64(tatum_embed_disasm_anatomy(one, sizeof(one), 16, 0, NULL), 0);

    static const uint8_t rip_rel[] = {0x48, 0x8B, 0x05, 0x10, 0x00, 0x00, 0x00};
    CHECK_I64(tatum_embed_disasm_one(rip_rel, sizeof(rip_rel), 64, 0, &ins), 7);
    CHECK_I64(tatum_embed_disasm_anatomy(rip_rel, sizeof(rip_rel), 64, 0, &an), 7);
    CHECK_STR(an.text, ins.text);
    CHECK_I64(an.len, ins.len);
    CHECK_I64(an.known, ins.known);
    CHECK_I64(an.reason, ins.reason);
    CHECK_I64(an.rip_rel, ins.rip_rel);
    CHECK_I64(an.rip_rel, 1);
    static const TatumEmbedAnatField want_rip[] = {
        {TATUM_EMBED_ANAT_REX, 0, 1},
        {TATUM_EMBED_ANAT_OPCODE, 1, 1},
        {TATUM_EMBED_ANAT_MODRM, 2, 1},
        {TATUM_EMBED_ANAT_DISP, 3, 4},
    };
    check_anatomy_fields(&an, want_rip, 4);

    static const uint8_t sib[] = {0xF3, 0x0F, 0x10, 0x44, 0x8D, 0x04};
    CHECK_I64(tatum_embed_disasm_one(sib, sizeof(sib), 64, 0, &ins), 6);
    CHECK_I64(tatum_embed_disasm_anatomy(sib, sizeof(sib), 64, 0, &an), 6);
    CHECK_STR(an.text, ins.text);
    CHECK_I64(an.len, ins.len);
    CHECK_I64(an.known, ins.known);
    CHECK_I64(an.reason, ins.reason);
    static const TatumEmbedAnatField want_sib[] = {
        {TATUM_EMBED_ANAT_LEGACY_PREFIX, 0, 1}, {TATUM_EMBED_ANAT_OPCODE, 1, 2},
        {TATUM_EMBED_ANAT_MODRM, 3, 1},         {TATUM_EMBED_ANAT_SIB, 4, 1},
        {TATUM_EMBED_ANAT_DISP, 5, 1},
    };
    check_anatomy_fields(&an, want_sib, 5);

    static const uint8_t unknown[] = {0x82};
    CHECK_I64(tatum_embed_disasm_anatomy(unknown, sizeof(unknown), 32, 0, &an), 1);
    CHECK_I64(an.known, 0);
    CHECK_I64(an.reason, TATUM_EMBED_DISASM_UNKNOWN);
    CHECK_I64(an.n_fields, 0);

    static const uint8_t trunc[] = {0xB8, 0x01, 0x00};
    CHECK_I64(tatum_embed_disasm_one(trunc, sizeof(trunc), 32, 0, &ins), 1);
    CHECK_I64(tatum_embed_disasm_anatomy(trunc, sizeof(trunc), 32, 0, &an), 1);
    CHECK_I64(an.known, 0);
    CHECK_I64(an.reason, TATUM_EMBED_DISASM_TRUNCATED);
    CHECK_I64(an.n_fields, 0);

    static const uint8_t prefix_only[] = {0x66, 0x67};
    CHECK_I64(tatum_embed_disasm_anatomy(prefix_only, sizeof(prefix_only), 32, 0, &an), 2);
    CHECK_I64(an.known, 0);
    CHECK_I64(an.reason, TATUM_EMBED_DISASM_PREFIX_ONLY);
    CHECK_I64(an.n_fields, 0);

    static const uint8_t unencodable[] = {0x8C, 0x00};
    CHECK_I64(tatum_embed_disasm_anatomy(unencodable, sizeof(unencodable), 32, 0, &an), 2);
    CHECK_I64(an.known, 0);
    CHECK_I64(an.reason, TATUM_EMBED_DISASM_UNENCODABLE);
    CHECK_I64(an.n_fields, 0);
}

/* ---------------- CPU execution ---------------- */

struct WriteLog {
    size_t n;
    uint64_t addr[64];
    uint8_t old_b[64];
    uint8_t new_b[64];
    TatumEmbedCpu *self;
    int reentrant_rc;
    int do_reenter;
    int reentrant_irq_rc;
    int do_reenter_irq;
    const TatumEmbedCpuState *state_to_set;
    int reentrant_setstate_rc;
    int do_reenter_setstate;
};

static void on_write(void *user, uint64_t addr, uint8_t old_b, uint8_t new_b) {
    struct WriteLog *wl = (struct WriteLog *)user;
    if (wl->do_reenter && wl->self) {
        wl->do_reenter = 0;
        wl->reentrant_rc = tatum_embed_cpu_step(wl->self);
    }
    if (wl->do_reenter_irq && wl->self) {
        wl->do_reenter_irq = 0;
        wl->reentrant_irq_rc = tatum_embed_cpu_inject_irq(wl->self, 0x21);
    }
    if (wl->do_reenter_setstate && wl->self && wl->state_to_set) {
        wl->do_reenter_setstate = 0;
        wl->reentrant_setstate_rc = tatum_embed_cpu_set_state(wl->self, wl->state_to_set);
    }
    if (wl->n < 64) {
        wl->addr[wl->n] = addr;
        wl->old_b[wl->n] = old_b;
        wl->new_b[wl->n] = new_b;
    }
    wl->n++;
}

/* ---------------- TC-478 / ADR-0285 public hooks ---------------- */

struct PortHooks {
    int in_calls;
    int out_calls;
    uint16_t in_port;
    uint16_t out_port;
    int in_width;
    int out_width;
    uint32_t out_value;
    uint32_t in_return;
};

static uint32_t pub_port_in(void *user, uint16_t port, int width) {
    struct PortHooks *h = (struct PortHooks *)user;
    h->in_calls++;
    h->in_port = port;
    h->in_width = width;
    return h->in_return;
}

static void pub_port_out(void *user, uint16_t port, int width, uint32_t value) {
    struct PortHooks *h = (struct PortHooks *)user;
    h->out_calls++;
    h->out_port = port;
    h->out_width = width;
    h->out_value = value;
}

static void cpu_port_hooks_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }

    struct PortHooks ph;
    memset(&ph, 0, sizeof ph);
    ph.in_return = 0xABCD;
    tatum_embed_cpu_set_port_cb(cpu, pub_port_in, pub_port_out, &ph);

    /* E4 60 -> in al, 0x60 (SDM Vol.2 IN). */
    static const uint8_t in_al[] = {0xE4, 0x60};
    CHECK_I64(tatum_embed_cpu_load_image(cpu, in_al, sizeof in_al), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(ph.in_calls, 1);
    CHECK_I64(ph.in_port, 0x60);
    CHECK_I64(ph.in_width, 1);
    uint64_t ax = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, 0xCD);

    /* E6 60 -> out 0x60, al passes the low byte. */
    static const uint8_t out_al[] = {0xE6, 0x60};
    CHECK_I64(tatum_embed_cpu_load_image(cpu, out_al, sizeof out_al), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(ph.out_calls, 1);
    CHECK_I64(ph.out_port, 0x60);
    CHECK_I64(ph.out_width, 1);
    CHECK_I64(ph.out_value, 0xCD);

    /* Reset preserves port callbacks. */
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, in_al, sizeof in_al), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(ph.in_calls, 2);

    /* Clearing callbacks restores Phase 2 rejection. */
    tatum_embed_cpu_set_port_cb(cpu, NULL, NULL, NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, in_al, sizeof in_al), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UNSUPPORTED);
    tatum_embed_cpu_set_port_cb(NULL, pub_port_in, pub_port_out, &ph); /* NULL safe */
    tatum_embed_cpu_free(cpu);
}

struct TrapPub {
    int calls;
    int kind;
    int vector;
    int ret;
};

static int pub_trap(void *user, int kind, int vector) {
    struct TrapPub *t = (struct TrapPub *)user;
    t->calls++;
    t->kind = kind;
    t->vector = vector;
    return t->ret;
}

static void cpu_trap_hook_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x10000;
    cfg.mem_size = 0x110000;
    cfg.segmented = 1;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }

    struct TrapPub tp;
    memset(&tp, 0, sizeof tp);
    tp.ret = 1;
    tatum_embed_cpu_set_trap_cb(cpu, pub_trap, &tp);

    static const uint8_t int21[] = {0xCD, 0x21};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, int21, sizeof int21), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tp.calls, 1);
    CHECK_I64(tp.kind, TATUM_EMBED_TRAP_INT);
    CHECK_I64(tp.vector, 0x21);
    uint64_t ip = 0, sp = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
    CHECK_I64(ip, 2);
    CHECK_I64(sp, 0xFFF8); /* host handled: no frame */

    /* Reset preserves the trap callback; default delivery via IVT when it returns 0. */
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x10000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
    uint8_t ivt[4] = {0x00, 0x02, 0x00, 0x30}; /* IP=0x0200 CS=0x3000 */
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x84, ivt, 4), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, int21, sizeof int21), 0);
    tp.ret = 0;
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tp.calls, 2);
    uint64_t cs = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
    CHECK_I64(ip, 0x0200);
    CHECK_I64(cs, 0x3000);
    CHECK_I64(sp, 0xFFF2);

    /* Clearing the callback falls back to real-mode IVT delivery. */
    tatum_embed_cpu_set_trap_cb(cpu, NULL, NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, int21, sizeof int21), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
    CHECK_I64(ip, 0x0200);
    CHECK_I64(cs, 0x3000);
    CHECK_I64(sp, 0xFFF2);
    tatum_embed_cpu_set_trap_cb(NULL, pub_trap, &tp); /* NULL safe */
    tatum_embed_cpu_free(cpu);
}

static void cpu_irq_counters_public_contract(void) {
    CHECK_I64(TATUM_EMBED_EXEC_IRQ_MASKED, 7);
    CHECK_STR(tatum_embed_exec_result_message(TATUM_EMBED_EXEC_IRQ_MASKED),
              "interrupt masked by IF=0");
    CHECK_I64(tatum_embed_cpu_insn_count(NULL), 0);
    CHECK_I64(tatum_embed_cpu_cycle_count(NULL), 0);
    CHECK_I64(tatum_embed_cpu_inject_irq(NULL, 0), -1);

    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x10000;
    cfg.mem_size = 0x110000;
    cfg.segmented = 1;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }

    /* Flat CPU rejects injection with -1. */
    TatumEmbedCpuConfig flat_cfg;
    tatum_embed_cpu_config_init(&flat_cfg);
    flat_cfg.bits = 16;
    flat_cfg.org = 0x100;
    flat_cfg.mem_size = 0x10000;
    TatumEmbedCpu *flat = tatum_embed_cpu_create(&flat_cfg);
    CHECK(flat != NULL);
    if (flat) {
        CHECK_I64(tatum_embed_cpu_inject_irq(flat, 0), -1);
        tatum_embed_cpu_free(flat);
    }

    /* NOP then HLT: counters 1/1 then 2/2; halted after HLT. */
    static const uint8_t prog[] = {0x90, 0xF4};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof prog), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 1);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* HLT */
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 1);

    /* IF=0: injection masked, CPU stays halted, counters unchanged. */
    CHECK_I64(tatum_embed_cpu_inject_irq(cpu, 0x21), TATUM_EMBED_EXEC_IRQ_MASKED);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 1);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_inject_irq(cpu, 256), -1);

    /* IF=1: frame pushed (6 changed bytes), halted cleared, write callbacks
     * delivered, re-entrant inject_irq rejected with -1. */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1111), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_IP, 0, 0x1234), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
    uint8_t ivt[4] = {0x00, 0x02, 0x00, 0x30};
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x84, ivt, 4), 0);

    struct WriteLog wl;
    memset(&wl, 0, sizeof wl);
    wl.self = cpu;
    wl.do_reenter_irq = 1;
    tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
    CHECK_I64(tatum_embed_cpu_inject_irq(cpu, 0x21), TATUM_EMBED_EXEC_OK);
    CHECK_I64(wl.n, 6);
    CHECK_I64(wl.reentrant_irq_rc, -1);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 0);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 2);
    uint64_t ip = 0, cs = 0, sp = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
    CHECK_I64(ip, 0x0200);
    CHECK_I64(cs, 0x3000);
    CHECK_I64(sp, 0xFFF2);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_IF), 0);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_TF), 0);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_CF), 1);
    uint8_t frame[6];
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
    static const uint8_t want_frame[] = {0x34, 0x12, 0x11, 0x11, 0x01, 0x03}; /* FLAGS=0x0301 */
    CHECK_I64(frame[0], want_frame[0]);
    CHECK_I64(frame[1], want_frame[1]);
    CHECK_I64(frame[2], want_frame[2]);
    CHECK_I64(frame[3], want_frame[3]);
    CHECK_I64(frame[4], want_frame[4]);
    CHECK_I64(frame[5], want_frame[5]);

    /* Reset zeroes both counters. */
    tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x10000), 0);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
    tatum_embed_cpu_free(cpu);
}

static void cpu_state_snapshot_and_restore(void) {
    TatumEmbedCpuState st;
    memset(&st, 0xAA, sizeof st);
    tatum_embed_cpu_state_init(&st);
    CHECK_I64(st.struct_size, sizeof(TatumEmbedCpuState));
    CHECK_I64(st.bits, 0);
    CHECK_I64(st.ip, 0);
    CHECK_I64(st.flags, 0);
    CHECK_I64(st.halted, 0);
    CHECK_I64(st.insn_count, 0);
    CHECK_I64(st.cycle_count, 0);
    tatum_embed_cpu_state_init(NULL); /* NULL safe */
    CHECK_I64(tatum_embed_cpu_get_state(NULL, &st), -1);
    CHECK_I64(tatum_embed_cpu_set_state(NULL, &st), -1);

    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }
    CHECK_I64(tatum_embed_cpu_get_state(cpu, NULL), -1);
    CHECK_I64(tatum_embed_cpu_set_state(cpu, NULL), -1);

    /* mov eax,0x12345678 (B8 78 56 34 12); mov [0x2000],eax (89 05 00 20 00 00) */
    static const uint8_t prog[] = {0xB8, 0x78, 0x56, 0x34, 0x12, 0x89,
                                   0x05, 0x00, 0x20, 0x00, 0x00};
    CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof prog), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 6);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xCAFE), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1111), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DS, 0, 0x2222), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
    uint8_t mem_before[4];
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, mem_before, 4), 0);

    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.bits, 32);
    CHECK_I64(st.ip, 0x10B);
    CHECK_I64(st.flags, 0x0240); /* ZF(0x40) | IF(0x200) */
    CHECK_I64(st.gpr[0], 0x12345678);
    CHECK_I64(st.gpr[1], 0xCAFE);
    CHECK_I64(st.seg[0], 0x1111);
    CHECK_I64(st.seg[1], 0x2222);
    CHECK_I64(st.halted, 0);
    CHECK_I64(st.insn_count, 2);
    CHECK_I64(st.cycle_count, 6);

    /* Mutate then restore atomically; memory is untouched. */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 0), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_IP, 0, 0x555), 0);
    CHECK_I64(tatum_embed_cpu_set_state(cpu, &st), 0);
    uint64_t v = 0, cs = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &v);
    CHECK_I64(v, 0x12345678);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &v);
    CHECK_I64(v, 0xCAFE);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &v);
    CHECK_I64(v, 0x10B);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
    CHECK_I64(cs, 0x1111);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_IF), 1);
    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 2);
    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 6);
    uint8_t mem_after[4];
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, mem_after, 4), 0);
    CHECK(memcmp(mem_before, mem_after, 4) == 0);

    /* Validation: bits mismatch, bad halted, oversized struct_size rejected
     * with no state change. */
    {
        TatumEmbedCpuState bad = st;
        TatumEmbedCpuState now;
        bad.bits = 16;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &bad), -1);
        bad = st;
        bad.halted = 2;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &bad), -1);
        bad.halted = -1;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &bad), -1);
        bad = st;
        bad.struct_size = sizeof(TatumEmbedCpuState) + 1;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &bad), -1);
        tatum_embed_cpu_state_init(&now);
        CHECK_I64(tatum_embed_cpu_get_state(cpu, &now), 0);
        CHECK(memcmp(&now, &st, sizeof now) == 0);
        now.struct_size = sizeof(TatumEmbedCpuState) + 1;
        CHECK_I64(tatum_embed_cpu_get_state(cpu, &now), -1);
    }

    /* Smaller non-zero struct_size: get writes only the prefix; set reads
     * missing trailing fields as zero. */
    {
        size_t cut = offsetof(TatumEmbedCpuState, halted);
        uint8_t buf[sizeof(TatumEmbedCpuState)];
        memset(buf, 0xAA, sizeof buf);
        TatumEmbedCpuState *small = (TatumEmbedCpuState *)buf;
        small->struct_size = cut;
        CHECK_I64(tatum_embed_cpu_get_state(cpu, small), 0);
        int tail_ok = 1;
        for (size_t i = cut; i < sizeof buf; i++) {
            if (buf[i] != 0xAA) {
                tail_ok = 0;
            }
        }
        CHECK(tail_ok);
        CHECK_I64(small->bits, 32);
        CHECK_I64(small->ip, 0x10B);
        CHECK_I64(small->gpr[0], 0x12345678);

        TatumEmbedCpuState small_in;
        memset(&small_in, 0, sizeof small_in);
        small_in.struct_size = cut;
        small_in.bits = 32;
        small_in.ip = 0x777;
        small_in.gpr[0] = 0xDEADBEEF;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &small_in), 0);
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
        CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
        CHECK_I64(tatum_embed_cpu_halted(cpu), 0);
        uint64_t ipv = 0;
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ipv);
        CHECK_I64(ipv, 0x777);

        /* struct_size == 0 means current size. */
        TatumEmbedCpuState zero_sz;
        tatum_embed_cpu_state_init(&zero_sz);
        zero_sz.bits = 32;
        zero_sz.ip = 0x100;
        zero_sz.halted = 1;
        zero_sz.struct_size = 0;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &zero_sz), 0);
        CHECK_I64(tatum_embed_cpu_halted(cpu), 1);
    }
    {
        /* struct_size smaller than the bits field reads bits as 0 -> -1. */
        TatumEmbedCpuState tiny;
        memset(&tiny, 0, sizeof tiny);
        tiny.struct_size = sizeof(size_t);
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &tiny), -1);
        uint8_t tbuf[sizeof(TatumEmbedCpuState)];
        memset(tbuf, 0xAA, sizeof tbuf);
        ((TatumEmbedCpuState *)tbuf)->struct_size = sizeof(size_t);
        CHECK_I64(tatum_embed_cpu_get_state(cpu, (TatumEmbedCpuState *)tbuf), 0);
        int rest_ok = 1;
        for (size_t i = sizeof(size_t); i < sizeof tbuf; i++) {
            if (tbuf[i] != 0xAA) {
                rest_ok = 0;
            }
        }
        CHECK(rest_ok);
    }

    /* ip is masked to mode width; gpr slots stay raw 64-bit. */
    {
        TatumEmbedCpuState s;
        tatum_embed_cpu_state_init(&s);
        s.bits = 32;
        s.ip = 0x123456789ULL;
        s.gpr[0] = 0x1122334455667788ULL;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &s), 0);
        TatumEmbedCpuState got;
        tatum_embed_cpu_state_init(&got);
        CHECK_I64(tatum_embed_cpu_get_state(cpu, &got), 0);
        CHECK_I64(got.ip, 0x23456789);
        CHECK_I64(got.gpr[0], 0x1122334455667788ULL);
    }

    /* set_state leaves A20 and callbacks untouched. */
    {
        CHECK_I64(tatum_embed_cpu_set_a20(cpu, 0), 0);
        TatumEmbedCpuState s;
        tatum_embed_cpu_state_init(&s);
        s.bits = 32;
        s.ip = 0x100;
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &s), 0);
        CHECK_I64(tatum_embed_cpu_a20(cpu), 0);
        CHECK_I64(tatum_embed_cpu_set_a20(cpu, 1), 0);

        static const uint8_t store[] = {0x89, 0x05, 0x00, 0x20, 0x00, 0x00};
        CHECK_I64(tatum_embed_cpu_load_image(cpu, store, sizeof store), 0);
        struct WriteLog wl;
        memset(&wl, 0, sizeof wl);
        tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(wl.n, 4);
        tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
    }

    /* Profile gate preserved across set_state. */
    {
        TatumEmbedCpuConfig pc;
        tatum_embed_cpu_config_init(&pc);
        pc.bits = 32;
        pc.org = 0x100;
        pc.mem_size = 0x10000;
        pc.cpu_profile = "386dx";
        TatumEmbedCpu *p = tatum_embed_cpu_create(&pc);
        CHECK(p != NULL);
        if (p) {
            TatumEmbedCpuState s;
            tatum_embed_cpu_state_init(&s);
            s.bits = 32;
            s.ip = 0x100;
            CHECK_I64(tatum_embed_cpu_set_state(p, &s), 0);
            static const uint8_t cpuid[] = {0x0F, 0xA2};
            CHECK_I64(tatum_embed_cpu_load_image(p, cpuid, sizeof cpuid), 0);
            CHECK_I64(tatum_embed_cpu_step(p), TATUM_EMBED_EXEC_UD);
            tatum_embed_cpu_free(p);
        }
    }

    /* 16-bit ip masking and initial_sp preservation across set_state + reset. */
    {
        TatumEmbedCpuConfig sc;
        tatum_embed_cpu_config_init(&sc);
        sc.bits = 16;
        sc.org = 0x100;
        sc.mem_size = 0x10000;
        sc.initial_sp = 0x8000;
        sc.initial_sp_set = 1;
        TatumEmbedCpu *spc = tatum_embed_cpu_create(&sc);
        CHECK(spc != NULL);
        if (spc) {
            TatumEmbedCpuState s;
            tatum_embed_cpu_state_init(&s);
            s.bits = 16;
            s.ip = 0x12345;
            s.gpr[4] = 0x1234;
            CHECK_I64(tatum_embed_cpu_set_state(spc, &s), 0);
            uint64_t ipv = 0;
            tatum_embed_cpu_reg_get(spc, TATUM_EMBED_REG_IP, 0, &ipv);
            CHECK_I64(ipv, 0x2345);
            CHECK_I64(tatum_embed_cpu_reset(spc, 0x100), 0);
            uint64_t spv = 0;
            tatum_embed_cpu_reg_get(spc, TATUM_EMBED_REG_SP, 0, &spv);
            CHECK_I64(spv, 0x8000);
            tatum_embed_cpu_free(spc);
        }
    }

    /* set_state rejected while a step/callback is in progress. */
    {
        static const uint8_t store[] = {0x89, 0x05, 0x00, 0x20, 0x00, 0x00};
        CHECK_I64(tatum_embed_cpu_load_image(cpu, store, sizeof store), 0);
        TatumEmbedCpuState s;
        tatum_embed_cpu_state_init(&s);
        s.bits = 32;
        s.ip = 0x100;
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x55667788), 0);
        struct WriteLog wl;
        memset(&wl, 0, sizeof wl);
        wl.self = cpu;
        wl.state_to_set = &s;
        wl.do_reenter_setstate = 1;
        tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(wl.reentrant_setstate_rc, -1);
        tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
    }
    tatum_embed_cpu_free(cpu);
}

static void cpu_flat_vga_and_register_access(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x1000;
    cfg.mem_size = 0x200000; /* 2 MiB */
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }
    CHECK_I64(tatum_embed_cpu_mem_size(cpu), 0x200000);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 0);

    /* 32-bit flat (SDM Vol.2):
     * C6 05 00 80 0B 00 41  -> mov byte [0xB8000], 0x41 (7 bytes)
     * 8B 05 00 80 0B 00     -> mov eax, [0xB8000]        (6 bytes)
     * F4                    -> hlt                        (1 byte) */
    static const uint8_t prog[] = {0xC6, 0x05, 0x00, 0x80, 0x0B, 0x00, 0x41,
                                   0x8B, 0x05, 0x00, 0x80, 0x0B, 0x00, 0xF4};
    CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof(prog)), 0);
    uint64_t ip = 0;
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip), 0);
    CHECK_I64(ip, 0x1000);

    struct WriteLog wl;
    memset(&wl, 0, sizeof(wl));
    tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(wl.n, 1);
    if (wl.n >= 1) {
        CHECK_I64(wl.addr[0], 0xB8000);
        CHECK_I64(wl.old_b[0], 0x00);
        CHECK_I64(wl.new_b[0], 0x41);
    }
    uint8_t v = 0;
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0xB8000, &v, 1), 0);
    CHECK_I64(v, 0x41);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x8000, &v, 1), 0);
    CHECK_I64(v, 0x00); /* 0xB8000 & 0xFFFF — must NOT have been touched */

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    uint64_t rax = 0;
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &rax), 0);
    CHECK_I64(rax, 0x41);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 1);

    /* Mode-width register set/get: 32-bit write zero-extends. */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x123456789ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &rax), 0);
    CHECK_I64(rax, 0x23456789ULL);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 1, 0xABULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 1, &rax), 0);
    CHECK_I64(rax, 0xABULL);

    /* Host mem_write and load_image never emit write callbacks. */
    size_t before = wl.n;
    uint8_t host_b = 0x99;
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0xB8000, &host_b, 1), 0);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0xB8000, &v, 1), 0);
    CHECK_I64(v, 0x99);
    CHECK_I64(wl.n, before);
    tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
    tatum_embed_cpu_free(cpu);
}

static void cpu_bounds_rollback_and_error_codes(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x1000;
    cfg.mem_size = 0x10000; /* 64 KiB */
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }

    /* 66 C7 05 FF FF 00 00 34 12 -> mov word [0xFFFF], 0x1234 (straddles 64 KiB).
     * SDM Vol.2 MOV r/m16, imm16: 66 C7 /0 iw. */
    static const uint8_t cross[] = {0x66, 0xC7, 0x05, 0xFF, 0xFF, 0x00, 0x00, 0x34, 0x12};
    uint8_t init_b = 0x77;
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0xFFFF, &init_b, 1), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, cross, sizeof(cross)), 0);

    struct WriteLog wl;
    memset(&wl, 0, sizeof(wl));
    tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
    uint64_t ip_before = 0, sp_before = 0, ip_after = 0, sp_after = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip_before);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp_before);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_MEM_RANGE);
    CHECK_I64(wl.n, 0); /* failed step emits zero write callbacks */
    uint8_t b = 0;
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0xFFFF, &b, 1), 0);
    CHECK_I64(b, 0x77); /* memory unchanged */
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip_after);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp_after);
    CHECK_I64(ip_after, ip_before);
    CHECK_I64(sp_after, sp_before);

    /* PUSH r32 with SP near top of memory: partial multi-byte stack write
     * must not happen. 53 = PUSH EBX (SDM Vol.2). */
    static const uint8_t push_ebx[] = {0x53};
    /* SP = 0 underflows on PUSH EBX (SP-4 wraps 64-bit), testing out-of-range stack. */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0ULL), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, push_ebx, 1), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0ULL), 0);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp_before);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_MEM_RANGE);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp_after);
    CHECK_I64(sp_after, sp_before);
    CHECK_I64(wl.n, 0);

    /* Out-of-image fetch still reports TRUNCATED (value 2, unchanged enum). */
    CHECK_I64(TATUM_EMBED_EXEC_OK, 0);
    CHECK_I64(TATUM_EMBED_EXEC_UNSUPPORTED, 1);
    CHECK_I64(TATUM_EMBED_EXEC_TRUNCATED, 2);
    CHECK_I64(TATUM_EMBED_EXEC_BITS, 3);
    CHECK_I64(TATUM_EMBED_EXEC_HALTED, 4);
    CHECK_I64(TATUM_EMBED_EXEC_MEM_RANGE, 5);
    CHECK_STR(tatum_embed_exec_result_message(TATUM_EMBED_EXEC_MEM_RANGE),
              "memory access outside configured flat memory");

    /* load_image overflow is all-or-nothing (-1). */
    cfg.bits = 16;
    cfg.org = 0xFFF0;
    cfg.mem_size = 0x10000;
    TatumEmbedCpu *small = tatum_embed_cpu_create(&cfg);
    CHECK(small != NULL);
    if (small) {
        uint8_t buf[32];
        memset(buf, 0x90, sizeof(buf));
        CHECK_I64(tatum_embed_cpu_load_image(small, buf, sizeof(buf)), -1);
        CHECK_I64(tatum_embed_cpu_mem_read(small, 0xFFF0, &b, 1), 0);
        CHECK_I64(b, 0);
        CHECK_I64(tatum_embed_cpu_mem_read(small, 0x10000, &b, 1), -1); /* OOB */
        tatum_embed_cpu_free(small);
    }

    /* Bad configs rejected with NULL. */
    cfg.mem_size = 0xFFFF;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.mem_size = 0x10000;
    cfg.bits = 8;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    tatum_embed_cpu_free(cpu);
}

static void cpu_profile_config_and_cpuid_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    CHECK_I64(cfg.a20_enabled, 1);
    CHECK_I64(cfg.segmented, 0);
    CHECK(cfg.cpu_profile == NULL);

    cfg.bits = 32;
    cfg.org = 0x100;
    cfg.mem_size = 0x110000;

    /* Unknown profile, profile max_bits below mode, invalid segmented flag,
     * and segmented with 32/64-bit modes are rejected with NULL. */
    cfg.cpu_profile = "no-such-cpu";
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.cpu_profile = "8086";
    cfg.bits = 32;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.bits = 64;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.bits = 16;
    cfg.cpu_profile = NULL;
    cfg.segmented = 2;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.segmented = 1;
    cfg.bits = 32;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.bits = 64;
    CHECK(tatum_embed_cpu_create(&cfg) == NULL);
    cfg.bits = 16;
    TatumEmbedCpu *seg = tatum_embed_cpu_create(&cfg);
    CHECK(seg != NULL);
    if (seg) {
        tatum_embed_cpu_free(seg);
    }
    cfg.segmented = 0;

    CHECK_I64(TATUM_EMBED_EXEC_UD, 6);
    CHECK_STR(tatum_embed_exec_result_message(TATUM_EMBED_EXEC_UD),
              "undefined instruction for configured CPU profile");

    /* 8086 profile: CPUID is undefined and leaves IP/registers unchanged. */
    cfg.cpu_profile = "8086";
    cfg.bits = 16;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t cpuid[] = {0x0F, 0xA2};
        CHECK_I64(tatum_embed_cpu_load_image(cpu, cpuid, sizeof cpuid), 0);
        uint64_t ip0 = 0, ax0 = 0;
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip0);
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
        uint64_t ip1 = 0, ax1 = 0;
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip1);
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax1);
        CHECK_I64(ip1, ip0);
        CHECK_I64(ax1, ax0);
        tatum_embed_cpu_free(cpu);
    }

    /* NULL / "all" are unrestricted: CPUID executes and returns zeros. */
    const char *unrestricted[] = {NULL, "all"};
    for (int i = 0; i < 2; i++) {
        cfg.cpu_profile = unrestricted[i];
        cfg.bits = 32;
        TatumEmbedCpu *c = tatum_embed_cpu_create(&cfg);
        CHECK(c != NULL);
        if (!c) {
            continue;
        }
        static const uint8_t cpuid[] = {0x0F, 0xA2};
        CHECK_I64(tatum_embed_cpu_load_image(c, cpuid, sizeof cpuid), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(c, TATUM_EMBED_REG_AX, 0, 0x12345678ULL), 0);
        CHECK_I64(tatum_embed_cpu_step(c), TATUM_EMBED_EXEC_OK);
        uint64_t ax = 1, bx = 1, cx = 1, dx = 1;
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_AX, 0, &ax);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_BX, 0, &bx);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_CX, 0, &cx);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_DX, 0, &dx);
        CHECK_I64(ax, 0);
        CHECK_I64(bx, 0);
        CHECK_I64(cx, 0);
        CHECK_I64(dx, 0);
        tatum_embed_cpu_free(c);
    }

    /* 486dx leaf 0: GenuineIntel vendor and max basic leaf 1. */
    cfg.cpu_profile = "486dx";
    cfg.bits = 32;
    TatumEmbedCpu *c = tatum_embed_cpu_create(&cfg);
    CHECK(c != NULL);
    if (c) {
        static const uint8_t cpuid[] = {0x0F, 0xA2};
        CHECK_I64(tatum_embed_cpu_load_image(c, cpuid, sizeof cpuid), 0);
        CHECK_I64(tatum_embed_cpu_step(c), TATUM_EMBED_EXEC_OK);
        uint64_t ax = 0, bx = 0, cx = 0, dx = 0;
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_AX, 0, &ax);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_BX, 0, &bx);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_CX, 0, &cx);
        tatum_embed_cpu_reg_get(c, TATUM_EMBED_REG_DX, 0, &dx);
        CHECK_I64(ax, 1);
        CHECK_I64(bx, 0x756e6547ULL);
        CHECK_I64(cx, 0x6c65746eULL);
        CHECK_I64(dx, 0x49656e69ULL);
        tatum_embed_cpu_free(c);
    }

    /* Reset preserves the configured profile gate. */
    cfg.cpu_profile = "386dx";
    cfg.bits = 16;
    c = tatum_embed_cpu_create(&cfg);
    CHECK(c != NULL);
    if (c) {
        static const uint8_t cpuid[] = {0x0F, 0xA2};
        CHECK_I64(tatum_embed_cpu_reset(c, cfg.org), 0);
        CHECK_I64(tatum_embed_cpu_load_image(c, cpuid, sizeof cpuid), 0);
        CHECK_I64(tatum_embed_cpu_step(c), TATUM_EMBED_EXEC_UD);
        tatum_embed_cpu_free(c);
    }

    /* A20 accessors: default on, set/get, NULL handling, preserved by reset. */
    cfg.cpu_profile = NULL;
    cfg.bits = 32;
    c = tatum_embed_cpu_create(&cfg);
    CHECK(c != NULL);
    if (c) {
        CHECK_I64(tatum_embed_cpu_a20(c), 1);
        CHECK_I64(tatum_embed_cpu_set_a20(c, 0), 0);
        CHECK_I64(tatum_embed_cpu_a20(c), 0);
        CHECK_I64(tatum_embed_cpu_reset(c, cfg.org), 0);
        CHECK_I64(tatum_embed_cpu_a20(c), 0);
        CHECK_I64(tatum_embed_cpu_set_a20(c, 7), 0);
        CHECK_I64(tatum_embed_cpu_a20(c), 1);
        tatum_embed_cpu_free(c);
    }
    CHECK_I64(tatum_embed_cpu_set_a20(NULL, 0), -1);
    CHECK_I64(tatum_embed_cpu_a20(NULL), -1);
}

static void cpu_segmented_real_mode_and_a20(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x10000;
    cfg.mem_size = 0x110000;
    cfg.segmented = 1;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }
    CHECK_I64(tatum_embed_cpu_a20(cpu), 1);

    /* CS=0x1000, IP=0 fetches from linear 0x10000 (image base). */
    static const uint8_t prog[] = {0xB8, 0x34, 0x12, 0x8B, 0x06, 0x10,
                                   0x00, 0x89, 0x06, 0x20, 0x00, 0xF4};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof prog), 0);
    uint8_t init[2] = {0x78, 0x56};
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x10010, init, 2), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    uint64_t ax = 0, ip = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    CHECK_I64(ax, 0x1234);
    CHECK_I64(ip, 3);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    CHECK_I64(ax, 0x5678);
    CHECK_I64(ip, 7);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    CHECK_I64(ip, 11);
    uint8_t out[2] = {0, 0};
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x10020, out, 2), 0);
    CHECK_I64(out[0], 0x78);
    CHECK_I64(out[1], 0x56);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x20, out, 2), 0);
    CHECK_I64(out[0], 0);
    CHECK_I64(out[1], 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 1);

    /* ES override: mov es:[0], ax writes linear 0xB8000 and reports the
     * linear address in the write callback. */
    static const uint8_t vga[] = {0x26, 0x89, 0x06, 0x00, 0x00};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_ES, 0, 0xB800), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x0741), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, vga, sizeof vga), 0);
    struct WriteLog wl;
    memset(&wl, 0, sizeof wl);
    tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(wl.n, 2);
    if (wl.n >= 2) {
        CHECK_I64(wl.addr[0], 0xB8000);
        CHECK_I64(wl.old_b[0], 0);
        CHECK_I64(wl.new_b[0], 0x41);
        CHECK_I64(wl.addr[1], 0xB8001);
        CHECK_I64(wl.new_b[1], 0x07);
    }
    tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
    uint8_t v = 0;
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0xB8000, &v, 1), 0);
    CHECK_I64(v, 0x41);

    /* [BP+disp8] defaults to SS even when DS differs. */
    static const uint8_t bp[] = {0x8B, 0x46, 0x04};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DS, 0, 0x3000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BP, 0, 0x10), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, bp, sizeof bp), 0);
    uint8_t ssval[2] = {0x21, 0x43};
    uint8_t dsval[2] = {0x99, 0x99};
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x20014, ssval, 2), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x30014, dsval, 2), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, 0x4321);

    /* A20 toggle: DS=0xFFFF offset 0x10 -> linear 0x100000 on / 0x00000 off. */
    static const uint8_t a20[] = {0x8B, 0x06, 0x10, 0x00};
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DS, 0, 0xFFFF), 0);
    uint8_t hi[2] = {0x11, 0x11};
    uint8_t lo[2] = {0x22, 0x22};
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x100000, hi, 2), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x00000, lo, 2), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, a20, sizeof a20), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, 0x1111);
    uint64_t ax_before = ax;
    CHECK_I64(tatum_embed_cpu_set_a20(cpu, 0), 0);
    CHECK_I64(tatum_embed_cpu_a20(cpu), 0);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, ax_before);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x100000, &v, 1), 0);
    CHECK_I64(v, 0x11);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, a20, sizeof a20), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, 0x2222);

    /* Reset zeroes segments but preserves segmented mode and A20 setting. */
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x10000), 0);
    CHECK_I64(tatum_embed_cpu_a20(cpu), 0);
    uint64_t cs = 1, ds = 1;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DS, 0, &ds);
    CHECK_I64(cs, 0);
    CHECK_I64(ds, 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DS, 0, 0xFFFF), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x100000, hi, 2), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x00000, lo, 2), 0);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, a20, sizeof a20), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
    CHECK_I64(ax, 0x2222);
    tatum_embed_cpu_free(cpu);

    /* Failed segmented write rolls back state and emits no callbacks. */
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.segmented = 1;
    TatumEmbedCpu *small = tatum_embed_cpu_create(&cfg);
    CHECK(small != NULL);
    if (small) {
        static const uint8_t st[] = {0x89, 0x06, 0x20, 0x00};
        CHECK_I64(tatum_embed_cpu_reg_set(small, TATUM_EMBED_REG_DS, 0, 0xFFFF), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(small, TATUM_EMBED_REG_AX, 0, 0x1234), 0);
        uint8_t b77 = 0x77;
        CHECK_I64(tatum_embed_cpu_mem_write(small, 0x20, &b77, 1), 0);
        CHECK_I64(tatum_embed_cpu_load_image(small, st, sizeof st), 0);
        uint64_t ip0 = 0, ax0 = 0;
        tatum_embed_cpu_reg_get(small, TATUM_EMBED_REG_IP, 0, &ip0);
        tatum_embed_cpu_reg_get(small, TATUM_EMBED_REG_AX, 0, &ax0);
        struct WriteLog wl2;
        memset(&wl2, 0, sizeof wl2);
        tatum_embed_cpu_set_mem_write_cb(small, on_write, &wl2);
        CHECK_I64(tatum_embed_cpu_step(small), TATUM_EMBED_EXEC_MEM_RANGE);
        CHECK_I64(wl2.n, 0);
        uint64_t ip1 = 0, ax1 = 0;
        tatum_embed_cpu_reg_get(small, TATUM_EMBED_REG_IP, 0, &ip1);
        tatum_embed_cpu_reg_get(small, TATUM_EMBED_REG_AX, 0, &ax1);
        CHECK_I64(ip1, ip0);
        CHECK_I64(ax1, ax0);
        uint8_t b = 0;
        CHECK_I64(tatum_embed_cpu_mem_read(small, 0x20, &b, 1), 0);
        CHECK_I64(b, 0x77);
        tatum_embed_cpu_free(small);
    }

    /* Flat 16-bit mode ignores DS and still rejects segment prefixes. */
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.segmented = 0;
    TatumEmbedCpu *flat = tatum_embed_cpu_create(&cfg);
    CHECK(flat != NULL);
    if (flat) {
        static const uint8_t code[] = {0x8B, 0x06, 0x10, 0x00};
        CHECK_I64(tatum_embed_cpu_reg_set(flat, TATUM_EMBED_REG_DS, 0, 0x1000), 0);
        uint8_t m[2] = {0x78, 0x56};
        CHECK_I64(tatum_embed_cpu_mem_write(flat, 0x10, m, 2), 0);
        CHECK_I64(tatum_embed_cpu_load_image(flat, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_step(flat), TATUM_EMBED_EXEC_OK);
        uint64_t fax = 0;
        tatum_embed_cpu_reg_get(flat, TATUM_EMBED_REG_AX, 0, &fax);
        CHECK_I64(fax, 0x5678);
        static const uint8_t pfx[] = {0x26, 0x90};
        CHECK_I64(tatum_embed_cpu_load_image(flat, pfx, sizeof pfx), 0);
        uint64_t ip0 = 0, ip1 = 0;
        tatum_embed_cpu_reg_get(flat, TATUM_EMBED_REG_IP, 0, &ip0);
        CHECK_I64(tatum_embed_cpu_step(flat), TATUM_EMBED_EXEC_UNSUPPORTED);
        tatum_embed_cpu_reg_get(flat, TATUM_EMBED_REG_IP, 0, &ip1);
        CHECK_I64(ip1, ip0);
        tatum_embed_cpu_free(flat);
    }
}

static void cpu_16bit_hlt_and_write_coalescing_and_reentry(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.mem_size = 0x110000;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (!cpu) {
        return;
    }

    /* 16-bit: C6 06 00 20 77  -> mov byte [0x2000], 0x77 (SDM C6 /0 imm8)
     *         C6 06 00 20 77  -> same value again (old == new -> no callback)
     *         C6 06 00 20 88  -> new value 0x88
     *         F4              -> hlt */
    static const uint8_t prog[] = {0xC6, 0x06, 0x00, 0x20, 0x77, 0xC6, 0x06, 0x00,
                                   0x20, 0x77, 0xC6, 0x06, 0x00, 0x20, 0x88, 0xF4};
    CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof(prog)), 0);
    struct WriteLog wl;
    memset(&wl, 0, sizeof(wl));
    wl.self = cpu;
    tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(wl.n, 1);
    if (wl.n >= 1) {
        CHECK_I64(wl.addr[0], 0x2000);
        CHECK_I64(wl.old_b[0], 0);
        CHECK_I64(wl.new_b[0], 0x77);
    }

    wl.do_reenter = 1;
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* old == new */
    CHECK_I64(wl.n, 1); /* unchanged byte produces no write event */

    wl.do_reenter = 1; /* next write triggers re-entrant step attempt */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(wl.n, 2);
    if (wl.n >= 2) {
        CHECK_I64(wl.old_b[1], 0x77);
        CHECK_I64(wl.new_b[1], 0x88);
    }
    CHECK_I64(wl.reentrant_rc, TATUM_EMBED_EXEC_UNSUPPORTED);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* HLT */
    CHECK_I64(tatum_embed_cpu_halted(cpu), 1);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_HALTED);

    /* reset clears halted, resets IP to new org and keeps RAM contents. */
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x200), 0);
    CHECK_I64(tatum_embed_cpu_halted(cpu), 0);
    uint8_t b = 0;
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, &b, 1), 0);
    CHECK_I64(b, 0x88);
    uint64_t ip = 0;
    tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
    CHECK_I64(ip, 0x200);

    /* Wide flat memory above 64 KiB in internal exec_init_mem path: tested in
     * test_exec; here 32-bit CPU at org > 64 KiB fetches and runs correctly. */
    TatumEmbedCpuConfig hi;
    tatum_embed_cpu_config_init(&hi);
    hi.bits = 32;
    hi.org = 0x10000;
    hi.mem_size = 0x20000;
    TatumEmbedCpu *wide = tatum_embed_cpu_create(&hi);
    CHECK(wide != NULL);
    if (wide) {
        static const uint8_t mov32[] = {0xB8, 0x78, 0x56, 0x34, 0x12}; /* mov eax,12345678h */
        CHECK_I64(tatum_embed_cpu_load_image(wide, mov32, sizeof(mov32)), 0);
        CHECK_I64(tatum_embed_cpu_step(wide), TATUM_EMBED_EXEC_OK);
        uint64_t v = 0;
        tatum_embed_cpu_reg_get(wide, TATUM_EMBED_REG_AX, 0, &v);
        CHECK_I64(v, 0x12345678ULL);
        tatum_embed_cpu_free(wide);
    }
    tatum_embed_cpu_free(cpu);
}

/* ---------------- TC-479 / ADR-0286 Phase 4 public contract ---------------- */

static void cpu_phase4_fault_and_alu_public_contract(void) {
    CHECK_I64(TATUM_EMBED_EXEC_FAULT, 8);
    CHECK_STR(tatum_embed_exec_result_message(TATUM_EMBED_EXEC_FAULT),
              "instruction fault delivered through real-mode IVT");

    /* Segmented 16-bit + 8086 profile: CPUID raises #UD delivered via IVT[6]. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.cpu_profile = "8086";
        cfg.segmented = 1;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cpuid[] = {0x0F, 0xA2};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            uint8_t ivt[4] = {0x00, 0x30, 0x00, 0x20}; /* IP=0x3000 CS=0x2000 */
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x18, ivt, 4), 0);
            uint8_t fill[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2FFF2, fill, 6), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cpuid, sizeof cpuid), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            wl.self = cpu;
            wl.do_reenter = 1;
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            CHECK_I64(wl.n, 6);
            CHECK_I64(wl.reentrant_rc, TATUM_EMBED_EXEC_UNSUPPORTED);
            if (wl.n >= 6) { /* first-touch order: FLAGS, CS, IP */
                CHECK_I64(wl.addr[0], 0x2FFF6);
                CHECK_I64(wl.new_b[0], 0x41);
                CHECK_I64(wl.addr[1], 0x2FFF7);
                CHECK_I64(wl.new_b[1], 0x03);
                CHECK_I64(wl.addr[2], 0x2FFF4);
                CHECK_I64(wl.new_b[2], 0x00);
                CHECK_I64(wl.addr[3], 0x2FFF5);
                CHECK_I64(wl.new_b[3], 0x10);
                CHECK_I64(wl.addr[4], 0x2FFF2);
                CHECK_I64(wl.new_b[4], 0x00);
                CHECK_I64(wl.addr[5], 0x2FFF3);
                CHECK_I64(wl.new_b[5], 0x01);
            }
            uint64_t ip = 0, cs = 0, sp = 0, flags = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_FLAGS, 0, &flags);
            CHECK_I64(ip, 0x3000);
            CHECK_I64(cs, 0x2000);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(flags, 0x0041);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            uint8_t frame[6];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
            static const uint8_t want_frame[] = {0x00, 0x01, 0x00, 0x10, 0x41, 0x03};
            CHECK(memcmp(frame, want_frame, 6) == 0);

            /* reset keeps profile/segmented/frame bytes; fault repeats. */
            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x10100), 0);
            tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);
            CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip), 0);
            CHECK_I64(ip, 0x0100);
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
            CHECK(memcmp(frame, want_frame, 6) == 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cpuid, sizeof cpuid), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + 8086 profile keeps TATUM_EMBED_EXEC_UD. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "8086";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cpuid[] = {0x0F, 0xA2};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cpuid, sizeof cpuid), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
            uint64_t ip = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            CHECK_I64(ip, 0x100);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* 32-bit + 386 profile keeps TATUM_EMBED_EXEC_UD. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 32;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "386dx";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cpuid[] = {0x0F, 0xA2};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cpuid, sizeof cpuid), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Playground example instruction sequences run on the public API:
     * mov rax,-1; and rax,0x5f; xor eax,eax; test al,1; add rdi,2;
     * cmp rcx,2000; lea rsi,[rel +0x10] (NASM 3.02 encodings). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t prog[] = {
                0x48, 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, /* mov rax,-1 */
                0x48, 0x83, 0xE0, 0x5F,                                     /* and rax,0x5f */
                0x31, 0xC0,                                                 /* xor eax,eax */
                0xA8, 0x01,                                                 /* test al,1 */
                0x48, 0x83, 0xC7, 0x02,                                     /* add rdi,2 */
                0x48, 0x81, 0xF9, 0xD0, 0x07, 0x00, 0x00,                   /* cmp rcx,2000 */
                0x48, 0x8D, 0x35, 0x10, 0x00, 0x00, 0x00                    /* lea rsi,[rel+16] */
            };
            CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof prog), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DI, 0, 5), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 2000), 0);
            uint64_t v = 0;
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &v);
            CHECK(v == 0xFFFFFFFFFFFFFFFFULL);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &v);
            CHECK_I64(v, 0x5F);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_PF), 1);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &v);
            CHECK_I64(v, 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DI, 0, &v);
            CHECK_I64(v, 7);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &v);
            CHECK_I64(v, 2000);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SI, 0, &v);
            CHECK_I64(v, 0x100 + 29 + 7 + 0x10); /* next IP 0x124 + 0x10 */
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 7);
            tatum_embed_cpu_free(cpu);
        }
    }
}

/* ---------------- TC-480 / ADR-0287 Phase 5 public contract ---------------- */

static void cpu_phase5_divide_public_contract(void) {
    CHECK_I64(TATUM_EMBED_EXEC_DIVIDE, 9);
    CHECK_STR(tatum_embed_exec_result_message(TATUM_EMBED_EXEC_DIVIDE),
              "divide error (no real-mode IVT delivery)");

    /* Flat 16-bit div by zero returns EXEC_DIVIDE with zero state change. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t div_bx[] = {0xF7, 0xF3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, div_bx, sizeof div_bx), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            TatumEmbedCpuState before, after;
            tatum_embed_cpu_state_init(&before);
            tatum_embed_cpu_state_init(&after);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_DIVIDE);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
            CHECK(memcmp(&before, &after, sizeof before) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 32-bit and 64-bit #DE return EXEC_DIVIDE. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 32;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t div_ebx[] = {0xF7, 0xF3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, div_ebx, sizeof div_ebx), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_DIVIDE);
            tatum_embed_cpu_free(cpu);
        }
    }
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t div_rbx[] = {0x48, 0xF7, 0xF3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, div_rbx, sizeof div_rbx), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_DIVIDE);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit #DE: vector-0 IVT frame delivered through write
     * callbacks, EXEC_FAULT returned, counters unchanged, re-entry rejected. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t div_bx[] = {0xF7, 0xF3};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            uint8_t ivt[4] = {0x00, 0x40, 0x00, 0x30}; /* IP=0x4000 CS=0x3000 */
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0, ivt, 4), 0);
            uint8_t fill[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2FFF2, fill, 6), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, div_bx, sizeof div_bx), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            wl.self = cpu;
            wl.do_reenter = 1;
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            CHECK_I64(wl.n, 6);
            CHECK_I64(wl.reentrant_rc, TATUM_EMBED_EXEC_UNSUPPORTED);
            if (wl.n >= 6) { /* first-touch order: FLAGS, CS, IP */
                CHECK_I64(wl.addr[0], 0x2FFF6);
                CHECK_I64(wl.new_b[0], 0x41);
                CHECK_I64(wl.addr[1], 0x2FFF7);
                CHECK_I64(wl.new_b[1], 0x03);
                CHECK_I64(wl.addr[2], 0x2FFF4);
                CHECK_I64(wl.new_b[2], 0x00);
                CHECK_I64(wl.addr[3], 0x2FFF5);
                CHECK_I64(wl.new_b[3], 0x10);
                CHECK_I64(wl.addr[4], 0x2FFF2);
                CHECK_I64(wl.new_b[4], 0x00);
                CHECK_I64(wl.addr[5], 0x2FFF3);
                CHECK_I64(wl.new_b[5], 0x01);
            }
            uint64_t ip = 0, cs = 0, sp = 0, flags = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_FLAGS, 0, &flags);
            CHECK_I64(ip, 0x4000);
            CHECK_I64(cs, 0x3000);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(flags, 0x0041);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            uint8_t frame[6];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
            static const uint8_t want_frame[] = {0x00, 0x01, 0x00, 0x10, 0x41, 0x03};
            CHECK(memcmp(frame, want_frame, 6) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
}

static void cpu_phase5_string_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t prog[] = {
            0xB8, 0x20, 0x07, /* mov ax, 0x0720 */
            0xBF, 0x00, 0x20, /* mov di, 0x2000 */
            0xB9, 0x04, 0x00, /* mov cx, 4 */
            0xF3, 0xAB,       /* rep stosw */
            0xF4              /* hlt */
        };
        CHECK_I64(tatum_embed_cpu_load_image(cpu, prog, sizeof prog), 0);
        struct WriteLog wl;
        memset(&wl, 0, sizeof wl);
        tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
        for (int i = 0; i < 3; i++) {
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        }
        TatumEmbedCpuState snap;
        tatum_embed_cpu_state_init(&snap);
        CHECK_I64(tatum_embed_cpu_get_state(cpu, &snap), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        static const uint8_t want[8] = {0x20, 0x07, 0x20, 0x07, 0x20, 0x07, 0x20, 0x07};
        uint8_t got[8];
        CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, got, 8), 0);
        CHECK(memcmp(got, want, 8) == 0);
        uint64_t di = 0, cx = 0, ip = 0;
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DI, 0, &di);
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &cx);
        tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
        CHECK_I64(di, 0x2008);
        CHECK_I64(cx, 0);
        CHECK_I64(ip, 0x10B);
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 4);
        CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 12);
        CHECK_I64(wl.n, 8);
        if (wl.n >= 8) {
            CHECK_I64(wl.addr[0], 0x2000);
            CHECK_I64(wl.new_b[0], 0x20);
            CHECK_I64(wl.addr[1], 0x2001);
            CHECK_I64(wl.new_b[1], 0x07);
            CHECK_I64(wl.addr[6], 0x2006);
            CHECK_I64(wl.new_b[6], 0x20);
            CHECK_I64(wl.addr[7], 0x2007);
            CHECK_I64(wl.new_b[7], 0x07);
        }
        /* Replay from the pre-REP snapshot with cleared destination memory. */
        static const uint8_t zeros[8] = {0, 0, 0, 0, 0, 0, 0, 0};
        CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, zeros, 8), 0);
        memset(&wl, 0, sizeof wl);
        tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
        CHECK_I64(tatum_embed_cpu_set_state(cpu, &snap), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, got, 8), 0);
        CHECK(memcmp(got, want, 8) == 0);
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 4);
        CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 12);
        CHECK_I64(wl.n, 8);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase6_integer_public_contract(void) {
    /* TC-481 / ADR-0288 D1-D4 through the public API: 186/386 integer forms,
     * per-instruction CPU profile gating, write callbacks and #UD delivery. */

    /* Flat 16-bit + "8086": 186/386 forms return EXEC_UD with no state change. */
    {
        static const uint8_t cases[][4] = {
            {0x60, 0, 0, 0},       /* PUSHA */
            {0x6A, 0x7F, 0, 0},    /* PUSH imm8 */
            {0x0F, 0xB6, 0xC3, 0}, /* MOVZX */
        };
        static const size_t lens[] = {1, 2, 3};
        for (int i = 0; i < 3; i++) {
            TatumEmbedCpuConfig cfg;
            tatum_embed_cpu_config_init(&cfg);
            cfg.bits = 16;
            cfg.org = 0x100;
            cfg.mem_size = 0x10000;
            cfg.cpu_profile = "8086";
            TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
            CHECK(cpu != NULL);
            if (cpu) {
                CHECK_I64(tatum_embed_cpu_load_image(cpu, cases[i], lens[i]), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 2), 0);
                TatumEmbedCpuState before, after;
                tatum_embed_cpu_state_init(&before);
                tatum_embed_cpu_state_init(&after);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                CHECK(memcmp(&before, &after, sizeof before) == 0);
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
                tatum_embed_cpu_free(cpu);
            }
        }
    }
    /* Flat 16-bit + "8086": LAHF (baseline) still executes. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "8086";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t lahf[] = {0x9F};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, lahf, sizeof lahf), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1200), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0x0300); /* AH = CF(1) | fixed bit1 = 0x03 */
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "80186": PUSHA executes with 16 write callbacks in push
     * order, POPA reads back with no writes; 0F AF still returns EXEC_UD. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "80186";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t pusha[] = {0x60};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, pusha, sizeof pusha), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 2), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 3), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 4), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BP, 0, 6), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SI, 0, 7), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DI, 0, 8), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            /* The public layer suppresses callbacks for bytes whose value
             * does not change: 8 low bytes + both original-SP bytes = 9. */
            CHECK_I64(wl.n, 9);
            if (wl.n >= 9) {
                CHECK_I64(wl.addr[0], 0xFFFC); /* AX low byte */
                CHECK_I64(wl.new_b[0], 1);
                CHECK_I64(wl.addr[4], 0xFFF4); /* original SP low byte */
                CHECK_I64(wl.new_b[4], 0xFE);
                CHECK_I64(wl.addr[5], 0xFFF5);
                CHECK_I64(wl.new_b[5], 0xFF);
                CHECK_I64(wl.addr[8], 0xFFEE); /* DI low byte */
                CHECK_I64(wl.new_b[8], 8);
            }
            uint64_t sp = 0, ip = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            CHECK_I64(sp, 0xFFEE);
            CHECK_I64(ip, 0x101);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 17);

            static const uint8_t popa[] = {0x61};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, popa, sizeof popa), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_IP, 0, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DI, 0, 0), 0);
            memset(&wl, 0, sizeof wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(wl.n, 0); /* POPA writes no memory */
            uint64_t ax = 0, di = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DI, 0, &di);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            CHECK_I64(ax, 1);
            CHECK_I64(di, 8);
            CHECK_I64(sp, 0xFFFE);
            tatum_embed_cpu_set_mem_write_cb(cpu, NULL, NULL);

            static const uint8_t imul2[] = {0x0F, 0xAF, 0xC3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, imul2, sizeof imul2), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_IP, 0, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "386": 186/386 forms execute (movsx, imul imm). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "386";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t movsx[] = {0x0F, 0xBE, 0xC3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, movsx, sizeof movsx), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x80), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0xFF80);

            static const uint8_t imul3[] = {0x6B, 0xC3, 0x03};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, imul3, sizeof imul3), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_IP, 0, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 4), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 12);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* 64-bit default profile: PUSHA stays mode-invalid (EXEC_UNSUPPORTED). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t pusha[] = {0x60};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, pusha, sizeof pusha), 0);
            TatumEmbedCpuState before, after;
            tatum_embed_cpu_state_init(&before);
            tatum_embed_cpu_state_init(&after);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UNSUPPORTED);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
            CHECK(memcmp(&before, &after, sizeof before) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit + "8086": PUSH imm8 raises #UD and delivers the
     * vector-6 frame through write callbacks (EXEC_FAULT, counters 0). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        cfg.cpu_profile = "8086";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t push_imm[] = {0x6A, 0x7F};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            uint8_t ivt[4] = {0x00, 0x40, 0x00, 0x30}; /* IP=0x4000 CS=0x3000 */
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x18, ivt, 4), 0);
            uint8_t fill[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2FFF2, fill, 6), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, push_imm, sizeof push_imm), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            wl.self = cpu;
            wl.do_reenter = 1;
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            CHECK_I64(wl.n, 6);
            CHECK_I64(wl.reentrant_rc, TATUM_EMBED_EXEC_UNSUPPORTED);
            if (wl.n >= 6) { /* first-touch order: FLAGS, CS, IP */
                CHECK_I64(wl.addr[0], 0x2FFF6);
                CHECK_I64(wl.new_b[0], 0x41);
                CHECK_I64(wl.addr[4], 0x2FFF2);
                CHECK_I64(wl.new_b[4], 0x00);
                CHECK_I64(wl.addr[5], 0x2FFF3);
                CHECK_I64(wl.new_b[5], 0x01);
            }
            uint64_t ip = 0, cs = 0, sp = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            CHECK_I64(ip, 0x4000);
            CHECK_I64(cs, 0x3000);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit + "80186": ENTER executes and writes its frame. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        cfg.cpu_profile = "80186";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t enter[] = {0xC8, 0x04, 0x00, 0x00};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BP, 0, 0x1234), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, enter, sizeof enter), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(wl.n, 2);
            if (wl.n >= 2) {
                CHECK_I64(wl.addr[0], 0x2FFF6);
                CHECK_I64(wl.new_b[0], 0x34);
                CHECK_I64(wl.addr[1], 0x2FFF7);
                CHECK_I64(wl.new_b[1], 0x12);
            }
            uint64_t bp = 0, sp = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_BP, 0, &bp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            CHECK_I64(bp, 0xFFF6);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 3);
            tatum_embed_cpu_free(cpu);
        }
    }
}

static void cpu_phase7_bitops_public_contract(void) {
    /* TC-482 / ADR-0289 D1-D5 through the public embedding API: Phase 7
     * instructions, per-instruction CPU profile gating (386/486/pentium-pro/
     * all), result codes, counters, snapshot rollback and write callbacks for
     * the memory forms of SETcc, BTS, SHLD, XADD and CMPXCHG. */

    /* Flat 16-bit + "8086": every Phase 7 form returns TATUM_EMBED_EXEC_UD
     * with the state snapshot unchanged and counters at zero; BSWAP with a
     * 16-bit operand size returns TATUM_EMBED_EXEC_UNSUPPORTED. */
    {
        static const uint8_t setcc[] = {0x0F, 0x90, 0xC0};
        static const uint8_t bt[] = {0x0F, 0xA3, 0xC8};
        static const uint8_t xadd[] = {0x0F, 0xC1, 0xD8};
        static const uint8_t cmov[] = {0x0F, 0x44, 0xC3};
        static const uint8_t bswap[] = {0x0F, 0xC8};
        const uint8_t *codes[] = {setcc, bt, xadd, cmov, bswap};
        const size_t lens[] = {sizeof setcc, sizeof bt, sizeof xadd, sizeof cmov, sizeof bswap};
        const int expects[] = {TATUM_EMBED_EXEC_UD, TATUM_EMBED_EXEC_UD, TATUM_EMBED_EXEC_UD,
                               TATUM_EMBED_EXEC_UD, TATUM_EMBED_EXEC_UNSUPPORTED};
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "8086";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            for (int i = 0; i < 5; i++) {
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, codes[i], lens[i]), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 2), 0);
                TatumEmbedCpuState before, after;
                tatum_embed_cpu_state_init(&before);
                tatum_embed_cpu_state_init(&after);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                CHECK_I64(tatum_embed_cpu_step(cpu), expects[i]);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                CHECK(memcmp(&before, &after, sizeof before) == 0);
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            }
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "386": i386 forms execute (SETcc, SHLD); i486 forms
     * (XADD, CMPXCHG) and CMOVcc return TATUM_EMBED_EXEC_UD; BSWAP with a
     * 16-bit operand size returns TATUM_EMBED_EXEC_UNSUPPORTED. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "386";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t setcc[] = {0x0F, 0x94, 0xC0};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, setcc, sizeof setcc), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1200), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0x1201);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 1);

            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            static const uint8_t shld[] = {0x0F, 0xA4, 0xD8, 0x03};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, shld, sizeof shld), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1234), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0xABCD), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0x91A5);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);

            static const uint8_t xadd[] = {0x0F, 0xC1, 0xD8};
            static const uint8_t cmpx[] = {0x0F, 0xB1, 0xD8};
            static const uint8_t cmov[] = {0x0F, 0x44, 0xC3};
            static const uint8_t bswap[] = {0x0F, 0xC8};
            const uint8_t *codes[] = {xadd, cmpx, cmov, bswap};
            const size_t lens[] = {sizeof xadd, sizeof cmpx, sizeof cmov, sizeof bswap};
            const int expects[] = {TATUM_EMBED_EXEC_UD, TATUM_EMBED_EXEC_UD, TATUM_EMBED_EXEC_UD,
                                   TATUM_EMBED_EXEC_UNSUPPORTED};
            for (int i = 0; i < 4; i++) {
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, codes[i], lens[i]), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 2), 0);
                TatumEmbedCpuState before, after;
                tatum_embed_cpu_state_init(&before);
                tatum_embed_cpu_state_init(&after);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                CHECK_I64(tatum_embed_cpu_step(cpu), expects[i]);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                CHECK(memcmp(&before, &after, sizeof before) == 0);
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            }
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "486": memory forms of SETcc, BTS, SHLD, XADD and
     * CMPXCHG execute with first-touch write callbacks; CMOVcc still
     * returns TATUM_EMBED_EXEC_UD with zero state change. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "486";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);

            /* SETcc byte [bx] (0F 94 07): setz writes 1; cycle 1+1 = 2. */
            {
                static const uint8_t code[] = {0x0F, 0x94, 0x07};
                uint8_t zero[2] = {0, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, zero, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 1);
                if (wl.n >= 1) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 0);
                    CHECK_I64(wl.new_b[0], 1);
                }
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 2);
            }
            /* BTS word [bx], ax (0F AB 07): bit 3 set; cycle 1+2+2 = 5. */
            {
                static const uint8_t code[] = {0x0F, 0xAB, 0x07};
                uint8_t zero[2] = {0, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, zero, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 3), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 1);
                if (wl.n >= 1) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 0);
                    CHECK_I64(wl.new_b[0], 8);
                }
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 5);
            }
            /* SHLD word [bx], cx, 3 (0F A4 0F 03): 0x1234 -> 0x91A5 in
             * first-touch order (low byte then high byte); cycle 1+2+2 = 5. */
            {
                static const uint8_t code[] = {0x0F, 0xA4, 0x0F, 0x03};
                uint8_t init[2] = {0x34, 0x12};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xABCD), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 2);
                if (wl.n >= 2) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 0x34);
                    CHECK_I64(wl.new_b[0], 0xA5);
                    CHECK_I64(wl.addr[1], 0x2001);
                    CHECK_I64(wl.old_b[1], 0x12);
                    CHECK_I64(wl.new_b[1], 0x91);
                }
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 5);
            }
            /* XADD word [bx], cx (0F C1 0F): 5 + 3 -> 8, CX <- 5. */
            {
                static const uint8_t code[] = {0x0F, 0xC1, 0x0F};
                uint8_t init[2] = {5, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 3), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 1);
                if (wl.n >= 1) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 5);
                    CHECK_I64(wl.new_b[0], 8);
                }
                uint64_t cx = 0;
                tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &cx);
                CHECK_I64(cx, 5);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 5);
            }
            /* CMPXCHG byte [bx], cl (0F B0 0F): equal writes CL and sets ZF
             * (cycle 1+1+1 = 3); mismatch emits no write callback, loads the
             * accumulator from memory and clears ZF (cycle 1+1 = 2). */
            {
                static const uint8_t code[] = {0x0F, 0xB0, 0x0F};
                uint8_t init[2] = {5, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 5), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 9), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 1);
                if (wl.n >= 1) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 5);
                    CHECK_I64(wl.new_b[0], 9);
                }
                CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 3);

                uint8_t init2[2] = {4, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init2, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 5), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 9), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 0);
                uint64_t ax = 0;
                tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
                CHECK_I64(ax, 4);
                CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 0);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 2);
            }
            /* CMOVcc on "486": TATUM_EMBED_EXEC_UD, zero state change. */
            {
                static const uint8_t code[] = {0x0F, 0x44, 0xC3};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1111), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2222), 0);
                TatumEmbedCpuState before, after;
                tatum_embed_cpu_state_init(&before);
                tatum_embed_cpu_state_init(&after);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
                CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                CHECK(memcmp(&before, &after, sizeof before) == 0);
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            }
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "pentium-pro": CMOVcc executes; "all" is unrestricted
     * and executes both CMOVcc and XADD. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "pentium-pro";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cmov[] = {0x0F, 0x44, 0xC3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmov, sizeof cmov), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1111), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2222), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0x2222);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 1);
            tatum_embed_cpu_free(cpu);
        }

        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "all";
        cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t xadd[] = {0x0F, 0xC1, 0xD8};
            static const uint8_t cmov[] = {0x0F, 0x44, 0xC3};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, xadd, sizeof xadd), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 1), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 2), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 3);

            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmov, sizeof cmov), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1111), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2222), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0x2222);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit + "8086": a gated Phase 7 form delivers vector 6
     * through the IVT, returns TATUM_EMBED_EXEC_FAULT with the 6-byte frame
     * written through callbacks, and leaves counters at zero. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        cfg.cpu_profile = "8086";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t bt[] = {0x0F, 0xA3, 0xC8};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            uint8_t ivt[4] = {0x00, 0x40, 0x00, 0x30}; /* IP=0x4000 CS=0x3000 */
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x18, ivt, 4), 0);
            uint8_t fill[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2FFF2, fill, 6), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, bt, sizeof bt), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            CHECK_I64(wl.n, 6);
            if (wl.n >= 6) { /* first-touch order: FLAGS, CS, IP */
                CHECK_I64(wl.addr[0], 0x2FFF6);
                CHECK_I64(wl.new_b[0], 0x41);
                CHECK_I64(wl.addr[1], 0x2FFF7);
                CHECK_I64(wl.new_b[1], 0x03);
                CHECK_I64(wl.addr[2], 0x2FFF4);
                CHECK_I64(wl.new_b[2], 0x00);
                CHECK_I64(wl.addr[3], 0x2FFF5);
                CHECK_I64(wl.new_b[3], 0x10);
                CHECK_I64(wl.addr[4], 0x2FFF2);
                CHECK_I64(wl.new_b[4], 0x00);
                CHECK_I64(wl.addr[5], 0x2FFF3);
                CHECK_I64(wl.new_b[5], 0x01);
            }
            uint64_t ip = 0, cs = 0, sp = 0, flags = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_FLAGS, 0, &flags);
            CHECK_I64(ip, 0x4000);
            CHECK_I64(cs, 0x3000);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(flags, 0x0041); /* IF/TF cleared; ZF|CF kept */
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            uint8_t frame[6];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
            static const uint8_t want_frame[] = {0x00, 0x01, 0x00, 0x10, 0x41, 0x03};
            CHECK(memcmp(frame, want_frame, sizeof want_frame) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
}

static void cpu_phase8_atomics_public_contract(void) {
    /* TC-483 / ADR-0290 D1-D5 through the public embedding API: LOCK-prefixed
     * memory forms, CMPXCHG8B/CMPXCHG16B and RDRAND/RDSEED, per-instruction
     * CPU profile gating (486/pentium/ivybridge/broadwell/all), result codes,
     * counters, snapshot rollback and write callbacks. */
    static const uint8_t init8[8] = {0x44, 0x33, 0x22, 0x11, 0x88, 0x77, 0x66, 0x55};

    /* Flat 16-bit + "486": locked memory forms execute with first-touch write
     * callbacks; LOCK on a non-lockable opcode or register destination returns
     * TATUM_EMBED_EXEC_UNSUPPORTED; CMPXCHG8B/RDRAND/RDSEED (cx8/rdrand/rdseed
     * missing) return TATUM_EMBED_EXEC_UD with zero state change. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "486";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);

            /* lock add word [bx], 1 (F0 83 07 01): 0xFFFF + 1 -> 0, CF=1,
             * cycle 1+2+2 = 5, two byte callbacks. */
            {
                static const uint8_t code[] = {0xF0, 0x83, 0x07, 0x01};
                uint8_t init[2] = {0xFF, 0xFF};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 2);
                if (wl.n >= 2) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 0xFF);
                    CHECK_I64(wl.new_b[0], 0x00);
                    CHECK_I64(wl.addr[1], 0x2001);
                    CHECK_I64(wl.old_b[1], 0xFF);
                    CHECK_I64(wl.new_b[1], 0x00);
                }
                CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_CF), 1);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 5);
                CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            }
            /* lock xadd word [bx], ax (F0 0F C1 07): mem 5 + AX 3 -> 8, AX 5;
             * cycle 5. */
            {
                static const uint8_t code[] = {0xF0, 0x0F, 0xC1, 0x07};
                uint8_t init[2] = {5, 0};
                CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init, 2), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 3), 0);
                CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
                memset(&wl, 0, sizeof wl);
                CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
                CHECK_I64(wl.n, 1); /* only the changed byte is reported */
                if (wl.n >= 1) {
                    CHECK_I64(wl.addr[0], 0x2000);
                    CHECK_I64(wl.old_b[0], 5);
                    CHECK_I64(wl.new_b[0], 8);
                }
                uint64_t ax = 0;
                tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
                CHECK_I64(ax, 5);
                CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 5);
            }
            /* LOCK nop (F0 90) and LOCK add ax, bx (F0 01 D8): UNSUPPORTED,
             * zero state change. */
            {
                static const uint8_t c_nop[] = {0xF0, 0x90};
                static const uint8_t c_reg[] = {0xF0, 0x01, 0xD8};
                const uint8_t *codes[] = {c_nop, c_reg};
                const size_t lens[] = {sizeof c_nop, sizeof c_reg};
                for (int i = 0; i < 2; i++) {
                    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                    CHECK_I64(tatum_embed_cpu_load_image(cpu, codes[i], lens[i]), 0);
                    TatumEmbedCpuState before, after;
                    tatum_embed_cpu_state_init(&before);
                    tatum_embed_cpu_state_init(&after);
                    CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UNSUPPORTED);
                    CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                    CHECK(memcmp(&before, &after, sizeof before) == 0);
                    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
                }
            }
            /* CMPXCHG8B/RDRAND/RDSEED on "486": UD, zero state change. */
            {
                static const uint8_t c_cmpx8[] = {0x0F, 0xC7, 0x0F};
                static const uint8_t c_rdrand[] = {0x0F, 0xC7, 0xF0};
                static const uint8_t c_rdseed[] = {0x0F, 0xC7, 0xF8};
                const uint8_t *codes[] = {c_cmpx8, c_rdrand, c_rdseed};
                const size_t lens[] = {sizeof c_cmpx8, sizeof c_rdrand, sizeof c_rdseed};
                for (int i = 0; i < 3; i++) {
                    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
                    CHECK_I64(tatum_embed_cpu_load_image(cpu, codes[i], lens[i]), 0);
                    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
                    TatumEmbedCpuState before, after;
                    tatum_embed_cpu_state_init(&before);
                    tatum_embed_cpu_state_init(&after);
                    CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
                    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
                    CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
                    CHECK(memcmp(&before, &after, sizeof before) == 0);
                    CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
                    CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
                }
            }
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 32-bit + "pentium": CMPXCHG8B executes (cx8 present) with an
     * 8-byte write callback and cycle 17; RDRAND raises UD (no rdrand). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 32;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "pentium";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cmpx8[] = {0x0F, 0xC7, 0x0B};
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init8, 8), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x11223344), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x55667788), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0x99AABBCC), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmpx8, sizeof cmpx8), 0);
            memset(&wl, 0, sizeof wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(wl.n, 8);
            if (wl.n >= 8) {
                CHECK_I64(wl.addr[0], 0x2000);
                CHECK_I64(wl.old_b[0], 0x44);
                CHECK_I64(wl.new_b[0], 0x00);
                CHECK_I64(wl.addr[7], 0x2007);
                CHECK_I64(wl.old_b[7], 0x55);
                CHECK_I64(wl.new_b[7], 0x99);
            }
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 17);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);

            static const uint8_t rdrand[] = {0x0F, 0xC7, 0xF0};
            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdrand, sizeof rdrand), 0);
            TatumEmbedCpuState before, after;
            tatum_embed_cpu_state_init(&before);
            tatum_embed_cpu_state_init(&after);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
            CHECK(memcmp(&before, &after, sizeof before) == 0);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "pentium": CMPXCHG8B executes in 16-bit mode. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "pentium";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cmpx8[] = {0x0F, 0xC7, 0x0F};
            /* 16-bit mode registers are masked to 16 bits by the public API;
             * the 32-bit EDX:EAX comparison sees zero upper halves. */
            static const uint8_t init16[8] = {0x44, 0x33, 0x00, 0x00, 0x88, 0x77, 0x00, 0x00};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init16, 8), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x3344), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x7788), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xBBCC), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmpx8, sizeof cmpx8), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 17);
            uint8_t mem[8];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, mem, 8), 0);
            static const uint8_t want16[8] = {0x00, 0x20, 0x00, 0x00, 0xCC, 0xBB, 0x00, 0x00};
            CHECK(memcmp(mem, want16, sizeof want16) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 64-bit + "ivybridge": RDRAND rax executes with the deterministic
     * value 0xF5D4A78173ABB1E1 and CF=1 / OF,SF,ZF,AF,PF=0 (TF/IF/DF kept);
     * RDSEED rax raises UD (no rdseed). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "ivybridge";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t rdrand[] = {0x48, 0x0F, 0xC7, 0xF0};
            static const uint8_t rdseed[] = {0x48, 0x0F, 0xC7, 0xF8};
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_PF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_AF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_SF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_OF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_DF, 1), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdrand, sizeof rdrand), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK(ax == 0xF5D4A78173ABB1E1ULL);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_CF), 1);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_PF), 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_AF), 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_SF), 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_OF), 0);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_TF), 1);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_IF), 1);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_DF), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 1);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);

            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdseed, sizeof rdseed), 0);
            TatumEmbedCpuState before, after;
            tatum_embed_cpu_state_init(&before);
            tatum_embed_cpu_state_init(&after);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD);
            CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
            CHECK(memcmp(&before, &after, sizeof before) == 0);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 64-bit + "broadwell": CMPXCHG16B executes with a 16-byte callback
     * and cycle 33; RDSEED rax executes with 0x9B7E9DAE0A41B299. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "broadwell";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cmpx16[] = {0x48, 0x0F, 0xC7, 0x0B};
            static const uint8_t init16[16] = {0x22, 0x22, 0x22, 0x22, 0x11, 0x11, 0x11, 0x11,
                                               0x44, 0x44, 0x44, 0x44, 0x33, 0x33, 0x33, 0x33};
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init16, 16), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x1111111122222222ULL),
                      0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x3333333344444444ULL),
                      0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0x5555555566666666ULL),
                      0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmpx16, sizeof cmpx16), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(wl.n, 16);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 33);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 1);
            uint8_t mem[16];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, mem, 16), 0);
            static const uint8_t want[16] = {0x00, 0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
                                             0x66, 0x66, 0x66, 0x66, 0x55, 0x55, 0x55, 0x55};
            CHECK(memcmp(mem, want, sizeof want) == 0);

            static const uint8_t rdseed[] = {0x48, 0x0F, 0xC7, 0xF8};
            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdseed, sizeof rdseed), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK(ax == 0x9B7E9DAE0A41B299ULL);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 1);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Flat 16-bit + "all": no gate applies; CMPXCHG8B and RDRAND/RDSEED
     * execute (rdrand ax -> 0xB1E1, rdseed ax -> 0xB299). */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "all";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t rdrand[] = {0x0F, 0xC7, 0xF0};
            static const uint8_t rdseed[] = {0x0F, 0xC7, 0xF8};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdrand, sizeof rdrand), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint64_t ax = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0xB1E1);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_CF), 1);

            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, rdseed, sizeof rdseed), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 0xB299);

            static const uint8_t cmpx8[] = {0x0F, 0xC7, 0x0F};
            static const uint8_t init16[8] = {0x44, 0x33, 0x00, 0x00, 0x88, 0x77, 0x00, 0x00};
            CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, init16, 8), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x3344), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x7788), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xBBCC), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmpx8, sizeof cmpx8), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_ZF), 1);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 17);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit + "486": gated CMPXCHG8B delivers vector 6 through the
     * IVT, returns TATUM_EMBED_EXEC_FAULT with the 6-byte frame written
     * through callbacks, and leaves counters at zero. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        cfg.cpu_profile = "486";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t cmpx8[] = {0x0F, 0xC7, 0x0F};
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_IF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_TF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);
            CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_CF, 1), 0);
            uint8_t ivt[4] = {0x00, 0x40, 0x00, 0x30}; /* IP=0x4000 CS=0x3000 */
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x18, ivt, 4), 0);
            uint8_t fill[6] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2FFF2, fill, 6), 0);
            CHECK_I64(tatum_embed_cpu_load_image(cpu, cmpx8, sizeof cmpx8), 0);
            struct WriteLog wl;
            memset(&wl, 0, sizeof wl);
            tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            CHECK_I64(wl.n, 6);
            uint64_t ip = 0, cs = 0, sp = 0, flags = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &sp);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_FLAGS, 0, &flags);
            CHECK_I64(ip, 0x4000);
            CHECK_I64(cs, 0x3000);
            CHECK_I64(sp, 0xFFF2);
            CHECK_I64(flags, 0x0041);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 0);
            uint8_t frame[6];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2FFF2, frame, 6), 0);
            static const uint8_t want_frame[] = {0x00, 0x01, 0x00, 0x10, 0x41, 0x03};
            CHECK(memcmp(frame, want_frame, sizeof want_frame) == 0);
            tatum_embed_cpu_free(cpu);
        }
    }
}

static void cpu_phase9_system_public_contract(void) {
    /* 64-bit sandybridge: RDTSC, RDTSCP, RDPMC, PAUSE, XGETBV (0x07), XSETBV,
     * SYSENTER/SYSEXIT via trap callback; FXSAVE gated #UD. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 64;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "sandybridge";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            struct TrapPub tp;
            memset(&tp, 0, sizeof tp);
            tp.ret = 1;
            tatum_embed_cpu_set_trap_cb(cpu, pub_trap, &tp);

            static const uint8_t code[] = {
                0x0F, 0x31,       /* RDTSC (pre-step cycle 0) */
                0xF3, 0x90,       /* PAUSE (cycle 1 -> 2) */
                0x0F, 0x01, 0xF9, /* RDTSCP (pre-step cycle 2, ECX=0) */
                0x0F, 0x33,       /* RDPMC ECX=0 (pre-step cycle 3) */
                0x0F, 0x01, 0xD0, /* XGETBV -> 0x07 */
                0x0F, 0x01, 0xD1, /* XSETBV (0x07 valid) */
                0x0F, 0x34,       /* SYSENTER -> trap */
                0x0F, 0x35,       /* SYSEXIT -> trap */
                0x0F, 0xAE, 0x03  /* FXSAVE [rbx] -> #UD on sandybridge */
            };
            CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0x99), 0);

            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* RDTSC */
            uint64_t ax = 0, dx = 0, cx = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DX, 0, &dx);
            CHECK_I64(ax, 0);
            CHECK_I64(dx, 0);

            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* PAUSE */
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* RDTSCP */
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &cx);
            CHECK_I64(ax, 2);
            CHECK_I64(cx, 0);

            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* RDPMC */
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            CHECK_I64(ax, 3);

            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* XGETBV */
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &ax);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DX, 0, &dx);
            CHECK_I64(ax, 0x07);
            CHECK_I64(dx, 0);

            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* XSETBV */
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* SYSENTER */
            CHECK_I64(tp.calls, 1);
            CHECK_I64(tp.kind, TATUM_EMBED_TRAP_SYSCALL);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* SYSEXIT */
            CHECK_I64(tp.calls, 2);

            CHECK_I64(tatum_embed_cpu_step(cpu),
                      TATUM_EMBED_EXEC_OK); /* FXSAVE (TC-486: fxsr via sse) */
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 9);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 521);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* 32-bit pentium2: FXSAVE writes canonical image and fires write callbacks. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 32;
        cfg.org = 0x100;
        cfg.mem_size = 0x10000;
        cfg.cpu_profile = "pentium2";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t code[] = {0x0F, 0xAE, 0x03}; /* FXSAVE [ebx] */
            CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
            uint8_t img[32];
            CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x1000, img, sizeof img), 0);
            CHECK_I64(img[0], 0x7F);
            CHECK_I64(img[1], 0x03);
            CHECK_I64(img[4], 0xFF);
            CHECK_I64(img[24], 0x80);
            CHECK_I64(img[25], 0x1F);
            CHECK_I64(img[28], 0xFF);
            CHECK_I64(img[29], 0xFF);
            CHECK_I64(tatum_embed_cpu_cycle_count(cpu), 513);
            tatum_embed_cpu_free(cpu);
        }
    }
    /* Segmented 16-bit UD2 (0F 0B) delivers vector-6 EXEC_FAULT. */
    {
        TatumEmbedCpuConfig cfg;
        tatum_embed_cpu_config_init(&cfg);
        cfg.bits = 16;
        cfg.org = 0x10100;
        cfg.mem_size = 0x110000;
        cfg.segmented = 1;
        cfg.cpu_profile = "486dx";
        TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
        CHECK(cpu != NULL);
        if (cpu) {
            static const uint8_t ud2[] = {0x0F, 0x0B};
            static const uint8_t ivt6[] = {0x00, 0x40, 0x00, 0x30};
            CHECK_I64(tatum_embed_cpu_load_image(cpu, ud2, sizeof ud2), 0);
            CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0018, ivt6, sizeof ivt6), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CS, 0, 0x1000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SS, 0, 0x2000), 0);
            CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0xFFF8), 0);
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
            uint64_t ip = 0, cs = 0;
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &ip);
            tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &cs);
            CHECK_I64(cs, 0x3000);
            CHECK_I64(ip, 0x4000);
            CHECK_I64(tatum_embed_cpu_insn_count(cpu), 0);
            tatum_embed_cpu_free(cpu);
        }
    }
}

static void cpu_sib_mod0_base5_disp32_regression(void) {
    /* BUG-079: 32-bit flat mov byte [0xB8000], 0x41 (C6 04 25 00 80 0B 00 41) + hlt (F4). */
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x1000;
    cfg.mem_size = 0x110000;
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {0xC6, 0x04, 0x25, 0x00, 0x80, 0x0B, 0x00, 0x41, 0xF4};
        struct WriteLog wl;
        memset(&wl, 0, sizeof wl);
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        tatum_embed_cpu_set_mem_write_cb(cpu, on_write, &wl);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        uint64_t rip = 0;
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &rip), 0);
        CHECK_I64(rip, 0x1008);
        uint8_t byte_val = 0;
        CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0xB8000, &byte_val, 1), 0);
        CHECK_I64(byte_val, 0x41);
        CHECK_I64(wl.n, 1);
        if (wl.n >= 1) {
            CHECK_I64(wl.addr[0], 0xB8000);
            CHECK_I64(wl.new_b[0], 0x41);
        }
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_halted(cpu), 1);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase10_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = "icelake";
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0x0F, 0xAE, 0xE8,       /* lfence */
            0x0F, 0xAE, 0x1B,       /* stmxcsr [ebx] */
            0xF3, 0x0F, 0xB8, 0xC3, /* popcnt eax, ebx */
            0x0F, 0x38, 0xF0, 0x0B  /* movbe ecx, [ebx] */
        };
        uint8_t buf[4] = {0x12, 0x34, 0x56, 0x78};
        uint64_t val = 0;
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
        CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, buf, 4), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2000, buf, 4), 0);
        CHECK_I64(buf[0], 0x80);
        CHECK_I64(buf[1], 0x1F);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK_I64(val, 1); /* popcnt(0x2000) == 1 */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &val), 0);
        CHECK_I64(val, 0x801F0000u);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase11_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = "broadwell";
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0x66, 0x0F, 0xAE, 0x33,       /* clwb [ebx] */
            0xF2, 0x0F, 0x38, 0xF0, 0xC3, /* crc32 eax, bl */
            0x66, 0x0F, 0x38, 0xF6, 0xC3, /* adcx eax, ebx */
            0xF3, 0x0F, 0x38, 0xF6, 0xC3  /* adox eax, ebx */
        };
        uint64_t val = 0;
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0xFFFFFFFFu), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* clwb */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* crc32 eax, 0x00 */
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK(val != 0xFFFFFFFFu);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* adcx */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* adox */
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase12_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = NULL; /* all features enabled */
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0xF3, 0x0F, 0x1E, 0xFA, /* endbr64 */
            0x0F, 0x01, 0xE8,       /* serialize */
            0xF3, 0x0F, 0xC7, 0xF8, /* rdpid rax */
            0x0F, 0x18, 0x0B,       /* prefetcht0 [rbx] */
            0x0F, 0x0D, 0x0B,       /* prefetchw [rbx] */
            0x0F, 0x0D, 0x13        /* prefetchwt1 [rbx] */
        };
        uint64_t val = 0;
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0xDEADBEEFULL), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* endbr64 */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* serialize */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* rdpid */
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK_I64((int64_t)val, 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* prefetcht0 */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* prefetchw */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* prefetchwt1 */
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase13_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = NULL; /* all features enabled */
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0x0F, 0x1F, 0x84, 0x00, 0x00, 0x00, 0x00, 0x00, /* nop [rax+rax*1+0] */
            0x0F, 0x1C, 0x03,                               /* cldemote [rbx] */
            0x0F, 0x0D, 0x03,                               /* prefetch [rbx] */
            0x9B                                            /* fwait */
        };
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0xFFFFFFFF00000000ULL), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* multi-byte nop */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* cldemote */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* prefetch */
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* fwait */
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 4);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase14_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = "haswell";
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0xC4, 0xE2, 0x70, 0xF2, 0xC2, /* andn eax, ecx, edx */
            0xC4, 0xE2, 0x70, 0xF7, 0xC2, /* bextr eax, edx, ecx */
            0xC4, 0xE2, 0x70, 0xF3, 0xCA, /* blsr ecx, edx */
            0xC4, 0xE2, 0x70, 0xF3, 0xD2, /* blsmsk ecx, edx */
            0xC4, 0xE2, 0x70, 0xF3, 0xDA  /* blsi ecx, edx */
        };
        uint64_t val = 0;
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0x00000F0FULL), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x0000FFFFULL), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK_I64(val, 0x0000F0F0ULL);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0x0804ULL), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK_I64(val, 0xFFULL);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 5);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase15_public_contract(void) {
    TatumEmbedCpuConfig cfg;
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cfg.mem_size = 0x10000;
    cfg.cpu_profile = "haswell";
    TatumEmbedCpu *cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    if (cpu) {
        static const uint8_t code[] = {
            0xC4, 0xE2, 0x70, 0xF5, 0xC2,      /* bzhi eax, edx, ecx */
            0xC4, 0xE2, 0x72, 0xF5, 0xC2,      /* pext eax, ecx, edx */
            0xC4, 0xE2, 0x73, 0xF5, 0xC2,      /* pdep eax, ecx, edx */
            0xC4, 0xE2, 0x73, 0xF6, 0xC2,      /* mulx eax, ecx, edx */
            0xC4, 0xE2, 0x71, 0xF7, 0xC2,      /* shlx eax, edx, ecx */
            0xC4, 0xE2, 0x72, 0xF7, 0xC2,      /* sarx eax, edx, ecx */
            0xC4, 0xE2, 0x73, 0xF7, 0xC2,      /* shrx eax, edx, ecx */
            0xC4, 0xE3, 0x7B, 0xF0, 0xC2, 0x04 /* rorx eax, edx, 4 */
        };
        uint64_t val = 0;
        CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 8ULL), 0);
        CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x12345678ULL), 0);
        CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
        CHECK_I64(val, 0x78ULL);
        for (int i = 0; i < 7; i++) {
            CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
        }
        CHECK_I64(tatum_embed_cpu_insn_count(cpu), 8);
        tatum_embed_cpu_free(cpu);
    }
}

static void cpu_phase16_public_contract(void) {
    /* ADR-0316: FSGSBASE, 64-bit FS:/GS: overrides, and versioned TatumEmbedCpuState. */
    static const uint8_t code[] = {
        0xF3, 0x48, 0x0F, 0xAE, 0xD0,                         /* wrfsbase rax */
        0x64, 0x48, 0x89, 0x1C, 0x25, 0x08, 0x00, 0x00, 0x00, /* mov [fs:8], rbx */
        0xF3, 0x48, 0x0F, 0xAE, 0xC9,                         /* rdgsbase rcx */
    };
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    TatumEmbedCpuState st, old_st;
    uint64_t val = 0;
    uint8_t buf[8];
    size_t old_sz = offsetof(TatumEmbedCpuState, fs_base);

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cfg.cpu_profile = "excavator";
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);

    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.fs_base, 0ULL);
    CHECK_I64(st.gs_base, 0ULL);

    st.gs_base = 0x5000ULL;
    CHECK_I64(tatum_embed_cpu_set_state(cpu, &st), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x2000ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x1122334455667788ULL), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &val), 0);
    CHECK_I64(val, 0x5000ULL);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2008ULL, buf, 8), 0);
    CHECK_I64(buf[0], 0x88);
    CHECK_I64(buf[7], 0x11);

    /* Smaller struct_size compatibility: trailing fs_base/gs_base untouched on get, 0 on set. */
    memset(&old_st, 0xAA, sizeof old_st);
    old_st.struct_size = old_sz;
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &old_st), 0);
    CHECK_I64(old_st.struct_size, old_sz);
    CHECK_I64(old_st.fs_base, 0xAAAAAAAAAAAAAAAAULL);
    CHECK_I64(tatum_embed_cpu_set_state(cpu, &old_st), 0);
    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.fs_base, 0ULL);
    CHECK_I64(st.gs_base, 0ULL);

    /* Reset clears fs_base/gs_base. */
    st.fs_base = 0x1234ULL;
    st.gs_base = 0x5678ULL;
    CHECK_I64(tatum_embed_cpu_set_state(cpu, &st), 0);
    CHECK_I64(tatum_embed_cpu_reset(cpu, 0x100), 0);
    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.fs_base, 0ULL);
    CHECK_I64(st.gs_base, 0ULL);
    tatum_embed_cpu_free(cpu);
}

static void cpu_phase17_public_contract(void) {
    /* ADR-0317: assemble & execute indirect CALL/JMP, PUSH/POP r/m, MOVSXD end-to-end. */
    static const char *src = "bits 64\n"
                             "movsxd rax, ecx\n"
                             "push qword [rbx]\n"
                             "pop qword [rbx+8]\n"
                             "call rdx\n"
                             "jmp rdi\n";
    TatumEmbedAsmOptions aopt;
    TatumEmbedAsmResult ares;
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;
    uint8_t buf[8];

    tatum_embed_asm_options_init(&aopt);
    aopt.bits = 64;
    aopt.syntax = TATUM_SYNTAX_NASM;
    CHECK_I64(tatum_embed_assemble(src, &aopt, &ares), 0);

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, ares.bytes, ares.n_bytes), 0);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xFFFFFFFFULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DX, 0, 0x100ULL + ares.n_bytes - 2), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_DI, 0, 0x300ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0x4000ULL), 0);
    buf[0] = 0x78;
    buf[1] = 0x56;
    buf[2] = 0x34;
    buf[3] = 0x12;
    buf[4] = 0x00;
    buf[5] = 0x00;
    buf[6] = 0x00;
    buf[7] = 0x00;
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000ULL, buf, 8), 0);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* movsxd rax, ecx */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0xFFFFFFFFFFFFFFFFULL);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* push qword [rbx] */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* pop qword [rbx+8] */
    memset(buf, 0, sizeof buf);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x2008ULL, buf, 8), 0);
    CHECK_I64(buf[0], 0x78);
    CHECK_I64(buf[3], 0x12);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* call rdx -> jmp rdi */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* jmp rdi */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x300ULL);

    tatum_embed_cpu_free(cpu);
    tatum_embed_asm_result_free(&ares);
}

static void cpu_phase18_public_contract(void) {
    /* ADR-0318: 64-bit 0x67 address-size override end-to-end via embedding API. */
    static const uint8_t code[] = {
        0x67, 0x8B, 0x44, 0x8B, 0x08, /* mov eax, [ebx+ecx*4+8] */
        0x67, 0xE2, 0xF9,             /* loop -7 (ECX, zero-extends to RCX) */
        0x67, 0xE3, 0x01,             /* jecxz +1 */
        0x90,                         /* nop */
        0xF4,                         /* hlt */
    };
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;
    uint8_t buf[4] = {0x78, 0x56, 0x34, 0x12};

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0xFFFFFFFF00002000ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 0xFFFFFFFF00000001ULL), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x200CULL, buf, 4), 0);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x12345678ULL);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* loop: ECX 1 -> 0 */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CX, 0, &val), 0);
    CHECK_I64(val, 0ULL);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* jecxz taken -> hlt */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x10CULL);

    tatum_embed_cpu_free(cpu);
}

static void cpu_phase19_public_contract(void) {
    /* ADR-0319: segmented 16-bit far call -> retf -> jmp far [bx] end-to-end. */
    static const uint8_t entry_code[] = {
        0x9A, 0x00, 0x00, 0x00, 0x10, /* call 0x1000:0x0000 */
        0xFF, 0x2F,                   /* jmp far [bx] */
    };
    static const uint8_t target_code[] = {
        0xCB, /* retf */
    };
    static const uint8_t far_ptr[] = {0x50, 0x00, 0x00, 0x20}; /* 0x2000:0x0050 */
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cfg.mem_size = 0x40000;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, entry_code, sizeof entry_code), 0);
    /* Expand loaded image window or place target inside mem_size: use 0x10000?
     * Keep entry + target both inside image by loading a flat image covering 0x10000.. */
    {
        uint8_t img[0x10001];
        memset(img, 0, sizeof img);
        memcpy(img, entry_code, sizeof entry_code);
        img[0x10000 - 0x100] = target_code[0];
        CHECK_I64(tatum_embed_cpu_load_image(cpu, img, sizeof img), 0);
    }
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0x4000), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x2000), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2000, far_ptr, sizeof far_ptr), 0);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* call 0x1000:0x0000 */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x0000);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &val), 0);
    CHECK_I64(val, 0x1000);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* retf */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x0105);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &val), 0);
    CHECK_I64(val, 0x0000);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* jmp far [bx] */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x0050);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_CS, 0, &val), 0);
    CHECK_I64(val, 0x2000);

    tatum_embed_cpu_free(cpu);
}

static uint32_t p20_pub_in(void *user, uint16_t port, int width) {
    (void)port;
    (void)width;
    uint32_t *v = (uint32_t *)user;
    return (*v)++;
}

static void p20_pub_out(void *user, uint16_t port, int width, uint32_t value) {
    (void)port;
    (void)width;
    uint32_t *v = (uint32_t *)user;
    *v = value;
}

static void cpu_phase20_public_contract(void) {
    /* ADR-0320: segmented 16-bit LDS/LES and REP INSB/OUTSB end-to-end. */
    static const uint8_t code[] = {
        0xC5, 0x37, /* lds si, [bx] */
        0xC4, 0x3F, /* les di, [bx] */
        0xF3, 0x6C, /* rep insb */
        0xF3, 0x6E, /* rep outsb */
    };
    static const uint8_t ptr_ds[] = {0x10, 0x00, 0x00, 0x10}; /* 0x1000:0x0010 */
    static const uint8_t ptr_es[] = {0x20, 0x00, 0x00, 0x20}; /* 0x2000:0x0020 */
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;
    uint32_t port_state = 0x61;
    uint8_t buf[2] = {0, 0};

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cfg.mem_size = 0x40000;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
    tatum_embed_cpu_set_port_cb(cpu, p20_pub_in, p20_pub_out, &port_state);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x0500), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0500, ptr_ds, sizeof ptr_ds), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x10500, ptr_es, sizeof ptr_es), 0);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* lds si, [bx] */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SI, 0, &val), 0);
    CHECK_I64(val, 0x0010);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DS, 0, &val), 0);
    CHECK_I64(val, 0x1000);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* les di, [bx] */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_DI, 0, &val), 0);
    CHECK_I64(val, 0x0020);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_ES, 0, &val), 0);
    CHECK_I64(val, 0x2000);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 2), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* rep insb */
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x20020, buf, 2), 0);
    CHECK_I64(buf[0], 0x61);
    CHECK_I64(buf[1], 0x62);

    buf[0] = 0x7A;
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x10010, buf, 1), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_CX, 0, 1), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* rep outsb */
    CHECK_I64(port_state, 0x7A);

    tatum_embed_cpu_free(cpu);
}

static void cpu_phase21_public_contract(void) {
    /* ADR-0321: 16-bit AAA/DAA/AAM/AAD end-to-end via embedding API. */
    static const uint8_t code[] = {
        0x37,       /* aaa */
        0x27,       /* daa */
        0xD4, 0x0A, /* aam 10 */
        0xD5, 0x0A, /* aad 10 */
    };
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x090E), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* aaa -> 0x0A04 */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x0A04);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x006C), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* daa w/ AF=1,CF=1 -> 0x00D2 */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x00D2);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* aam 10 -> 0x1500 (210) */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x1500);

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* aad 10 -> 0x00D2 (210) */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x00D2);

    tatum_embed_cpu_free(cpu);
}

static int p22_embed_trap(void *user, int kind, int vector) {
    int *got = (int *)user;
    if (kind == TATUM_EMBED_TRAP_INT && vector == 1) {
        *got = 1;
        return 1;
    }
    return 0;
}

static void cpu_phase22_public_contract(void) {
    /* ADR-0322: 0x82, BOUND, INT1 (trap hook), and real-mode LSS end-to-end. */
    static const uint8_t code[] = {
        0x82, 0xC0, 0x05, /* add al, 5 (alias) */
        0x62, 0x07,       /* bound ax, [bx] */
        0xF1,             /* int1 */
        0x0F, 0xB2, 0x27, /* lss sp, [bx] */
    };
    static const uint8_t ptr_and_bounds[4] = {0x00, 0x08, 0x00, 0x03}; /* [0x0800, 0x0300] */
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint64_t val = 0;
    int got_int1 = 0;

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code, sizeof code), 0);
    tatum_embed_cpu_set_trap_cb(cpu, p22_embed_trap, &got_int1);

    /* 0x82 add al, 5 */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x000A), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x000F);

    /* BOUND ax, [bx]: lower=0x0000, upper=0x0100, ax=0x000F in range */
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x0200), 0);
    {
        static const uint8_t b16[4] = {0x00, 0x00, 0x00, 0x01};
        CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0200, b16, sizeof b16), 0);
    }
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);

    /* INT1 trap hook */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(got_int1, 1);

    /* LSS sp, [bx] */
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0200, ptr_and_bounds, sizeof ptr_and_bounds), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &val), 0);
    CHECK_I64(val, 0x0800);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SS, 0, &val), 0);
    CHECK_I64(val, 0x0300);

    tatum_embed_cpu_free(cpu);
}

static void cpu_phase23_public_contract(void) {
    /* ADR-0323: near Jcc rel16, MOVNTI, and UD1/UD0 end-to-end. */
    static const uint8_t code16[] = {
        0x0F, 0x84, 0x02, 0x00, /* jz +2 -> 0x106 */
        0x90, 0x90,             /* skipped */
        0x0F, 0xC3, 0x07,       /* movnti [bx], eax */
        0x0F, 0xB9,             /* ud1 -> IVT[6] */
    };
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    uint8_t ivt6[4] = {0x50, 0x02, 0x00, 0x00}; /* 0000:0250 */
    uint8_t got[4] = {0};
    uint64_t val = 0;

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code16, sizeof code16), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 6 * 4, ivt6, sizeof ivt6), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0x0500), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x0200), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x12345678u), 0);
    CHECK_I64(tatum_embed_cpu_flag_set(cpu, TATUM_EMBED_F_ZF, 1), 0);

    /* Jcc rel16 taken */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x106);

    /* MOVNTI [bx], eax (16-bit reg_set masks AX to 0x5678) */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x0200, got, sizeof got), 0);
    CHECK(got[0] == 0x78 && got[1] == 0x56 && got[2] == 0x00 && got[3] == 0x00);

    /* UD1 -> EXEC_ERR_FAULT through IVT[6] */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_FAULT);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_IP, 0, &val), 0);
    CHECK_I64(val, 0x0250);

    tatum_embed_cpu_free(cpu);
}

static void cpu_phase24_public_contract(void) {
    /* ADR-0325 D1-D4: SHLD/SHRD, LFS/LGS, PUSH/POP FS/GS, segmented FS:/GS: end-to-end. */
    static const uint8_t code16[] = {
        0x0F, 0xA4, 0xC3, 0x04,       /* shld bx, ax, 4 */
        0x0F, 0xB4, 0x1E, 0x20, 0x01, /* lfs bx, [0x0120] */
        0x0F, 0xA0,                   /* push fs */
        0x64, 0xA1, 0x30, 0x00,       /* mov ax, [fs:0x0030] */
        0x0F, 0xA9,                   /* pop gs */
        0xF0, 0x0F, 0xA0,             /* lock push fs -> unsupported */
    };
    static const uint8_t far_ptr[4] = {0x30, 0x00, 0x00, 0x02}; /* off=0x0030, FS=0x0200 */
    static const uint8_t word_abcd[2] = {0x34, 0x12};
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    TatumEmbedCpuState before, after;
    uint8_t stack_sel[2] = {0};
    uint64_t val = 0;

    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code16, sizeof code16), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x0120, far_ptr, sizeof far_ptr), 0);
    CHECK_I64(tatum_embed_cpu_mem_write(cpu, 0x2030, word_abcd, sizeof word_abcd), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0xABCD), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_BX, 0, 0x1234), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0x0500), 0);

    /* SHLD BX, AX, 4: (0x1234 << 4) | (0xABCD >> 12) = 0x234A. */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_BX, 0, &val), 0);
    CHECK_I64(val, 0x234A);
    CHECK_I64(tatum_embed_cpu_flag_get(cpu, TATUM_EMBED_F_CF), 1);

    /* LFS BX, [0x0120] -> BX=0x0030, FS=0x0200, fs_base=0x2000. */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_BX, 0, &val), 0);
    CHECK_I64(val, 0x0030);
    tatum_embed_cpu_state_init(&before);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
    CHECK_I64(before.fs_base, 0x2000);

    /* PUSH FS -> SP=0x04FE and selector 0x0200 on stack. */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &val), 0);
    CHECK_I64(val, 0x04FE);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x04FE, stack_sel, sizeof stack_sel), 0);
    CHECK(stack_sel[0] == 0x00 && stack_sel[1] == 0x02);

    /* 0x64 FS: prefix loads AX from (0x2000 + 0x0030). */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x1234);

    /* POP GS -> GS=0x0200, gs_base=0x2000, SP=0x0500. */
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &val), 0);
    CHECK_I64(val, 0x0500);
    tatum_embed_cpu_state_init(&after);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
    CHECK_I64(after.gs_base, 0x2000);

    /* LOCK PUSH FS fails atomically: state snapshot and IP unchanged. */
    tatum_embed_cpu_state_init(&before);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UNSUPPORTED);
    tatum_embed_cpu_state_init(&after);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
    CHECK_I64(after.ip, before.ip);
    CHECK_I64(after.gpr[TATUM_EMBED_REG_SP], before.gpr[TATUM_EMBED_REG_SP]);
    CHECK_I64(after.flags, before.flags);
    CHECK_I64(after.insn_count, before.insn_count);

    tatum_embed_cpu_free(cpu);
}

static void cpu_phase25_public_contract(void) {
    /* ADR-0326: 8C/8E FS/GS, 8C operand-size width (BUG-098), 64-bit segment stack. */
    static const uint8_t code16[] = {
        0x8E, 0xE0, /* mov fs, ax */
        0x8C, 0xE0, /* mov ax, fs */
        0x8E, 0xE8, /* mov gs, ax */
        0x8C, 0xE8, /* mov ax, gs */
    };
    static const uint8_t code32[] = {0x8C, 0xC0}; /* mov eax, es */
    static const uint8_t code64[] = {
        0x0F, 0xA0, /* push fs */
        0x0F, 0xA9, /* pop gs */
        0x06,       /* push es -> #UD in 64-bit mode */
    };
    TatumEmbedCpuConfig cfg;
    TatumEmbedCpu *cpu;
    TatumEmbedCpuState st, before, after;
    uint64_t val = 0;
    uint8_t slot[8] = {0};

    /* 16-bit segmented: 8E loads FS/GS (base = sel << 4), 8C reads them back. */
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 16;
    cfg.org = 0x100;
    cfg.segmented = 1;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code16, sizeof code16), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x0200), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.fs_base, 0x2000);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0xFFFF), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x0200);

    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x0340), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    tatum_embed_cpu_state_init(&st);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &st), 0);
    CHECK_I64(st.gs_base, 0x3400);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x0340);
    tatum_embed_cpu_free(cpu);

    /* 32-bit flat: 8C C0 writes the full 32-bit destination (BUG-098). */
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 32;
    cfg.org = 0x100;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code32, sizeof code32), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_AX, 0, 0x55667788ULL), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_ES, 0, 0x2B), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK);
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_AX, 0, &val), 0);
    CHECK_I64(val, 0x000000000000002BULL);
    tatum_embed_cpu_free(cpu);

    /* 64-bit flat: PUSH FS / POP GS execute with an 8-byte slot; PUSH ES is #UD. */
    tatum_embed_cpu_config_init(&cfg);
    cfg.bits = 64;
    cfg.org = 0x100;
    cpu = tatum_embed_cpu_create(&cfg);
    CHECK(cpu != NULL);
    CHECK_I64(tatum_embed_cpu_load_image(cpu, code64, sizeof code64), 0);
    CHECK_I64(tatum_embed_cpu_reg_set(cpu, TATUM_EMBED_REG_SP, 0, 0x6000), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* push fs */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &val), 0);
    CHECK_I64(val, 0x5FF8);
    CHECK_I64(tatum_embed_cpu_mem_read(cpu, 0x5FF8, slot, sizeof slot), 0);
    CHECK(slot[0] == 0 && slot[1] == 0); /* null FS selector zero-extended to 8 bytes */

    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_OK); /* pop gs */
    CHECK_I64(tatum_embed_cpu_reg_get(cpu, TATUM_EMBED_REG_SP, 0, &val), 0);
    CHECK_I64(val, 0x6000);

    tatum_embed_cpu_state_init(&before);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &before), 0);
    CHECK_I64(tatum_embed_cpu_step(cpu), TATUM_EMBED_EXEC_UD); /* push es in 64-bit */
    tatum_embed_cpu_state_init(&after);
    CHECK_I64(tatum_embed_cpu_get_state(cpu, &after), 0);
    CHECK_I64(after.ip, before.ip);
    CHECK_I64(after.gpr[TATUM_EMBED_REG_SP], before.gpr[TATUM_EMBED_REG_SP]);
    CHECK_I64(after.insn_count, before.insn_count);
    tatum_embed_cpu_free(cpu);
}

static void run_tests(void) {
    asm_basic_tatum_spans_and_options();
    asm_dialects_nasm_masm_asm86();
    asm_cpu_profile_and_injection_guard();
    asm_diagnostics_structured_and_context_isolated();
    disasm_wrapper_matches_core_and_rejects_bad_bits();
    disasm_anatomy_public_contract();
    cpu_flat_vga_and_register_access();
    cpu_bounds_rollback_and_error_codes();
    cpu_profile_config_and_cpuid_contract();
    cpu_segmented_real_mode_and_a20();
    cpu_16bit_hlt_and_write_coalescing_and_reentry();
    cpu_port_hooks_public_contract();
    cpu_trap_hook_public_contract();
    cpu_irq_counters_public_contract();
    cpu_state_snapshot_and_restore();
    cpu_phase4_fault_and_alu_public_contract();
    cpu_phase5_divide_public_contract();
    cpu_phase5_string_public_contract();
    cpu_phase6_integer_public_contract();
    cpu_phase7_bitops_public_contract();
    cpu_phase8_atomics_public_contract();
    cpu_phase9_system_public_contract();
    cpu_sib_mod0_base5_disp32_regression();
    cpu_phase10_public_contract();
    cpu_phase11_public_contract();
    cpu_phase12_public_contract();
    cpu_phase13_public_contract();
    cpu_phase14_public_contract();
    cpu_phase15_public_contract();
    cpu_phase16_public_contract();
    cpu_phase17_public_contract();
    cpu_phase18_public_contract();
    cpu_phase19_public_contract();
    cpu_phase20_public_contract();
    cpu_phase21_public_contract();
    cpu_phase22_public_contract();
    cpu_phase23_public_contract();
    cpu_phase24_public_contract();
    cpu_phase25_public_contract();
}

TEST_MAIN()
