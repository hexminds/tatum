/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Headless C11 embedding API (Phase 1, ADR-0281).
 *
 * Self-contained public surface for in-memory assembly, disassembly and
 * offline flat-memory CPU execution. Depends only on C11 headers and
 * <tatum/tatum.h>; no FILE* input, temporary files, stderr output, TTY, or
 * host CPU execution is involved. Safe to compile from C++ or Emscripten
 * glue with only the public include directory on the include path.
 */
#ifndef TATUM_TATUM_EMBED_H
#define TATUM_TATUM_EMBED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "tatum/tatum.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Disassembly reasons: values locked to LANG_DISASM_* in lang_disasm.h. */
#define TATUM_EMBED_DISASM_OK 0
#define TATUM_EMBED_DISASM_UNKNOWN 1
#define TATUM_EMBED_DISASM_TRUNCATED 2
#define TATUM_EMBED_DISASM_PREFIX_ONLY 3
#define TATUM_EMBED_DISASM_UNENCODABLE 4

/* Execution results: values locked to EXEC_* in exec.h. */
#define TATUM_EMBED_EXEC_OK 0
#define TATUM_EMBED_EXEC_UNSUPPORTED 1
#define TATUM_EMBED_EXEC_TRUNCATED 2
#define TATUM_EMBED_EXEC_BITS 3
#define TATUM_EMBED_EXEC_HALTED 4
#define TATUM_EMBED_EXEC_MEM_RANGE 5
#define TATUM_EMBED_EXEC_UD 6
#define TATUM_EMBED_EXEC_IRQ_MASKED 7
#define TATUM_EMBED_EXEC_FAULT 8
#define TATUM_EMBED_EXEC_DIVIDE 9

/* Register indices (locked to EXEC_* in exec.h). */
#define TATUM_EMBED_REG_AX 0
#define TATUM_EMBED_REG_CX 1
#define TATUM_EMBED_REG_DX 2
#define TATUM_EMBED_REG_BX 3
#define TATUM_EMBED_REG_SP 4
#define TATUM_EMBED_REG_BP 5
#define TATUM_EMBED_REG_SI 6
#define TATUM_EMBED_REG_DI 7
#define TATUM_EMBED_REG_CS 8
#define TATUM_EMBED_REG_DS 9
#define TATUM_EMBED_REG_ES 10
#define TATUM_EMBED_REG_SS 11
#define TATUM_EMBED_REG_IP 12
#define TATUM_EMBED_REG_FLAGS 13
#define TATUM_EMBED_REG_R8 14
#define TATUM_EMBED_REG_R9 15
#define TATUM_EMBED_REG_R10 16
#define TATUM_EMBED_REG_R11 17
#define TATUM_EMBED_REG_R12 18
#define TATUM_EMBED_REG_R13 19
#define TATUM_EMBED_REG_R14 20
#define TATUM_EMBED_REG_R15 21

/* Flag bit positions (SDM Vol.1 3.4.3, locked to EXEC_F_*). */
#define TATUM_EMBED_F_CF 0
#define TATUM_EMBED_F_PF 2
#define TATUM_EMBED_F_AF 4
#define TATUM_EMBED_F_ZF 6
#define TATUM_EMBED_F_SF 7
#define TATUM_EMBED_F_TF 8
#define TATUM_EMBED_F_IF 9
#define TATUM_EMBED_F_DF 10
#define TATUM_EMBED_F_OF 11

/* Default flat memory size: 1 MiB + 64 KiB (covers VGA 0xA0000/0xB8000). */
#define TATUM_EMBED_DEFAULT_MEM_SIZE 0x110000u

/* ---------------- In-memory assembly ---------------- */

typedef struct {
    size_t struct_size;      /* 0 = current version, or sizeof via init */
    int bits;                /* 0 = 16; otherwise 16, 32, or 64 */
    uint64_t org;            /* origin address; 0 valid */
    int syntax;              /* TATUM_SYNTAX_TATUM (0), NASM, ASM86, MASM */
    const char *cpu_profile; /* NULL or "all" = unrestricted; else CPU/ISA name */
    int max_diags;           /* 0 = TATUM_DEFAULT_MAX_ERRORS; <0 = unlimited */
    const char *input_name;  /* diagnostic file name; NULL/"" -> "<embed>" */
} TatumEmbedAsmOptions;

typedef struct {
    int line;           /* 1-based line in caller's original source */
    uint64_t addr;      /* statement address */
    uint32_t len;       /* emitted byte count (0 for non-emitting statements) */
    size_t byte_offset; /* byte index into TatumEmbedAsmResult.bytes (0 if len == 0) */
} TatumEmbedSpan;

