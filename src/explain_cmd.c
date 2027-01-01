/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* `tatum --explain` / `--explain-bytes` 的实现（TC-527 / ADR-0310）。
 *
 * 两个模式汇合到同一条「解码 → 渲染」路径：文本模式经 `tatum_embed_assemble`
 * 在内存中汇编一条指令（与嵌入 API 同一管线，诊断自带源位置），字节模式解析
 * 十六进制 token；随后统一走 `lang_disasm_one_gate()`（字节段解剖 + ISA 门控 +
 * disp8×N 比例），渲染 ADR-0310 D3 钉死的报告块。字节模式的解码失败是硬错误
 * （严格语义，与 fail-soft 的 `--disasm` 相反）：交互式解剖静默回落会印出错误
 * 的报告。诊断码 CL026–CL029 的分工见 `diag_codes.def`。
 */

#include "explain_cmd.h"

#include "compat.h"
#include "diag.h"
#include "lang_disasm.h"
#include "tatum/tatum.h"
#include "tatum/tatum_embed.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 诊断渲染（与 cli_run.c 的 cli_diag_sink 同一版式：主题化默认渲染）
 * ================================================================ */

typedef struct {
    const TatumTheme *theme;
    int enabled;
} ExplainSinkCtx;

static void explain_sink(void *user, int level, const char *code, const char *file, int line,
                         int col, const char *message) {
    ExplainSinkCtx *ctx = (ExplainSinkCtx *)user;
    diag_render_default(stderr, ctx ? ctx->theme : NULL, ctx ? ctx->enabled : 0, level, code, file,
                        line, col, message);
}

static void explain_fail(const char *code, const char *fmt, ...) {
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    diag_error_c(code, NULL, 0, "%s", msg);
}

/* ================================================================
 * 十六进制解析（字节模式）
 * ================================================================ */

static int hexval(int c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

static bool is_tok_sep(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == ',';
}

/* token 只接受 1–2 位十六进制（可选 0x 前缀）。0 成功；-1 非法 token
 * （bad_off 记录原始串里的字符偏移）；-2 超容量（EXPLAIN_MAX_BYTES 内不会
 * 发生，防御性保留）。空串按 -1 处理（至少一个字节）。 */
#define EXPLAIN_MAX_BYTES 15
static int parse_hex_bytes(const char *s, unsigned char *out, size_t *out_n, size_t *bad_off) {
    size_t n = 0;
    const char *p = s;

    *out_n = 0;
    for (;;) {
        while (is_tok_sep((unsigned char)*p)) {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        *bad_off = (size_t)(p - s);
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            p += 2;
        }
        if (hexval((unsigned char)p[0]) < 0) {
            return -1;
        }
        int hi = hexval((unsigned char)p[0]);
        int lo = hexval((unsigned char)p[1]);
        if (lo >= 0) {
            p += 2;
        } else {
            p += 1;
        }
        if (*p != '\0' && !is_tok_sep((unsigned char)*p)) {
            *bad_off = (size_t)(p - s);
            return -1; /* 3 位以上连写 */
        }
        if (n >= EXPLAIN_MAX_BYTES) {
            return -2;
        }
        out[n++] = (unsigned char)((hi << 4) | (lo < 0 ? 0 : lo));
    }
    if (n == 0) {
        return -1;
    }
    *out_n = n;
    return 0;
}

/* ================================================================
 * 文本模式：effective bits（leading bits 行 / 方言默认）
 * ================================================================ */

static int dialect_default_bits(int syntax) {
    /* tatum 原生源默认 64（lang_asm_internal.h）；NASM 系方言是 NASM 的
     * 16 位初始模式（preproc.c）。 */
    return syntax == TATUM_SYNTAX_TATUM ? 64 : 16;
}

/* 跳过空行/注释行后，若首个内容行是 `bits 16|32|64`（可带 [ ] 括号，
 * ADR-0208），返回该宽度；否则返回 -1。 */
static int leading_bits_line(const char *src) {
    const char *p = src;

    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\r') {
            p++;
        }
        if (*p == '\n') {
            p++;
            continue;
        }
        if (*p == ';') { /* 注释行 */
            while (*p && *p != '\n') {
                p++;
            }
            continue;
        }
        break;
    }
    const char *line = p;
    const char *end = strchr(line, '\n');
    size_t len = end ? (size_t)(end - line) : strlen(line);

    /* 容忍 [bits 64] 与 bits 64 两种写法 */
    if (len > 0 && line[0] == '[') {
        line++;
        len--;
        while (len > 0 && (line[len - 1] == ' ' || line[len - 1] == '\r' || line[len - 1] == ']')) {
            len--;
        }
    }
    if (len < 7 || strncmp(line, "bits", 4) != 0) {
        return -1;
    }
    const char *q = line + 4;
    if (*q != ' ' && *q != '\t') {
        return -1;
    }
    while (*q == ' ' || *q == '\t') {
        q++;
    }
    const char *num = q;
    while (*q >= '0' && *q <= '9') {
        q++;
    }
    if (q == num || (size_t)(q - num) > 2) {
        return -1;
    }
    /* 数字后只允许行尾/空白/注释/']' */
    if (*q != '\0' && *q != ';' && *q != ' ' && *q != '\t' && *q != '\r' && *q != '\n' &&
        *q != ']') {
        return -1;
    }
    int v = 0;
    for (const char *d = num; d < q; d++) {
        v = v * 10 + (*d - '0');
    }
    if (v != 16 && v != 32 && v != 64) {
        return -1;
    }
    return v;
}

