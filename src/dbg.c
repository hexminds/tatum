/* tatum-dbg —— 交互式汇编前端（ADR-0052）。
 *
 * 进入命令态后按单字母命令操作（DOS DEBUG 风格）：`A` 进汇编模式逐行
 * 输入语句，每提交一行就回显「地址 字节 源码」；`D` 转储、`O`/`B` 改
 * 起点与位宽、`U` 反汇编、`R` 寄存器、`T` 单步（ADR-0112）、`W` 写
 * flat binary、`Q` 退出。
 *
 * 会话模型：`bits` / `org` 两条前导行 + 不断增长的语句文本。每次提交都
 * 把整段会话重新走一遍 lex→parse→exec→assemble（ADR-0052 D2），因此
 * 前向引用的标签与分支松弛都能成立；出错的行从会话里撤回，会话保持在
 * 上一次成功的状态。 */

#include "compat.h"
#include "console.h"
#include "diag.h"
#include "exec.h"
#include "lang_disasm.h"
#include "lang_run.h"
#include "lineedit.h"
#include "opts.h"
#include "strutil.h"
#include "theme.h"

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
#define DBG_MAX_GO_STEPS   1000000u /* G 连续执行步数上限（ADR-0112 / TC-160） */
#define DBG_MAX_BREAKPOINTS 8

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
    /* 配色（ADR-0103 D5）：两个流各自判定，诊断走 stderr、其余走 stdout。 */
    TatumTheme theme;
    bool       color_out;
    bool       color_err;
    /* 实时高亮（ADR-0104）：只有 tty + 颜色开启 + raw 模式启用成功时才为真。
     * 为假时整条走 `fgets`，输出与上色前逐字节相同。 */
    bool       raw;
    LeState    le;
    LeHistory  hist_cmd;
    LeHistory  hist_src;
    /* 离线执行状态（ADR-0112 / TC-159）：镜像采纳时重置，R/T 命令访问。 */
    ExecCpu    cpu;
    uint8_t    mem[EXEC_MEM_SIZE];
    /* 持久断点（ADR-0113 / TC-161）：会话属性，A/B/O 重装配时保留。 */
    uint64_t   bp[DBG_MAX_BREAKPOINTS];
    int        nbp;
    /* 条件断点与只写观察点（ADR-0114 / TC-162）：同为会话属性。
     * 条件表达式按用户原文保存，求值在每次地址命中时现解析。 */
    struct { uint64_t addr; char expr[64]; } cbp[DBG_MAX_BREAKPOINTS];
    int        ncbp;
    uint64_t   wp[DBG_MAX_BREAKPOINTS];
    int        nwp;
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
    /* 启动参数的错误发生在 Dbg 存在之前（user == NULL）：那时没有主题，
     * 按纯文本渲染。会话内的诊断走 user 指向的 Dbg（ADR-0103 D5）。 */
    const Dbg *d = (const Dbg *)user;
    const TatumTheme *theme = d ? &d->theme : NULL;
    int         enabled = d ? (d->color_err ? 1 : 0) : 0;
    const char *label = level == DIAG_ERROR     ? "error"
                        : level == DIAG_WARNING ? "warning"
                                                : "note";
    TatumRole   role = level == DIAG_ERROR     ? TATUM_ROLE_ERROR
                       : level == DIAG_WARNING ? TATUM_ROLE_WARNING
                                               : TATUM_ROLE_NOTE;
    int         n = line - DBG_PREAMBLE_LINES;

    /* 工具级诊断（ADR-0058 D6）：`-b 12` 这类启动参数的错发生在任何会话
     * 语句之前，`read_line` 的「行太长」也一样。它们**没有**会话坐标，
     * 硬套下面的分支会渲染成 `<dbg>:1:`，看着像「第 1 条语句错了」。
     * 判据是「没有源位置」，不需要新参数：`file == NULL` 且 `line == 0`。 */
    if (!file && line == 0) {
        fputs("tatum-dbg: ", stderr);
    } else {
        if (n < 1) {
            n = 1;
        }
        if (col > 0) {
            fprintf(stderr, "%s:%d:%d: ", file ? file : "<dbg>", n, col);
        } else {
            fprintf(stderr, "%s:%d: ", file ? file : "<dbg>", n);
        }
    }

    theme_put(stderr, theme, role, enabled != 0, label);
    fputc('[', stderr);
    /* 码只在存在时渲染（ADR-0056 D2）；tatum-dbg 与批处理前端口径一致。 */
    if (code) {
        theme_put(stderr, theme, TATUM_ROLE_CODE, enabled != 0, code);
    }
    fputs("]: ", stderr);
    fputs(message, stderr);
    fputc('\n', stderr);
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
static void trim_line(char *buf) {
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' ||
                     buf[n - 1] == '\t' || buf[n - 1] == ' ')) {
        buf[--n] = '\0';
    }
}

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
    trim_line(buf);
    if (too_long) {
        diag_error_c("DB001", NULL, 0,
                     "input line too long (max %d bytes)", DBG_LINE_MAX - 1);
        buf[0] = '\0';
    }
    return true;
}

/* 行读取的三种结局（ADR-0104 D1）。`Ctrl-C` 只丢弃当前行，不结束会话。 */
typedef enum { DBG_LINE_OK = 0, DBG_LINE_EOF, DBG_LINE_CANCEL } DbgLineResult;

/* 两条输入路径的唯一入口：raw 成功时提示符与高亮由 `le_render` 输出，
 * 否则在这里打印提示符再 `fgets`——与上色前逐字节相同。 */
