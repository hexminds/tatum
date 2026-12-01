#include "cli.h"

#include "config.h"
#include "console.h"
#include "disasm_cmd.h"
#include "diag.h"
#include "diag_suppress.h" /* 抑制规格校验（ADR-0057） */
#include "opts.h"
#include "outfile.h"
#include "tatum/tatum.h"
#include "theme.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

/* 带样式的诊断 sink（ADR-0103 D5）：格式由 diag_render_default 独家决定，
 * 关闭时与默认 sink 逐字节相同。user 指向本文件的 CliDiagCtx。 */
typedef struct {
    const TatumTheme *theme;
    int               enabled;
} CliDiagCtx;

static void cli_diag_sink(void *user, int level, const char *code,
                          const char *file, int line, int col,
                          const char *message) {
    CliDiagCtx *ctx = (CliDiagCtx *)user;
    diag_render_default(stderr, ctx ? ctx->theme : NULL,
                        ctx ? ctx->enabled : 0, level, code, file, line, col,
                        message);
}

static const OptSpec OPTIONS[] = {
    {"output", 'o', true},
    {"include", 'I', true},
    {"define", 'D', true},
    {"prefix", 'p', true},
    {"config", 0, true},
    {"no-config", 0, false},
    {"comment", 0, true},
    {"comment-priority", 0, true},
    {"comment-nesting", 0, true},
    {"whitespace", 0, true},
    {"empty-ws", 0, true},
    {"max-depth", 0, true},
    {"max-include", 0, true},
    {"max-rep", 0, true},
    {"max-errors", 0, true},
    {"read-buffer", 0, true},
    {"suppress", 0, true},
    {"show-suppressed", 0, false},
    {NULL, 'W', true}, /* -Werror / -Wno-* / -Werror=<spec>（ADR-0100） */
    {NULL, 'w', true}, /* -w+error / -w-* / -w+error=<spec> */
    {"branch-relax", 0, true},
    {"number-overflow", 0, true},
    {"show-config", 0, true},
    {"color", 0, true},
    {"theme", 0, true},
    {"no-theme", 0, false},
    {"show-colors", 0, false},
    {"line-markers", 0, false},
    {"debug-info", 'g', false},
    {"dependencies", 'M', false},
    {"frontend", 0, true},
    {"syntax", 0, true},
    {"compat", 0, true},
    {"rom-size", 0, true},
    {"rom-fill", 0, true},
    {"rom-checksum", 0, false},
    {"assemble", 'a', false},
    {"preprocess", 'E', false},
    {"emit-asm", 0, false},
    {"dump-tokens", 0, false},
    {"list", 'l', true},
    {"disasm", 0, false},
    {"disasm-bits", 0, true},
    {"base", 0, true},
    {"format", 'f', true},
    {NULL, 'O', true},
    {"help", 'h', false},
    {"version", 'V', false},
};

static void usage(FILE *fp) {
    fprintf(fp,
        "tatum " TATUM_VERSION " - x86 macro assembler\n"
        "\n"
        "usage: tatum [options] <input>\n"
        "\n"
        "options:\n"
        "  -o, --output <file>      write output to <file> (default: derived\n"
        "                           from <input>, see below; '-' = stdout)\n"
        "  -I, --include <dir>      add %%include search directory"
        " (repeatable)\n"
        "  -D, --define <name[=v]>  predefine macro"
        " (default value: 1, repeatable)\n"
        "  -p, --prefix <char>      set directive prefix character"
        " (default: '%%')\n"
        "      --config <file>      load configuration from <file>"
        " (default: ./" CONFIG_DEFAULT_FILE ")\n"
        "      --no-config          do not load the default configuration file\n"
        "      --comment <char>     set source line comment character"
        " (default: ';')\n"
        "      --comment-priority <keep|discard>\n"
        "                           prefer keepable or discardable comments"
        " on delimiter conflict (default: discard)\n"
        "      --comment-nesting <on|off>\n"
        "                           let block comments nest"
        " (default: off)\n"
        "      --whitespace <normalize|preserve>\n"
        "                           collapse whitespace between tokens, or"
        " keep the original spacing (default: preserve)\n"
        "      --empty-ws <keep|drop>\n"
        "                           keep or drop the whitespace after an"
        " empty macro expansion (default: keep)\n"
        "      --max-depth <n>      set the macro expansion recursion limit"
        " (default: 256)\n"
        "      --max-include <n>    set the %%include nesting limit"
        " (default: 64)\n"
        "      --max-rep <n>        set the %%rep iteration limit"
        " (default: 1000000)\n"
        "      --max-errors <n>     lang frontend: stop after n errors"
        " (default: 20, 0 = unlimited)\n"
        "      --read-buffer <n>    preproc: stream input with a ring buffer"
        " of <n>\n"
        "                           bytes (0 = line reads, default 0;"
        " max 16777216)\n"
        "      --suppress <spec>    silence diagnostics by code or prefix"
        " (e.g. AS014, PP;\n"
        "                           repeatable, comma-separated;"
        " warnings and notes only)\n"
        "      --show-suppressed    end with a note summarizing how many"
        " diagnostics\n"
        "                           were silenced and by which codes\n"
        "  -Werror, -w+error    promote all warnings to errors (exit 1);\n"
        "  -Wno-error           cancel that promotion\n"
        "  -Werror=<spec>       promote one warning code or PP-style prefix;\n"
        "  -Wno-error=<spec>    cancel promotion for that spec\n"
        "  -Wno-<spec>          disable a warning/note (like --suppress)\n"
        "      --branch-relax <auto|none>\n"
        "                           let lang branches relax to the shortest form,"
        " or fix them near (default: auto)\n"
        "      --number-overflow <error|warn>\n"
        "                           lang frontend: reject out-of-range values,"
        " or warn and\n"
        "                           truncate them to the field width"
        " (default: error)\n"
        "      --show-config <default|actual>\n"
        "                           print the built-in default configuration"
        " or the effective configuration as JSON\n"
        "      --color <auto|always|never>\n"
        "                           colourise diagnostics and --disasm"
        " output (default: auto)\n"
        "      --theme <file>       read colour roles from <file>"
        " (default: tatum-theme.jsonc\n"
        "                           when present)\n"
        "      --no-theme           do not read the default theme file\n"
        "      --show-colors        print the effective colour theme as"
        " JSONC and exit\n"
        "      --line-markers       emit %%line markers before output lines\n"
        "  -M, --dependencies       emit a Make dependency rule instead of"
        " output\n"
        "                           (implies --frontend=preproc)\n"
        "      --frontend <preproc|lang|asm>\n"
        "                           select the processing frontend"
        " (default: asm)\n"
        "                           preproc = expand macros only, lang = only\n"
        "                           assemble already-expanded input, asm =\n"
        "                           preprocess then assemble in one run\n"
        "      --syntax <tatum|nasm|asm86>\n"
        "                           assembly syntax dialect (default: tatum)\n"
        "                           nasm = NASM 3.02 compatible lexing plus\n"
        "                           equ / section align= / bare-memory width\n"
        "                           asm86 = Intel ASM86/MASM compatible subset\n"
        "      --compat <none|asm86|asm86-v2>\n"
        "                           encoding compatibility (orthogonal to"
        " --syntax);\n"
        "                           asm86 = reproduce ASM86 V1.0 form choices"
        " (e.g. reg,reg direction)\n"
        "                           asm86-v2 = V1.0 plus ASM86 V2.0 disp8"
        " optimization\n"
        "      --rom-size <n>       asm86 + -f bin: emit exactly n bytes (power"
        " of two),\n"
        "                           window aligned down from the first"
        " initialised byte\n"
        "      --rom-fill <0..255>  fill byte for the ROM window (default: 0xFF"
        " with\n"
        "                           --rom-size, 0x00 otherwise)\n"
        "      --rom-checksum       asm86 + -f bin: make the last byte the"
        " two's-complement\n"
        "                           checksum of all preceding bytes\n"
        "  -a, --assemble           same as --frontend=asm, stated explicitly\n"
        "  -E, --preprocess         stop after macro expansion: write the\n"
        "                           expanded text (the only way to get it)\n"
        "      --emit-asm           assembling frontends: dump the statement IR"
        " as\n"
        "                           normalized assembly text instead of"
        " assembling\n"
        "                           (writes to stdout unless -o is given)\n"
        "      --dump-tokens        assembling frontends: dump the token stream"
        " after\n"
        "                           lexing\n"
        "      --disasm             disassemble a flat binary instead of "
        "assembling\n"
        "      --disasm-bits <n>    disassembly mode width: 16, 32 or 64 "
        "(default: 16)\n"
        "      --base <addr>        image base address for disassembly "
        "(default: 0)\n"
        "  -l, --list <file>        write a source listing to <file>\n"
        "                           (assembling frontends: addresses and"
        " bytes;\n"
        "                           preproc: line numbers and macro chains;\n"
        "                           '-' = stdout, needs a different file"
        " than -o)\n"
        "  -g, --debug-info    emit debug info (DWARF for elf/macho,\n"
        "                           CodeView for win; all object formats)\n"
        "  -f, --format <bin|elf64|win64|macho64|elf32|win32|macho32>\n"
        "                           assembling frontend output format"
        " (default: bin)\n"
        "                           elf64 produces a linkable ELF64 ET_REL"
        " object file,\n"
        "                           win64 a COFF AMD64 object, macho64 a"
        " Mach-O x86-64\n"
        "                           object (all three require bits 64);"
        " elf32/win32/macho32\n"
        "                           are the i386 counterparts and require"
        " bits 32\n"
        "  -O <n>                   optimization level: only one tier exists,\n"
        "                           equivalent to NASM -O2 and above; -O0/-O1\n"
        "                           are rejected (default: the -O2 tier)\n"
        "  -h, --help               show this help\n"
        "  -V, --version            show version\n"
        "  --                       stop option parsing\n"
        "\n"
        "Without -o the output is written to <name><ext> in the current\n"
        "directory, where <name> is the input file name without its last\n"
        "extension and <ext> is .bin for -f bin, .o for elf/macho and .obj\n"
        "for win. Reading from standard input needs an explicit -o. Use -E\n"
        "to print the expanded source text instead of assembling.\n"
        "\n"
        "Use '-' as <input> to read from standard input. Short options may\n"
        "be combined (-hV) and take attached arguments (-Ifoo, -DFOO=1);\n"
        "long options accept --name=value and unambiguous prefixes.\n");
}