/* ================================================================
 * 渲染（ADR-0310 D3：版式为公共契约，Golden 锁定）
 * ================================================================ */

static const char *const ANAT_KIND[] = {"",    "legacy", "rex",   "rex2", "vex",  "evex",
                                        "xop", "opcode", "modrm", "sib",  "disp", "imm"};
#define ANAT_KIND_COUNT (sizeof ANAT_KIND / sizeof ANAT_KIND[0])

static const char *anat_kind_name(int kind) {
    if (kind > 0 && (size_t)kind < ANAT_KIND_COUNT) {
        return ANAT_KIND[kind];
    }
    return "?";
}

/* 3 位/2 位二进制串（mod/sib 细节用）。 */
static const char *bin3(int v) {
    static const char *T[] = {"000", "001", "010", "011", "100", "101", "110", "111"};
    return (v >= 0 && v < 8) ? T[v] : "???";
}

static const char *bin2(int v) {
    static const char *T[] = {"00", "01", "10", "11"};
    return (v >= 0 && v < 4) ? T[v] : "??";
}

static const char *pp_name(int pp) {
    switch (pp) {
    case 1:
        return "66";
    case 2:
        return "F3";
    case 3:
        return "F2";
    default:
        return "none";
    }
}

/* VEX/EVEX/XOP 的 map 名（m 为 5 位原始值）。 */
static const char *map_name(int m) {
    switch (m) {
    case 1:
        return "0F";
    case 2:
        return "0F38";
    case 3:
        return "0F3A";
    case 5:
        return "MAP5";
    case 6:
        return "MAP6";
    case 7:
        return "MAP7";
    case 8:
        return "XOP8";
    case 9:
        return "XOP9";
    case 10:
        return "XOP10";
    default:
        return "MAP?";
    }
}

static void fmt_hex_bytes(const unsigned char *b, int len, char *out, size_t cap) {
    size_t h = 0;

    out[0] = '\0';
    for (int k = 0; k < len; k++) {
        int w = snprintf(out + h, cap - h, k ? " %02X" : "%02X", (unsigned)b[k]);
        if (w < 0 || (size_t)w >= cap - h) {
            break;
        }
        h += (size_t)w;
    }
}

/* 助记符：ins->text 的首个空白前的 token（含前缀时退化为前缀词，
 * Golden 用例不含该形态）。 */
static void first_token(const char *text, char *out, size_t cap) {
    size_t n = 0;

    while (text[n] && text[n] != ' ' && text[n] != '\t') {
        n++;
    }
    if (n >= cap) {
        n = cap - 1;
    }
    memcpy(out, text, n);
    out[n] = '\0';
}

