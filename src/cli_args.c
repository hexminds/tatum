#include "cli_internal.h"

#include "config.h"
#include "diag.h"
#include "diag_suppress.h"
#include "opts.h"
#include "theme.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* cli_args.c：选项表、用法文本、参数解析与第一次用法校验（TC-265）。 */

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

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
    {"emit-doc", 0, true},
    {"list", 'l', true},
    {"disasm", 0, false},
    {"disasm-bits", 0, true},
    {"base", 0, true},
    {"format", 'f', true},
    {NULL, 'O', true},
    {"help", 'h', false},
    {"version", 'V', false},
};

void usage(FILE *fp) {
    fprintf(fp, "tatum " TATUM_VERSION " - x86 macro assembler\n"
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
                " (default: lang)\n"
                "                           preproc = expand macros only, lang = only\n"
                "                           assemble already-expanded input, asm =\n"
                "                           preprocess then assemble in one run\n"
                "      --syntax <tatum|nasm|asm86|masm>\n"
                "                           assembly syntax dialect (default: tatum)\n"
                "                           nasm = NASM 3.02 compatible lexing plus\n"
                "                           equ / section align= / bare-memory width\n"
                "                           asm86 = Intel ASM86/MASM compatible subset\n"
                "                           masm = extended MASM subset (ADR-0217)\n"
                "      --compat <none|asm86|asm86-v2>\n"
                "                           encoding compatibility (orthogonal to"
                " --syntax);\n"
                "                           applies to asm86 and masm; asm86 ="
                " reproduce ASM86 V1.0 form choices (e.g. reg,reg direction)\n"
                "                           asm86-v2 = V1.0 plus ASM86 V2.0 disp8"
                " optimization\n"
                "      --rom-size <n>       asm86|masm + -f bin: emit exactly n bytes"
                " (power of two),\n"
                "                           window aligned down from the first"
                " initialised byte\n"
                "      --rom-fill <0..255>  fill byte for the ROM window (default: 0xFF"
                " with\n"
                "                           --rom-size, 0x00 otherwise)\n"
                "      --rom-checksum       asm86|masm + -f bin: make the last byte"
                " the two's-complement\n"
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
                "      --emit-doc <html|markdown|json>\n"
                "                           lang frontend: scan documentation comments\n"
                "                           and write an API reference instead of assembling\n"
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
                "  -f, --format <bin|elf64|win64|macho64|elf32|win32|macho32|omf>\n"
                "                           assembling frontend output format"
                " (default: bin)\n"
                "                           elf64 produces a linkable ELF64 ET_REL"
                " object file,\n"
                "                           win64 a COFF AMD64 object, macho64 a"
                " Mach-O x86-64\n"
                "                           object (all three require bits 64);"
                " elf32/win32/macho32\n"
                "                           are the i386 counterparts and require"
                " bits 32;\n"
                "                           omf is an OMF object and requires"
                " bits 16 or bits 32\n"
                "  -O <n>                   optimization level: 0, 1 or 2 and above\n"
                "                           (default: the -O2 tier; -O0/-O1 reproduce\n"
                "                           NASM's stricter form choices)\n"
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
    const char **na = (const char **)realloc(*arr, (size_t)(*n + 1) * sizeof(char *));
    if (!na) {
        diag_oom();
    }
    na[(*n)++] = value;
    *arr = na;
}

/* 解析一条抑制值：可含逗号分隔的多个规格（ADR-0057 D2/D3）。
 * 成功后把去重后的规格追加到 dst；失败时把出错的片段写入 bad。 */
DiagSuppressStatus parse_suppress_value(const char *value, char (*dst)[6], int *n, char *bad,
                                        size_t badlen) {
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

/* 抑制规格非法时的用法错误（CL017 / CL018 / CL019）。 */
void report_suppress_error(DiagSuppressStatus st, const char *bad) {
    switch (st) {
    case DIAG_SUPPRESS_IS_ERROR:
        diag_tool_error_c("CL017", "suppress '%s': error codes cannot be suppressed", bad);
        break;
    case DIAG_SUPPRESS_FULL:
        diag_tool_error_c("CL019", "too many suppress specs (limit %d)", TATUM_MAX_SUPPRESS);
        break;
    default:
        diag_tool_error_c("CL018", "invalid suppress spec '%s'", bad);
        break;
    }
}

static void report_warn_error(const char *bad) { diag_tool_error_c("CL023", "%s", bad); }

/* 解析 -W<arg> / -w<arg>。成功返回 true；失败把说明写入 bad。
 * -Wno-<spec> 走既有抑制表（ADR-0057 并集），本函数只管提升层。 */
static bool parse_warn_value(const char *arg, WarnCli *w, char (*suppress_dst)[6], int *n_suppress,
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
            snprintf(bad, badlen, "too many warning specs (limit %d)", TATUM_MAX_SUPPRESS);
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
        return parse_suppress_value(a, suppress_dst, n_suppress, bad, badlen) == DIAG_SUPPRESS_OK;
    }
    snprintf(bad, badlen, "invalid warning option '%s'", arg);
    return false;
}

void cli_args_init(CliArgs *a) {
    memset(a, 0, sizeof *a);
    /* 与拆分前 cli_main 局部变量的初值逐项对应；哨兵值表示「命令行未指定」，
     * 留给配置文件/默认值决定。 */
    a->prefix = 0;
    a->comment = 0;
    a->comment_keep_priority = -1;
    a->whitespace_preserve = -1;
    a->empty_ws_drop = -1;
    a->comment_nesting = -1;
    a->read_buffer = -1;
    a->warn_cli.all = -1;
    a->warn_cli.n_specs = 0;
    a->branch_relax = -1;
    a->number_overflow = -1;
    a->syntax = TATUM_SYNTAX_TATUM;
    a->compat = TATUM_COMPAT_NONE;
    a->rom_fill = -1;
    a->color_mode = TATUM_COLOR_AUTO;
    a->frontend = TATUM_FRONTEND_LANG;
    a->disasm_bits = 16;
    a->format = TATUM_FORMAT_BIN;
    a->emit_doc = -1;
}

int cli_parse_args(CliArgs *a, int argc, char **argv) {
    OptParser parser;
    opt_parser_init(&parser, argc, argv, OPTIONS, (int)(sizeof OPTIONS / sizeof OPTIONS[0]));

    OptResult r;
    for (;;) {
        OptEvent ev = opt_next(&parser, &r);
        if (ev == OPT_END) {
            break;
        }
        if (ev == OPT_ERROR) {
            diag_tool_error_c("CL011", "%s", r.error);
            usage(stderr);
            return 2;
        }
        if (ev == OPT_OPERAND) {
            if (a->input) {
                diag_tool_error_c("CL009", "multiple input files given");
                usage(stderr);
                return 2;
            }
            a->input = r.operand;
            continue;
        }

        /* OPT_OPTION：按规范短选项字符分发（纯长选项为 'line-markers'） */
        switch (r.opt) {
        case 'o':
            if (a->output) {
                diag_tool_error_c("CL005", "duplicate output option");
                usage(stderr);
                return 2;
            }
            a->output = r.arg;
            break;
        case 'g':
            a->debug_info = true;
            break;
        case 'W':
        case 'w': {
            char bad[160];
            if (!parse_warn_value(r.arg, &a->warn_cli, a->suppress_cli, &a->n_suppress_cli, bad,
                                  sizeof bad)) {
                report_warn_error(bad);
                usage(stderr);
                return 2;
            }
            break;
        }
        case 'f':
            if (strcmp(r.arg, "bin") == 0) {
                a->format = TATUM_FORMAT_BIN;
            } else if (strcmp(r.arg, "elf64") == 0) {
                a->format = TATUM_FORMAT_ELF64;
            } else if (strcmp(r.arg, "win64") == 0) {
                a->format = TATUM_FORMAT_WIN64;
            } else if (strcmp(r.arg, "macho64") == 0) {
                a->format = TATUM_FORMAT_MACHO64;
            } else if (strcmp(r.arg, "elf32") == 0) {
                a->format = TATUM_FORMAT_ELF32;
            } else if (strcmp(r.arg, "win32") == 0) {
                a->format = TATUM_FORMAT_WIN32;
            } else if (strcmp(r.arg, "macho32") == 0) {
                a->format = TATUM_FORMAT_MACHO32;
            } else if (strcmp(r.arg, "omf") == 0) {
                a->format = TATUM_FORMAT_OMF;
            } else {
                diag_tool_error_c("CL001",
                                  "invalid format '%s' (expected 'bin', 'elf64', 'win64', "
                                  "'macho64', 'elf32', 'win32', 'macho32' or 'omf')",
                                  r.arg);
                usage(stderr);
                return 2;
            }
            break;
        case 'O':
            /* 只记原始取值，校验放到选项扫描之后：重复出现时最后生效，
             * 与 NASM 一致（ADR-0091 D3）。 */
            a->opt_level_arg = r.arg;
            break;
        case 'I':
            push_str(&a->incdirs, &a->n_incdirs, r.arg);
            break;
        case 'D':
            push_str(&a->defines, &a->n_defines, r.arg);
            break;
        case 'p':
            if (strlen(r.arg) != 1 || !config_prefix_char_ok(r.arg[0])) {
                diag_tool_error_c("CL002", "invalid prefix character '%s'", r.arg);
                usage(stderr);
                return 2;
            }
            a->prefix = r.arg[0];
            break;
        case 'M':
            a->dependencies = true;
            break;
        case 'a':
            a->assemble = true;
            break;
        case 'E':
            a->preprocess_only = true;
            break;
        case 'l':
            if (a->list_file) {
                diag_tool_error_c("CL005", "duplicate list option");
                usage(stderr);
                return 2;
            }
            a->list_file = r.arg;
            break;
        case 'h':
            /* 帮助立即生效，不再校验其后的参数 */
            usage(stdout);
            return 0;
        case 'V':
            /* 版本立即生效，不再校验其后的参数 */
            printf("tatum " TATUM_VERSION "\n");
            return 0;
        default:
            if (r.name && strcmp(r.name, "show-suppressed") == 0) {
                a->show_suppressed = true;
                break;
            }
            if (r.name && strcmp(r.name, "line-markers") == 0) {
                a->line_markers = true;
                break;
            }
            if (r.name && strcmp(r.name, "emit-asm") == 0) {
                a->emit_asm = true;
                break;
            }
            if (r.name && strcmp(r.name, "dump-tokens") == 0) {
                a->dump_tokens = true;
                break;
            }
            if (r.name && strcmp(r.name, "emit-doc") == 0) {
                if (strcmp(r.arg, "html") == 0) {
                    a->emit_doc = TATUM_DOC_HTML;
                } else if (strcmp(r.arg, "markdown") == 0) {
                    a->emit_doc = TATUM_DOC_MARKDOWN;
                } else if (strcmp(r.arg, "json") == 0) {
                    a->emit_doc = TATUM_DOC_JSON;
                } else {
                    diag_tool_error_c("CL001",
                                      "invalid doc format '%s' (expected html, markdown or json)",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "frontend") == 0) {
                if (strcmp(r.arg, "preproc") == 0) {
                    a->frontend = TATUM_FRONTEND_PREPROC;
                } else if (strcmp(r.arg, "lang") == 0) {
                    a->frontend = TATUM_FRONTEND_LANG;
                } else if (strcmp(r.arg, "asm") == 0) {
                    a->frontend = TATUM_FRONTEND_ASM;
                } else {
                    diag_tool_error_c("CL001",
                                      "invalid frontend '%s' (expected 'preproc', 'lang' or 'asm')",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                a->frontend_given = true;
                break;
            }
            if (r.name && strcmp(r.name, "config") == 0) {
                a->config_path = r.arg;
                break;
            }
            if (r.name && strcmp(r.name, "no-config") == 0) {
                a->no_config = true;
                break;
            }
            if (r.name && strcmp(r.name, "comment") == 0) {
                if (strlen(r.arg) != 1 || !config_comment_char_ok(r.arg[0])) {
                    diag_tool_error_c("CL002", "invalid comment character '%s'", r.arg);
                    usage(stderr);
                    return 2;
                }
                a->comment = r.arg[0];
                break;
            }
            if (r.name && strcmp(r.name, "comment-priority") == 0) {
                if (strcmp(r.arg, "keep") == 0) {
                    a->comment_keep_priority = 1;
                } else if (strcmp(r.arg, "discard") == 0) {
                    a->comment_keep_priority = 0;
                } else {
                    diag_tool_error_c(
                        "CL001", "invalid comment priority '%s' (expected 'keep' or 'discard')",
                        r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "comment-nesting") == 0) {
                if (strcmp(r.arg, "on") == 0) {
                    a->comment_nesting = 1;
                } else if (strcmp(r.arg, "off") == 0) {
                    a->comment_nesting = 0;
                } else {
                    diag_tool_error_c("CL001",
                                      "invalid comment nesting mode '%s' (expected 'on' or 'off')",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "whitespace") == 0) {
                if (strcmp(r.arg, "normalize") == 0) {
                    a->whitespace_preserve = 0;
                } else if (strcmp(r.arg, "preserve") == 0) {
                    a->whitespace_preserve = 1;
                } else {
                    diag_tool_error_c(
                        "CL001",
                        "invalid whitespace mode '%s' (expected 'normalize' or 'preserve')", r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "empty-ws") == 0) {
                if (strcmp(r.arg, "keep") == 0) {
                    a->empty_ws_drop = 0;
                } else if (strcmp(r.arg, "drop") == 0) {
                    a->empty_ws_drop = 1;
                } else {
                    diag_tool_error_c(
                        "CL001", "invalid empty whitespace mode '%s' (expected 'keep' or 'drop')",
                        r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-depth") == 0) {
                if (!parse_limit(r.arg, &a->max_depth)) {
                    diag_tool_error_c("CL003", "invalid max-depth '%s' (expected 1..%d)", r.arg,
                                      CLI_LIMIT_MAX);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-include") == 0) {
                if (!parse_limit(r.arg, &a->max_include)) {
                    diag_tool_error_c("CL003", "invalid max-include '%s' (expected 1..%d)", r.arg,
                                      CLI_LIMIT_MAX);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "max-rep") == 0) {
                if (!parse_limit(r.arg, &a->max_rep)) {
                    diag_tool_error_c("CL003", "invalid max-rep '%s' (expected 1..%d)", r.arg,
                                      CLI_LIMIT_MAX);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "read-buffer") == 0) {
                int n = -1;
                if (!parse_limit_allow_zero(r.arg, &n) || n > (int)TATUM_MAX_READ_BUFFER) {
                    diag_tool_error_c("CL003", "invalid read-buffer '%s' (expected 0..%u)", r.arg,
                                      TATUM_MAX_READ_BUFFER);
                    usage(stderr);
                    return 2;
                }
                a->read_buffer = n;
                break;
            }
            if (r.name && strcmp(r.name, "max-errors") == 0) {
                /* 0 = 不限制（映射为 -1），其余 1..CLI_LIMIT_MAX（ADR-0039 D6） */
                int v = 0;
                if (!parse_limit_allow_zero(r.arg, &v)) {
                    diag_tool_error_c("CL003", "invalid max-errors '%s' (expected 0..%d)", r.arg,
                                      CLI_LIMIT_MAX);
                    usage(stderr);
                    return 2;
                }
                a->max_errors = (v == 0) ? -1 : v;
                break;
            }
            if (r.name && strcmp(r.name, "suppress") == 0) {
                char bad[16];
                DiagSuppressStatus st = parse_suppress_value(r.arg, a->suppress_cli,
                                                             &a->n_suppress_cli, bad, sizeof bad);
                if (st != DIAG_SUPPRESS_OK) {
                    report_suppress_error(st, bad);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "branch-relax") == 0) {
                if (strcmp(r.arg, "auto") == 0) {
                    a->branch_relax = TATUM_BRANCH_RELAX_AUTO;
                } else if (strcmp(r.arg, "none") == 0) {
                    a->branch_relax = TATUM_BRANCH_RELAX_NONE;
                } else {
                    diag_tool_error_c(
                        "CL001", "invalid branch relaxation mode '%s' (expected 'auto' or 'none')",
                        r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "number-overflow") == 0) {
                if (strcmp(r.arg, "error") == 0) {
                    a->number_overflow = TATUM_NUMBER_OVERFLOW_ERROR;
                } else if (strcmp(r.arg, "warn") == 0) {
                    a->number_overflow = TATUM_NUMBER_OVERFLOW_WARN;
                } else {
                    diag_tool_error_c(
                        "CL001", "invalid number overflow mode '%s' (expected 'error' or 'warn')",
                        r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "syntax") == 0) {
                if (strcmp(r.arg, "tatum") == 0) {
                    a->syntax = TATUM_SYNTAX_TATUM;
                } else if (strcmp(r.arg, "nasm") == 0) {
                    a->syntax = TATUM_SYNTAX_NASM;
                } else if (strcmp(r.arg, "asm86") == 0) {
                    a->syntax = TATUM_SYNTAX_ASM86;
                } else if (strcmp(r.arg, "masm") == 0) {
                    a->syntax = TATUM_SYNTAX_MASM;
                } else {
                    diag_tool_error_c("CL001",
                                      "invalid syntax '%s' "
                                      "(expected 'tatum', 'nasm', 'asm86' or "
                                      "'masm')",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "compat") == 0) {
                if (strcmp(r.arg, "none") == 0) {
                    a->compat = TATUM_COMPAT_NONE;
                } else if (strcmp(r.arg, "asm86") == 0) {
                    a->compat = TATUM_COMPAT_ASM86;
                } else if (strcmp(r.arg, "asm86-v2") == 0) {
                    a->compat = TATUM_COMPAT_ASM86_V2;
                } else {
                    diag_tool_error_c("CL001",
                                      "invalid compat '%s' "
                                      "(expected 'none', 'asm86' or "
                                      "'asm86-v2')",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "rom-size") == 0) {
                char *end = NULL;
                errno = 0;
                unsigned long long v = strtoull(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0 || v == 0) {
                    diag_tool_error_c("CL004",
                                      "invalid --rom-size '%s' "
                                      "(expected a positive power of two)",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                a->rom_size = v;
                break;
            }
            if (r.name && strcmp(r.name, "rom-fill") == 0) {
                char *end = NULL;
                errno = 0;
                long v = strtol(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0 || v < 0 || v > 255) {
                    diag_tool_error_c("CL004",
                                      "invalid --rom-fill '%s' "
                                      "(expected 0..255)",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                a->rom_fill = (int)v;
                break;
            }
            if (r.name && strcmp(r.name, "rom-checksum") == 0) {
                a->rom_checksum = 1;
                break;
            }
            if (r.name && strcmp(r.name, "show-config") == 0) {
                if (strcmp(r.arg, "default") == 0) {
                    a->show_config = 1;
                } else if (strcmp(r.arg, "actual") == 0) {
                    a->show_config = 2;
                } else {
                    diag_tool_error_c(
                        "CL001", "invalid show-config mode '%s' (expected 'default' or 'actual')",
                        r.arg);
                    usage(stderr);
                    return 2;
                }
                break;
            }
            if (r.name && strcmp(r.name, "color") == 0) {
                int m = theme_mode_from_name(r.arg);
                if (m < 0) {
                    diag_tool_error_c(
                        "CL001",
                        "invalid --color value '%s' (expected 'auto', 'always' or 'never')", r.arg);
                    usage(stderr);
                    return 2;
                }
                a->color_mode = m;
                a->color_given = true;
                break;
            }
            if (r.name && strcmp(r.name, "theme") == 0) {
                a->theme_path = r.arg;
                break;
            }
            if (r.name && strcmp(r.name, "no-theme") == 0) {
                a->no_theme = true;
                break;
            }
            if (r.name && strcmp(r.name, "show-colors") == 0) {
                a->show_colors = true;
                break;
            }
            if (r.name && strcmp(r.name, "disasm") == 0) {
                a->disasm = true;
                break;
            }
            if (r.name && strcmp(r.name, "disasm-bits") == 0) {
                char *end = NULL;
                long v = strtol(r.arg, &end, 10);
                if (!end || *end != '\0' || (v != 16 && v != 32 && v != 64)) {
                    diag_tool_error_c("CL001", "invalid --disasm-bits '%s' (expected 16, 32 or 64)",
                                      r.arg);
                    usage(stderr);
                    return 2;
                }
                a->disasm_bits = (int)v;
                break;
            }
            if (r.name && strcmp(r.name, "base") == 0) {
                char *end = NULL;
                errno = 0;
                unsigned long long v = strtoull(r.arg, &end, 0);
                if (!end || *end != '\0' || errno != 0) {
                    diag_tool_error_c(
                        "CL004", "invalid --base '%s' (expected an address such as 0x100)", r.arg);
                    usage(stderr);
                    return 2;
                }
                a->disasm_base = (uint64_t)v;
                break;
            }
            diag_tool_error_c("CL014", "internal error: unhandled option '%s'",
                              r.name ? r.name : "");
            return 2;
        }
    }

    /* -O<level>：三档编码择优（ADR-0213）。0 = NASM -O0、1 = NASM -O1，
     * 2 及以上 = 默认的全择优档（与不带 -O 逐字节相同）。只把「取值非法」
     * 当 CL022；三档都接受，重复出现最后生效。 */
    if (a->opt_level_arg) {
        int level = parse_opt_level(a->opt_level_arg);
        if (level < 0) {
            diag_tool_error_c("CL022",
                              "invalid optimization level '%s' (expected a decimal level or 'x')",
                              a->opt_level_arg);
            usage(stderr);
            return 2;
        }
        a->opt_level = level == 0 ? TATUM_OPT_NONE : level == 1 ? TATUM_OPT_IMM : TATUM_OPT_FULL;
    }

    /* --disasm：把输入当二进制反汇编，不进前端、不写产物。与装配相关的
     * 选项一律拒绝，避免「给了 -o 却什么都没写」的困惑。
     *
     * 这里只做校验：**执行点在后**（配置合并之后），因为反汇编现在要读
     * 配置文件（ADR-0058 D5）——抑制的三个来源必须与批处理一致，配置
     * 写错也照常报错终止，而不是静默跳过。 */
    if (a->disasm) {
        if (!a->input) {
            diag_tool_error_c("CL008", "--disasm requires an input file");
            usage(stderr);
            return 2;
        }
        if (a->warn_cli.all >= 0 || a->warn_cli.n_specs > 0) {
            /* 提升层只接在批处理入口的 Diag 上；反汇编出口另走自己的
             * Diag（ADR-0058 D5），本卡不扩它的签名（ADR-0100 D7）。 */
            diag_tool_error_c("CL006", "--disasm does not combine with -W/-w");
            usage(stderr);
            return 2;
        }
        if (a->output || a->list_file || a->emit_asm || a->dump_tokens || a->emit_doc >= 0 ||
            a->show_config || a->assemble || a->preprocess_only) {
            diag_tool_error_c(
                "CL006",
                "--disasm does not combine with "
                "-o/--list/--emit-asm/--dump-tokens/--emit-doc/--show-config/--assemble/-E");
            usage(stderr);
            return 2;
        }
    }

    if (a->no_config && a->config_path) {
        diag_tool_error_c("CL006", "--config and --no-config are mutually exclusive");
        return 2;
    }

    /* 配色主题（ADR-0103 D2/D4）：独立于 tatum.jsonc。--theme 指定时
     * 打不开是错误；默认文件不存在则静默用内置默认。 */
    if (a->no_theme && a->theme_path) {
        diag_tool_error_c("CL006", "--theme and --no-theme are mutually exclusive");
        return 2;
    }

    return -1;
}