static DbgLineResult dbg_read_line(Dbg *d, char *buf, size_t cap,
                                   const char *prompt, int command_line,
                                   LeHistory *hist) {
    if (d->raw) {
        LeLineStatus st = le_read_line(&d->le, hist, prompt, command_line,
                                       &d->theme, d->color_out, buf, cap);
        if (le_take_truncated(&d->le)) {
            diag_error_c("DB001", NULL, 0,
                         "input line too long (max %d bytes)",
                         DBG_LINE_MAX - 1);
            buf[0] = '\0';
        }
        if (st == LE_LINE_EOF) {
            return DBG_LINE_EOF;
        }
        if (st == LE_LINE_CANCEL) {
            return DBG_LINE_CANCEL;
        }
        /* 粘贴超过队列上限：那批行是整行丢掉的，说一次（ADR-0111 D3）。
         * 取消 / EOF 出口已把计数清掉，所以这里只会为「真的采纳了第一行」
         * 的粘贴报一次。 */
        int dropped = le_pending_take_dropped(&d->le);
        if (dropped > 0) {
            diag_warn_c("DB011", NULL, 0,
                        "paste exceeds the %d-line queue; %d trailing line(s) "
                        "dropped",
                        LE_PEND_MAX, dropped);
        }
        trim_line(buf);
        if (buf[0] != '\0') {
            le_history_add(hist, buf);
        }
        return DBG_LINE_OK;
    }
    if (d->tty) {
        theme_put(stdout, &d->theme, TATUM_ROLE_PROMPT, d->color_out, prompt);
        fflush(stdout);
    }
    return read_line(buf, cap) ? DBG_LINE_OK : DBG_LINE_EOF;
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
    /* 镜像变化后 CPU 状态回到初值：旧镜像的单步结果不能带到新会话。 */
    memset(d->mem, 0, sizeof d->mem);
    exec_init(&d->cpu, d->bits, (uint16_t)d->org, d->mem);
    exec_load_image(&d->cpu, (const uint8_t *)d->image.data, d->image.len);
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

        char addr[24];
        snprintf(addr, sizeof addr, "%0*llX", w,
                 (unsigned long long)(sp->addr + base));
        theme_put(stdout, &d->theme, TATUM_ROLE_ADDRESS, d->color_out, addr);
        fputs("  ", stdout);

        SBuf hex;
        sbuf_init(&hex);
        for (size_t i = 0; i < n; i++) {
            if (i > 0) {
                sbuf_putc(&hex, ' ');
            }
            sbuf_printf(&hex, "%02X",
                        (unsigned)(sp->bytes ? sp->bytes[base + i] : 0));
        }
        const char *hx = hex.data ? hex.data : "";
        theme_put(stdout, &d->theme, TATUM_ROLE_BYTES, d->color_out, hx);
        if (r == 0 && src) {
            /* 源码行按显示级分类器着色（ADR-0103 D6）：`A` 模式回显的
             * 这一行是程序打印的，不是终端 echo，所以能上色。 */
            for (int pad = (int)hex.len; pad < DBG_HEX_WIDTH; pad++) {
                fputc(' ', stdout);
            }
            fputs("  ", stdout);
            theme_text(stdout, &d->theme, d->color_out, TATUM_TEXT_SOURCE, src);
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
        char prompt[32];
        snprintf(prompt, sizeof prompt, "%0*llX  ", addr_width(d),
                 (unsigned long long)(d->org + d->image.len));
        DbgLineResult r =
            dbg_read_line(d, line, sizeof line, prompt, 0, &d->hist_src);
        if (r == DBG_LINE_EOF) {
            break;
        }
        if (r == DBG_LINE_CANCEL) {
            continue;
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
    bool     explicit_addr = 0;

    first[0] = '\0';
    second[0] = '\0';
    if (sscanf(args, "%63s %63s", first, second) >= 1) {
        if (!parse_hex(first, &start)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid address '%s' (hexadecimal expected)", first);
            return;
        }
        explicit_addr = 1;
    }
    if (second[0] != '\0') {
        if (!parse_hex(second, &len)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid length '%s' (hexadecimal expected)", second);
            return;
        }
    }

    /* ADR-0113：D 改为转储执行内存 d->mem。缺省区间仍是 org..org+image.len
     * （未执行过时与旧版逐字节相同）；显式地址放宽到整个 64 KiB 镜像，
     * 这样 E 写入或 T/G 执行改写的任意地址都可见。 */
    if (explicit_addr) {
        if (start >= EXEC_MEM_SIZE) {
            diag_error_c("DB005", NULL, 0, "address 0x%llX is outside the image",
                         (unsigned long long)start);
            return;
        }
    } else {
        if (start < d->org || start - d->org > (uint64_t)d->image.len) {
            diag_error_c("DB005", NULL, 0, "address 0x%llX is outside the image",
                         (unsigned long long)start);
            return;
        }
    }
    size_t off = (size_t)start;
    uint64_t avail = explicit_addr ? (uint64_t)EXEC_MEM_SIZE - off
                                   : (uint64_t)d->image.len - (start - d->org);
    if (len > avail) {
        len = avail;
    }

    const unsigned char *data = (const unsigned char *)d->mem;
    for (size_t at = 0; at < (size_t)len; at += DBG_DUMP_PER_ROW) {
        size_t n = (size_t)len - at;
        if (n > DBG_DUMP_PER_ROW) {
            n = DBG_DUMP_PER_ROW;
        }
        char addr[24];
        snprintf(addr, sizeof addr, "%0*llX", addr_width(d),
                 (unsigned long long)(start + at));
        theme_put(stdout, &d->theme, TATUM_ROLE_ADDRESS, d->color_out, addr);
        fputs("  ", stdout);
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
        theme_put(stdout, &d->theme, TATUM_ROLE_BYTES, d->color_out,
                  hex.data ? hex.data : "");
        for (int pad = (int)hex.len; pad < DBG_DUMP_HEX_WIDTH; pad++) {
            fputc(' ', stdout);
        }
        fputs("  ", stdout);
        theme_put(stdout, &d->theme, TATUM_ROLE_ASCII, d->color_out,
                  txt.data ? txt.data : "");
        fputc('\n', stdout);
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
        if (d->color_out) {
            lang_disasm_print_row_themed(stdout, &d->theme, 1, digits, addr,
                                         data + off, len, &ins);
        } else {
            lang_disasm_print_row(stdout, digits, addr, data + off, len, &ins);
        }
        off += (size_t)len;
        addr += (uint64_t)len;
    }
    d->upos = addr;
}

static void cmd_org(Dbg *d, const char *args) {
    if (*args == '\0') {
        theme_put(stdout, &d->theme, TATUM_ROLE_COMMAND, d->color_out, "org");
        printf(" 0x%llX\n", (unsigned long long)d->org);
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
    theme_put(stdout, &d->theme, TATUM_ROLE_COMMAND, d->color_out, "org");
    printf(" 0x%llX\n", (unsigned long long)d->org);
}

static void cmd_bits(Dbg *d, const char *args) {
    if (*args == '\0') {
        theme_put(stdout, &d->theme, TATUM_ROLE_COMMAND, d->color_out, "bits");
        printf(" %d\n", d->bits);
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
    theme_put(stdout, &d->theme, TATUM_ROLE_COMMAND, d->color_out, "bits");
    printf(" %d\n", d->bits);
}

/* ---- 离线执行：R（寄存器）与 T（单步），ADR-0112 / TC-159 ---- */

static void print_reg(const Dbg *d, const char *name, int index, int high) {
    uint64_t v = exec_reg_get(&d->cpu, index, high);
    int      w = high ? 2 : (d->bits == 64 ? 16 : d->bits == 32 ? 8 : 4);

    printf("%s=%0*llX", name, w, (unsigned long long)v);
}

static void cmd_reg(Dbg *d, const char *args) {
    char     name[16];
    char    *eq;
    size_t   n = 0;
    int      index, high;
    uint64_t value = 0;

    if (*args == '\0') {
        static const int order[] = {EXEC_AX, EXEC_CX, EXEC_DX, EXEC_BX,
                                    EXEC_SP, EXEC_BP, EXEC_SI, EXEC_DI};
        for (size_t i = 0; i < 8; i++) {
            if (i) {
                fputc(' ', stdout);
            }
            print_reg(d, exec_reg_name(order[i], d->bits, 0), order[i], 0);
        }
        fputc(' ', stdout);
        print_reg(d, exec_reg_name(EXEC_IP, d->bits, 0), EXEC_IP, 0);
        fputc(' ', stdout);
        print_reg(d, exec_reg_name(EXEC_FLAGS, d->bits, 0), EXEC_FLAGS, 0);
        fputc('\n', stdout);

        static const int segs[] = {EXEC_CS, EXEC_DS, EXEC_ES, EXEC_SS};
        for (size_t i = 0; i < 4; i++) {
            if (i) {
                fputc(' ', stdout);
            }
            print_reg(d, exec_reg_name(segs[i], d->bits, 0), segs[i], 0);
        }
        fputc('\n', stdout);
        if (d->bits == 64) {
            for (size_t i = 0; i < 8; i++) {
                if (i) {
                    fputc(' ', stdout);
                }
                int idx = EXEC_R8 + (int)i;
                print_reg(d, exec_reg_name(idx, 64, 0), idx, 0);
            }
            fputc('\n', stdout);
        }
        return;
    }

    while (*args && *args != '=' && n < sizeof name - 1) {
        name[n++] = *args++;
    }
    name[n] = '\0';
    eq = strchr(args, '=');
    index = exec_reg_index(name);
    high = exec_reg_is_high_byte(name);
    if (index < 0) {
        diag_error_c("DB004", NULL, 0, "invalid register '%s'", name);
        return;
    }
    if (eq) {
        if (!parse_hex(eq + 1, &value) || value > 0xFFFFu) {
            diag_error_c("DB004", NULL, 0,
                         "invalid register value '%s'", eq + 1);
            return;
        }
        exec_reg_set(&d->cpu, index, high, value);
    }
    print_reg(d, exec_reg_name(index, d->bits, high), index, high);
    fputc('\n', stdout);
}

static void print_reg_summary(const Dbg *d) {
    static const int order[] = {EXEC_AX, EXEC_BX, EXEC_CX, EXEC_DX,
                                EXEC_SP, EXEC_BP, EXEC_SI, EXEC_DI};
    for (size_t i = 0; i < 8; i++) {
        if (i) {
            fputc(' ', stdout);
        }
        print_reg(d, exec_reg_name(order[i], d->bits, 0), order[i], 0);
    }
    fputc(' ', stdout);
    print_reg(d, exec_reg_name(EXEC_IP, d->bits, 0), EXEC_IP, 0);
    fputc(' ', stdout);
    print_reg(d, exec_reg_name(EXEC_FLAGS, d->bits, 0), EXEC_FLAGS, 0);
    fputc('\n', stdout);
}

/* 反汇编当前 IP 处的一条指令，版式与 U 完全一致（ADR-0053 D6）。 */
static void print_exec_row(const Dbg *d, uint64_t ip) {
    unsigned char bytes[16];
    size_t        avail = 0;
    LangDisasmInsn ins;
    int            len;

    if (ip >= d->org && ip - d->org < d->image.len) {
        size_t off = (size_t)(ip - d->org);
        avail = d->image.len - off;
        if (avail > sizeof bytes) {
            avail = sizeof bytes;
        }
        memcpy(bytes, d->image.data + off, avail);
    }
    if (avail == 0) {
        return;
    }
    len = lang_disasm_one(bytes, avail, d->bits, ip, &ins);
    if (len <= 0) {
        len = 1;
    }
    lang_disasm_print_row(stdout, lang_disasm_addr_digits(d->bits), ip,
                          bytes, len, &ins);
}

static void cmd_step(Dbg *d, const char *args) {
    int n = 1;

    if (*args) {
        char *end = NULL;
        long v = strtol(args, &end, 10);
        if (end == args || *end != '\0' || v < 1 || v > 1000) {
            diag_error_c("DB004", NULL, 0,
                         "invalid step count '%s' (1..1000)", args);
            return;
        }
        n = (int)v;
    }

    for (int k = 0; k < n; k++) {
        uint64_t   ip = d->cpu.ip;
        ExecResult r = exec_step(&d->cpu);

        if (r != EXEC_OK) {
            diag_error_c("DB012", NULL, 0, "step failed: %s",
                         exec_result_message(r));
            return;
        }
        print_exec_row(d, ip);
        print_reg_summary(d);
    }
}

/* ---- 调试命令集（ADR-0113 / TC-161） ---------------------------- */

/* 标志位名字到 EXEC_F_* 位号；只认 9 个 architectural 标志。 */
static int flag_bit(const char *name) {
    static const struct { const char *name; int bit; } table[] = {
        {"CF", EXEC_F_CF}, {"PF", EXEC_F_PF}, {"AF", EXEC_F_AF},
        {"ZF", EXEC_F_ZF}, {"SF", EXEC_F_SF}, {"TF", EXEC_F_TF},
        {"IF", EXEC_F_IF}, {"DF", EXEC_F_DF}, {"OF", EXEC_F_OF},
    };
    char upper[8];
    size_t n = 0;

    while (*name && n < sizeof upper - 1) {
        upper[n++] = (char)toupper((unsigned char)*name++);
    }
    upper[n] = '\0';
    for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
        if (strcmp(upper, table[i].name) == 0) {
            return table[i].bit;
        }
    }
    return -1;
}

/* E addr byte [byte ...]：写执行内存（十六进制）；非法输入报 DB004。 */
static void cmd_mem_edit(Dbg *d, const char *args) {
    uint64_t addr = 0;
    uint8_t  values[64];
    size_t   nv = 0;
    const char *p = args;
    char     tok[32];

    if (sscanf(p, "%31s", tok) != 1 || !parse_hex(tok, &addr)) {
        diag_error_c("DB004", NULL, 0, "invalid address '%s'", tok);
        return;
    }
    if (addr >= EXEC_MEM_SIZE) {
        diag_error_c("DB005", NULL, 0, "address 0x%llX is outside the image",
                     (unsigned long long)addr);
        return;
    }
    p += strlen(tok);

    /* 先把所有字节解析到局部数组，全部合法后才写——失败零副作用。 */
    while (*p && nv < sizeof values) {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (!*p) {
            break;
        }
        size_t n = 0;
        while (*p && *p != ' ' && *p != '\t' && n < sizeof tok - 1) {
            tok[n++] = *p++;
        }
        tok[n] = '\0';
        uint64_t v = 0;
        if (!parse_hex(tok, &v) || v > 0xFFu) {
            diag_error_c("DB004", NULL, 0, "invalid byte '%s'", tok);
            return;
        }
        values[nv++] = (uint8_t)v;
    }
    if (nv == 0) {
        diag_error_c("DB004", NULL, 0, "E requires at least one byte");
        return;
    }
    for (size_t i = 0; i < nv; i++) {
        exec_mem_set(&d->cpu, (uint16_t)(addr + i), values[i]);
    }
}

/* P [addr | -addr | *]：持久断点的列出/添加/删除/清空。 */
static void cmd_breakpoint(Dbg *d, const char *args) {
    char tok[32];

    while (*args == ' ' || *args == '\t') {
        args++;
    }
    if (*args == '\0') {
        if (d->nbp == 0) {
            puts("breakpoints: (none)");
            return;
        }
        fputs("breakpoints:", stdout);
        for (int i = 0; i < d->nbp; i++) {
            printf(" %04llX", (unsigned long long)d->bp[i]);
        }
        fputc('\n', stdout);
        return;
    }
    if (sscanf(args, "%31s", tok) != 1) {
        diag_error_c("DB004", NULL, 0, "invalid breakpoint argument");
        return;
    }
    if (strcmp(tok, "*") == 0) {
        d->nbp = 0;
        puts("breakpoints cleared");
        return;
    }

    int remove = 0;
    const char *num = tok;
    if (*num == '-') {
        remove = 1;
        num++;
    }
    uint64_t addr = 0;
    if (!parse_hex(num, &addr)) {
        diag_error_c("DB004", NULL, 0, "invalid breakpoint '%s'", tok);
        return;
    }
    if (remove) {
        int found = -1;
        for (int i = 0; i < d->nbp; i++) {
            if (d->bp[i] == addr) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            diag_error_c("DB004", NULL, 0,
                         "breakpoint 0x%llX is not set",
                         (unsigned long long)addr);
            return;
        }
        for (int i = found; i + 1 < d->nbp; i++) {
            d->bp[i] = d->bp[i + 1];
        }
        d->nbp--;
        printf("breakpoint removed: %04llX\n", (unsigned long long)addr);
        return;
    }
    for (int i = 0; i < d->nbp; i++) {
        if (d->bp[i] == addr) {
            printf("breakpoint added: %04llX\n", (unsigned long long)addr);
            return; /* 重复添加幂等 */
        }
    }
    if (d->nbp >= DBG_MAX_BREAKPOINTS) {
        diag_error_c("DB004", NULL, 0, "too many breakpoints (max %d)",
                     DBG_MAX_BREAKPOINTS);
        return;
    }
    d->bp[d->nbp++] = addr;
    printf("breakpoint added: %04llX\n", (unsigned long long)addr);
}

/* ---- 条件表达式（ADR-0114 / TC-162）：单个比较，不引入解析库。 ---- */
enum { CO_REG, CO_FLAG, CO_MEM, CO_IMM };
enum { CO_EQ, CO_NE, CO_LT, CO_GT, CO_LE, CO_GE };

typedef struct {
    int      kind;
    int      index; /* 寄存器索引 / 标志位号 / 内存地址 */
    uint64_t imm;
} CondOperand;

typedef struct {
    CondOperand lhs;
    CondOperand rhs;
    int         op;
} CondExpr;

static int cond_operand(const char *s, size_t n, CondOperand *out) {
    char buf[32];
    size_t i;

    if (n == 0 || n >= sizeof buf) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        buf[i] = s[i];
    }
    buf[n] = '\0';

    if (n > 6 && strncmp(buf, "byte[", 5) == 0 && buf[n - 1] == ']') {
        uint64_t addr = 0;
        buf[n - 1] = '\0';
        if (!parse_hex(buf + 5, &addr) || addr > 0xFFFF) {
            return 0;
        }
        out->kind = CO_MEM;
        out->index = (int)addr;
        return 1;
    }
    if (exec_reg_index(buf) >= 0) {
        out->kind = CO_REG;
        out->index = exec_reg_index(buf);
        return 1;
    }
    if (flag_bit(buf) >= 0) {
        out->kind = CO_FLAG;
        out->index = flag_bit(buf);
        return 1;
    }
    if (!parse_hex(buf, &out->imm)) {
        return 0;
    }
    out->kind = CO_IMM;
    return 1;
}

static uint64_t cond_value(const Dbg *d, const CondOperand *o) {
    if (o->kind == CO_REG) {
        return exec_reg_get(&d->cpu, o->index, 0);
    }
    if (o->kind == CO_FLAG) {
        return (uint64_t)exec_flag_get(&d->cpu, o->index);
    }
    if (o->kind == CO_MEM) {
        return exec_mem_get(&d->cpu, (uint16_t)o->index);
    }
    return o->imm;
}

static int cond_parse(const char *text, CondExpr *out) {
    const char *p = text;
    const char *op_at = NULL;
    size_t lhs_n;
    int op = -1;
    int op_len = 0;

    while (*p) {
        if (*p == '!' && p[1] == '=') {
            op = CO_NE; op_at = p; op_len = 2; break;
        }
        if (*p == '<' && p[1] == '=') {
            op = CO_LE; op_at = p; op_len = 2; break;
        }
        if (*p == '>' && p[1] == '=') {
            op = CO_GE; op_at = p; op_len = 2; break;
        }
        if (*p == '=') { op = CO_EQ; op_at = p; op_len = 1; break; }
        if (*p == '<') { op = CO_LT; op_at = p; op_len = 1; break; }
        if (*p == '>') { op = CO_GT; op_at = p; op_len = 1; break; }
        p++;
    }
    if (!op_at) {
        return 0;
    }
    lhs_n = (size_t)(op_at - text);
    if (lhs_n == 0 || op_at[op_len] == '\0') {
        return 0;
    }
    if (!cond_operand(text, lhs_n, &out->lhs)) {
        return 0;
    }
    if (!cond_operand(op_at + op_len, strlen(op_at + op_len), &out->rhs)) {
        return 0;
    }
    out->op = op;
    return 1;
}

static int cond_eval(const Dbg *d, const CondExpr *e) {
    uint64_t a = cond_value(d, &e->lhs);
    uint64_t b = cond_value(d, &e->rhs);

    switch (e->op) {
    case CO_EQ: return a == b;
    case CO_NE: return a != b;
    case CO_LT: return a < b;
    case CO_GT: return a > b;
    case CO_LE: return a <= b;
    case CO_GE: return a >= b;
    default:    return 0;
    }
}

/* C [addr expr | -addr | *]：条件断点的列出/添加/删除/清空。 */
static void cmd_cond_bp(Dbg *d, const char *args) {
    char tok[32];
    char expr[64];
    CondExpr ce;
    const char *num;
    uint64_t addr = 0;
    int remove = 0;
    int found = -1;

    while (*args == ' ' || *args == '\t') {
        args++;
    }
    if (*args == '\0') {
        if (d->ncbp == 0) {
            puts("conditional breakpoints: (none)");
            return;
        }
        fputs("conditional breakpoints:", stdout);
        for (int i = 0; i < d->ncbp; i++) {
            printf(" %04llX %s", (unsigned long long)d->cbp[i].addr,
                   d->cbp[i].expr);
        }
        fputc('\n', stdout);
        return;
    }
    if (sscanf(args, "%31s %63s", tok, expr) != 2) {
        diag_error_c("DB004", NULL, 0,
                     "conditional breakpoint needs an address and an expression");
        return;
    }
    if (strcmp(tok, "*") == 0) {
        d->ncbp = 0;
        puts("conditional breakpoints cleared");
        return;
    }
    num = tok;
    if (*num == '-') {
        remove = 1;
        num++;
    }
    if (!parse_hex(num, &addr)) {
        diag_error_c("DB004", NULL, 0, "invalid breakpoint '%s'", tok);
        return;
    }
    if (remove) {
        for (int i = 0; i < d->ncbp; i++) {
            if (d->cbp[i].addr == addr) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            diag_error_c("DB004", NULL, 0,
                         "conditional breakpoint 0x%llX is not set",
                         (unsigned long long)addr);
            return;
        }
        for (int i = found; i + 1 < d->ncbp; i++) {
            d->cbp[i] = d->cbp[i + 1];
        }
        d->ncbp--;
        printf("conditional breakpoint removed: %04llX\n",
               (unsigned long long)addr);
        return;
    }
    if (!cond_parse(expr, &ce)) {
        diag_error_c("DB004", NULL, 0, "invalid condition '%s'", expr);
        return;
    }
    for (int i = 0; i < d->ncbp; i++) {
        if (d->cbp[i].addr == addr) {
            printf("conditional breakpoint added: %04llX (%s)\n",
                   (unsigned long long)addr, expr);
            return; /* 同地址幂等：保留首次条件 */
        }
    }
    if (d->ncbp >= DBG_MAX_BREAKPOINTS) {
        diag_error_c("DB004", NULL, 0, "too many conditional breakpoints (max %d)",
                     DBG_MAX_BREAKPOINTS);
        return;
    }
    d->cbp[d->ncbp].addr = addr;
    strcpy(d->cbp[d->ncbp].expr, expr);
    d->ncbp++;
    printf("conditional breakpoint added: %04llX (%s)\n",
           (unsigned long long)addr, expr);
}

/* M [addr | -addr | *]：只写观察点的列出/添加/删除/清空。 */
static void cmd_watch(Dbg *d, const char *args) {
    char tok[32];

    while (*args == ' ' || *args == '\t') {
        args++;
    }
    if (*args == '\0') {
        if (d->nwp == 0) {
            puts("watchpoints: (none)");
            return;
        }
        fputs("watchpoints:", stdout);
        for (int i = 0; i < d->nwp; i++) {
            printf(" %04llX", (unsigned long long)d->wp[i]);
        }
        fputc('\n', stdout);
        return;
    }
    if (sscanf(args, "%31s", tok) != 1) {
        diag_error_c("DB004", NULL, 0, "invalid watchpoint argument");
        return;
    }
    if (strcmp(tok, "*") == 0) {
        d->nwp = 0;
        puts("watchpoints cleared");
        return;
    }

    int remove = 0;
    const char *num = tok;
    if (*num == '-') {
        remove = 1;
        num++;
    }
    uint64_t addr = 0;
    if (!parse_hex(num, &addr)) {
        diag_error_c("DB004", NULL, 0, "invalid watchpoint '%s'", tok);
        return;
    }
    if (remove) {
        int found = -1;
        for (int i = 0; i < d->nwp; i++) {
            if (d->wp[i] == addr) {
                found = i;
                break;
            }
        }
        if (found < 0) {
            diag_error_c("DB004", NULL, 0, "watchpoint 0x%llX is not set",
                         (unsigned long long)addr);
            return;
        }
        for (int i = found; i + 1 < d->nwp; i++) {
            d->wp[i] = d->wp[i + 1];
        }
        d->nwp--;
        printf("watchpoint removed: %04llX\n", (unsigned long long)addr);
        return;
    }
    for (int i = 0; i < d->nwp; i++) {
        if (d->wp[i] == addr) {
            printf("watchpoint added: %04llX\n", (unsigned long long)addr);
            return;
        }
    }
    if (d->nwp >= DBG_MAX_BREAKPOINTS) {
        diag_error_c("DB004", NULL, 0, "too many watchpoints (max %d)",
                     DBG_MAX_BREAKPOINTS);
        return;
    }
    d->wp[d->nwp++] = addr;
    printf("watchpoint added: %04llX\n", (unsigned long long)addr);
}

/* F [flag[=0|1]]：符号列出或置位/清零单个标志位。 */
static void cmd_flags(Dbg *d, const char *args) {
    static const int order[] = {EXEC_F_CF, EXEC_F_PF, EXEC_F_AF, EXEC_F_ZF,
                                EXEC_F_SF, EXEC_F_TF, EXEC_F_IF, EXEC_F_DF,
                                EXEC_F_OF};
    static const char *const names[] = {"CF", "PF", "AF", "ZF", "SF",
                                        "TF", "IF", "DF", "OF"};
    char name[16];
    char *eq;
    size_t n = 0;

    while (*args == ' ' || *args == '\t') {
        args++;
    }
    if (*args == '\0') {
        for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
            if (i) {
                fputc(' ', stdout);
            }
            printf("%s=%d", names[i], exec_flag_get(&d->cpu, order[i]));
        }
        fputc('\n', stdout);
        return;
    }
    while (*args && *args != '=' && n < sizeof name - 1) {
        name[n++] = *args++;
    }
    name[n] = '\0';
    int bit = flag_bit(name);
    if (bit < 0) {
        diag_error_c("DB004", NULL, 0, "invalid flag '%s'", name);
        return;
    }
    eq = strchr(args, '=');
    if (!eq) {
        for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
            if (order[i] == bit) {
                printf("%s=%d\n", names[i], exec_flag_get(&d->cpu, bit));
                return;
            }
        }
        return;
    }
    if (eq[1] != '0' && eq[1] != '1') {
        diag_error_c("DB004", NULL, 0, "invalid flag value '%s'", eq + 1);
        return;
    }
    exec_flag_set(&d->cpu, bit, eq[1] == '1');
    for (size_t i = 0; i < sizeof order / sizeof order[0]; i++) {
        if (order[i] == bit) {
            printf("%s=%c\n", names[i], eq[1]);
            return;
        }
    }
}