/* 单个字段的 detail 文本；buf 至少 160 字节。 */
static void render_detail(const unsigned char *bytes, const LangDisasmAnatField *f, int ebits,
                          int disp8n, const LangDisasmInsn *ins, char *out, size_t cap) {
    const unsigned char *b = bytes + f->offset;
    int len = f->len;

    out[0] = '\0';
    switch (f->kind) {
    case LANG_DISASM_ANAT_LEGACY_PREFIX: {
        size_t h = 0;
        static const char *const MEAN[] = {"es", "cs", "ss", "ds", "fs", "gs"};
        for (int k = 0; k < len; k++) {
            const char *m = NULL;
            switch (b[k]) {
            case 0x2E:
                m = "cs";
                break;
            case 0x36:
                m = "ss";
                break;
            case 0x3E:
                m = "ds";
                break;
            case 0x26:
                m = "es";
                break;
            case 0x64:
                m = "fs";
                break;
            case 0x65:
                m = "gs";
                break;
            case 0x66:
                m = "opsize";
                break;
            case 0x67:
                m = "adsize";
                break;
            case 0xF0:
                m = "lock";
                break;
            case 0xF2:
                m = "repne";
                break;
            case 0xF3:
                m = "rep";
                break;
            default:
                break;
            }
            char tok[16];
            if (m) {
                snprintf(tok, sizeof tok, "%s", m);
            } else {
                snprintf(tok, sizeof tok, "pfx%02X", (unsigned)b[k]);
            }
            int w = snprintf(out + h, cap - h, k ? ", %s" : "%s", tok);
            if (w < 0 || (size_t)w >= cap - h) {
                break;
            }
            h += (size_t)w;
        }
        break;
    }
    case LANG_DISASM_ANAT_REX:
        snprintf(out, cap, "W=%d R=%d X=%d B=%d", (b[0] >> 3) & 1, (b[0] >> 2) & 1, (b[0] >> 1) & 1,
                 b[0] & 1);
        break;
    case LANG_DISASM_ANAT_REX2: {
        int payload = (len >= 2) ? b[1] : 0;
        snprintf(out, cap, "W=%d R=%d X=%d B=%d M0=%d", (payload >> 3) & 1, (payload >> 2) & 1,
                 (payload >> 1) & 1, payload & 1, (payload >> 7) & 1);
        break;
    }
    case LANG_DISASM_ANAT_VEX:
        if (len == 2) { /* C5：R vvvv L pp */
            int p1 = b[1];
            snprintf(out, cap, "R=%d v=%d L=%d pp=%s", (((p1 >> 7) & 1) ^ 1),
                     (~((p1 >> 3) & 0xF)) & 0xF, (p1 >> 2) & 1, pp_name(p1 & 3));
        } else { /* C4：RXB m-mmmm W vvvv L pp */
            int p0 = (len >= 2) ? b[1] : 0;
            int p1 = (len >= 3) ? b[2] : 0;
            snprintf(out, cap, "R=%d X=%d B=%d m=%d W=%d v=%d L=%d pp=%s", (((p0 >> 7) & 1) ^ 1),
                     (((p0 >> 6) & 1) ^ 1), (((p0 >> 5) & 1) ^ 1), p0 & 0x1F, (p1 >> 7) & 1,
                     (~((p1 >> 3) & 0xF)) & 0xF, (p1 >> 2) & 1, pp_name(p1 & 3));
        }
        break;
    case LANG_DISASM_ANAT_XOP: {
        int p0 = (len >= 2) ? b[1] : 0;
        int p1 = (len >= 3) ? b[2] : 0;
        snprintf(out, cap, "R=%d X=%d B=%d m=%d W=%d v=%d L=%d pp=%s", (((p0 >> 7) & 1) ^ 1),
                 (((p0 >> 6) & 1) ^ 1), (((p0 >> 5) & 1) ^ 1), p0 & 0x1F, (p1 >> 7) & 1,
                 (~((p1 >> 3) & 0xF)) & 0xF, (p1 >> 2) & 1, pp_name(p1 & 3));
        break;
    }
    case LANG_DISASM_ANAT_EVEX: {
        int p0 = (len >= 2) ? b[1] : 0;
        int p1 = (len >= 3) ? b[2] : 0;
        int p2 = (len >= 4) ? b[3] : 0;
        snprintf(out, cap,
                 "P0=%02X(R=%d X=%d B=%d R4=%d m=%d) P1=%02X(W=%d v=%d pp=%s)"
                 " P2=%02X(z=%d LL=%d b=%d v3=%d k=%d)",
                 p0, (((p0 >> 7) & 1) ^ 1), (((p0 >> 6) & 1) ^ 1), (((p0 >> 5) & 1) ^ 1),
                 (((p0 >> 4) & 1) ^ 1), p0 & 0x7, p1, (p1 >> 7) & 1, (~((p1 >> 3) & 0xF)) & 0xF,
                 pp_name(p1 & 3), p2, (p2 >> 7) & 1, (p2 >> 5) & 3, (p2 >> 4) & 1,
                 (~((p2 >> 3) & 1)) & 1, p2 & 0x7);
        break;
    }
    case LANG_DISASM_ANAT_OPCODE: {
        char mn[32];
        first_token(ins->text, mn, sizeof mn);
        snprintf(out, cap, "%s", mn);
        break;
    }
    case LANG_DISASM_ANAT_MODRM: {
        int mod = (b[0] >> 6) & 3;
        int reg = (b[0] >> 3) & 7;
        int rm = b[0] & 7;
        const char *mark = "";
        if (rm == 4 && mod != 3) {
            mark = "(SIB)";
        } else if (rm == 5 && mod == 0) {
            mark = "(disp32)";
        }
        snprintf(out, cap, "mod=%s reg=%s rm=%s%s", bin2(mod), bin3(reg), bin3(rm), mark);
        break;
    }
    case LANG_DISASM_ANAT_SIB: {
        int scale = (b[0] >> 6) & 3;
        int index = (b[0] >> 3) & 7;
        int base = b[0] & 7;
        if (index == 4) {
            snprintf(out, cap, "scale=%s index=%s(none) base=%s", bin2(scale), bin3(index),
                     bin3(base));
        } else {
            snprintf(out, cap, "scale=%s index=%s base=%s", bin2(scale), bin3(index), bin3(base));
        }
        break;
    }
    case LANG_DISASM_ANAT_DISP: {
        if (len == 1) {
            int raw = (int)(signed char)b[0];
            if (disp8n > 1) {
                snprintf(out, cap, "0x%02X x%d = +0x%X", (unsigned)b[0], disp8n, raw * disp8n);
            } else {
                snprintf(out, cap, "0x%02X (%+d)", (unsigned)b[0], raw);
            }
        } else if (len == 2) {
            int raw = (int)(int16_t)((unsigned)b[0] | ((unsigned)b[1] << 8));
            snprintf(out, cap, "0x%04X (%+d)", (unsigned)((unsigned)b[0] | ((unsigned)b[1] << 8)),
                     raw);
        } else if (len == 4) {
            unsigned u = (unsigned)b[0] | ((unsigned)b[1] << 8) | ((unsigned)b[2] << 16) |
                         ((unsigned)b[3] << 24);
            snprintf(out, cap, "0x%08X (%+d)", u, (int)(int32_t)u);
        } else {
            fmt_hex_bytes(b, len, out, cap);
        }
        break;
    }
    case LANG_DISASM_ANAT_IMM: {
        if (len == 1) {
            snprintf(out, cap, "0x%02X", (unsigned)b[0]);
        } else if (len == 2) {
            snprintf(out, cap, "0x%04X", (unsigned)(b[0] | (b[1] << 8)));
        } else if (len == 4) {
            unsigned u = (unsigned)b[0] | ((unsigned)b[1] << 8) | ((unsigned)b[2] << 16) |
                         ((unsigned)b[3] << 24);
            snprintf(out, cap, "0x%08X", u);
        } else if (len == 8) {
            unsigned long long u = 0;
            for (int k = 7; k >= 0; k--) {
                u = (u << 8) | (unsigned long long)b[k];
            }
            snprintf(out, cap, "0x%016llX", (unsigned long long)u);
        } else {
            fmt_hex_bytes(b, len, out, cap);
        }
        break;
    }
    default:
        snprintf(out, cap, "?");
        break;
    }
}

