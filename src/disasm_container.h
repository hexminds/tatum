/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Container-format probe for `tatum --disasm` (ADR-0304 / TC-517).
 *
 * Recognises Mach-O (32/64, LE/BE), ELF (32/64, LE/BE) and PE/COFF by magic,
 * derives the disassembly width and extracts executable code sections with
 * their virtual addresses. The returned section `data` pointers reference the
 * caller-owned buffer, which must outlive the DisasmContainer.
 */

#ifndef TATUM_DISASM_CONTAINER_H
#define TATUM_DISASM_CONTAINER_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    DISASM_CONTAINER_NONE = 0,
    DISASM_CONTAINER_MACHO,
    DISASM_CONTAINER_ELF,
    DISASM_CONTAINER_PE,
    DISASM_CONTAINER_COFF
} DisasmContainerKind;

typedef struct {
    uint64_t va;
    const unsigned char *data;
    size_t size;
} DisasmContainerSection;

typedef struct {
    uint64_t va;
    char *name;
} DisasmSymbol;

typedef struct {
    DisasmSymbol *items;
    size_t n;
    size_t cap;
} DisasmSymbolTable;

typedef struct {
    DisasmContainerKind kind;
    int bits; /* 32 or 64; 0 for NONE */
    DisasmContainerSection *sections;
    size_t n_sections;
    size_t cap;
    DisasmSymbolTable symbols; /* best-effort, ADR-0305 / TC-520 */
} DisasmContainer;

/* Returns 0 on success (kind == NONE when no magic matches), 1 when a
 * recognised magic has malformed or truncated headers. On failure the
 * container is reset to NONE and caller should fall back to flat decoding. */
int disasm_container_probe(const unsigned char *buf, size_t n, DisasmContainer *out);

void disasm_container_free(DisasmContainer *c);

#endif /* TATUM_DISASM_CONTAINER_H */
