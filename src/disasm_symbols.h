/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Best-effort symbol-table reader for `tatum --disasm --disasm-symbols`
 * (ADR-0305 / TC-520). Uses only the C11 standard library (INV-05).
 *
 * Symbol names are copied into heap storage owned by the returned table;
 * addresses are container virtual addresses matching DisasmContainerSection.
 * A malformed or truncated symbol table is skipped silently so that code
 * sections still disassemble without diagnostics.
 */

#ifndef TATUM_DISASM_SYMBOLS_H
#define TATUM_DISASM_SYMBOLS_H

#include <stddef.h>
#include <stdint.h>

#include "disasm_container.h"

/* Collects symbols whose va falls inside an executable section of `c`.
 * Returns 0 on success (with n == 0 when no usable symbol table exists),
 * 1 on allocation failure. The result is sorted by (va, name) and deduplicated. */
int disasm_symbols_collect(const unsigned char *buf, size_t n, const DisasmContainer *c,
                           DisasmSymbolTable *out);

void disasm_symbols_free(DisasmSymbolTable *t);

#endif /* TATUM_DISASM_SYMBOLS_H */
