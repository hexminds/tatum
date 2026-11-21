/* tatum-dbg —— 交互式汇编前端（ADR-0052）。
 *
 * 进入命令态后按单字母命令操作（DOS DEBUG 风格）：`A` 进汇编模式逐行
 * 输入语句，每提交一行就回显「地址 字节 源码」；`D` 转储、`O`/`B` 改
 * 起点与位宽、`W` 写 flat binary、`Q` 退出。
 *
 * 会话模型：`bits` / `org` 两条前导行 + 不断增长的语句文本。每次提交都
 * 把整段会话重新走一遍 lex→parse→exec→assemble（ADR-0052 D2），因此
 * 前向引用的标签与分支松弛都能成立；出错的行从会话里撤回，会话保持在
 * 上一次成功的状态。 */

#include "compat.h"
#include "diag.h"
#include "lang_disasm.h"
#include "lang_run.h"
#include "opts.h"
#include "strutil.h"

#include <ctype.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 前导行数：bits 与 org 各一行，诊断行号按此回折成会话语句序号 */
#define DBG_PREAMBLE_LINES 2
#define DBG_DEFAULT_BITS   16
#define DBG_DEFAULT_ORG    0x100u
#define DBG_MAX_SRC        (1024u * 1024u) /* 会话源码上限（ADR-0052 D7） */
#define DBG_LINE_MAX       1024
#define DBG_BYTES_PER_ROW  8
#define DBG_DUMP_PER_ROW   16
#define DBG_HEX_WIDTH      (DBG_BYTES_PER_ROW * 3 - 1)
#define DBG_DUMP_HEX_WIDTH (DBG_DUMP_PER_ROW * 3 - 1)
#define DBG_DEFAULT_FILE   "tatum-dbg.bin"

#ifndef TATUM_VERSION
#  define TATUM_VERSION "0.1.0"
#endif

typedef struct {
    int      bits;  /* 16 / 32 / 64 */
    uint64_t org;   /* 起始地址 */
    SBuf     body;  /* 会话语句文本（每行以 '\n' 结尾） */
    size_t   nstmt; /* body 里的语句行数 */
    SBuf     image; /* 最近一次成功装配的 flat binary 字节 */
    uint64_t upos;  /* `U` 的起点游标：缺省从上次 `U`/`A` 的位置继续 */
    bool     tty;   /* stdin 与 stdout 都连终端：只有这时才打印提示符 */
} Dbg;

/* ================================================================
 * 诊断
 * ================================================================ */

/* 会话源码是合成的，行号是「前导行 + 语句序号」。这里回折成会话语句
 * 序号（ADR-0052 D6）：INV-06 要的是可定位的坐标，会话内坐标比一个假
 * 的磁盘行号更接近用户看到的东西。 */
static void dbg_sink(void *user, int level, const char *code,
                     const char *file, int line,
                     int col, const char *message) {
    (void)user;
    const char *label = level == DIAG_ERROR     ? "error"
                        : level == DIAG_WARNING ? "warning"
                                                : "note";
    int         n = line - DBG_PREAMBLE_LINES;
    char        tag[24];

    /* 码只在存在时渲染（ADR-0056 D2）；tatum-dbg 与批处理前端口径一致。 */
    if (code) {
        snprintf(tag, sizeof tag, "[%s]", code);
    } else {
        tag[0] = '\0';
    }

    /* 工具级诊断（ADR-0058 D6）：`-b 12` 这类启动参数的错发生在任何会话
     * 语句之前，`read_line` 的「行太长」也一样。它们**没有**会话坐标，
     * 硬套下面的分支会渲染成 `<dbg>:1:`，看着像「第 1 条语句错了」。
     * 判据是「没有源位置」，不需要新参数：`file == NULL` 且 `line == 0`。 */
    if (!file && line == 0) {
        fprintf(stderr, "tatum-dbg: %s%s: %s\n", label, tag, message);
        return;
    }

    if (n < 1) {
        n = 1;
    }
    if (col > 0) {
        fprintf(stderr, "%s:%d:%d: %s%s: %s\n", file ? file : "<dbg>", n, col,
                label, tag, message);
    } else {
        fprintf(stderr, "%s:%d: %s%s: %s\n", file ? file : "<dbg>", n, label,
                tag, message);
    }
}

