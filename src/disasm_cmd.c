/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* `tatum --disasm` 的实现：读文件 → 逐条反汇编 → 打印。
 *
 * 版式与 `tatum-dbg` 的 `U` 命令一致：`地址  字节  文本`。地址列宽随
 * 位宽（16 位 4 位十六进制、32 位 8 位、64 位 16 位），字节列宽 23 后
 * 接两空格。字节一律大写、空格分隔，与清单（`-l`）的写法一致。
 *
 * 反汇编器本身「永不失败」（`design-disassembler.md` §8）：认不出的字节
 * 退成 `db 0xXX`。本文件负责把「为什么退」讲给用户听（ADR-0058）：
 * 四类原因各一个 `DS` 码，默认开、按类只报首条、运行末尾一行汇总。
 * 被 `--suppress` 掉的类既不报也不计数，因此汇总里不会出现它。
 */

#include "disasm_cmd.h"

#include "compat.h"
#include "diag.h"
#include "disasm_container.h"
#include "lang_disasm.h"

#include <inttypes.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ================================================================
 * 诊断渲染（ADR-0058 D3）
 * ================================================================ */

/* 反汇编没有源行号，坐标是「输入文件 + 字节偏移」。`line` 在本文件里承载
 * 偏移，渲染成 `file:+0x1A:`——与清单的地址列同为大写十六进制，便于对齐。
 * 这条约定只在本文件成立，不改 diag.h 的公共语义。
 *
 * 空位置用 **-1** 而不是 0：`line == 0` 在 `diag` 的公共语义里表示「无行号」，
 * 但偏移 0 是一个合法的坐标（文件头的第一个字节认不出是最常见的情形）。
 * 两者只能用符号区分，否则 `+0x0` 永远渲染不出来。
 *
 * 上色（ADR-0103 D5）：只包裹标签与码；`enabled == 0` 时逐字节等同旧输出。 */
typedef struct {
    const TatumTheme *theme;
    int enabled;
} DisasmSinkCtx;

static void disasm_sink(void *user, int level, const char *code, const char *file, int line,
                        int col, const char *message) {
    const char *label = level == DIAG_ERROR ? "error" : level == DIAG_WARNING ? "warning" : "note";
    TatumRole role = level == DIAG_ERROR     ? TATUM_ROLE_ERROR
                     : level == DIAG_WARNING ? TATUM_ROLE_WARNING
                                             : TATUM_ROLE_NOTE;
    DisasmSinkCtx *ctx = (DisasmSinkCtx *)user;
    const TatumTheme *theme = ctx ? ctx->theme : NULL;
    int enabled = ctx ? ctx->enabled : 0;
    (void)col;
    if (!file) {
        fputs("tatum: ", stderr);
    } else if (line >= 0) {
        fprintf(stderr, "%s:+0x%X: ", file, line);
    } else {
        fprintf(stderr, "%s: ", file);
    }
    theme_put(stderr, theme, role, enabled != 0, label);
    fputc('[', stderr);
    theme_put(stderr, theme, TATUM_ROLE_CODE, enabled != 0, code);
    fputs("]: ", stderr);
    fputs(message, stderr);
    fputc('\n', stderr);
}

/* ================================================================
 * 读取输入
 * ================================================================ */