/* G [addr [bp ...]]：连续执行到 HLT / 断点 / 步数上限。 */
static void cmd_go(Dbg *d, const char *args) {
    uint64_t bp[DBG_MAX_BREAKPOINTS];
    int      nbp = 0;
    uint64_t start = d->cpu.ip;
    int      have_start = 0;
    const char *p = args;

    while (*p) {
        char     tok[32];
        size_t   n = 0;
        uint64_t v = 0;

        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (!*p) {
            break;
        }
        while (*p && *p != ' ' && *p != '\t' && n < sizeof tok - 1) {
            tok[n++] = *p++;
        }
        tok[n] = '\0';
        if (!parse_hex(tok, &v)) {
            diag_error_c("DB004", NULL, 0,
                         "invalid address or breakpoint '%s'", tok);
            return;
        }
        if (!have_start) {
            start = v;
            have_start = 1;
        } else {
            if (nbp >= DBG_MAX_BREAKPOINTS) {
                diag_error_c("DB004", NULL, 0,
                             "too many breakpoints (max %d)", DBG_MAX_BREAKPOINTS);
                return;
            }
            bp[nbp++] = v;
        }
    }

    /* ADR-0113：本次运行合并显式 bp 与持久 bp（去重），不写回持久表。 */
    for (int i = 0; i < d->nbp; i++) {
        int dup = 0;
        for (int j = 0; j < nbp; j++) {
            if (bp[j] == d->bp[i]) {
                dup = 1;
                break;
            }
        }
        if (!dup) {
            if (nbp >= DBG_MAX_BREAKPOINTS) {
                diag_error_c("DB004", NULL, 0,
                             "too many breakpoints (max %d)",
                             DBG_MAX_BREAKPOINTS);
                return;
            }
            bp[nbp++] = d->bp[i];
        }
    }

    d->cpu.ip = (uint16_t)start;
    for (unsigned long steps = 0; steps < DBG_MAX_GO_STEPS; steps++) {
        uint64_t ip = d->cpu.ip;
        ExecResult r;
        int hit = 0;
        int ci = -1;
        uint8_t before[DBG_MAX_BREAKPOINTS];

        for (int i = 0; i < nbp; i++) {
            if (bp[i] == ip) {
                hit = 1;
                break;
            }
        }
        if (hit) {
            print_exec_row(d, ip);
            print_reg_summary(d);
            printf("breakpoint at %0*llX\n", lang_disasm_addr_digits(d->bits),
                   (unsigned long long)ip);
            return;
        }

        /* ADR-0114：条件断点在地址命中、指令尚未执行时求值。 */
        for (int i = 0; i < d->ncbp; i++) {
            CondExpr ce;
            if (d->cbp[i].addr == ip && cond_parse(d->cbp[i].expr, &ce) &&
                cond_eval(d, &ce)) {
                ci = i;
                break;
            }
        }
        if (ci >= 0) {
            print_exec_row(d, ip);
            print_reg_summary(d);
            printf("breakpoint at %0*llX (%s)\n",
                   lang_disasm_addr_digits(d->bits), (unsigned long long)ip,
                   d->cbp[ci].expr);
            return;
        }

        /* ADR-0114：只写观察点按指令边界做快照，检测净变化。 */
        for (int i = 0; i < d->nwp; i++) {
            before[i] = exec_mem_get(&d->cpu, (uint16_t)d->wp[i]);
        }

        r = exec_step(&d->cpu);
        if (r == EXEC_ERR_HALTED) {
            /* HLT 之后 IP 已前进；显示停机前那条指令。 */
            print_exec_row(d, ip);
            print_reg_summary(d);
            printf("halted\n");
            return;
        }
        if (r != EXEC_OK) {
            diag_error_c("DB012", NULL, 0, "run failed: %s",
                         exec_result_message(r));
            return;
        }
        if (d->cpu.halted) {
            print_exec_row(d, ip);
            print_reg_summary(d);
            printf("halted\n");
            return;
        }
        for (int i = 0; i < d->nwp; i++) {
            if (exec_mem_get(&d->cpu, (uint16_t)d->wp[i]) != before[i]) {
                print_exec_row(d, ip);
                print_reg_summary(d);
                printf("watchpoint at %04llX\n", (unsigned long long)d->wp[i]);
                return;
            }
        }
    }
    diag_error_c("DB013", NULL, 0,
                 "step limit reached (%u instructions); CPU left at 0x%llX",
                 DBG_MAX_GO_STEPS, (unsigned long long)d->cpu.ip);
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
    theme_put(stdout, &d->theme, TATUM_ROLE_COMMAND, d->color_out, "wrote");
    printf(" %zu bytes to %s\n", n, path);
}