/* opcode 字段的 map/W 补充：在 anat 里向前找 VEX/EVEX/XOP 段。 */
static void opcode_map_suffix(const unsigned char *bytes, const LangDisasmAnat *anat,
                              const LangDisasmAnatField *f, char *out, size_t cap) {
    out[0] = '\0';
    int p1 = -1;
    int m = -1;
    for (int i = 0; i < anat->n_fields && anat->fields[i].offset < f->offset; i++) {
        const LangDisasmAnatField *pf = &anat->fields[i];
        const unsigned char *pb = bytes + pf->offset;
        if (pf->kind == LANG_DISASM_ANAT_VEX && pf->len >= 3) {
            m = pb[1] & 0x1F;
            p1 = pb[2];
        } else if (pf->kind == LANG_DISASM_ANAT_VEX && pf->len == 2) {
            m = 1; /* 两字节 VEX 恒为 map 0F；无 W 位，恒 W0 */
            p1 = -2;
        } else if (pf->kind == LANG_DISASM_ANAT_XOP && pf->len >= 3) {
            m = pb[1] & 0x1F;
            p1 = pb[2];
        } else if (pf->kind == LANG_DISASM_ANAT_EVEX && pf->len >= 4) {
            m = pb[1] & 0x7;
            p1 = pb[2];
        }
    }
    if (m < 0) {
        return;
    }
    int w = 0;
    if (p1 >= 0) {
        w = (p1 >> 7) & 1;
    }
    snprintf(out, cap, ", map %s, W%d", map_name(m), w);
}