/* ================================================================
 * 小工具
 * ================================================================ */

static int addr_width(const Dbg *d) { return d->bits == 16 ? 4 : 8; }

/* 十六进制解析（允许 0x 前缀）；位宽不走这条路径（见 cmd_bits）。 */
static bool parse_hex(const char *s, uint64_t *out) {
    if (!s || !*s) {
        return false;
    }
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        s += 2;
    }
    if (!*s) {
        return false;
    }
    uint64_t v = 0;
    for (; *s; s++) {
        int dig;
        if (*s >= '0' && *s <= '9') {
            dig = *s - '0';
        } else if (*s >= 'a' && *s <= 'f') {
            dig = *s - 'a' + 10;
        } else if (*s >= 'A' && *s <= 'F') {
            dig = *s - 'A' + 10;
        } else {
            return false;
        }
        if (v > (UINT64_MAX - (uint64_t)dig) / 16u) {
            return false;
        }
        v = v * 16u + (uint64_t)dig;
    }
    *out = v;
    return true;
}

/* 读一行（去掉行尾换行与空白）。返回 false 表示输入结束。
 * 超长行被截断丢弃：宁可让用户重敲，也不拿半行去汇编。 */
static bool read_line(char *buf, size_t cap) {
    if (!fgets(buf, (int)cap, stdin)) {
        return false;
    }
    size_t n = strlen(buf);
    bool   too_long = false;
    if (n > 0 && buf[n - 1] != '\n' && !feof(stdin)) {
        int c;
        while ((c = getchar()) != '\n' && c != EOF) {
            /* 丢弃行尾剩余内容 */
        }
        too_long = true;
    }
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
                     buf[n - 1] == '\t' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
    }
    if (too_long) {
        diag_error_c("DB001", NULL, 0,
                     "input line too long (max %d bytes)", DBG_LINE_MAX - 1);
        buf[0] = '\0';
    }
    return true;
}

/* ================================================================
 * 装配
 * ================================================================ */

/* 用当前 bits/org 与整段会话源码重汇编一次。img 由调用方初始化。 */
static bool dbg_build(Dbg *d, LangRunImage *img) {
    SBuf src;
    sbuf_init(&src);
    sbuf_printf(&src, "bits %d\norg 0x%llX\n", d->bits,
                (unsigned long long)d->org);
    if (d->body.len > 0) {
        sbuf_putn(&src, d->body.data, d->body.len);
    }

    lang_run_image_init(img);

    Diag  diag;
    diag_init(&diag, dbg_sink, d);
    diag_set_max_errors(&diag, TATUM_DEFAULT_MAX_ERRORS);
    Diag *prev = diag_bind(&diag);
    bool  ok = lang_run_image("<dbg>", src.data ? src.data : "", img);
    diag_unbind(prev);

    sbuf_free(&src);
    return ok;
}

/* 采纳一次成功的装配结果（复制字节：img 随即释放）。 */
static void adopt_image(Dbg *d, const LangRunImage *img) {
    d->image.len = 0;
    if (d->image.data) {
        d->image.data[0] = '\0';
    }
    if (img->bytes.len > 0) {
        sbuf_putn(&d->image, img->bytes.data, img->bytes.len);
    }
}

/* 改 bits/org 之后重建镜像。失败时调用方负责回滚设置并再次调用本函数。 */
static bool dbg_reload(Dbg *d) {
    LangRunImage img;

    if (!dbg_build(d, &img)) {
        lang_run_image_free(&img);
        return false;
    }
    adopt_image(d, &img);
    lang_run_image_free(&img);
    return true;
}