/* 命令表的一行：命令词按 `command` 角色，随后补到 16 列再写说明。
 * 关闭颜色时与原来的定长文本逐字节相同（`%-16s` 的等价物）。
 * d 为 NULL（`--help` 与用法错误）时没有主题，按纯文本输出。 */
static void put_cmd_row(const Dbg *d, const char *label, const char *text) {
    const TatumTheme *theme = d ? &d->theme : NULL;
    int               enabled = d ? (d->color_out ? 1 : 0) : 0;

    fputs("  ", stdout);
    theme_put(stdout, theme, TATUM_ROLE_COMMAND, enabled != 0, label);
    for (size_t n = strlen(label); n < 16; n++) {
        fputc(' ', stdout);
    }
    fputs(text, stdout);
    fputc('\n', stdout);
}

static void print_commands(const Dbg *d) {
    put_cmd_row(d, "A", "enter assemble mode (empty line returns)");
    put_cmd_row(d, "D [addr [len]]",
                "hex dump (default: from origin to end of image)");
    put_cmd_row(d, "O [addr]", "show or set origin (hexadecimal)");
    put_cmd_row(d, "B [16|32|64]", "show or set bit width");
    put_cmd_row(d, "W [file]",
                "write flat binary (default: " DBG_DEFAULT_FILE ")");
    put_cmd_row(d, "U [addr [n]]",
                "unassemble (default: 8 instructions from the last U/A "
                "position)");
    put_cmd_row(d, "R [reg[=value]]",
                "show registers or read/write one (hexadecimal)");
    put_cmd_row(d, "T [n]", "single-step n instructions (default: 1)");
    put_cmd_row(d, "E addr byte [byte ...]",
                "write bytes to execution memory (hexadecimal)");
    put_cmd_row(d, "P [addr | -addr | *]",
                "list / add / remove / clear persistent breakpoints");
    put_cmd_row(d, "F [flag[=0|1]]",
                "show flags or set one flag (0/1)");
    put_cmd_row(d, "G [addr [bp ...]]",
                "run until HLT or breakpoint (includes persistent ones)");
    put_cmd_row(d, "C [addr expr | -addr | *]",
                "list / add / remove / clear conditional breakpoints");
    put_cmd_row(d, "M [addr | -addr | *]",
                "list / add / remove / clear write watchpoints");
    put_cmd_row(d, "Q", "quit");
    put_cmd_row(d, "?", "this help");
    fputs("\nNote: in A mode use // or /* */ for comments; ';' ends a statement "
          "on the same line.\n", stdout);
}

