/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "cli.h"
#include "compat.h"

int main(int argc, char **argv) {
    /* Windows 窄 main 的 argv 按 ANSI 代码页转码，非 ASCII 路径在入口即丢。
     * 改用 GetCommandLineW 取宽命令行转 UTF-8（ADR-0252）。 */
    int n = 0;
    char **av = tatum_argv_utf8(argc, argv, &n);
    int rc = cli_main(n, av);
    tatum_argv_free(av);
    return rc;
}