/* 整读一个文件；path 为 "-" 读标准输入。返回 0 成功。 */
static int read_all(const char *path, unsigned char **out, size_t *out_n,
                    unsigned long long max_input_bytes) {
    FILE *fp = NULL;
    bool close_it = false;

    if (strcmp(path, "-") == 0) {
        fp = stdin;
    } else {
        fp = fopen_utf8(path, "rb");
        close_it = true;
    }
    if (!fp) {
        diag_error_c("IO006", NULL, 0, "cannot open '%s'", path);
        return 1;
    }

    size_t cap = 1u << 16;
    size_t n = 0;
    unsigned char *buf = (unsigned char *)malloc(cap);
    if (!buf) {
        diag_error_c("IO001", NULL, 0, "out of memory");
        if (close_it) {
            fclose(fp);
        }
        return 1;
    }
    for (;;) {
        if (n == cap) {
            size_t ncap = cap * 2;
            unsigned char *nbuf = (unsigned char *)realloc(buf, ncap);
            if (!nbuf) {
                free(buf);
                diag_error_c("IO001", NULL, 0, "out of memory");
                if (close_it) {
                    fclose(fp);
                }
                return 1;
            }
            buf = nbuf;
            cap = ncap;
        }
        size_t got = fread(buf + n, 1, cap - n, fp);
        n += got;
        if (max_input_bytes > 0 && (unsigned long long)n > max_input_bytes) {
            diag_error_c("IO008", path, 0,
                         "input file exceeds --max-input-bytes limit (%llu bytes)",
                         max_input_bytes);
            free(buf);
            if (close_it) {
                fclose(fp);
            }
            return 1;
        }
        if (got == 0) {
            break;
        }
    }
    if (ferror(fp)) {
        diag_error_c("IO005", NULL, 0, "read error on '%s'", path);
        free(buf);
        if (close_it) {
            fclose(fp);
        }
        return 1;
    }
    if (close_it) {
        fclose(fp);
    }
    *out = buf;
    *out_n = n;
    return 0;
}

/* 地址列宽（十六进制位数）。 */
static int addr_digits(int bits) { return lang_disasm_addr_digits(bits); }

/* ================================================================
 * 未识别的聚合（ADR-0058 D4）
 * ================================================================ */

/* 四类原因各一档，下标 = reason - 1（`LANG_DISASM_OK` 不参与）。 */
enum { DS_KINDS = 4 };

static const char *const DS_CODE[DS_KINDS] = {"DS001", "DS002", "DS003", "DS004"};

typedef struct {
    const char *path;                   /* 坐标里的「文件」一栏 */
    unsigned long long total;           /* 输入总字节数（汇总的百分比分母） */
    unsigned long long bytes[DS_KINDS]; /* 各类留作数据的字节数（只算未抑制的） */
    unsigned hits[DS_KINDS];            /* 各类命中次数（同上） */
    int reported[DS_KINDS];             /* 该类是否已发过首条 */
} DsStats;

/* 把 len 个字节渲染成 `0x66 0x8E` 形态（最多 15 字节，96 字节够）。 */
static void fmt_bytes(const unsigned char *b, int len, char *out, size_t cap) {
    size_t h = 0;
    out[0] = '\0';
    for (int k = 0; k < len; k++) {
        int w = snprintf(out + h, cap - h, k ? " 0x%02X" : "0x%02X", (unsigned)b[k]);
        if (w < 0 || (size_t)w >= cap - h) {
            break;
        }
        h += (size_t)w;
    }
}

/* 一条未识别：首次出现时报完整诊断，之后只计数。
 *
 * 「首次」的判据是「真的发出去了」：被抑制的 warning 在 report() 里就被
 * 丢弃，`diag_warning_count()` 因此不增——此时既不标记已报，也不计数，
 * 汇总里就不会出现这一类（ADR-0058 D4）。 */
static void ds_count(DsStats *st, int reason, uint64_t off, const unsigned char *bytes, int len) {
    int k = reason - 1;
    if (k < 0 || k >= DS_KINDS) {
        return;
    }
    if (!st->reported[k]) {
        char hex[96];
        int before = diag_warning_count();
        /* 偏移 0 也是合法坐标；只有超过 INT_MAX 才退化成无位置形态。 */
        int line = off > (uint64_t)INT_MAX ? -1 : (int)off;
        fmt_bytes(bytes, len, hex, sizeof hex);
        switch (reason) {
        case LANG_DISASM_UNKNOWN:
            diag_warn_c(DS_CODE[k], st->path, line, "no instruction matches %s", hex);
            break;
        case LANG_DISASM_TRUNCATED:
            diag_warn_c(DS_CODE[k], st->path, line,
                        "instruction truncated: input ends inside an "
                        "instruction (%s)",
                        hex);
            break;
        case LANG_DISASM_PREFIX_ONLY:
            diag_warn_c(DS_CODE[k], st->path, line, "prefix bytes %s with no following opcode",
                        hex);
            break;
        default:
            diag_warn_c(DS_CODE[k], st->path, line,
                        "bytes %s are valid x86 but not expressible in tatum "
                        "syntax",
                        hex);
            break;
        }
        if (diag_warning_count() == before) {
            return; /* 被抑制：不计入汇总 */
        }
        st->reported[k] = 1;
    }
    st->hits[k]++;
    st->bytes[k] += (unsigned long long)len;
}

