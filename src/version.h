/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Toolchain version identity (ADR-0312 / TC-532).
 *
 * Every user-facing binary prints the same one-line identity
 *   <tool> <X.Y.Z>[+g<rev12>][.dirty]
 * for `-V`/`--version`, and the same identity line starts `--help`.
 * The three values come from the generated `tatum_version.h` written by
 * `tools/version.py` (build stamp; see ADR-0312).
 */

#ifndef TATUM_VERSION_API_H
#define TATUM_VERSION_API_H

#include <stddef.h>
#include <stdio.h>

/* "X.Y.Z[+g<rev12>][.dirty]" without the tool name. */
const char *tatum_version_identity(void);

/* Format "<tool> <identity>" (no newline) into buf; returns buf. */
const char *tatum_version_line(char *buf, size_t cap, const char *tool);

/* Print "<tool> <identity>\n" to fp. */
void tatum_print_version(FILE *fp, const char *tool);

#endif /* TATUM_VERSION_API_H */