/* 一行语句的回显：地址 + 最多 8 字节 + （首行）源码。 */
static void print_span(const Dbg *d, const LangAsmSpan *sp, const char *src) {
    const int w = addr_width(d);
    size_t    rows = sp->len > 0
                         ? (sp->len + DBG_BYTES_PER_ROW - 1) / DBG_BYTES_PER_ROW
                         : 1;

    for (size_t r = 0; r < rows; r++) {
        size_t base = r * DBG_BYTES_PER_ROW;
        size_t n = sp->len > base ? sp->len - base : 0;
        if (n > DBG_BYTES_PER_ROW) {
            n = DBG_BYTES_PER_ROW;
        }

        printf("%0*llX  ", w, (unsigned long long)(sp->addr + base));

        SBuf hex;
        sbuf_init(&hex);
        for (size_t i = 0; i < n; i++) {
            if (i > 0) {
                sbuf_putc(&hex, ' ');
            }
            sbuf_printf(&hex, "%02X",
                        (unsigned)(sp->bytes ? sp->bytes[base + i] : 0));
        }
        if (r == 0 && src) {
            printf("%-*s  %s", DBG_HEX_WIDTH, hex.data ? hex.data : "", src);
        } else if (hex.len > 0) {
            printf("%s", hex.data);
        }
        sbuf_free(&hex);
        putchar('\n');
    }
}

/* ================================================================
 * 命令
 * ================================================================ */

static void cmd_assemble(Dbg *d);

/* 会话内禁写的指令：它们要么与工具自己的状态（bits/org）冲突，要么改变
 * 转储语义（section）。发现后给一条指向对应命令的提示，不把它记进会话。 */
static bool forbid_directive(const char *line) {
    static const struct {
        const char *name;
        char        hint; /* 0 表示没有对应命令 */
    } banned[] = {{"bits", 'B'}, {"org", 'O'}, {"section", 0}};
    char word[16];
    size_t i = 0;

    while (line[i] == ' ' || line[i] == '\t') {
        i++;
    }
    size_t n = 0;
    while (line[i] != '\0' &&
           (isalnum((unsigned char)line[i]) || line[i] == '_')) {
        if (n + 1 < sizeof word) {
            word[n++] = line[i];
        }
        i++;
    }
    word[n] = '\0';
    for (size_t k = 0; k < sizeof banned / sizeof banned[0]; k++) {
        if (strcasecmp(word, banned[k].name) == 0) {
            if (banned[k].hint) {
                diag_error_c("DB003", NULL, 0,
                             "'%s' is not allowed here; use the %c command",
                             banned[k].name, banned[k].hint);
            } else {
                diag_error_c("DB003", NULL, 0, "'%s' is not allowed here",
                             banned[k].name);
            }
            return true;
        }
    }
    return false;
}

static void cmd_assemble(Dbg *d) {
    char line[DBG_LINE_MAX];
    /* 块起点：`A` 结束后 `U` 从这一块的开头接着看（DOS DEBUG 的游标
     * 语义——写完后光标停在整块的起点，而不是末尾）。 */
    uint64_t a_start = d->org + (uint64_t)d->image.len;

    for (;;) {
        if (d->tty) {
            printf("%0*llX  ", addr_width(d),
                   (unsigned long long)(d->org + d->image.len));
            fflush(stdout);
        }
        if (!read_line(line, sizeof line)) {
            break;
        }
        if (line[0] == '\0') {
            break;
        }
        if (forbid_directive(line)) {
            continue;
        }
        if (d->body.len + strlen(line) + 1 > DBG_MAX_SRC) {
            diag_error_c("DB002", NULL, 0,
                         "session source limit (%u bytes) reached", DBG_MAX_SRC);
            break;
        }

        size_t saved = d->body.len;
        size_t nprev = d->nstmt;
        sbuf_puts(&d->body, line);
        sbuf_putc(&d->body, '\n');
        d->nstmt++;

        LangRunImage img;
        if (!dbg_build(d, &img)) {
            /* 回滚：错误行留在会话里会让后面每一行都报同一批错误 */
            d->body.len = saved;
            if (d->body.data) {
                d->body.data[saved] = '\0';
            }
            d->nstmt = nprev;
            lang_run_image_free(&img);
            continue;
        }

        adopt_image(d, &img);
        bool first = true;
        for (size_t i = 0; i < img.spans.n; i++) {
            const LangAsmSpan *sp = &img.spans.v[i];
            if (sp->line - DBG_PREAMBLE_LINES <= (int)nprev) {
                continue;
            }
            print_span(d, sp, first ? line : NULL);
            first = false;
        }
        lang_run_image_free(&img);
    }
    d->upos = a_start;
}