/* 格式名回写：诊断里复用，避免各处三目表达式漏掉新格式 */
/* 派生产物名的后缀（ADR-0072 D2）：与 format 一一对应，未知格式回落 .bin */
static const char *format_suffix(int format) {
    switch (format) {
    case TATUM_FORMAT_ELF64:
    case TATUM_FORMAT_ELF32:
    case TATUM_FORMAT_MACHO64:
    case TATUM_FORMAT_MACHO32:
        return ".o";
    case TATUM_FORMAT_WIN64:
    case TATUM_FORMAT_WIN32:
        return ".obj";
    case TATUM_FORMAT_BIN:
    default:
        return ".bin";
    }
}

/* 无 -o 时按输入名派生产物名（ADR-0072 D2）：取 basename、去掉最后一个
 * 扩展名（点在首位时保留，`.tasm` 这种纯隐藏文件名不剥），拼格式后缀，
 * 落在当前目录。返回堆内存，调用方负责 free。 */
static char *derive_output_name(const char *input, int format) {
    const char *base = input;
    for (const char *p = input; *p; p++) {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
    }
    const char *dot = strrchr(base, '.');
    size_t stem = (dot && dot != base) ? (size_t)(dot - base) : strlen(base);
    const char *suffix = format_suffix(format);
    char *name = malloc(stem + strlen(suffix) + 1);
    if (!name) {
        return NULL;
    }
    memcpy(name, base, stem);
    strcpy(name + stem, suffix);
    return name;
}

/* 预处理器上限的取值范围：与配置文件一致（1..1000000000） */
#define CLI_LIMIT_MAX 1000000000

static bool parse_limit(const char *arg, int *out) {
    if (!arg || !*arg) {
        return false;
    }
    long value = 0;
    for (const char *p = arg; *p; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        value = value * 10 + (*p - '0');
        if (value > CLI_LIMIT_MAX) {
            return false;
        }
    }
    if (value < 1) {
        return false;
    }
    *out = (int)value;
    return true;
}

/* 同 parse_limit，但允许 0（--max-errors 用 0 表示不限制）。 */
static bool parse_limit_allow_zero(const char *arg, int *out) {
    if (!arg || !*arg) {
        return false;
    }
    long value = 0;
    for (const char *p = arg; *p; p++) {
        if (*p < '0' || *p > '9') {
            return false;
        }
        value = value * 10 + (*p - '0');
        if (value > CLI_LIMIT_MAX) {
            return false;
        }
    }
    *out = (int)value;
    return true;
}

/* `-O<level>` 的取值解析（ADR-0091 D3）：十进制，允许前导 `+` 与前导零，
 * 溢出饱和到上限；小写 `x` 是 NASM 的最高档写法（大写 `X` NASM 也拒）。
 * 负数、空串与非数字返回 -1。 */
#define CLI_OPT_LEVEL_MAX 99

static int parse_opt_level(const char *arg) {
    if (!arg || !*arg) {
        return -1;
    }
    const char *p = arg;
    if (*p == '+') {
        p++;
    }
    if (*p == 'x') {
        return p[1] ? -1 : CLI_OPT_LEVEL_MAX;
    }
    if (*p < '0' || *p > '9') {
        return -1;
    }
    long value = 0;
    for (; *p; p++) {
        if (*p < '0' || *p > '9') {
            return -1;
        }
        value = value * 10 + (*p - '0');
        if (value > CLI_OPT_LEVEL_MAX) {
            value = CLI_OPT_LEVEL_MAX;
        }
    }
    return (int)value;
}

/* 追加一个字符串元素（借用 argv 指针，不复制） */
static void push_str(const char ***arr, int *n, const char *value) {
    const char **na = (const char **)realloc(
        *arr, (size_t)(*n + 1) * sizeof(char *));
    if (!na) {
        diag_oom();
    }
    na[(*n)++] = value;
    *arr = na;
}

/* 解析一条抑制值：可含逗号分隔的多个规格（ADR-0057 D2/D3）。
 * 成功后把去重后的规格追加到 dst；失败时把出错的片段写入 bad。 */
