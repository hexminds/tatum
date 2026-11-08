#include "cli.h"

#include "diag.h"
#include "opts.h"
#include "tatum/tatum.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

static const OptSpec OPTIONS[] = {
    {"output", 'o', true},
    {"include", 'I', true},
    {"define", 'D', true},
    {"prefix", 'p', true},
    {"line-markers", 0, false},
    {"dependencies", 'M', false},
    {"help", 'h', false},
    {"version", 'V', false},
};

static void usage(FILE *fp) {
    fprintf(fp,
        "tatum " TATUM_VERSION " - macro preprocessor for assembly\n"
        "\n"
        "usage: tatum [options] <input>\n"
        "\n"
        "options:\n"
        "  -o, --output <file>      write output to <file>"
        " (default: stdout, '-' = stdout)\n"
        "  -I, --include <dir>      add %%include search directory"
        " (repeatable)\n"
        "  -D, --define <name[=v]>  predefine macro"
        " (default value: 1, repeatable)\n"
        "  -p, --prefix <char>      set directive prefix character"
        " (default: '%%')\n"
        "      --line-markers       emit %%line markers before output lines\n"
        "  -M, --dependencies       emit a Make dependency rule instead of output\n"
        "  -h, --help               show this help\n"
        "  -V, --version            show version\n"
        "  --                       stop option parsing\n"
        "\n"
        "Use '-' as <input> to read from standard input. Short options may\n"
        "be combined (-hV) and take attached arguments (-Ifoo, -DFOO=1);\n"
        "long options accept --name=value and unambiguous prefixes.\n");
}

/* 指令前缀必须是单个可打印 ASCII 标点字符。
 * 字母/数字/标识符字符（_ . @ $ # ? ~）会与记号语法冲突；
 * 引号与反引号会破坏字符串，分号会破坏注释。 */
static bool prefix_char_ok(char c) {
    if (c < 0x21 || c > 0x7e) {
        return false;
    }
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') ||
        (c >= 'a' && c <= 'z')) {
        return false;
    }
    switch (c) {
    case '_':
    case '.':
    case '@':
    case '$':
    case '#':
    case '?':
    case '~':
    case ';':
    case '\'':
    case '"':
    case '`':
        return false;
    default:
        return true;
    }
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

int cli_main(int argc, char **argv) {
    const char *input = NULL;
    const char *output = NULL;
    const char **incdirs = NULL;
    int n_incdirs = 0;
    const char **defines = NULL;
    int n_defines = 0;
    bool line_markers = false;
    bool dependencies = false;
    char prefix = '%';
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
            fprintf(stderr, "tatum: %s\n", r.error);
            usage(stderr);
            rc = 2;
            goto done;
        }
        if (ev == OPT_OPERAND) {
            if (input) {
                fprintf(stderr, "tatum: multiple input files given\n");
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
                fprintf(stderr, "tatum: duplicate output option\n");
                usage(stderr);
                rc = 2;
                goto done;
            }
            output = r.arg;
            break;
        case 'I':
            push_str(&incdirs, &n_incdirs, r.arg);
            break;
        case 'D':
            push_str(&defines, &n_defines, r.arg);
            break;
        case 'p':
            if (strlen(r.arg) != 1 || !prefix_char_ok(r.arg[0])) {
                fprintf(stderr, "tatum: invalid prefix character '%s'\n",
                        r.arg);
                usage(stderr);
                rc = 2;
                goto done;
            }
            prefix = r.arg[0];
            break;
        case 'M':
            dependencies = true;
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
            if (r.name && strcmp(r.name, "line-markers") == 0) {
                line_markers = true;
                break;
            }
            /* 选项表新增了未分发的选项：属于实现错误，明确报错而非静默忽略 */
            fprintf(stderr, "tatum: internal error: unhandled option '%s'\n",
                    r.name ? r.name : "");
            rc = 2;
            goto done;
        }
    }

    if (!input) {
        fprintf(stderr, "tatum: no input file\n");
        usage(stderr);
        rc = 2;
        goto done;
    }

    /* GNU 惯例：-o - 表示 stdout */
    if (output && strcmp(output, "-") == 0) {
        output = NULL;
    }
    if (output && output[0] == '\0') {
        fprintf(stderr, "tatum: empty output file name\n");
        usage(stderr);
        rc = 2;
        goto done;
    }

    /* -M 且无 -o 时依赖目标由输入文件名推导；标准输入没有文件名 */
    if (dependencies && !output && strcmp(input, "-") == 0) {
        fprintf(stderr,
                "tatum: dependency output requires an output file "
                "when reading from standard input\n");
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
    opt.prefix = prefix;
    opt.diag_sink = NULL;
    opt.diag_user = NULL;

    if (strcmp(input, "-") == 0) {
        rc = tatum_run_stream(stdin, "<stdin>", output, &opt);
    } else {
        rc = tatum_run_file(input, output, &opt);
    }

done:
    free(incdirs);
    free(defines);
    return rc;
}
