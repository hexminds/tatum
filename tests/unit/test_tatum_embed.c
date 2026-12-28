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
    const char *sec_src =
        "section .text\n"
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
        {TATUM_EMBED_ANAT_LEGACY_PREFIX, 0, 1},
        {TATUM_EMBED_ANAT_OPCODE, 1, 2},
        {TATUM_EMBED_ANAT_MODRM, 3, 1},
        {TATUM_EMBED_ANAT_SIB, 4, 1},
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
};

static void on_write(void *user, uint64_t addr, uint8_t old_b, uint8_t new_b) {
    struct WriteLog *wl = (struct WriteLog *)user;
    if (wl->do_reenter && wl->self) {
        wl->do_reenter = 0;
        wl->reentrant_rc = tatum_embed_cpu_step(wl->self);
    }
    if (wl->n < 64) {
        wl->addr[wl->n] = addr;
        wl->old_b[wl->n] = old_b;
        wl->new_b[wl->n] = new_b;
    }
    wl->n++;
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
    static const uint8_t prog[] = {0xB8, 0x34, 0x12, 0x8B, 0x06, 0x10, 0x00,
                                   0x89, 0x06, 0x20, 0x00, 0xF4};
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
    static const uint8_t prog[] = {0xC6, 0x06, 0x00, 0x20, 0x77,
                                   0xC6, 0x06, 0x00, 0x20, 0x77,
                                   0xC6, 0x06, 0x00, 0x20, 0x88, 0xF4};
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
}

TEST_MAIN()