static DiagSuppressStatus parse_suppress_value(const char *value,
                                               char (*dst)[6], int *n,
                                               char *bad, size_t badlen) {
    const char *p = value;

    for (;;) {
        const char *comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);

        snprintf(bad, badlen, "%.*s", (int)len, p);
        if (len != 2 && len != 5) {
            return DIAG_SUPPRESS_BAD_SPEC;
        }
        char spec[6];
        memcpy(spec, p, len);
        spec[len] = '\0';

        DiagSuppressStatus st = diag_suppress_check(spec);
        if (st != DIAG_SUPPRESS_OK) {
            return st;
        }
        bool dup = false;
        for (int i = 0; i < *n; i++) {
            if (strcmp(dst[i], spec) == 0) {
                dup = true;
                break;
            }
        }
        if (!dup) {
            if (*n >= TATUM_MAX_SUPPRESS) {
                return DIAG_SUPPRESS_FULL;
            }
            memcpy(dst[*n], spec, len + 1);
            (*n)++;
        }
        if (!comma) {
            return DIAG_SUPPRESS_OK;
        }
        p = comma + 1;
    }
}

/* 把一批规格并入配置：去重 + 容量检查（并集语义，ADR-0057 D3）。 */
static DiagSuppressStatus merge_suppress(TatumConfig *cfg,
                                         char (*src)[6], int n) {
    for (int i = 0; i < n; i++) {
        bool dup = false;
        for (int j = 0; j < cfg->n_suppress; j++) {
            if (strcmp(cfg->suppress[j], src[i]) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) {
            continue;
        }
        if (cfg->n_suppress >= TATUM_MAX_SUPPRESS) {
            return DIAG_SUPPRESS_FULL;
        }
        memcpy(cfg->suppress[cfg->n_suppress], src[i], strlen(src[i]) + 1);
        cfg->n_suppress++;
    }
    return DIAG_SUPPRESS_OK;
}

/* 抑制规格非法时的用法错误（CL017 / CL018 / CL019）。 */
static void report_suppress_error(DiagSuppressStatus st, const char *bad) {
    switch (st) {
    case DIAG_SUPPRESS_IS_ERROR:
        diag_tool_error_c("CL017",
                          "suppress '%s': error codes cannot be suppressed",
                          bad);
        break;
    case DIAG_SUPPRESS_FULL:
        diag_tool_error_c("CL019", "too many suppress specs (limit %d)",
                          TATUM_MAX_SUPPRESS);
        break;
    default:
        diag_tool_error_c("CL018", "invalid suppress spec '%s'", bad);
        break;
    }
}

/* 警告提升的 CLI 累积状态（ADR-0100 D1/D4）。规格字串带前导 '-' 表示
 * 取消提升；全局档 last-write-wins，规格级精确码覆盖前缀。 */
typedef struct {
    int  all; /* -1：未指定；0：-Wno-error；1：-Werror */
    char specs[TATUM_MAX_SUPPRESS][7];
    int  n_specs;
} WarnCli;

static void report_warn_error(const char *bad) {
    diag_tool_error_c("CL023", "%s", bad);
}

/* 解析 -W<arg> / -w<arg>。成功返回 true；失败把说明写入 bad。
 * -Wno-<spec> 走既有抑制表（ADR-0057 并集），本函数只管提升层。 */
static bool parse_warn_value(const char *arg, WarnCli *w,
                             char (*suppress_dst)[6], int *n_suppress,
                             char *bad, size_t badlen) {
    const char *a = arg;
    int promote = 1;

    if (*a == '+') {
        a++;
    } else if (*a == '-') {
        a++;
        promote = 0;
    } else if (strncmp(a, "no-", 3) == 0) {
        a += 3;
        promote = 0;
    }

    if (strcmp(a, "error") == 0) {
        w->all = promote ? 1 : 0;
        return true;
    }
    if (strncmp(a, "error=", 6) == 0) {
        const char *spec = a + 6;
        char stored[7];
        if (!diag_warn_spec_valid(spec)) {
            snprintf(bad, badlen, "invalid warning spec '%s' (expected a warning code or prefix)",
                     spec);
            return false;
        }
        snprintf(stored, sizeof stored, "%s%s", promote ? "" : "-", spec);
        for (int i = 0; i < w->n_specs; i++) {
            if (strcmp(w->specs[i], stored) == 0) {
                return true;
            }
        }
        if (w->n_specs >= TATUM_MAX_SUPPRESS) {
            snprintf(bad, badlen, "too many warning specs (limit %d)",
                     TATUM_MAX_SUPPRESS);
            return false;
        }
        memcpy(w->specs[w->n_specs++], stored, strlen(stored) + 1);
        return true;
    }

    size_t len = strlen(a);
    if (len == 2 || len == 5) {
        if (promote) {
            /* Tatum 没有默认 off 的 warning，纯 enable 只能是空操作；
             * 与 ADR-0057 D3 的「并集无减法」也会冲突，明确报错（D3）。 */
            snprintf(bad, badlen, "warning '%s' is enabled by default; use -Wno-%s to disable it",
                     a, a);
            return false;
        }
        return parse_suppress_value(a, suppress_dst, n_suppress, bad,
                                    badlen) == DIAG_SUPPRESS_OK;
    }
    snprintf(bad, badlen, "invalid warning option '%s'", arg);
    return false;
}

int cli_main(int argc, char **argv) {
    /* 控制台的输出代码页（TC-147）：本程序写出去的一律是 UTF-8 字节，
     * 中文 Windows 的控制台默认按 936 解释，中文会成乱码。这里在**任何
     * 输出之前**对齐一次，退出时由 atexit 恢复。重定向的流不受影响。 */
    tatum_console_utf8();

    const char *input = NULL;
    const char *output = NULL;
    const char **incdirs = NULL;
    int n_incdirs = 0;
    const char **defines = NULL;
    int n_defines = 0;
    bool line_markers = false;
    bool debug_info = false;
    bool dependencies = false;
    char prefix = 0;        /* 0 表示命令行未指定，沿用配置文件/默认 */
    char comment = 0;       /* 0 表示命令行未指定 */
    int comment_keep_priority = -1; /* -1 表示命令行未指定 */
    int whitespace_preserve = -1;   /* -1 表示命令行未指定 */
    int empty_ws_drop = -1;         /* -1 表示命令行未指定 */
    int comment_nesting = -1;       /* -1 表示命令行未指定 */
    int max_depth = 0;              /* 0 表示命令行未指定 */
    int max_include = 0;            /* 0 表示命令行未指定 */
    int max_rep = 0;                /* 0 表示命令行未指定 */
    int max_errors = 0;             /* 0 表示命令行未指定 */
    int read_buffer = -1;           /* -1 表示命令行未指定；0 = 按行读入 */
    char suppress_cli[TATUM_MAX_SUPPRESS][6]; /* --suppress 累积（ADR-0057） */
    int n_suppress_cli = 0;
    WarnCli warn_cli; /* -W/-w 提升层（ADR-0100） */
    warn_cli.all = -1;
    warn_cli.n_specs = 0;
    int branch_relax = -1;          /* -1 表示命令行未指定 */
    int number_overflow = -1;       /* -1 表示命令行未指定 */
    int syntax = TATUM_SYNTAX_TATUM; /* 语法方言（ADR-0074），默认 tatum */
    int compat = TATUM_COMPAT_NONE;   /* 编码兼容（ADR-0162 D3），默认无 */
    unsigned long long rom_size = 0;  /* ASM86 ROM 映像（ADR-0162） */
    int rom_fill = -1;                /* -1 = 未指定 */
    int rom_checksum = 0;
    int show_config = 0;            /* 0=无，1=默认配置，2=实际配置 */
    /* 配色（ADR-0103 D2）：--color 显式值 > 主题文件 "color" > 环境变量。
     * color_given 区分「用户给了 auto」与「没给」，前者压过主题文件。 */
    int         color_mode = TATUM_COLOR_AUTO;
    bool        color_given = false;
    const char *theme_path = NULL;
    bool        no_theme = false;
    bool        show_colors = false;
    bool show_suppressed = false;   /* ADR-0059：末尾补一条抑制统计 */
    /* 默认前端是汇编流水线（ADR-0072 D1）：无选项即出产物，只出展开文本
     * 必须显式 -E。ADR-0071 D2「默认不动」由 ADR-0072 取代。 */
    int frontend = TATUM_FRONTEND_ASM;
    bool frontend_given = false;    /* 是否显式给过 --frontend */
    bool assemble = false;          /* -a/--assemble：等价 --frontend=asm */
    bool preprocess_only = false;   /* -E/--preprocess：只做宏替换 */
    bool emit_asm = false;
    bool dump_tokens = false;
    const char *list_file = NULL;
    char *derived_output = NULL;    /* 派生产物名（ADR-0072 D2），需 free */
    bool output_stdout = false;     /* -o - ：用户点名要 stdout，不派生 */
    bool        disasm = false;
    int         disasm_bits = 16;
    uint64_t    disasm_base = 0;
    int format = TATUM_FORMAT_BIN;
    const char *opt_level_arg = NULL; /* -O 的原始取值，最后生效（ADR-0091） */
    const char *config_path = NULL;
    bool no_config = false;
    int rc = 0;

    OptParser parser;
    opt_parser_init(&parser, argc, argv, OPTIONS,
                    (int)(sizeof OPTIONS / sizeof OPTIONS[0]));

    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&parser, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_tool_error_c("CL011", "%s", r.error);
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (ev == OPT_OPERAND) {
            if (input) {
                diag_tool_error_c("CL009", "multiple input files given");
                usage(stderr);
                rc = 2;
                goto done;
            }
            input = r.operand;
            continue;
        }

        /* OPT_OPTION：按规范短选项字符分发（纯长选项为 'line-markers'） */
        switch (r.opt) {
        case 'o':
            if (output) {
                diag_tool_error_c("CL005", "duplicate output option");
                usage(stderr);
                rc = 2;
                goto done;
            }
            output = r.arg;
            break;
        case 'g':
            debug_info = true;
            break;
        case 'W':
        case 'w': {
            char bad[160];
            if (!parse_warn_value(r.arg, &warn_cli, suppress_cli,
                                  &n_suppress_cli, bad, sizeof bad)) {
                report_warn_error(bad);
                usage(stderr);
                rc = 2;
                goto done;
            }
            break;
        }
        case 'f':
            if (strcmp(r.arg, "bin") == 0) {
                format = TATUM_FORMAT_BIN;
            } else if (strcmp(r.arg, "elf64") == 0) {
                format = TATUM_FORMAT_ELF64;
            } else if (strcmp(r.arg, "win64") == 0) {
                format = TATUM_FORMAT_WIN64;
            } else if (strcmp(r.arg, "macho64") == 0) {
                format = TATUM_FORMAT_MACHO64;
            } else if (strcmp(r.arg, "elf32") == 0) {
                format = TATUM_FORMAT_ELF32;
            } else if (strcmp(r.arg, "win32") == 0) {
                format = TATUM_FORMAT_WIN32;
            } else if (strcmp(r.arg, "macho32") == 0) {
                format = TATUM_FORMAT_MACHO32;
            } else {
                diag_tool_error_c("CL001", "invalid format '%s' (expected 'bin', 'elf64', 'win64', 'macho64', 'elf32', 'win32' or 'macho32')", r.arg);
                usage(stderr);
                rc = 2;
                goto done;
            }
            break;
        case 'O':
            /* 只记原始取值，校验放到选项扫描之后：重复出现时最后生效，
             * 与 NASM 一致（ADR-0091 D3）。 */
            opt_level_arg = r.arg;
            break;
        case 'I':
            push_str(&incdirs, &n_incdirs, r.arg);
            break;
        case 'D':
            push_str(&defines, &n_defines, r.arg);
            break;
        case 'p':
            if (strlen(r.arg) != 1 || !config_prefix_char_ok(r.arg[0])) {
                diag_tool_error_c("CL002", "invalid prefix character '%s'", r.arg);
                usage(stderr);
                rc = 2;
                goto done;
            }
            prefix = r.arg[0];
            break;
        case 'M':
            dependencies = true;
            break;
        case 'a':
            assemble = true;
            break;
        case 'E':
            preprocess_only = true;
            break;
        case 'l':
            if (list_file) {
                diag_tool_error_c("CL005", "duplicate list option");
                usage(stderr);
                rc = 2;
                goto done;
            }
            list_file = r.arg;
            break;
        case 'h':
            /* 帮助立即生效，不再校验其后的参数 */
            usage(stdout);
            rc = 0;
            goto done;
        case 'V':
            /* 版本立即生效，不再校验其后的参数 */
            printf("tatum " TATUM_VERSION "\n");
            rc = 0;
            goto done;
        default:
            if (r.name && strcmp(r.name, "show-suppressed") == 0) {
                show_suppressed = true;
                break;
            }
            if (r.name && strcmp(r.name, "line-markers") == 0) {
                line_markers = true;
                break;
            }
            if (r.name && strcmp(r.name, "emit-asm") == 0) {
                emit_asm = true;
                break;
            }
            if (r.name && strcmp(r.name, "dump-tokens") == 0) {
                dump_tokens = true;
                break;
            }
            if (r.name && strcmp(r.name, "frontend") == 0) {
                if (strcmp(r.arg, "preproc") == 0) {
                    frontend = TATUM_FRONTEND_PREPROC;
                } else if (strcmp(r.arg, "lang") == 0) {
                    frontend = TATUM_FRONTEND_LANG;
                } else if (strcmp(r.arg, "asm") == 0) {
                    frontend = TATUM_FRONTEND_ASM;
                } else {
                    diag_tool_error_c("CL001", "invalid frontend '%s' (expected 'preproc', 'lang' or 'asm')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                frontend_given = true;
                break;
            }
            if (r.name && strcmp(r.name, "config") == 0) {
                config_path = r.arg;
                break;
            }
            if (r.name && strcmp(r.name, "no-config") == 0) {
                no_config = true;
                break;
            }
            if (r.name && strcmp(r.name, "comment") == 0) {
                if (strlen(r.arg) != 1 || !config_comment_char_ok(r.arg[0])) {
                    diag_tool_error_c("CL002", "invalid comment character '%s'", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                comment = r.arg[0];
                break;
            }
            if (r.name && strcmp(r.name, "comment-priority") == 0) {
                if (strcmp(r.arg, "keep") == 0) {
                    comment_keep_priority = 1;
                } else if (strcmp(r.arg, "discard") == 0) {
                    comment_keep_priority = 0;
                } else {
                    diag_tool_error_c("CL001", "invalid comment priority '%s' (expected 'keep' or 'discard')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "comment-nesting") == 0) {
                if (strcmp(r.arg, "on") == 0) {
                    comment_nesting = 1;
                } else if (strcmp(r.arg, "off") == 0) {
                    comment_nesting = 0;
                } else {
                    diag_tool_error_c("CL001", "invalid comment nesting mode '%s' (expected 'on' or 'off')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "whitespace") == 0) {
                if (strcmp(r.arg, "normalize") == 0) {
                    whitespace_preserve = 0;
                } else if (strcmp(r.arg, "preserve") == 0) {
                    whitespace_preserve = 1;
                } else {
                    diag_tool_error_c("CL001", "invalid whitespace mode '%s' (expected 'normalize' or 'preserve')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "empty-ws") == 0) {
                if (strcmp(r.arg, "keep") == 0) {
                    empty_ws_drop = 0;
                } else if (strcmp(r.arg, "drop") == 0) {
                    empty_ws_drop = 1;
                } else {
                    diag_tool_error_c("CL001", "invalid empty whitespace mode '%s' (expected 'keep' or 'drop')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-depth") == 0) {
                if (!parse_limit(r.arg, &max_depth)) {
                    diag_tool_error_c("CL003", "invalid max-depth '%s' (expected 1..%d)", r.arg, CLI_LIMIT_MAX);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-include") == 0) {
                if (!parse_limit(r.arg, &max_include)) {
                    diag_tool_error_c("CL003", "invalid max-include '%s' (expected 1..%d)", r.arg, CLI_LIMIT_MAX);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-rep") == 0) {
                if (!parse_limit(r.arg, &max_rep)) {
                    diag_tool_error_c("CL003", "invalid max-rep '%s' (expected 1..%d)", r.arg, CLI_LIMIT_MAX);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "read-buffer") == 0) {
                int n = -1;
                if (!parse_limit_allow_zero(r.arg, &n) ||
                    n > (int)TATUM_MAX_READ_BUFFER) {
                    diag_tool_error_c("CL003", "invalid read-buffer '%s' (expected 0..%u)", r.arg, TATUM_MAX_READ_BUFFER);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                read_buffer = n;
                break;
            }
            if (r.name && strcmp(r.name, "max-errors") == 0) {
                /* 0 = 不限制（映射为 -1），其余 1..CLI_LIMIT_MAX（ADR-0039 D6） */
                int v = 0;
                if (!parse_limit_allow_zero(r.arg, &v)) {
                    diag_tool_error_c("CL003", "invalid max-errors '%s' (expected 0..%d)", r.arg, CLI_LIMIT_MAX);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                max_errors = (v == 0) ? -1 : v;
                break;
            }
            if (r.name && strcmp(r.name, "suppress") == 0) {
                char bad[16];
                DiagSuppressStatus st = parse_suppress_value(
                    r.arg, suppress_cli, &n_suppress_cli, bad, sizeof bad);
                if (st != DIAG_SUPPRESS_OK) {
                    report_suppress_error(st, bad);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "branch-relax") == 0) {
                if (strcmp(r.arg, "auto") == 0) {
                    branch_relax = TATUM_BRANCH_RELAX_AUTO;
                } else if (strcmp(r.arg, "none") == 0) {
                    branch_relax = TATUM_BRANCH_RELAX_NONE;
                } else {
                    diag_tool_error_c("CL001", "invalid branch relaxation mode '%s' (expected 'auto' or 'none')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "number-overflow") == 0) {
                if (strcmp(r.arg, "error") == 0) {
                    number_overflow = TATUM_NUMBER_OVERFLOW_ERROR;
                } else if (strcmp(r.arg, "warn") == 0) {
                    number_overflow = TATUM_NUMBER_OVERFLOW_WARN;
                } else {
                    diag_tool_error_c("CL001", "invalid number overflow mode '%s' (expected 'error' or 'warn')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "syntax") == 0) {
                if (strcmp(r.arg, "tatum") == 0) {
                    syntax = TATUM_SYNTAX_TATUM;
                } else if (strcmp(r.arg, "nasm") == 0) {
                    syntax = TATUM_SYNTAX_NASM;
                } else if (strcmp(r.arg, "asm86") == 0) {
                    syntax = TATUM_SYNTAX_ASM86;
                } else {
                    diag_tool_error_c("CL001", "invalid syntax '%s' "
                                      "(expected 'tatum', 'nasm' or 'asm86')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "compat") == 0) {
                if (strcmp(r.arg, "none") == 0) {
                    compat = TATUM_COMPAT_NONE;
                } else if (strcmp(r.arg, "asm86") == 0) {
                    compat = TATUM_COMPAT_ASM86;
                } else if (strcmp(r.arg, "asm86-v2") == 0) {
                    compat = TATUM_COMPAT_ASM86_V2;
                } else {
                    diag_tool_error_c("CL001", "invalid compat '%s' "
                                      "(expected 'none', 'asm86' or "
                                      "'asm86-v2')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "rom-size") == 0) {
                char *end = NULL;
                errno = 0;
                unsigned long long v = strtoull(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0 || v == 0) {
                    diag_tool_error_c("CL004", "invalid --rom-size '%s' "
                                      "(expected a positive power of two)",
                                      r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                rom_size = v;
                break;
            }
            if (r.name && strcmp(r.name, "rom-fill") == 0) {
                char *end = NULL;
                errno = 0;
                long v = strtol(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0 || v < 0 || v > 255) {
                    diag_tool_error_c("CL004", "invalid --rom-fill '%s' "
                                      "(expected 0..255)", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                rom_fill = (int)v;
                break;
            }
            if (r.name && strcmp(r.name, "rom-checksum") == 0) {
                rom_checksum = 1;
                break;
            }
            if (r.name && strcmp(r.name, "show-config") == 0) {
                if (strcmp(r.arg, "default") == 0) {
                    show_config = 1;
                } else if (strcmp(r.arg, "actual") == 0) {
                    show_config = 2;
                } else {
                    diag_tool_error_c("CL001", "invalid show-config mode '%s' (expected 'default' or 'actual')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                break;
            }
            if (r.name && strcmp(r.name, "color") == 0) {
                int m = theme_mode_from_name(r.arg);
                if (m < 0) {
                    diag_tool_error_c("CL001", "invalid --color value '%s' (expected 'auto', 'always' or 'never')", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                color_mode = m;
                color_given = true;
                break;
            }
            if (r.name && strcmp(r.name, "theme") == 0) {
                theme_path = r.arg;
                break;
            }
            if (r.name && strcmp(r.name, "no-theme") == 0) {
                no_theme = true;
                break;
            }
            if (r.name && strcmp(r.name, "show-colors") == 0) {
                show_colors = true;
                break;
            }
            if (r.name && strcmp(r.name, "disasm") == 0) {
                disasm = true;
                break;
            }
            if (r.name && strcmp(r.name, "disasm-bits") == 0) {
                char *end = NULL;
                long  v = strtol(r.arg, &end, 10);
                if (!end || *end != '\0' || (v != 16 && v != 32 && v != 64)) {
                    diag_tool_error_c("CL001", "invalid --disasm-bits '%s' (expected 16, 32 or 64)", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                disasm_bits = (int)v;
                break;
            }
            if (r.name && strcmp(r.name, "base") == 0) {
                char *end = NULL;
                errno = 0;
                unsigned long long v = strtoull(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0) {
                    diag_tool_error_c("CL004", "invalid --base '%s' (expected an address such as 0x100)", r.arg);
                    usage(stderr);
                    rc = 2;
                    goto done;
                }
                disasm_base = (uint64_t)v;
                break;
            }
            diag_tool_error_c("CL014", "internal error: unhandled option '%s'",
                              r.name ? r.name : "");
            rc = 2;
            goto done;
        }
    }

    /* -O<level>：本实现只有一档择优，字节上等价 NASM -O2 及以上（ADR-0091）。
     * 因此 level >= 2 接受且不影响产物；level <= 1 会改变 NASM 的编码，静默
     * 接受就变成字节不同的 `diff`，故显式拒收。 */
    if (opt_level_arg) {
        int level = parse_opt_level(opt_level_arg);
        if (level < 0) {
            diag_tool_error_c("CL022", "invalid optimization level '%s' (expected a decimal level or 'x')", opt_level_arg);
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (level < 2) {
            diag_tool_error_c("CL022", "optimization level %d is not supported: this assembler implements only the -O2 tier, and NASM encodes -O0/-O1 differently", level);
            usage(stderr);
            rc = 2;
            goto done;
        }
    }

    /* --disasm：把输入当二进制反汇编，不进前端、不写产物。与装配相关的
     * 选项一律拒绝，避免「给了 -o 却什么都没写」的困惑。
     *
     * 这里只做校验：**执行点在后**（配置合并之后），因为反汇编现在要读
     * 配置文件（ADR-0058 D5）——抑制的三个来源必须与批处理一致，配置
     * 写错也照常报错终止，而不是静默跳过。 */
    if (disasm) {
        if (!input) {
            diag_tool_error_c("CL008", "--disasm requires an input file");
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (warn_cli.all >= 0 || warn_cli.n_specs > 0) {
            /* 提升层只接在批处理入口的 Diag 上；反汇编出口另走自己的
             * Diag（ADR-0058 D5），本卡不扩它的签名（ADR-0100 D7）。 */
            diag_tool_error_c("CL006", "--disasm does not combine with -W/-w");
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (output || list_file || emit_asm || dump_tokens || show_config ||
            assemble || preprocess_only) {
            diag_tool_error_c("CL006", "--disasm does not combine with -o/--list/--emit-asm/--dump-tokens/--show-config/--assemble/-E");
            usage(stderr);
            rc = 2;
            goto done;
        }
    }

    if (no_config && config_path) {
        diag_tool_error_c("CL006", "--config and --no-config are mutually exclusive");
        rc = 2;
        goto done;
    }

    /* 配色主题（ADR-0103 D2/D4）：独立于 tatum.jsonc。--theme 指定时
     * 打不开是错误；默认文件不存在则静默用内置默认。 */
    if (no_theme && theme_path) {
        diag_tool_error_c("CL006", "--theme and --no-theme are mutually exclusive");
        rc = 2;
        goto done;
    }

    TatumTheme theme;
    theme_defaults(&theme);
    {
        ThemeError terr;
        terr.line = 0;
        terr.message[0] = '\0';
        const char *active_theme =
            theme_path ? theme_path : (no_theme ? NULL : THEME_DEFAULT_FILE);
        if (active_theme) {
            ThemeStatus ts = theme_load_file(active_theme, &theme, &terr);
            if (ts == THEME_NOT_FOUND) {
                if (theme_path) {
                    diag_tool_error_c("CL012", "cannot open theme file '%s'", theme_path);
                    rc = 2;
                    goto done;
                }
            } else if (ts == THEME_ERROR) {
                if (terr.line > 0) {
                    diag_error_c("CL013", active_theme, terr.line, "%s", terr.message);
                } else {
                    diag_error_c("CL013", active_theme, 0, "%s", terr.message);
                }
                rc = 2;
                goto done;
            }
        }
    }

    if (show_colors) {
        /* 打印**生效**主题：命令行 --color 也并进去，输出可以直接当配置
         * 模板被 --theme 重读（往返断言见 unit_tests.py）。 */
        if (color_given) {
            theme.mode = (TatumColorMode)color_mode;
            theme.mode_from_file = 1;
        }
        theme_print(stdout, &theme);
        rc = 0;
        goto done;
    }

    TatumColorMode active_mode =
        theme_resolve_mode((TatumColorMode)color_mode, color_given, &theme);
    bool vt_out_failed = false;
    bool vt_err_failed = false;
    bool color_out = theme_stream_enabled(stdout, active_mode, &vt_out_failed);
    bool color_err = theme_stream_enabled(stderr, active_mode, &vt_err_failed);

    CliDiagCtx diag_ctx;
    diag_ctx.theme = &theme;
    diag_ctx.enabled = color_err ? 1 : 0;
    if (vt_out_failed || vt_err_failed) {
        /* 请求了彩色、但该流是控制台且 VT 启用失败：退回单色并告知一次。
         * 此处 stderr 已判定为无色，警告本身就是纯文本。 */
        diag_warn_c("CL024", NULL, 0,
                    "terminal does not support ANSI colours; output stays plain");
    }

    /* --show-config default：输出内置默认配置，不读取配置文件/输入文件 */
    if (show_config == 1) {
        TatumConfig def;
        config_defaults(&def);
        config_print(stdout, &def);
        rc = 0;
        goto done;
    }

    if (!input && !show_config) {
        diag_tool_error_c("CL008", "no input file");
        usage(stderr);
        rc = 2;
        goto done;
    }

    /* GNU 惯例：-o - 表示 stdout。与「没给 -o」必须分开（ADR-0072 D3）：
     * 前者是用户点名要 stdout，后者才按输入名派生。 */
    if (output && strcmp(output, "-") == 0) {
        output = NULL;
        output_stdout = true;
    }
    if (output && output[0] == '\0') {
        diag_tool_error_c("CL008", "empty output file name");
        usage(stderr);
        rc = 2;
        goto done;
    }

    /* -M 且无 -o 时依赖目标由输入文件名推导；标准输入没有文件名 */
    if (dependencies && !output && input && strcmp(input, "-") == 0) {
        diag_tool_error_c("CL008", "dependency output requires an output file when reading from standard input");
        usage(stderr);
        rc = 2;
        goto done;
    }

    /* 配置优先级：命令行 > 配置文件 > 内置默认 */
    TatumConfig cfg;
    config_defaults(&cfg);
    ConfigError cfg_err = {0, {0}};
    const char *active_config = NULL;
    ConfigStatus cfg_status = CONFIG_NOT_FOUND;
    if (config_path) {
        active_config = config_path;
        cfg_status = config_load_file(config_path, &cfg, &cfg_err);
        if (cfg_status == CONFIG_NOT_FOUND) {
            diag_tool_error_c("CL012", "cannot open configuration file '%s'", config_path);
            rc = 2;
            goto done;
        }
    } else if (!no_config) {
        active_config = CONFIG_DEFAULT_FILE;
        cfg_status = config_load_file(CONFIG_DEFAULT_FILE, &cfg, &cfg_err);
    }
    if (cfg_status == CONFIG_ERROR) {
        if (cfg_err.line > 0) {
            diag_error_c("CL013", active_config, cfg_err.line, "%s", cfg_err.message);
        } else {
            diag_error_c("CL013", active_config, 0, "%s", cfg_err.message);
        }
        rc = 2;
        goto done;
    }

    if (prefix) {
        cfg.directive_prefix = prefix;
    }
    if (comment) {
        /* --comment 改写首条行注释规则；没有行注释规则时追加一条（保留原文） */
        int idx = -1;
        for (int i = 0; i < cfg.n_comments; i++) {
            if (!cfg.comments[i].is_block) {
                idx = i;
                break;
            }
        }
        if (idx < 0) {
            if (cfg.n_comments >= TATUM_MAX_COMMENTS) {
                diag_tool_error_c("CL015", "too many comment entries (at most %d)", TATUM_MAX_COMMENTS);
                rc = 2;
                goto done;
            }
            idx = cfg.n_comments++;
            memset(&cfg.comments[idx], 0, sizeof cfg.comments[idx]);
            cfg.comments[idx].is_block = 0;
            cfg.comments[idx].keep = 1;
        }
        cfg.comments[idx].start[0] = comment;
        cfg.comments[idx].start[1] = '\0';
    }
    if (comment_keep_priority >= 0) {
        cfg.comment_keep_priority = comment_keep_priority;
    }
    if (whitespace_preserve >= 0) {
        cfg.whitespace_preserve = whitespace_preserve;
    }
    if (empty_ws_drop >= 0) {
        cfg.empty_ws_drop = empty_ws_drop;
    }
    if (comment_nesting >= 0) {
        cfg.comment_nesting = comment_nesting;
    }
    if (max_depth > 0) {
        cfg.max_depth = max_depth;
    }
    if (max_include > 0) {
        cfg.max_include = max_include;
    }
    if (max_rep > 0) {
        cfg.max_rep = max_rep;
    }
    if (read_buffer >= 0) {
        cfg.read_buffer = read_buffer;
    }
    if (debug_info) {
        cfg.debug_info = 1;
    }
    if (branch_relax >= 0) {
        cfg.branch_relax = branch_relax;
    }
    if (number_overflow >= 0) {
        cfg.number_overflow = number_overflow;
    }

    /* 抑制表（ADR-0057 D3）：环境变量 → 配置文件 → 命令行，只做并集。 */
    {
        char bad[16] = "";
        char env_specs[TATUM_MAX_SUPPRESS][6];
        int  n_env = 0;
        const char *env = getenv("TATUM_SUPPRESS");
        DiagSuppressStatus st = DIAG_SUPPRESS_OK;

        if (env && env[0] != '\0') {
            st = parse_suppress_value(env, env_specs, &n_env, bad, sizeof bad);
            if (st == DIAG_SUPPRESS_OK) {
                st = merge_suppress(&cfg, env_specs, n_env);
            }
        }
        if (st == DIAG_SUPPRESS_OK) {
            st = merge_suppress(&cfg, suppress_cli, n_suppress_cli);
        }
        if (st != DIAG_SUPPRESS_OK) {
            report_suppress_error(st, bad);
            rc = 2;
            goto done;
        }
    }
    if (!config_comments_valid(&cfg, &cfg_err)) {
        diag_tool_error_c("CL013", "%s", cfg_err.message);
        rc = 2;
        goto done;
    }

    /* --disasm 的执行点（ADR-0058 D5）：配置已经合并、校验过，抑制表
     * 三来源齐了。它压过 --show-config actual（选项冲突已在前面挡住）。 */
    if (disasm) {
        const char *sup[TATUM_MAX_SUPPRESS];
        for (int i = 0; i < cfg.n_suppress; i++) {
            sup[i] = cfg.suppress[i];
        }
        rc = disasm_run_file(input, disasm_bits, disasm_base, stdout, sup,
                             cfg.n_suppress, show_suppressed ? 1 : 0, &theme,
                             color_out ? 1 : 0, color_err ? 1 : 0);
        goto done;
    }
    if (cfg.line_markers) {
        line_markers = true;
    } else if (line_markers) {
        cfg.line_markers = 1;
    }

    /* --show-config actual：输出命令行与配置文件合并后的实际配置 */
    if (show_config == 2) {
        config_print(stdout, &cfg);
        rc = 0;
        goto done;
    }

    /* 前端归一化（ADR-0071 D1）：--assemble 与 --frontend=asm 是同一件事的
     * 两种写法，同时给且取值一致时不算冲突；与另一个取值同时给则矛盾。
     * 归一化放在所有「会不会汇编」的判定之前，后面的校验只看 frontend。 */
    if (assemble) {
        if (frontend_given && frontend != TATUM_FRONTEND_ASM) {
            diag_tool_error_c("CL006",
                              "--assemble and --frontend=%s are mutually exclusive",
                              frontend == TATUM_FRONTEND_PREPROC ? "preproc"
                                                                 : "lang");
            usage(stderr);
            rc = 2;
            goto done;
        }
        frontend = TATUM_FRONTEND_ASM;
    }
    /* -E 就是要「只到宏替换」（ADR-0071 D5 / ADR-0072 D1）：它自己选定
     * preproc，与显式要求汇编的写法冲突（--assemble 或 --frontend=asm|lang）；
     * 与默认值不冲突——默认虽是 asm，-E 是显式点名的另一个模式。 */
    if (preprocess_only) {
        if (assemble || (frontend_given && frontend != TATUM_FRONTEND_PREPROC)) {
            diag_tool_error_c("CL006",
                              "--preprocess (-E) cannot be combined with an "
                              "assembling frontend (--assemble or "
                              "--frontend=asm|lang)");
            usage(stderr);
            rc = 2;
            goto done;
        }
        frontend = TATUM_FRONTEND_PREPROC;
    }
    /* -M 只属于预处理阶段（ADR-0072 D4）：没显式点名前端就回落 preproc，
     * 否则「默认汇编」会把依赖生成这条路堵死（-M 与 asm 互斥）。 */
    if (dependencies && !frontend_given && !assemble) {
        frontend = TATUM_FRONTEND_PREPROC;
    }

    /* 默认汇编时没给 -o 就派生产物名（ADR-0072 D2/D3）：名字只由输入名与
     * 格式决定，落在当前目录，可写进 Makefile。三类例外不派生——只出文本
     * （-E）、替代汇编（--emit-asm / --dump-tokens）、与前端无关
     * （--disasm / --show-config）：它们本来就该写 stdout 或不写文件。
     * 派生放在所有 -o/-l 冲突判定之前，下游只看见最终产物路径。 */
    if (!output && !output_stdout && !disasm && !emit_asm && !dump_tokens &&
        !show_config && frontend != TATUM_FRONTEND_PREPROC) {
        if (!input || strcmp(input, "-") == 0) {
            diag_tool_error_c("CL021",
                              "cannot derive an output file name from standard "
                              "input; use -o");
            usage(stderr);
            rc = 2;
            goto done;
        }
        derived_output = derive_output_name(input, format);
        if (!derived_output) {
            diag_tool_error_c("CL014",
                              "cannot derive an output file name from '%s'",
                              input);
            rc = 2;
            goto done;
        }
        output = derived_output;
    }

    /* 前端选项校验：--emit-asm 只适用于会汇编的前端（lang 或 asm） */
    if (frontend == TATUM_FRONTEND_PREPROC && emit_asm) {
        diag_tool_error_c("CL007", "--emit-asm requires --frontend=lang or --assemble");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (frontend == TATUM_FRONTEND_PREPROC && dump_tokens) {
        diag_tool_error_c("CL007", "--dump-tokens requires --frontend=lang or --assemble");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (list_file && emit_asm) {
        diag_tool_error_c("CL006", "--list and --emit-asm are mutually exclusive");
        usage(stderr);
        rc = 2;
        goto done;
    }
    /* -M 的语义是「出依赖规则、丢弃预处理结果」，没有可列的语句（ADR-0070 D4） */
    if (list_file && dependencies) {
        diag_tool_error_c("CL006", "--list and --dependencies are mutually exclusive");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (list_file && dump_tokens) {
        diag_tool_error_c("CL006", "--list and --dump-tokens are mutually exclusive");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (list_file && list_file[0] == '\0') {
        diag_tool_error_c("CL008", "empty list file name");
        usage(stderr);
        rc = 2;
        goto done;
    }
    /* 清单与二进制输出不能落在同一处：先写二进制再写清单会覆盖它 */
    if (list_file && strcmp(list_file, "-") == 0 && !output) {
        diag_tool_error_c("CL010", "listing and output cannot both go to stdout");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (list_file && output && outfile_same_path(list_file, output)) {
        diag_tool_error_c("CL010", "--list and --output must be different files");
        usage(stderr);
        rc = 2;
        goto done;
    }
    /* -g 只在会真正写对象的前端生效（ADR-0099 D1/D5、ADR-0101 D4）。
     * 复用 CL006 而非新增诊断码：这些都是「选项组合无意义」的用法错误。
     * bin 恒拒；六种对象格式均可（ADR-0101：ELF/Mach-O=DWARF，win=CodeView）。 */
    if (cfg.debug_info) {
        if (frontend == TATUM_FRONTEND_PREPROC || emit_asm || dump_tokens) {
            diag_tool_error_c("CL006", "--debug-info requires an assembling frontend");
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (format == TATUM_FORMAT_BIN) {
            diag_tool_error_c("CL006", "--debug-info requires an object format (not bin)");
            usage(stderr);
            rc = 2;
            goto done;
        }
    }
    if (format != TATUM_FORMAT_BIN && frontend == TATUM_FRONTEND_PREPROC) {
        diag_tool_error_c("CL007", "--format=%s requires --frontend=lang or --assemble", tatum_format_name(format));
        usage(stderr);
        rc = 2;
        goto done;
    }
    /* ASM86 的绝对段与 ROM 映像只定义在 bin 输出上（ADR-0162 D4）。 */
    if (syntax == TATUM_SYNTAX_ASM86 && format != TATUM_FORMAT_BIN) {
        diag_tool_error_c("CL006", "--syntax=asm86 requires -f bin");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (compat != TATUM_COMPAT_NONE && syntax != TATUM_SYNTAX_ASM86) {
        diag_tool_error_c("CL006", "--compat=%s requires --syntax=asm86",
                          compat == TATUM_COMPAT_ASM86_V2 ? "asm86-v2"
                          : compat == TATUM_COMPAT_ASM86 ? "asm86" : "?");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if ((rom_size != 0 || rom_fill >= 0 || rom_checksum) &&
        (syntax != TATUM_SYNTAX_ASM86 || format != TATUM_FORMAT_BIN)) {
        diag_tool_error_c("CL006", "--rom-* requires --syntax=asm86 and -f bin");
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (format != TATUM_FORMAT_BIN && emit_asm) {
        diag_tool_error_c("CL006", "--format=%s and --emit-asm are mutually exclusive", tatum_format_name(format));
        usage(stderr);
        rc = 2;
        goto done;
    }
    if (frontend == TATUM_FRONTEND_LANG && dependencies) {
        diag_tool_error_c("CL007", "--dependencies is not supported by the lang frontend");
        usage(stderr);
        rc = 2;
        goto done;
    }
    /* -M 丢弃预处理结果，没有东西可以交给汇编阶段（ADR-0071 D7） */
    if (frontend == TATUM_FRONTEND_ASM && dependencies) {
        diag_tool_error_c("CL007", "--dependencies is not supported with --assemble");
        usage(stderr);
        rc = 2;
        goto done;
    }

    TatumOptions opt;
    opt.include_dirs = incdirs;
    opt.n_include_dirs = n_incdirs;
    opt.defines = defines;
    opt.n_defines = n_defines;
    opt.emit_line_markers = line_markers ? 1 : 0;
    opt.emit_dependencies = dependencies ? 1 : 0;
    opt.prefix = cfg.directive_prefix;
    opt.comment = 0; /* 注释规则统一经 comments 传递 */
    opt.comments = cfg.comments;
    opt.n_comments = cfg.n_comments;
    opt.comment_keep_priority = cfg.comment_keep_priority;
    opt.whitespace_preserve = cfg.whitespace_preserve;
    opt.empty_ws_drop = cfg.empty_ws_drop;
    opt.comment_nesting = cfg.comment_nesting;
    opt.max_depth = cfg.max_depth;
    opt.max_include = cfg.max_include;
    opt.max_rep = cfg.max_rep;
    opt.read_buffer = cfg.read_buffer;
    opt.debug_info = cfg.debug_info;
    opt.max_errors = max_errors;
    opt.branch_relax = cfg.branch_relax;
    opt.number_overflow = cfg.number_overflow;
    opt.frontend = frontend;
    opt.syntax = syntax;
    opt.compat = compat;
    opt.rom_size = rom_size;
    opt.rom_fill = rom_fill;
    opt.rom_fill_set = rom_fill >= 0 ? 1 : 0;
    opt.rom_checksum = rom_checksum;
    opt.emit_asm = emit_asm ? 1 : 0;
    opt.dump_tokens = dump_tokens ? 1 : 0;
    opt.format = format;
    opt.list_file = list_file;
    const char *suppress_ptrs[TATUM_MAX_SUPPRESS];
    for (int i = 0; i < cfg.n_suppress; i++) {
        suppress_ptrs[i] = cfg.suppress[i];
    }
    opt.suppress = suppress_ptrs;
    opt.n_suppress = cfg.n_suppress;
    opt.warn_error = warn_cli.all > 0 ? 1 : 0;
    const char *warn_ptrs[TATUM_MAX_SUPPRESS];
    for (int i = 0; i < warn_cli.n_specs; i++) {
        warn_ptrs[i] = warn_cli.specs[i];
    }
    opt.warn_error_specs = warn_ptrs;
    opt.n_warn_error_specs = warn_cli.n_specs;
    opt.show_suppressed = show_suppressed ? 1 : 0;
    opt.diag_sink = cli_diag_sink;
    opt.diag_user = &diag_ctx;

    if (strcmp(input, "-") == 0) {
        rc = tatum_run_stream(stdin, "<stdin>", output, &opt);
    } else {
        rc = tatum_run_file(input, output, &opt);
    }

done:
    free(derived_output);
    free(incdirs);
    free(defines);
    return rc;
}