static void cmd_dump(Dbg *d, const char *args) {
    char     first[64];
    char     second[64];
    uint64_t start = d->org;
    uint64_t len = (uint64_t)d->image.len;

    first[0] = '\0';
    second[0] = '\0';
    if (sscanf(args, "%63s %63s", first, second) >= 1) {
        if (!parse_hex(first, &start)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid address '%s' (hexadecimal expected)", first);
            return;
        }
    }
    if (second[0] != '\0') {
        if (!parse_hex(second, &len)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid length '%s' (hexadecimal expected)", second);
            return;
        }
    }

    if (start < d->org || start - d->org > (uint64_t)d->image.len) {
        diag_error_c("DB005", NULL, 0, "address 0x%llX is outside the image",
                     (unsigned long long)start);
        return;
    }
    size_t off = (size_t)(start - d->org);
    if (len > (uint64_t)d->image.len - off) {
        len = (uint64_t)d->image.len - off;
    }

    const unsigned char *data = (const unsigned char *)d->image.data;
    for (size_t at = 0; at < (size_t)len; at += DBG_DUMP_PER_ROW) {
        size_t n = (size_t)len - at;
        if (n > DBG_DUMP_PER_ROW) {
            n = DBG_DUMP_PER_ROW;
        }
        printf("%0*llX  ", addr_width(d),
               (unsigned long long)(start + at));
        SBuf hex;
        SBuf txt;
        sbuf_init(&hex);
        sbuf_init(&txt);
        for (size_t i = 0; i < n; i++) {
            unsigned char b = data[off + at + i];
            if (i > 0) {
                sbuf_putc(&hex, ' ');
            }
            sbuf_printf(&hex, "%02X", (unsigned)b);
            sbuf_putc(&txt, (b >= 32 && b < 127) ? (char)b : '.');
        }
        printf("%-*s  %s\n", DBG_DUMP_HEX_WIDTH, hex.data ? hex.data : "",
               txt.data ? txt.data : "");
        sbuf_free(&hex);
        sbuf_free(&txt);
    }
}

/* U [addr [n]]：反汇编。缺省从上次 `U`/`A` 的位置起 8 条（ADR-0053 D6）。
 * 地址与条数都按十六进制读，与 `D` 的第二参数同口径。 */
static void cmd_unassemble(Dbg *d, const char *args) {
    char     first[64];
    char     second[64];
    uint64_t start = d->upos;
    uint64_t count = 8;

    first[0] = '\0';
    second[0] = '\0';
    if (sscanf(args, "%63s %63s", first, second) >= 1) {
        if (!parse_hex(first, &start)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid address '%s' (hexadecimal expected)", first);
            return;
        }
    }
    if (second[0] != '\0') {
        if (!parse_hex(second, &count)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid count '%s' (hexadecimal expected)", second);
            return;
        }
    }
    if (start < d->org || start - d->org >= (uint64_t)d->image.len) {
        diag_error_c("DB005", NULL, 0, "address 0x%llX is outside the image",
                     (unsigned long long)start);
        return;
    }

    const unsigned char *data = (const unsigned char *)d->image.data;
    const int            digits = addr_width(d);
    size_t               off = (size_t)(start - d->org);
    uint64_t             addr = start;

    for (uint64_t k = 0; k < count && off < d->image.len; k++) {
        LangDisasmInsn ins;
        int len = lang_disasm_one(data + off, d->image.len - off, d->bits,
                                 addr, &ins);
        if (len <= 0) {
            break;
        }
        lang_disasm_print_row(stdout, digits, addr, data + off, len, &ins);
        off += (size_t)len;
        addr += (uint64_t)len;
    }
    d->upos = addr;
}

static void cmd_org(Dbg *d, const char *args) {
    if (*args == '\0') {
        printf("org 0x%llX\n", (unsigned long long)d->org);
        return;
    }
    uint64_t value;
    if (!parse_hex(args, &value)) {
        diag_error_c("DB004", NULL, 0,
                     "invalid origin '%s' (hexadecimal expected)", args);
        return;
    }
    uint64_t old = d->org;
    d->org = value;
    if (!dbg_reload(d)) {
        /* 新起点让现有会话无法成立（例如 org 与绝对偏移冲突）：撤回设置 */
        d->org = old;
        dbg_reload(d);
        return;
    }
    d->upos = d->org;
    printf("org 0x%llX\n", (unsigned long long)d->org);
}