typedef struct {
    int level;     /* TATUM_DIAG_ERROR / TATUM_DIAG_WARNING / TATUM_DIAG_NOTE */
    char code[8];  /* NUL-terminated diagnostic code */
    char *file;    /* owned by result; never NULL */
    int line;      /* 1-based original source line; 0 for preamble/unknown */
    int col;       /* column; 0 = unknown */
    char *message; /* owned by result; NUL-terminated */
} TatumEmbedDiag;

typedef struct {
    uint8_t *bytes; /* owned; NULL when empty or failed */
    size_t n_bytes;
    TatumEmbedSpan *spans; /* owned */
    size_t n_spans;
    TatumEmbedDiag *diags; /* owned; up to max_diags entries */
    size_t n_diags;        /* entries stored in diags[] */
    size_t n_diags_total;  /* total diagnostics delivered (including capped) */
} TatumEmbedAsmResult;

/* Initializes opt to defaults (bits=16, syntax=TATUM, max_diags=0). */
void tatum_embed_asm_options_init(TatumEmbedAsmOptions *opt);

/*
 * Assembles NUL-terminated src in memory.
 * Returns 0 on success (warnings allowed), 1 on assembly failure (diagnostics
 * populated in out->diags), or -1 on C-argument contract error (out is zeroed
 * and no diagnostic is emitted). cpu_profile is validated before formatting
 * into the preamble, so embedded newlines/names cannot inject source lines.
 * out owns all returned buffers/strings; release with tatum_embed_asm_result_free.
 */
int tatum_embed_assemble(const char *src, const TatumEmbedAsmOptions *opt,
                         TatumEmbedAsmResult *out);

/* Frees all buffers in result and zeroes *result. Safe on zeroed struct. */
void tatum_embed_asm_result_free(TatumEmbedAsmResult *result);

/* ---------------- Disassembly ---------------- */

typedef struct {
    char text[192]; /* mnemonic and operands (same contract as LangDisasmInsn) */
    int len;        /* consumed byte count (> 0) */
    int known;      /* 1 = decoded; 0 = db fallback */
    int reason;     /* TATUM_EMBED_DISASM_* */
    int rip_rel;    /* non-zero for 64-bit RIP-relative addressing */
} TatumEmbedInsn;

/*
 * Decodes one instruction from buf at virtual address base and mode bits
 * (16, 32, or 64). Returns consumed byte count (> 0), or 0 when avail == 0,
 * pointers are NULL, or bits is not 16/32/64.
 */
int tatum_embed_disasm_one(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                           TatumEmbedInsn *out);

/* Encoding anatomy (ADR-0284 D2): byte spans of one decoded instruction. */
#define TATUM_EMBED_ANAT_MAX_FIELDS 8
#define TATUM_EMBED_ANAT_LEGACY_PREFIX 1
#define TATUM_EMBED_ANAT_REX 2
#define TATUM_EMBED_ANAT_REX2 3
#define TATUM_EMBED_ANAT_VEX 4
#define TATUM_EMBED_ANAT_EVEX 5
#define TATUM_EMBED_ANAT_XOP 6
#define TATUM_EMBED_ANAT_OPCODE 7
#define TATUM_EMBED_ANAT_MODRM 8
#define TATUM_EMBED_ANAT_SIB 9
#define TATUM_EMBED_ANAT_DISP 10
#define TATUM_EMBED_ANAT_IMM 11

typedef struct {
    int kind;   /* TATUM_EMBED_ANAT_* */
    int offset; /* byte offset from the instruction start */
    int len;    /* byte count (> 0) */
} TatumEmbedAnatField;

typedef struct {
    char text[192];
    int len;
    int known;
    int reason; /* TATUM_EMBED_DISASM_* */
    int rip_rel;
    int n_fields;
    TatumEmbedAnatField fields[TATUM_EMBED_ANAT_MAX_FIELDS];
} TatumEmbedAnatomy;

/*
 * Same argument/return contract as tatum_embed_disasm_one. On invalid
 * arguments returns 0 and zeroes *out (when out is non-NULL). When
 * known == 1 and reason == TATUM_EMBED_DISASM_OK, fields[0..n_fields)
 * partition [0, len) in ascending order; when known == 0, n_fields == 0.
 */
int tatum_embed_disasm_anatomy(const uint8_t *buf, size_t avail, int bits, uint64_t base,
                               TatumEmbedAnatomy *out);

/* ---------------- Offline flat-memory CPU execution ---------------- */

typedef struct TatumEmbedCpu TatumEmbedCpu; /* opaque */