/* cpu 行：门控位升序列出 cpus.dat 键名，全零为 none。 */
static void render_cpu_line(FILE *out, const CpuFeat *gate) {
    if (cpu_feat_is_zero(*gate)) {
        fprintf(out, "cpu:      none\n");
        return;
    }
    fprintf(out, "cpu:      ");
    int first = 1;
    for (unsigned bit = 0; bit < CPU_FEAT_BITS; bit++) {
        if (((gate->w[bit / 64] >> (bit % 64)) & 1ull) == 0) {
            continue;
        }
        const char *name = cpu_feat_name_at(bit);
        char fb[32];
        if (!name) {
            snprintf(fb, sizeof fb, "feat%u", bit);
            name = fb;
        }
        fprintf(out, "%s%s", first ? "" : ", ", name);
        first = 0;
    }
    fputc('\n', out);
}

static void render_report(FILE *out, const char *text_echo, int ebits, const unsigned char *bytes,
                          int len, const LangDisasmInsn *ins, const LangDisasmAnat *anat,
                          const LangDisasmGate *gate) {
    char hex[64];
    char detail[256];
    char suffix[48];

    if (text_echo) {
        fprintf(out, "%-10s%s\n", "text:", text_echo);
    }
    fprintf(out, "%-10s%d\n", "bits:", ebits);
    fmt_hex_bytes(bytes, len, hex, sizeof hex);
    fprintf(out, "%-10s%d bytes (%s)\n", "length:", len, hex);
    fputs("fields:\n", out);
    for (int i = 0; i < anat->n_fields; i++) {
        const LangDisasmAnatField *f = &anat->fields[i];
        char label[12];
        char coord[16];
        char hexf[48];

        const char *base = anat_kind_name(f->kind);
        if (f->kind == LANG_DISASM_ANAT_DISP || f->kind == LANG_DISASM_ANAT_IMM) {
            snprintf(label, sizeof label, "%s%d", base, f->len * 8);
        } else {
            snprintf(label, sizeof label, "%s", base);
        }
        if (f->len == 1) {
            snprintf(coord, sizeof coord, "@%d", f->offset);
        } else {
            snprintf(coord, sizeof coord, "@%d..%d", f->offset, f->offset + f->len - 1);
        }
        fmt_hex_bytes(bytes + f->offset, f->len, hexf, sizeof hexf);
        if (f->kind == LANG_DISASM_ANAT_OPCODE) {
            render_detail(bytes, f, ebits, gate->disp8n, ins, detail, sizeof detail);
            opcode_map_suffix(bytes, anat, f, suffix, sizeof suffix);
            strncat(detail, suffix, sizeof detail - strlen(detail) - 1);
        } else {
            render_detail(bytes, f, ebits, gate->disp8n, ins, detail, sizeof detail);
        }
        fprintf(out, "  %-8s%-8s%-14s%s\n", label, coord, hexf, detail);
    }
    render_cpu_line(out, &gate->gate);
}

/* ================================================================
 * 入口
 * ================================================================ */