static void cmd_bits(Dbg *d, const char *args) {
    if (*args == '\0') {
        printf("bits %d\n", d->bits);
        return;
    }
    /* 位宽按十进制读：`b 16` 是 16 位，不是 0x16 —— 与地址的十六进制约定
     * 刻意不同，否则 `b 32` 会读成 50。 */
    if (strcmp(args, "16") != 0 && strcmp(args, "32") != 0 &&
        strcmp(args, "64") != 0) {
        diag_error_c("DB004", NULL, 0,
                     "invalid bit width '%s' (use 16, 32 or 64)", args);
        return;
    }
    int  old = d->bits;
    d->bits = atoi(args);
    if (!dbg_reload(d)) {
        d->bits = old;
        dbg_reload(d);
        return;
    }
    d->upos = d->org;
    printf("bits %d\n", d->bits);
}

static void cmd_write(Dbg *d, const char *args) {
    const char *path = *args ? args : DBG_DEFAULT_FILE;
    FILE       *f = fopen(path, "wb");

    if (!f) {
        diag_error_c("DB006", NULL, 0, "cannot open '%s' for writing", path);
        return;
    }
    size_t n = d->image.len;
    if (n > 0 && fwrite(d->image.data, 1, n, f) != n) {
        diag_error_c("DB006", NULL, 0, "write to '%s' failed", path);
        fclose(f);
        return;
    }
    if (fclose(f) != 0) {
        diag_error_c("DB006", NULL, 0, "write to '%s' failed", path);
        return;
    }
    printf("wrote %zu bytes to %s\n", n, path);
}

static void print_commands(void) {
    fputs("  A               enter assemble mode (empty line returns)\n"
          "  D [addr [len]]  hex dump (default: from origin to end of image)\n"
          "  O [addr]        show or set origin (hexadecimal)\n"
          "  B [16|32|64]    show or set bit width\n"
          "  W [file]        write flat binary (default: " DBG_DEFAULT_FILE
          ")\n"
          "  U [addr [n]]    unassemble (default: 8 instructions from the "
          "last U/A position)\n"
          "  Q               quit\n"
          "  ?               this help\n",
          stdout);
}

static void print_help(void) {
    fputs("tatum-dbg: interactive assembler front end.\ncommands:\n", stdout);
    print_commands();
}

static void print_usage(FILE *out) {
    fputs("usage: tatum-dbg [options]\n"
          "\n"
          "Interactive assembler front end (DOS DEBUG style). Reads commands "
          "from stdin.\n"
          "commands:\n",
          out);
    print_commands();
    fputs("\noptions:\n"
          "  -b, --bits <16|32|64>  initial bit width (default: 16)\n"
          "  -o, --org <addr>       initial origin, hexadecimal (default: "
          "0x100)\n"
          "  -h, --help             show this help and exit\n"
          "  -V, --version          print version and exit\n",
          out);
}

static struct {
    int      bits;
    uint64_t org;
} g_opts;

static const OptSpec DBG_OPTIONS[] = {
    {"bits", 'b', true},
    {"org", 'o', true},
    {"help", 'h', false},
    {"version", 'V', false},
};