typedef struct {
    size_t struct_size;  /* 0 = current version, or sizeof via init */
    int bits;            /* 0 = 16; otherwise 16, 32, or 64 */
    uint64_t org;        /* initial IP and image load base */
    size_t mem_size;     /* 0 = TATUM_EMBED_DEFAULT_MEM_SIZE; min 64 KiB */
    uint64_t initial_sp; /* used when initial_sp_set != 0; otherwise engine default */
    int initial_sp_set;
    const char *cpu_profile; /* NULL or "all" = unrestricted; else CPU/ISA name */
    int segmented;           /* 0 = flat (default); 1 = 16-bit real-mode translation */
    int a20_enabled;         /* meaningful when segmented != 0; init sets 1 */
} TatumEmbedCpuConfig;

/*
 * Per-step memory write event: old_byte is the value before the instruction
 * and new_byte the value after it. Delivered synchronously on the calling
 * thread after a successful step (only for changed bytes). Never called on
 * failed steps, load_image, or host mem_write.
 */
typedef void (*TatumEmbedMemWriteFn)(void *user, uint64_t addr, uint8_t old_byte, uint8_t new_byte);

void tatum_embed_cpu_config_init(TatumEmbedCpuConfig *cfg);

/*
 * Creates a CPU with a zero-initialized flat memory buffer (owned by handle).
 * Returns NULL on invalid config (bits not 0/16/32/64, mem_size < 64 KiB,
 * struct_size too new, unknown cpu_profile, profile max_bits < bits,
 * segmented not 0/1, or segmented with bits != 16).
 * mem_size == 0 defaults to TATUM_EMBED_DEFAULT_MEM_SIZE.
 */
TatumEmbedCpu *tatum_embed_cpu_create(const TatumEmbedCpuConfig *cfg);
void tatum_embed_cpu_free(TatumEmbedCpu *cpu);

/* Re-initializes registers/IP/flags/halted at org and keeps RAM contents. 0 ok / -1 NULL. */
int tatum_embed_cpu_reset(TatumEmbedCpu *cpu, uint64_t org);

/*
 * Loads bytes at the current image base (org), sets image length and resets
 * IP to org without altering other registers. All-or-nothing: returns -1
 * and leaves memory unchanged if len does not fit inside mem_size.
 */
int tatum_embed_cpu_load_image(TatumEmbedCpu *cpu, const uint8_t *bytes, size_t len);

/*
 * Executes one instruction and returns TATUM_EMBED_EXEC_*.
 * On any non-OK result, IP, registers, flags, and memory are unchanged,
 * except TATUM_EMBED_EXEC_FAULT which commits a delivered real-mode IVT
 * frame (#UD vector 6 per ADR-0286 D4, #DE vector 0 per ADR-0287 D1, pushed
 * faulting IP, cleared IF/TF) and leaves insn_count/cycle_count unchanged.
 * TATUM_EMBED_EXEC_DIVIDE is #DE with no real-mode IVT delivery.
 */
int tatum_embed_cpu_step(TatumEmbedCpu *cpu);
const char *tatum_embed_exec_result_message(int result);

/*
 * Mode-width register access (0 ok / -1 invalid reg or out pointer):
 * GPR 0..7 and R8..R15 use mode width (16/32/64); high_byte non-zero on regs
 * 0..3 accesses AH/CH/DH/BH. GPR writes zero-extend to 64 bits. IP uses mode
 * width; FLAGS and segment registers are 16 bits.
 */
int tatum_embed_cpu_reg_get(const TatumEmbedCpu *cpu, int reg, int high_byte, uint64_t *out);
int tatum_embed_cpu_reg_set(TatumEmbedCpu *cpu, int reg, int high_byte, uint64_t value);

/* Flag access: flag_get returns 0/1 or -1 on bad arg; flag_set returns 0 ok / -1 bad arg. */
int tatum_embed_cpu_flag_get(const TatumEmbedCpu *cpu, int bit);
int tatum_embed_cpu_flag_set(TatumEmbedCpu *cpu, int bit, int value);

/* Bulk flat-memory access; bounds-checked and all-or-nothing. 0 ok / -1 error. */
int tatum_embed_cpu_mem_read(const TatumEmbedCpu *cpu, uint64_t addr, uint8_t *dst, size_t len);
int tatum_embed_cpu_mem_write(TatumEmbedCpu *cpu, uint64_t addr, const uint8_t *src, size_t len);

int tatum_embed_cpu_halted(const TatumEmbedCpu *cpu);      /* 1/0, -1 on NULL */
size_t tatum_embed_cpu_mem_size(const TatumEmbedCpu *cpu); /* 0 on NULL */

/* A20 line control: set returns 0 ok / -1 NULL; get returns 1/0 or -1 NULL.
 * Stored in both modes and preserved by reset; affects address translation
 * only when segmented != 0. */
int tatum_embed_cpu_set_a20(TatumEmbedCpu *cpu, int enabled);
int tatum_embed_cpu_a20(const TatumEmbedCpu *cpu);