int explain_run(const char *text, const char *hex, int syntax, int bits, uint64_t base, FILE *out,
                const TatumTheme *theme, int color_out, int color_err) {
    ExplainSinkCtx sink_ctx;
    Diag diag;
    int rc = 2;

    sink_ctx.theme = theme;
    sink_ctx.enabled = color_err;
    diag_init(&diag, explain_sink, &sink_ctx);
    Diag *prev = diag_bind(&diag);

    unsigned char bytes[EXPLAIN_MAX_BYTES];
    size_t n = 0;
    int ebits = bits;

    if (text) {
        TatumEmbedAsmOptions eopt;
        TatumEmbedAsmResult res;
        int lead = leading_bits_line(text);

        tatum_embed_asm_options_init(&eopt);
        eopt.syntax = syntax;
        eopt.input_name = "<explain>";
        eopt.bits = lead >= 0 ? lead : dialect_default_bits(syntax);
        ebits = eopt.bits;
        memset(&res, 0, sizeof res);
        int ar = tatum_embed_assemble(text, &eopt, &res);
        if (ar < 0) {
            diag_error_c("CL014", NULL, 0, "internal error: embed assembly contract violation");
            goto done;
        }
        for (size_t i = 0; i < res.n_diags; i++) {
            const TatumEmbedDiag *d = &res.diags[i];
            if (d->level == TATUM_DIAG_ERROR) {
                diag_error_c_at(d->code, d->file, d->line, d->col, "%s", d->message);
            } else if (d->level == TATUM_DIAG_WARNING) {
                diag_warn_c_at(d->code, d->file, d->line, d->col, "%s", d->message);
            } else {
                diag_note_c_at(d->code, d->file, d->line, d->col, "%s", d->message);
            }
        }
        if (ar != 0) {
            goto done; /* 汇编失败：诊断已发，退 2 */
        }
        /* 恰好一条产生字节的语句（ADR-0310 D1）。 */
        const TatumEmbedSpan *span = NULL;
        int n_emit = 0;
        for (size_t i = 0; i < res.n_spans; i++) {
            if (res.spans[i].len > 0) {
                n_emit++;
                span = &res.spans[i];
            }
        }
        if (n_emit != 1 || !span || span->len > EXPLAIN_MAX_BYTES ||
            span->byte_offset + (size_t)span->len > res.n_bytes) {
            explain_fail("CL028", "--explain text must produce exactly one instruction");
            goto done;
        }
        memcpy(bytes, res.bytes + span->byte_offset, (size_t)span->len);
        n = (size_t)span->len;
        tatum_embed_asm_result_free(&res);
        /* 解码后立刻渲染；res 已释放，字节在栈上。 */
        {
            LangDisasmInsn ins;
            LangDisasmAnat anat;
            LangDisasmGate gate;
            int len = lang_disasm_one_gate(bytes, n, ebits, base, &ins, &anat, &gate);
            if (!ins.known || ins.reason != LANG_DISASM_OK) {
                explain_fail("CL029", "--explain text decoded to no known instruction form");
                goto done;
            }
            if (len != (int)n) {
                explain_fail("CL028", "--explain text must produce exactly one instruction "
                                      "(trailing bytes)");
                goto done;
            }
            render_report(out, ins.text, ebits, bytes, len, &ins, &anat, &gate);
        }
        rc = 0;
        goto done;
    }

    /* 字节模式 */
    {
        size_t bad_off = 0;
        int pr = parse_hex_bytes(hex, bytes, &n, &bad_off);
        if (pr == -1) {
            explain_fail("CL026", "--explain-bytes: invalid hex byte string at offset %zu",
                         bad_off);
            goto done;
        }
        if (pr == -2) {
            explain_fail("CL026", "--explain-bytes: more than %d bytes", EXPLAIN_MAX_BYTES);
            goto done;
        }
        LangDisasmInsn ins;
        LangDisasmAnat anat;
        LangDisasmGate gate;
        int len = lang_disasm_one_gate(bytes, n, ebits, base, &ins, &anat, &gate);
        if (!ins.known || ins.reason != LANG_DISASM_OK) {
            explain_fail("CL029", "--explain-bytes: bytes match no known instruction form");
            goto done;
        }
        if (len < (int)n) {
            explain_fail("CL027", "--explain-bytes: %zu trailing bytes after one instruction",
                         n - (size_t)len);
            goto done;
        }
        render_report(out, NULL, ebits, bytes, len, &ins, &anat, &gate);
        rc = 0;
    }

done:
    diag_unbind(prev);
    return rc;
}