/* 命令行：与 tatum 共用同一套 GNU 风格解析（opts.c），语义一致。 */
static int parse_args(int argc, char **argv, bool *want_help, bool *want_version) {
    OptParser parser;
    OptResult r;

    g_opts.bits = DBG_DEFAULT_BITS;
    g_opts.org = DBG_DEFAULT_ORG;
    *want_help = false;
    *want_version = false;

    opt_parser_init(&parser, argc, argv, DBG_OPTIONS,
                    (int)(sizeof DBG_OPTIONS / sizeof DBG_OPTIONS[0]));
    for (;;) {
        OptEvent ev = opt_next(&parser, &r);
        if (ev == OPT_END) {
            return 0;
        }
        if (ev == OPT_ERROR) {
            diag_error_c("DB007", NULL, 0, "%s", r.error);
            print_usage(stderr);
            return 2;
        }
        if (ev == OPT_OPERAND) {
            diag_error_c("DB007", NULL, 0, "unexpected argument '%s'",
                         r.operand);
            print_usage(stderr);
            return 2;
        }
        switch (r.opt) {
        case 'b':
            if (strcmp(r.arg, "16") != 0 && strcmp(r.arg, "32") != 0 &&
                strcmp(r.arg, "64") != 0) {
                diag_error_c("DB007", NULL, 0,
                             "invalid bit width '%s' (use 16, 32 or 64)",
                             r.arg);
                print_usage(stderr);
                return 2;
            }
            g_opts.bits = atoi(r.arg);
            break;
        case 'o':
            if (!parse_hex(r.arg, &g_opts.org)) {
                diag_error_c("DB007", NULL, 0,
                             "invalid origin '%s' (hexadecimal expected)",
                             r.arg);
                print_usage(stderr);
                return 2;
            }
            break;
        case 'h':
            *want_help = true;
            break;
        case 'V':
            *want_version = true;
            break;
        default:
            diag_error_c("DB007", NULL, 0, "unknown option");
            print_usage(stderr);
            return 2;
        }
    }
}

static void cmd_loop(Dbg *d) {
    char line[DBG_LINE_MAX];

    for (;;) {
        if (d->tty) {
            fputs("- ", stdout);
            fflush(stdout);
        }
        if (!read_line(line, sizeof line)) {
            return;
        }

        char *p = line;
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            continue;
        }
        char cmd = (char)tolower((unsigned char)*p++);
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        const char *args = p;

        switch (cmd) {
        case 'a':
            cmd_assemble(d);
            break;
        case 'd':
            cmd_dump(d, args);
            break;
        case 'o':
            cmd_org(d, args);
            break;
        case 'b':
            cmd_bits(d, args);
            break;
        case 'w':
            cmd_write(d, args);
            break;
        case 'q':
            return;
        case '?':
            print_help();
            break;
        case 'u':
            cmd_unassemble(d, args);
            break;
        default:
            diag_error_c("DB008", NULL, 0,
                         "unknown command '%c'; type ? for help", cmd);
            break;
        }
    }
}

/* 进程级诊断上下文（ADR-0058 D6）。`parse_args` 的 `-b 12` 一类错误发生在
 * 任何 `Dbg` 存在之前，没有它就会落到 `diag.c` 的默认 sink 上渲染成
 * `tatum: error[DB007]:`——同一个进程两种前缀。`dbg_build` 里的局部 `Diag`
 * 每次重汇编都要设错误上限，两者靠 `diag_bind` 的嵌套正确恢复外层。
 *
 * `max_errors` 不另外设：`diag_init` 的默认是 0（不限制），这正是交互会话
 * 需要的口径——连打 21 条错命令不该被「too many errors」闸住，那是批处理
 * （`TATUM_DEFAULT_MAX_ERRORS`）的规矩。 */
static Diag g_diag;

int main(int argc, char **argv) {
    bool want_help = false;
    bool want_version = false;

    diag_init(&g_diag, dbg_sink, NULL);
    diag_bind(&g_diag);

    int rc = parse_args(argc, argv, &want_help, &want_version);

    if (rc != 0) {
        return rc;
    }
    if (want_help) {
        print_usage(stdout);
        return 0;
    }
    if (want_version) {
        printf("tatum-dbg %s\n", TATUM_VERSION);
        return 0;
    }

    Dbg d;
    memset(&d, 0, sizeof d);
    d.bits = g_opts.bits;
    d.org = g_opts.org;
    d.upos = d.org;
    d.tty = tatum_isatty(stdin) && tatum_isatty(stdout);
    sbuf_init(&d.body);
    sbuf_init(&d.image);

    printf("tatum-dbg %s (bits %d, org 0x%llX)\n", TATUM_VERSION, d.bits,
           (unsigned long long)d.org);
    fflush(stdout);

    cmd_loop(&d);

    sbuf_free(&d.body);
    sbuf_free(&d.image);
    return 0;
}