/* fn == NULL disables callbacks. Re-entrant step() from callback is rejected. */
void tatum_embed_cpu_set_mem_write_cb(TatumEmbedCpu *cpu, TatumEmbedMemWriteFn fn, void *user);

/*
 * Port I/O hooks (ADR-0285 D2). in_fn receives (user, port, width) and its
 * return value is masked to width bytes into AL/AX/EAX; out_fn receives
 * (user, port, width, accumulator & width_mask). Width is 1 for AL forms and
 * 2 or 4 for AX/EAX forms. A NULL callback for the executed direction rejects
 * the step with TATUM_EMBED_EXEC_UNSUPPORTED. Replaces both atomically;
 * NULL, NULL clears; preserved by reset.
 */
typedef uint32_t (*TatumEmbedPortInFn)(void *user, uint16_t port, int width);
typedef void (*TatumEmbedPortOutFn)(void *user, uint16_t port, int width, uint32_t value);
void tatum_embed_cpu_set_port_cb(TatumEmbedCpu *cpu, TatumEmbedPortInFn in_fn,
                                 TatumEmbedPortOutFn out_fn, void *user);

/*
 * Architectural CPU state snapshot (ADR-0285 D5). Memory, profile, segmented
 * mode, A20, callbacks and initial_sp are host-owned and not part of the
 * snapshot. struct_size follows the config convention: 0 = current version;
 * a smaller non-zero size reads/writes only that many leading bytes (missing
 * trailing fields read as zero for set_state and are not written by
 * get_state); larger than sizeof(TatumEmbedCpuState) is rejected with -1.
 */
typedef struct {
    size_t struct_size; /* 0 = current version, or sizeof via init */
    int bits;
    uint64_t ip;
    uint16_t flags;
    uint64_t gpr[16];
    uint16_t seg[4];
    int halted;
    uint64_t insn_count;
    uint64_t cycle_count;
    uint64_t fs_base; /* 64-bit FS segment base (ADR-0316 D1) */
    uint64_t gs_base; /* 64-bit GS segment base (ADR-0316 D1) */
} TatumEmbedCpuState;

/* Zeroes the struct and sets struct_size = sizeof(TatumEmbedCpuState). */
void tatum_embed_cpu_state_init(TatumEmbedCpuState *state);

/* Copies architectural state verbatim; 0 ok / -1 NULL or bad struct_size. */
int tatum_embed_cpu_get_state(const TatumEmbedCpu *cpu, TatumEmbedCpuState *state);

/*
 * Atomically restores state: validates bits == handle bits, halted in {0,1},
 * struct_size, and rejects calls while a step/callback is in progress
 * (in_step) with -1 and no state change. ip is masked to mode width; gpr
 * slots are copied raw.
 */
int tatum_embed_cpu_set_state(TatumEmbedCpu *cpu, const TatumEmbedCpuState *state);

/*
 * Host trap override (ADR-0285 D3). fn(user, kind, vector) is consulted for
 * INT n / INT3 (kind TATUM_EMBED_TRAP_INT) and 64-bit SYSCALL (kind
 * TATUM_EMBED_TRAP_SYSCALL, vector 0). A non-zero return means handled: no
 * IVT frame, no flag/register change, IP advances. NULL or 0 falls back to
 * real-mode IVT delivery (INT in segmented 16-bit) or unsupported. Preserved
 * by reset.
 */
#define TATUM_EMBED_TRAP_INT 0
#define TATUM_EMBED_TRAP_SYSCALL 1
typedef int (*TatumEmbedTrapFn)(void *user, int kind, int vector);
void tatum_embed_cpu_set_trap_cb(TatumEmbedCpu *cpu, TatumEmbedTrapFn fn, void *user);

/*
 * Injects one interrupt vector into a segmented 16-bit real-mode CPU
 * (ADR-0285 D4). Returns TATUM_EMBED_EXEC_OK after delivering the IVT frame
 * and clearing halted, TATUM_EMBED_EXEC_IRQ_MASKED when IF == 0 (no state
 * change), TATUM_EMBED_EXEC_MEM_RANGE on stack/IVT bounds failure (full
 * rollback), or -1 for NULL, out-of-range vector, wrong mode, or re-entry.
 * Never changes insn_count/cycle_count.
 */
int tatum_embed_cpu_inject_irq(TatumEmbedCpu *cpu, int vector);

/* Deterministic counters (ADR-0285 D4); return 0 on NULL. */
uint64_t tatum_embed_cpu_insn_count(const TatumEmbedCpu *cpu);
uint64_t tatum_embed_cpu_cycle_count(const TatumEmbedCpu *cpu);

#ifdef __cplusplus
}
#endif
#endif /* TATUM_TATUM_EMBED_H */
