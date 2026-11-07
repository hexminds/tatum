#include "cli.h"

#include "tatum/tatum.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef TATUM_VERSION
#define TATUM_VERSION "0.1.0"
#endif

static void usage(FILE *fp) {
    fprintf(fp,
        "tatum " TATUM_VERSION " - macro preprocessor for assembly\n"
        "\n"
        "usage: tatum [options] <input>\n"
        "\n"
        "options:\n"
        "  -o <file>      write output to <file> (default: stdout)\n"
        "  -I <dir>       add %%include search directory\n"
        "  -D <name[=v]>  predefine macro (default value: 1)\n"
        "  --line-markers emit %%line markers before output lines\n"
        "  --help         show this help\n"
        "  --version      show version\n"
        "  --             stop option parsing\n");
}

/* 取选项参数：支持粘连（-Ifoo）与分离（-I foo）两种形式 */
static const char *opt_value(const char *arg, int *i, int argc, char **argv) {
    if (arg[2]) {
        return arg + 2;
    }
    if (*i + 1 < argc) {
        return argv[++(*i)];
    }
    return NULL;
}

int cli_main(int argc, char **argv) {
    const char *input = NULL;
    const char *output = NULL;
    const char **incdirs = NULL;
    int n_incdirs = 0;
    const char **defines = NULL;
    int n_defines = 0;
    bool end_opts = false;
    int line_markers = 0;
    int argi = 0;

    for (int i = 1; i < argc; i++) {
        const char *arg = argv[i];
        argi = i;

        if (!end_opts && arg[0] == '-' && arg[1]) {
            if (strcmp(arg, "--") == 0) {
                end_opts = true;
            } else if (strcmp(arg, "--help") == 0) {
                usage(stdout);
                free(incdirs);
                free(defines);
                return 0;
            } else if (strcmp(arg, "--version") == 0) {
                printf("tatum " TATUM_VERSION "\n");
                free(incdirs);
                free(defines);
                return 0;
            } else if (strcmp(arg, "--line-markers") == 0) {
                line_markers = 1;
            } else if (arg[1] == 'o') {
                output = opt_value(arg, &i, argc, argv);
                if (!output) {
                    fprintf(stderr, "tatum: option '-o' requires an argument\n");
                    free(incdirs);
                    free(defines);
                    return 2;
                }
            } else if (arg[1] == 'I') {
                const char *v = opt_value(arg, &i, argc, argv);
                if (!v) {
                    fprintf(stderr, "tatum: option '-I' requires an argument\n");
                    free(incdirs);
                    free(defines);
                    return 2;
                }
                const char **nd = (const char **)realloc(
                    incdirs, (size_t)(n_incdirs + 1) * sizeof(char *));
                if (!nd) {
                    fprintf(stderr, "tatum: out of memory\n");
                    exit(2);
                }
                incdirs = nd;
                incdirs[n_incdirs++] = v;
            } else if (arg[1] == 'D') {
                const char *v = opt_value(arg, &i, argc, argv);
                if (!v) {
                    fprintf(stderr, "tatum: option '-D' requires an argument\n");
                    free(incdirs);
                    free(defines);
                    return 2;
                }
                const char **nd = (const char **)realloc(
                    defines, (size_t)(n_defines + 1) * sizeof(char *));
                if (!nd) {
                    fprintf(stderr, "tatum: out of memory\n");
                    exit(2);
                }
                defines = nd;
                defines[n_defines++] = v;
            } else {
                fprintf(stderr, "tatum: unknown option '%s'\n", arg);
                usage(stderr);
                free(incdirs);
                free(defines);
                return 2;
            }
        } else {
            if (input) {
                fprintf(stderr, "tatum: multiple input files given\n");
                usage(stderr);
                free(incdirs);
                free(defines);
                return 2;
            }
            input = arg;
        }
        (void)argi;
    }

    if (!input) {
        fprintf(stderr, "tatum: no input file\n");
        usage(stderr);
        free(incdirs);
        free(defines);
        return 2;
    }

    TatumOptions opt;
    opt.include_dirs = incdirs;
    opt.n_include_dirs = n_incdirs;
    opt.defines = defines;
    opt.n_defines = n_defines;
    opt.emit_line_markers = line_markers;
    opt.prefix = '%';

    int rc = tatum_run_file(input, output, &opt);
    free(incdirs);
    free(defines);
    return rc;
}