static void print_help(const Dbg *d) {
    fputs("tatum-dbg: interactive assembler front end.\ncommands:\n", stdout);
    print_commands(d);
}

static void print_usage(FILE *out) {
    fputs("usage: tatum-dbg [options]\n"
          "\n"
          "Interactive assembler front end (DOS DEBUG style). Reads commands "
          "from stdin.\n"
          "commands:\n",
          out);
    print_commands(NULL);
    fputs("\noptions:\n"
          "  -b, --bits <16|32|64>  initial bit width (default: 16)\n"
          "  -o, --org <addr>       initial origin, hexadecimal (default: "
          "0x100)\n"
          "      --color <auto|always|never>\n"
          "                           colourise output (default: auto)\n"
          "      --theme <file>       read colour roles from <file>"
          " (default: tatum-theme.jsonc\n"
          "                           when present)\n"
          "      --no-theme           do not read the default theme file\n"
          "      --show-colors        print the effective colour theme as"
          " JSONC and exit\n"
          "  -h, --help             show this help and exit\n"
          "  -V, --version          print version and exit\n",
          out);
}

static struct {
    int      bits;
    uint64_t org;
    int      color_mode;   /* TATUM_COLOR_AUTO / ALWAYS / NEVER */
    bool     color_given;  /* 用户显式给过 --color（压过主题文件） */
    const char *theme_path;
    bool     no_theme;
    bool     show_colors;
} g_opts;