/* 运行末尾的汇总：只在确实有字节留作数据时发一条。 */
static void ds_summary(const DsStats *st) {
    unsigned long long db = 0;
    char detail[128];
    size_t h = 0;

    for (int k = 0; k < DS_KINDS; k++) {
        db += st->bytes[k];
    }
    if (db == 0) {
        return;
    }
    detail[0] = '\0';
    for (int k = 0; k < DS_KINDS; k++) {
        if (st->hits[k] == 0) {
            continue;
        }
        int w = snprintf(detail + h, sizeof detail - h, "%s%s x%u", h ? ", " : "", DS_CODE[k],
                         st->hits[k]);
        if (w < 0 || (size_t)w >= sizeof detail - h) {
            break;
        }
        h += (size_t)w;
    }
    /* 千分比四舍五入到 0.1%：3/7 要显示 42.9% 而不是 42.8%。 */
    unsigned long long permille = st->total ? (db * 1000ull + st->total / 2) / st->total : 0;
    diag_warn_c("DS005", st->path, -1, "%llu of %llu bytes (%llu.%llu%%) left as data: %s", db,
                st->total, permille / 10, permille % 10, detail);
}

/* ================================================================
 * 入口
 * ================================================================ */

/* One contiguous byte range to disassemble (ADR-0304 / TC-517). */
typedef struct {
    const unsigned char *data;
    size_t size;
    int bits;
    uint64_t base;
    uint64_t file_off; /* diagnostic coordinate: byte offset in the input file */
} DisasmChunk;

static void disasm_decode_chunks(DsStats *st, const DisasmChunk *chunks, size_t n_chunks, FILE *out,
                                 const TatumTheme *theme, int color_out,
                                 const DisasmSymbolTable *symbols) {
    for (size_t ci = 0; ci < n_chunks; ci++) {
        const DisasmChunk *ch = &chunks[ci];
        int digits = addr_digits(ch->bits);
        size_t off = 0;
        uint64_t addr = ch->base;
        /* Symbols are sorted by VA; advance to this chunk's starting address. */
        size_t si = 0;
        if (symbols) {
            while (si < symbols->n && symbols->items[si].va < addr) {
                si++;
            }
        }
        while (off < ch->size) {
            if (symbols && si < symbols->n && symbols->items[si].va <= addr) {
                while (si < symbols->n && symbols->items[si].va <= addr) {
                    if (symbols->items[si].va == addr) {
                        fprintf(out, "%0*llx  %s:\n", digits, (unsigned long long)addr,
                                symbols->items[si].name);
                    }
                    si++;
                }
            }
            LangDisasmInsn ins;
            int len = lang_disasm_one(ch->data + off, ch->size - off, ch->bits, addr, &ins);
            if (len <= 0) {
                break;
            }
            if (color_out) {
                lang_disasm_print_row_themed(out, theme, color_out, digits, addr, ch->data + off,
                                             len, &ins);
            } else {
                /* 颜色关闭（含所有管道/基准）走快路径：ADR-0066 的吞吐基线
                 * 就是量这条路径，ADR-0103 D5 明确不为着色改它。 */
                lang_disasm_print_row(out, digits, addr, ch->data + off, len, &ins);
            }
            if (ins.reason != LANG_DISASM_OK) {
                ds_count(st, ins.reason, ch->file_off + (uint64_t)off, ch->data + off, len);
            }
            off += (size_t)len;
            addr += (uint64_t)len;
        }
    }
}

