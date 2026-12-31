/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cli_internal.h"

#include "console.h"

#include <stdlib.h>
#include <string.h>

int cli_main(int argc, char **argv) {
    /* 控制台的输出代码页（TC-147）：本程序写出去的一律是 UTF-8 字节，
     * 中文 Windows 的控制台默认按 936 解释，中文会成乱码。这里在**任何
     * 输出之前**对齐一次，退出时由 atexit 恢复。重定向的流不受影响。 */
    tatum_console_utf8();

    CliArgs a;
    cli_args_init(&a);

    int rc = cli_parse_args(&a, argc, argv);
    if (rc < 0) {
        rc = cli_resolve_config(&a);
    }
    if (rc < 0) {
        rc = cli_run(&a);
    }

    free(a.derived_output);
    free(a.incdirs);
    free(a.defines);
    return rc;
}