static const OptSpec DBG_OPTIONS[] = {
    {"bits", 'b', true},
    {"org", 'o', true},
    {"color", 0, true},
    {"theme", 0, true},
    {"no-theme", 0, false},
    {"show-colors", 0, false},
    {"help", 'h', false},
    {"version", 'V', false},
};

/* 命令行：与 tatum 共用同一套 GNU 风格解析（opts.c），语义一致。 */
static int parse_args(int argc, char **argv, bool *want_help, bool *want_version) {
    OptParser parser;
    OptResult r;

    g_opts.bits = DBG_DEFAULT_BITS;
    g_opts.org = DBG_DEFAULT_ORG;
    g_opts.color_mode = TATUM_COLOR_AUTO;
    g_opts.color_given = false;
    g_opts.theme_path = NULL;
    g_opts.no_theme = false;
    g_opts.show_colors = false;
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
        case 0: /* 纯长选项（ADR-0103 D2） */
            if (r.name && strcmp(r.name, "color") == 0) {
                int m = theme_mode_from_name(r.arg);
                if (m < 0) {
                    diag_error_c("DB007", NULL, 0,
                                 "invalid --color value '%s' (expected 'auto', "
                                 "'always' or 'never')",
                                 r.arg);
                    print_usage(stderr);
                    return 2;
                }
                g_opts.color_mode = m;
                g_opts.color_given = true;
                break;
            }
            if (r.name && strcmp(r.name, "theme") == 0) {
                g_opts.theme_path = r.arg;
                break;
            }
            if (r.name && strcmp(r.name, "no-theme") == 0) {
                g_opts.no_theme = true;
                break;
            }
            if (r.name && strcmp(r.name, "show-colors") == 0) {
                g_opts.show_colors = true;
                break;
            }
            diag_error_c("DB007", NULL, 0, "unknown option '%s'",
                         r.name ? r.name : "");
            print_usage(stderr);
            return 2;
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
        DbgLineResult r =
            dbg_read_line(d, line, sizeof line, "- ", 1, &d->hist_cmd);
        if (r == DBG_LINE_EOF) {
            return;
        }
        if (r == DBG_LINE_CANCEL) {
            continue;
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
            print_help(d);
            break;
        case 'u':
            cmd_unassemble(d, args);
            break;
        case 'r':
            cmd_reg(d, args);
            break;
        case 't':
            cmd_step(d, args);
            break;
        case 'e':
            cmd_mem_edit(d, args);
            break;
        case 'p':
            cmd_breakpoint(d, args);
            break;
        case 'c':
            cmd_cond_bp(d, args);
            break;
        case 'm':
            cmd_watch(d, args);
            break;
        case 'f':
            cmd_flags(d, args);
            break;
        case 'g':
            cmd_go(d, args);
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

    /* 控制台代码页对齐（TC-147）：raw 模式读的是 UTF-16 码元、编辑器内部
     * 一律 UTF-8，只有控制台按 936 解释才会把中文回显成乱码。放在
     * `parse_args` 之前——它自己也会往 stderr 写错。 */
    tatum_console_utf8();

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

    /* 配色主题（ADR-0103 D2/D4）：与 tatum.jsonc 无关，两个二进制共用
     * 同一份 tatum-theme.jsonc。--theme 打不开/内容非法用 DB009
     * （ADR-0103 D8）；默认文件不存在则静默用内置默认。 */
    if (g_opts.no_theme && g_opts.theme_path) {
        diag_error_c("DB007", NULL, 0,
                     "--theme and --no-theme are mutually exclusive");
        return 2;
    }

    TatumTheme theme;
    theme_defaults(&theme);
    {
        ThemeError terr;
        terr.line = 0;
        terr.message[0] = '\0';
        const char *active = g_opts.theme_path
                                 ? g_opts.theme_path
                                 : (g_opts.no_theme ? NULL : THEME_DEFAULT_FILE);
        if (active) {
            ThemeStatus ts = theme_load_file(active, &theme, &terr);
            if (ts == THEME_NOT_FOUND) {
                if (g_opts.theme_path) {
                    diag_error_c("DB009", NULL, 0,
                                 "cannot open theme file '%s'",
                                 g_opts.theme_path);
                    return 2;
                }
            } else if (ts == THEME_ERROR) {
                /* 主题文件的坐标不是会话语句坐标，不走 dbg_sink 的行号
                 * 回折（那会减掉前导行数），直接把 file:line 写进消息。 */
                char msg[320];
                if (terr.line > 0) {
                    snprintf(msg, sizeof msg, "%s:%d: %s", active, terr.line,
                             terr.message);
                } else {
                    snprintf(msg, sizeof msg, "%s: %s", active, terr.message);
                }
                diag_error_c("DB009", NULL, 0, "%s", msg);
                return 2;
            }
        }
    }

    if (g_opts.show_colors) {
        if (g_opts.color_given) {
            theme.mode = (TatumColorMode)g_opts.color_mode;
            theme.mode_from_file = 1;
        }
        theme_print(stdout, &theme);
        return 0;
    }

    Dbg d;
    memset(&d, 0, sizeof d);
    d.bits = g_opts.bits;
    d.org = g_opts.org;
    d.upos = d.org;
    d.tty = tatum_isatty(stdin) && tatum_isatty(stdout);
    d.theme = theme;
    {
        TatumColorMode mode = theme_resolve_mode(
            (TatumColorMode)g_opts.color_mode, g_opts.color_given, &theme);
        bool vt_out = false;
        bool vt_err = false;
        d.color_out = theme_stream_enabled(stdout, mode, &vt_out);
        d.color_err = theme_stream_enabled(stderr, mode, &vt_err);
        if (vt_out || vt_err) {
            /* 请求了彩色、但控制台不支持 VT：退回单色并说一次（D8）。 */
            diag_warn_c("DB010", NULL, 0,
                        "terminal does not support ANSI colours; output stays "
                        "plain");
        }
    }
    sbuf_init(&d.body);
    sbuf_init(&d.image);
    /* 命令态一进入就有合法 CPU 初值：`R` 在任何 A 命令之前也可用。 */
    memset(d.mem, 0, sizeof d.mem);
    exec_init(&d.cpu, d.bits, (uint16_t)d.org, d.mem);
    le_history_init(&d.hist_cmd);
    le_history_init(&d.hist_src);
    /* 实时高亮（ADR-0104 D1）：tty + 颜色开启 + raw 启用成功三者同时成立
     * 才进 raw 路径。任一不满足就整条退回 `fgets`，管道路径永不出现 ESC。 */
    if (d.tty && d.color_out && le_term_init()) {
        d.raw = true;
        le_init(&d.le, DBG_LINE_MAX);
        /* Tab 制表位宽度来自主题文件（ADR-0103 §7）：默认 4，`"tab": N` 覆盖。 */
        le_set_tab_width(&d.le, d.theme.tab_width);
    }

    /* banner 的版本串按 prompt 角色着色（ADR-0103 D5 的 8 个输出点之一：
     * 它是会话的第一行，与提示符同一视觉层级）。 */
    theme_put(stdout, &d.theme, TATUM_ROLE_PROMPT, d.color_out, "tatum-dbg");
    printf(" %s (bits %d, org 0x%llX)\n", TATUM_VERSION, d.bits,
           (unsigned long long)d.org);
    fflush(stdout);

    cmd_loop(&d);

    /* 终端恢复优先于一切（ADR-0104 D8）：正常退出、`Ctrl-D`、读错误
     * 三条路径都落到这里，`le_restore` 自身幂等，`atexit` 再兜一层。 */
    le_restore();
    if (d.raw) {
        le_free(&d.le);
    }
    le_history_free(&d.hist_cmd);
    le_history_free(&d.hist_src);
    sbuf_free(&d.body);
    sbuf_free(&d.image);
    return 0;
}