int disasm_run_file(const char *path, int bits, uint64_t base, FILE *out,
                    const char *const *suppress, int n_suppress, int show_suppressed,
                    const TatumTheme *theme, int color_out, int color_err) {
    return disasm_run_file_limited(path, bits, base, out, suppress, n_suppress, show_suppressed,
                                   theme, color_out, color_err, 0);
}

int disasm_run_file_limited(const char *path, int bits, uint64_t base, FILE *out,
                            const char *const *suppress, int n_suppress, int show_suppressed,
                            const TatumTheme *theme, int color_out, int color_err,
                            unsigned long long max_input_bytes) {
    return disasm_run_auto_limited(path, 1, 0, bits, base, out, suppress, n_suppress,
                                   show_suppressed, theme, color_out, color_err, max_input_bytes);
}

int disasm_run_auto_limited(const char *path, int flat_mode, int show_symbols, int bits,
                            uint64_t base, FILE *out, const char *const *suppress, int n_suppress,
                            int show_suppressed, const TatumTheme *theme, int color_out,
                            int color_err, unsigned long long max_input_bytes) {
    unsigned char *buf = NULL;
    size_t n = 0;
    Diag diag;
    DisasmSinkCtx sink_ctx;
    int rc = 0;

    sink_ctx.theme = theme;
    sink_ctx.enabled = color_err;
    diag_init(&diag, disasm_sink, &sink_ctx);
    Diag *prev = diag_bind(&diag);
    /* 规格在 cli 侧已经校验过（CL017/CL018），这里只管灌进表里。 */
    for (int i = 0; i < n_suppress; i++) {
        (void)diag_add_suppress(&diag, suppress[i]);
    }

    if (read_all(path, &buf, &n, max_input_bytes) != 0) {
        if (show_suppressed) {
            diag_report_suppressed();
        }
        diag_unbind(prev);
        return 1;
    }
    if (n == 0) {
        free(buf);
        if (show_suppressed) {
            diag_report_suppressed();
        }
        diag_unbind(prev);
        return 0;
    }

    DisasmContainer container;
    DisasmChunk flat;
    DisasmChunk *chunks = &flat;
    size_t n_chunks = 1;
    unsigned long long total = (unsigned long long)n;

    memset(&container, 0, sizeof container);
    if (!flat_mode && disasm_container_probe(buf, n, &container) == 0 && container.n_sections > 0) {
        chunks = (DisasmChunk *)calloc(container.n_sections, sizeof *chunks);
        if (!chunks) {
            diag_error_c("IO001", NULL, 0, "out of memory");
            disasm_container_free(&container);
            free(buf);
            diag_unbind(prev);
            return 1;
        }
        total = 0;
        for (size_t i = 0; i < container.n_sections; i++) {
            const DisasmContainerSection *s = &container.sections[i];
            chunks[i].data = s->data;
            chunks[i].size = s->size;
            chunks[i].bits = container.bits;
            chunks[i].base = s->va;
            chunks[i].file_off = (uint64_t)(s->data - buf);
            total += (unsigned long long)s->size;
        }
        n_chunks = container.n_sections;
    } else {
        flat.data = buf;
        flat.size = n;
        flat.bits = bits;
        flat.base = base;
        flat.file_off = 0;
    }

    DsStats st;
    memset(&st, 0, sizeof st);
    st.path = strcmp(path, "-") == 0 ? "<stdin>" : path;
    st.total = total;
    disasm_decode_chunks(&st, chunks, n_chunks, out, theme, color_out,
                         show_symbols && !flat_mode ? &container.symbols : NULL);
    ds_summary(&st);

    if (diag_error_count() != 0) {
        rc = 1;
    }
    /* 抑制统计在解绑之前（ADR-0059 D5）：它读的是本函数自建的那个 Diag。 */
    if (show_suppressed) {
        diag_report_suppressed();
    }
    if (chunks != &flat) {
        free(chunks);
    }
    disasm_container_free(&container);
    free(buf);
    diag_unbind(prev);
    return rc;
}
