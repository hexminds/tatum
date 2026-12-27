/* Offline integer execution engine (ADR-0112 / docs/design-execution-engine.md).
 *
 * One execution core parameterised by operand width (16/32/64) serves all
 * three modes, so flag computation, ModRM decoding, register and memory access
 * each exist in exactly one place (TC-418). Opcode semantics follow SDM Vol.2
 * each instruction page's Operation / Flags Affected; byte layouts match
 * NASM 3.02. Decoding is read-only and execution writes state only after every
 * opcode byte is confirmed readable, so a failed step leaves the CPU snapshot
 * unchanged. */

#include "exec.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* ================================================================
 * State and registers
 * ================================================================ */

void exec_init(ExecCpu *cpu, int bits, uint16_t org, uint8_t *mem) {
    memset(cpu, 0, sizeof *cpu);
    cpu->bits = bits;
    cpu->ip = org;
    cpu->gpr[EXEC_SP] = bits == 64 ? 0xFFFFFFFFFFFFFFF8ULL : bits == 32 ? 0xFFFFFFFCULL : 0xFFFE;
    cpu->mem = mem;
    cpu->image_start = org;
    cpu->image_len = 0;
}

void exec_load_image(ExecCpu *cpu, const uint8_t *bytes, size_t len) {
    size_t i;

    if (!cpu->mem) {
        return;
    }
    if (len > EXEC_MEM_SIZE) {
        len = EXEC_MEM_SIZE;
    }
    for (i = 0; i < len; i++) {
        cpu->mem[(cpu->image_start + (uint16_t)i) & 0xFFFF] = bytes[i];
    }
    cpu->image_len = (uint16_t)len;
}

static uint64_t width_mask(int w) {
    return w == 8 ? 0xFFFFFFFFFFFFFFFFULL : w == 4 ? 0xFFFFFFFFULL : w == 2 ? 0xFFFFULL : 0xFFULL;
}

static uint64_t reg_get(const ExecCpu *c, int r, int w) {
    uint64_t v = c->gpr[r & 15];
    return w >= 8 ? v : v & width_mask(w);
}

static void reg_set(ExecCpu *c, int r, int w, uint64_t v) {
    uint64_t m = width_mask(w);
    c->gpr[r & 15] = (c->gpr[r & 15] & ~m) | (v & m);
}

/* 8-bit register: without REX, 4..7 are AH/CH/DH/BH; with REX they are low bytes. */
static uint64_t reg8_get(const ExecCpu *c, int r, int rex) {
    r &= 15;
    if (r >= 4 && !rex) {
        return (c->gpr[r - 4] >> 8) & 0xFFu;
    }
    return c->gpr[r] & 0xFFu;
}

static void reg8_set(ExecCpu *c, int r, int rex, uint64_t v) {
    r &= 15;
    if (r >= 4 && !rex) {
        c->gpr[r - 4] = (c->gpr[r - 4] & 0x00FFULL) | ((v & 0xFFULL) << 8);
    } else {
        c->gpr[r] = (c->gpr[r] & ~0xFFULL) | (v & 0xFFULL);
    }
}

/* Operand access: width 1 selects the 8-bit register bank, other widths the
 * masked GPR. `rex` is 0 in 16-bit and 32-bit modes. */
static uint64_t op_get(const ExecCpu *c, int r, int w, int rex) {
    return w == 1 ? reg8_get(c, r, rex) : reg_get(c, r, w);
}

static void op_set(ExecCpu *c, int r, int w, int rex, uint64_t v) {
    if (w == 1) {
        reg8_set(c, r, rex, v);
    } else {
        reg_set(c, r, w, v);
    }
}

static uint64_t mem_get(const ExecCpu *c, uint64_t a, int w) {
    uint64_t v = 0;
    for (int i = 0; i < w; i++) {
        v |= (uint64_t)c->mem[(a + (uint64_t)i) & 0xFFFF] << (8 * i);
    }
    return v;
}

static void mem_put(ExecCpu *c, uint64_t a, int w, uint64_t v) {
    for (int i = 0; i < w; i++) {
        c->mem[(a + (uint64_t)i) & 0xFFFF] = (uint8_t)(v >> (8 * i));
    }
}

/* ================================================================
 * Flags (SDM Vol.1 §3.4.3)
 * ================================================================ */

static void set_flag(ExecCpu *c, int bit, int on) {
    if (on) {
        c->flags = (uint16_t)(c->flags | (1u << bit));
    } else {
        c->flags = (uint16_t)(c->flags & ~(uint16_t)(1u << bit));
    }
}

static int parity8(uint8_t v) {
    int n = 0;
    for (int i = 0; i < 8; i++) {
        if (v & (1u << i)) {
            n++;
        }
    }
    return (n & 1) == 0;
}

/* One flag helper per operation for every operand width (1/2/4/8 bytes). */
static void add_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t sum, int w) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1), rv = sum & m;
    set_flag(c, EXEC_F_CF, w == 8 ? sum < a : (sum & ~m) != 0);
    set_flag(c, EXEC_F_OF, ((~(a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

static void sub_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t d, int w) {
    uint64_t m = width_mask(w), sign = 1ULL << (w * 8 - 1), rv = d & m;
    set_flag(c, EXEC_F_CF, a < b);
    set_flag(c, EXEC_F_OF, (((a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

static int bit(const ExecCpu *c, int b) { return (c->flags & (1u << b)) != 0; }

/* SDM Vol.2 `Jcc` condition table (cc = op & 0xF). */
static int jcc_taken(const ExecCpu *c, int cc) {
    int cf = bit(c, EXEC_F_CF), zf = bit(c, EXEC_F_ZF);
    int sf = bit(c, EXEC_F_SF), of = bit(c, EXEC_F_OF);
    int pf = bit(c, EXEC_F_PF);

    switch (cc) {
    case 0x0:
        return of; /* JO  */
    case 0x1:
        return !of; /* JNO */
    case 0x2:
        return cf; /* JB/JC/JNAE */
    case 0x3:
        return !cf; /* JAE/JNB */
    case 0x4:
        return zf; /* JZ/JE */
    case 0x5:
        return !zf; /* JNZ/JNE */
    case 0x6:
        return cf || zf; /* JBE/JNA */
    case 0x7:
        return !cf && !zf; /* JA/JNBE */
    case 0x8:
        return sf; /* JS */
    case 0x9:
        return !sf; /* JNS */
    case 0xA:
        return pf; /* JP/JPE */
    case 0xB:
        return !pf; /* JNP/JPO */
    case 0xC:
        return sf != of; /* JL/JNGE */
    case 0xD:
        return sf == of; /* JGE/JNL */
    case 0xE:
        return zf || (sf != of); /* JLE/JNG */
    default:
        return !zf && (sf == of); /* JG/JNLE */
    }
}

/* ================================================================
 * Pending-instruction state, fetch and ModRM
 * ================================================================ */

typedef struct {
    int bits;  /* 16 / 32 / 64 */
    int width; /* effective operand width: 1/2/4/8 */
    int rex;   /* REX byte, 0 = none */
    int rex_r, rex_x, rex_b, rex_w;
    int op66;
    int stack_w; /* stack slot width: 2 in 16/66-bit, 8 in 64-bit mode, else width */
} StepMode;

typedef struct {
    int mod;
    int reg;
    int rm;
    uint64_t addr;
} ModRM;

/* Image bounds: 16-bit mode wraps at 64 KiB, wide modes use 64-bit offsets. */
static int image_ok(const ExecCpu *c, uint64_t ip, int n) {
    if (c->bits == 16) {
        uint32_t off = (uint16_t)((uint16_t)ip - c->image_start);
        return (int)off + n <= (int)c->image_len;
    }
    {
        uint64_t off = ip - c->image_start;
        return off + (uint64_t)n <= c->image_len;
    }
}

/* Little-endian immediate/displacement fetch (n = 1/2/4/8); IP wraps at 16 bits. */
static uint64_t fetch_le(const ExecCpu *c, uint64_t *ip, int n, int bits) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        v |= (uint64_t)c->mem[(*ip + (uint64_t)i) & 0xFFFF] << (8 * i);
    }
    *ip += (uint64_t)n;
    if (bits == 16) {
        *ip = (uint16_t)*ip;
    }
    return v;
}

static uint64_t sign_extend(uint64_t v, int bytes) {
    uint64_t sign;
    if (bytes >= 8) {
        return v;
    }
    sign = 1ULL << (bytes * 8 - 1);
    return (v ^ sign) - sign;
}

/* Single ModRM decoder. 16-bit mode uses the SDM §2.1.5 16-bit table; 32/64-bit
 * modes use SIB, disp8/disp32 and RIP-relative addressing (SDM §2.1.5/§2.1.7).
 * Returns 1 when the displacement bytes extend past the loaded image. */
static int decode_modrm(const ExecCpu *c, uint64_t *ip, uint8_t byte, const StepMode *md,
                        ModRM *out) {
    int rm_low = byte & 7, mod = (byte >> 6) & 3;

    out->mod = mod;
    out->reg = ((byte >> 3) & 7) | (md->rex_r ? 8 : 0);
    out->rm = rm_low | (md->rex_b ? 8 : 0);
    out->addr = 0;
    if (mod == 3) {
        return 0;
    }

    if (md->bits == 16) {
        uint64_t base = 0, d = 0;
        switch (rm_low) {
        case 0:
            base = reg_get(c, EXEC_BX, 2) + reg_get(c, EXEC_SI, 2);
            break;
        case 1:
            base = reg_get(c, EXEC_BX, 2) + reg_get(c, EXEC_DI, 2);
            break;
        case 2:
            base = reg_get(c, EXEC_BP, 2) + reg_get(c, EXEC_SI, 2);
            break;
        case 3:
            base = reg_get(c, EXEC_BP, 2) + reg_get(c, EXEC_DI, 2);
            break;
        case 4:
            base = reg_get(c, EXEC_SI, 2);
            break;
        case 5:
            base = reg_get(c, EXEC_DI, 2);
            break;
        case 6:
            base = reg_get(c, EXEC_BP, 2);
            break;
        default:
            base = reg_get(c, EXEC_BX, 2);
            break;
        }
        if (mod == 0 && rm_low == 6) {
            /* disp16 direct address, no base register. */
            if (!image_ok(c, *ip, 2)) {
                return 1;
            }
            out->addr = fetch_le(c, ip, 2, 16);
            return 0;
        }
        if (mod == 1) {
            if (!image_ok(c, *ip, 1)) {
                return 1;
            }
            d = (uint16_t)(int16_t)(int8_t)fetch_le(c, ip, 1, 16);
        } else if (mod == 2) {
            if (!image_ok(c, *ip, 2)) {
                return 1;
            }
            d = fetch_le(c, ip, 2, 16);
        }
        out->addr = (uint16_t)(base + d);
        return 0;
    }

    {
        uint64_t base = 0, index = 16; /* 16 = no index unless SIB says otherwise */
        int scale = 1;
        if (rm_low == 4) {
            uint8_t sib;
            if (!image_ok(c, *ip, 1)) {
                return 1;
            }
            sib = c->mem[*ip & 0xFFFF];
            (*ip)++;
            scale = 1 << (sib >> 6);
            index = ((sib >> 3) & 7) | (md->rex_x ? 8 : 0);
            if (index == 4 && !md->rex_x) {
                index = 16; /* no index */
            }
            base = (sib & 7) | (md->rex_b ? 8 : 0);
            if (mod == 0 && (sib & 7) == 5) {
                base = 16; /* no base */
            }
        } else {
            base = out->rm;
        }

        uint64_t disp = 0;
        int dbytes = 0;
        if (mod == 0 && rm_low == 5) {
            dbytes = 4;
            if (md->bits == 64) {
                base = 17; /* RIP-relative: target = end of instruction + disp32 */
            } else {
                base = 16; /* absolute disp32 */
            }
        } else if (mod == 1) {
            dbytes = 1;
        } else if (mod == 2) {
            dbytes = 4;
        }
        if (dbytes) {
            if (!image_ok(c, *ip, dbytes)) {
                return 1;
            }
            uint64_t d = fetch_le(c, ip, dbytes, md->bits);
            disp = dbytes == 1 ? sign_extend(d, 1) : sign_extend(d, 4);
        }
        uint64_t ea = base == 16 ? 0 : base == 17 ? *ip : reg_get(c, (int)base, 8);
        if (index < 16) {
            ea += reg_get(c, (int)index, 8) * (uint64_t)scale;
        }
        out->addr = ea + disp;
        return 0;
    }
}

/* Read/write a ModRM operand at operand width w (1 = 8-bit register bank). */
static uint64_t rm_get(const ExecCpu *c, const ModRM *m, int w, int rex) {
    if (m->mod == 3) {
        return op_get(c, m->rm, w, rex);
    }
    return mem_get(c, m->addr, w);
}

static void rm_put(ExecCpu *c, const ModRM *m, int w, int rex, uint64_t v) {
    if (m->mod == 3) {
        op_set(c, m->rm, w, rex, v);
    } else {
        mem_put(c, m->addr, w, v);
    }
}

/* ================================================================
 * Single step
 * ================================================================ */

static ExecResult exec_step_core(ExecCpu *cpu) {
    const ExecCpu *c = cpu;
    ExecResult r = EXEC_OK;
    uint64_t ip = cpu->ip;
    StepMode md;
    uint8_t op = 0;

#define NEED(n)                                                                                    \
    do {                                                                                           \
        if (!image_ok(c, ip, (n))) {                                                               \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

#define FETCH8(v)                                                                                  \
    do {                                                                                           \
        (v) = c->mem[ip & 0xFFFF];                                                                 \
        ip++;                                                                                      \
        if (md.bits == 16) {                                                                       \
            ip = (uint16_t)ip;                                                                     \
        }                                                                                          \
    } while (0)

#define DECODE_RM()                                                                                \
    do {                                                                                           \
        uint8_t mb_ = 0;                                                                           \
        NEED(1);                                                                                   \
        FETCH8(mb_);                                                                               \
        if (decode_modrm(c, &ip, mb_, &md, &rm)) {                                                 \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

    memset(&md, 0, sizeof md);
    md.bits = cpu->bits;
    if (md.bits == 16 && cpu->halted) {
        return EXEC_ERR_HALTED;
    }

    /* Prefixes exist only in 32/64-bit modes; 16-bit mode reads the opcode
     * directly (0x40..4x are INC/DEC there, and 0x66/0x67 are unsupported). */
    if (md.bits != 16) {
        for (;;) {
            uint8_t p;
            NEED(1);
            p = c->mem[ip & 0xFFFF];
            if (p == 0x66) {
                ip++;
                md.width = 2;
                md.op66 = 1;
                continue;
            }
            if (cpu->bits == 64 && p >= 0x40 && p <= 0x4F) {
                ip++;
                md.rex = p;
                md.rex_w = (p & 8) != 0;
                md.rex_r = (p & 4) != 0;
                md.rex_x = (p & 2) != 0;
                md.rex_b = (p & 1) != 0;
                continue;
            }
            if (p == 0x67 || p == 0xF0 || p == 0xF2 || p == 0xF3) {
                r = EXEC_ERR_UNSUPPORTED;
                goto done;
            }
            break;
        }
        if (!md.width) {
            md.width = md.rex_w ? 8 : 4;
        }
        if (md.rex_w) {
            md.width = 8;
        }
    } else {
        md.width = 2;
    }
    md.stack_w = md.width == 2 || md.op66 ? 2 : (cpu->bits == 64 ? 8 : md.width);
    NEED(1);
    FETCH8(op);

    switch (op) {
    case 0x90: /* NOP */
        break;

    case 0xF4: /* HLT */
        cpu->halted = true;
        break;

    case 0xB0:
    case 0xB1:
    case 0xB2:
    case 0xB3:
    case 0xB4:
    case 0xB5:
    case 0xB6:
    case 0xB7: {
        uint64_t v;
        NEED(1);
        v = fetch_le(c, &ip, 1, md.bits);
        op_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), 1, md.rex, v);
        break;
    }
    case 0xB8:
    case 0xB9:
    case 0xBA:
    case 0xBB:
    case 0xBC:
    case 0xBD:
    case 0xBE:
    case 0xBF: {
        int nb = md.width == 8 ? 8 : md.width == 2 ? 2 : 4;
        uint64_t v;
        NEED(nb);
        v = fetch_le(c, &ip, nb, md.bits);
        reg_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), md.width, v);
        break;
    }

    case 0x88:
    case 0x8A:
    case 0x89:
    case 0x8B: {
        int width8 = (op & 1) == 0;
        int w = width8 ? 1 : md.width;
        int to_rm = (op & 2) == 0;
        ModRM rm;
        DECODE_RM();
        if (to_rm) {
            rm_put(cpu, &rm, w, md.rex, op_get(c, rm.reg, w, md.rex));
        } else {
            op_set(cpu, rm.reg, w, md.rex, rm_get(c, &rm, w, md.rex));
        }
        break;
    }

    case 0xC6:
    case 0xC7: {
        int width8 = op == 0xC6;
        int w = width8 ? 1 : md.width;
        int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
        ModRM rm;
        uint64_t v;
        DECODE_RM();
        if (rm.reg != 0) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(nb);
        v = fetch_le(c, &ip, nb, md.bits);
        if (!width8 && md.width == 8) {
            v = sign_extend(v, 4);
        }
        rm_put(cpu, &rm, w, md.rex, v);
        break;
    }

    case 0x00:
    case 0x01:
    case 0x02:
    case 0x03:
    case 0x28:
    case 0x29:
    case 0x2A:
    case 0x2B:
    case 0x38:
    case 0x39:
    case 0x3A:
    case 0x3B:
    case 0x04:
    case 0x05:
    case 0x2C:
    case 0x2D:
    case 0x3C:
    case 0x3D: {
        int width8 = (op & 1) == 0;
        int imm = op == 0x04 || op == 0x05 || op == 0x2C || op == 0x2D || op == 0x3C || op == 0x3D;
        int to_rm = (op & 2) == 0;
        int kind = op >= 0x38 ? 2 : (op >= 0x28 ? 1 : 0); /* 0 add, 1 sub, 2 cmp */
        int w = width8 ? 1 : md.width;
        ModRM rm;
        uint64_t a, b, out;

        memset(&rm, 0, sizeof rm);
        if (imm) {
            int nb = width8 ? 1 : (md.width == 2 ? 2 : 4);
            uint64_t v;
            NEED(nb);
            v = fetch_le(c, &ip, nb, md.bits);
            b = width8 ? v : (md.width == 8 ? sign_extend(v, 4) : v);
            a = reg_get(c, 0, w);
            rm.mod = 3;
            rm.reg = 0;
        } else {
            DECODE_RM();
            a = to_rm ? rm_get(c, &rm, w, md.rex) : op_get(c, rm.reg, w, md.rex);
            b = to_rm ? op_get(c, rm.reg, w, md.rex) : rm_get(c, &rm, w, md.rex);
        }
        out = kind == 0 ? a + b : a - b;
        if (kind == 0) {
            add_flags(cpu, a, b, out, w);
        } else {
            sub_flags(cpu, a, b, out, w);
        }
        if (kind != 2) {
            if (imm) {
                reg_set(cpu, 0, w, out);
            } else if (to_rm) {
                rm_put(cpu, &rm, w, md.rex, out);
            } else {
                op_set(cpu, rm.reg, w, md.rex, out);
            }
        }
        break;
    }

    /* INC/DEC r16/r32 short forms: 40..4F. In 64-bit mode these bytes are REX
     * prefixes consumed before the opcode fetch, so this arm cannot be reached. */
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
    case 0x44:
    case 0x45:
    case 0x46:
    case 0x47:
    case 0x48:
    case 0x49:
    case 0x4A:
    case 0x4B:
    case 0x4C:
    case 0x4D:
    case 0x4E:
    case 0x4F: {
        int w = md.bits == 16 ? 2 : 4;
        int inc = (op & 8) == 0, idx = op & 7;
        uint64_t a, out, cf;
        if (md.bits == 64) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        a = reg_get(c, idx, w);
        cf = cpu->flags & (1u << EXEC_F_CF);
        out = inc ? a + 1 : a - 1;
        if (inc) {
            add_flags(cpu, a, 1, out, w);
        } else {
            sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        reg_set(cpu, idx, w, out);
        break;
    }
    case 0xFE:
    case 0xFF: {
        int width8 = op == 0xFE;
        int w = width8 ? 1 : md.width;
        ModRM rm;
        uint64_t a, out, cf;
        DECODE_RM();
        if (rm.reg > 1) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        a = rm_get(c, &rm, w, md.rex);
        out = rm.reg == 0 ? a + 1 : a - 1;
        cf = cpu->flags & (1u << EXEC_F_CF);
        if (rm.reg == 0) {
            add_flags(cpu, a, 1, out, w);
        } else {
            sub_flags(cpu, a, 1, out, w);
        }
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        rm_put(cpu, &rm, w, md.rex, out);
        break;
    }

    case 0xEB: { /* JMP rel8 */
        uint64_t d;
        NEED(1);
        d = fetch_le(c, &ip, 1, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0xE9: { /* JMP rel16 (16-bit mode) / rel32 */
        int nb = md.bits == 16 ? 2 : 4;
        uint64_t d;
        NEED(nb);
        d = fetch_le(c, &ip, nb, md.bits);
        ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, nb));
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0x0F: { /* Jcc rel32 (80..8F): 32/64-bit modes only */
        uint8_t cc;
        if (md.bits == 16) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        NEED(2);
        FETCH8(cc);
        if (cc < 0x80 || cc > 0x8F) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        {
            uint64_t d;
            NEED(4);
            d = fetch_le(c, &ip, 4, md.bits);
            if (jcc_taken(cpu, cc & 0x0F)) {
                ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 4));
            }
        }
        break;
    }
    case 0x70:
    case 0x71:
    case 0x72:
    case 0x73:
    case 0x74:
    case 0x75:
    case 0x76:
    case 0x77:
    case 0x78:
    case 0x79:
    case 0x7A:
    case 0x7B:
    case 0x7C:
    case 0x7D:
    case 0x7E:
    case 0x7F: { /* Jcc rel8 */
        uint64_t d;
        NEED(1);
        d = fetch_le(c, &ip, 1, md.bits);
        if (jcc_taken(cpu, op & 0x0F)) {
            ip = (uint64_t)((int64_t)ip + (int64_t)sign_extend(d, 1));
            if (md.bits == 16) {
                ip = (uint16_t)ip;
            }
        }
        break;
    }
    case 0xE8: { /* CALL rel16/rel32 */
        int nb = md.bits == 16 ? 2 : (md.width == 2 ? 2 : 4);
        int sp_w = md.bits == 16 ? 2 : 8;
        uint64_t d, step, sp;
        NEED(nb);
        d = fetch_le(c, &ip, nb, md.bits);
        d = sign_extend(d, nb);
        step = (uint64_t)md.stack_w;
        sp = reg_get(c, EXEC_SP, sp_w) - step;
        mem_put(cpu, sp, md.stack_w, ip);
        reg_set(cpu, EXEC_SP, sp_w, sp);
        ip = (uint64_t)((int64_t)ip + (int64_t)d);
        if (md.bits == 16) {
            ip = (uint16_t)ip;
        }
        break;
    }
    case 0xC3: { /* RET */
        int sp_w = md.bits == 16 ? 2 : 8;
        uint64_t sp = reg_get(c, EXEC_SP, sp_w);
        uint64_t target = mem_get(c, sp, md.stack_w);
        reg_set(cpu, EXEC_SP, sp_w, sp + (uint64_t)md.stack_w);
        ip = target;
        break;
    }
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
    case 0x54:
    case 0x55:
    case 0x56:
    case 0x57: { /* PUSH r16/r32/r64 */
        int sp_w = md.bits == 16 ? 2 : 8;
        int src_w = md.stack_w == 8 ? 8 : md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(c, EXEC_SP, sp_w) - step;
        mem_put(cpu, sp, md.stack_w, reg_get(c, (op & 7) | (md.rex_b ? 8 : 0), src_w));
        reg_set(cpu, EXEC_SP, sp_w, sp);
        break;
    }
    case 0x58:
    case 0x59:
    case 0x5A:
    case 0x5B:
    case 0x5C:
    case 0x5D:
    case 0x5E:
    case 0x5F: { /* POP r16/r32/r64 */
        int sp_w = md.bits == 16 ? 2 : 8;
        int dst_w = md.stack_w == 8 ? 8 : md.width;
        uint64_t step = (uint64_t)md.stack_w;
        uint64_t sp = reg_get(c, EXEC_SP, sp_w);
        reg_set(cpu, (op & 7) | (md.rex_b ? 8 : 0), dst_w, mem_get(c, sp, md.stack_w));
        reg_set(cpu, EXEC_SP, sp_w, sp + step);
        break;
    }
    default:
        r = EXEC_ERR_UNSUPPORTED;
        goto done;
    }

#undef DECODE_RM
#undef FETCH8
#undef NEED

done:
    if (r == EXEC_OK) {
        if (md.bits == 16) {
            cpu->ip = (uint16_t)ip;
        } else if (md.bits == 32) {
            cpu->ip = ip & 0xFFFFFFFFULL;
        } else {
            cpu->ip = ip;
        }
    }
    return r;
}

ExecResult exec_step(ExecCpu *cpu) {
    if (!cpu || !cpu->mem) {
        return EXEC_ERR_UNSUPPORTED;
    }
    return exec_step_core(cpu);
}

/* ================================================================
 * Diagnostics text and register access
 * ================================================================ */

const char *exec_result_message(ExecResult r) {
    switch (r) {
    case EXEC_OK:
        return "ok";
    case EXEC_ERR_UNSUPPORTED:
        return "unsupported opcode in execution whitelist";
    case EXEC_ERR_TRUNCATED:
        return "instruction extends beyond loaded image";
    case EXEC_ERR_BITS:
        return "execution supports only 16-bit mode in this batch";
    case EXEC_ERR_HALTED:
        return "CPU is halted";
    default:
        return "execution error";
    }
}

/* Thin accessors for the debug command set (ADR-0113 / TC-161). */
uint8_t exec_mem_get(const ExecCpu *cpu, uint16_t addr) {
    if (!cpu || !cpu->mem) {
        return 0;
    }
    return cpu->mem[addr];
}

void exec_mem_set(ExecCpu *cpu, uint16_t addr, uint8_t value) {
    if (!cpu || !cpu->mem) {
        return;
    }
    cpu->mem[addr] = value;
}

int exec_flag_get(const ExecCpu *cpu, int bit) {
    if (!cpu || bit < 0 || bit > 15) {
        return 0;
    }
    return (cpu->flags >> bit) & 1u;
}

void exec_flag_set(ExecCpu *cpu, int bit, int value) {
    uint16_t mask;

    if (!cpu || bit < 0 || bit > 15) {
        return;
    }
    mask = (uint16_t)(1u << bit);
    if (value) {
        cpu->flags = (uint16_t)(cpu->flags | mask);
    } else {
        cpu->flags = (uint16_t)(cpu->flags & (uint16_t)~mask);
    }
}

int exec_reg_index(const char *name) {
    static const char *gpr[] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
    char buf[8] = {0};
    size_t i, n = 0;

    if (!name) {
        return -1;
    }
    while (*name && n < sizeof buf - 1) {
        buf[n++] = (char)tolower((unsigned char)*name++);
    }
    buf[n] = '\0';

    for (i = 0; i < 8; i++) {
        if (strcmp(buf, gpr[i]) == 0) {
            return (int)i;
        }
        /* AH/CH/DH/BH and AL/CL/DL/BL fold onto the GPR; `high` selects AH..BH. */
        if (n == 2 && (buf[1] == 'h' || buf[1] == 'l') && buf[0] == gpr[i][0]) {
            return (int)i;
        }
    }
    if (n >= 2 && n <= 3 && buf[0] == 'r' && buf[1] >= '8' && buf[1] <= '9' &&
        (n == 2 || buf[2] == 'd' || buf[2] == 'w')) {
        return EXEC_R8 + (buf[1] - '8');
    }
    if (strcmp(buf, "cs") == 0)
        return EXEC_CS;
    if (strcmp(buf, "ds") == 0)
        return EXEC_DS;
    if (strcmp(buf, "es") == 0)
        return EXEC_ES;
    if (strcmp(buf, "ss") == 0)
        return EXEC_SS;
    if (strcmp(buf, "ip") == 0)
        return EXEC_IP;
    if (strcmp(buf, "flags") == 0)
        return EXEC_FLAGS;
    return -1;
}

int exec_reg_is_high_byte(const char *name) {
    if (!name || name[1] == '\0' || name[2] != '\0') {
        return 0;
    }
    return tolower((unsigned char)name[1]) == 'h';
}

uint64_t exec_reg_get(const ExecCpu *cpu, int index, int high_byte) {
    if (index >= 0 && index < 8) {
        return high_byte ? (cpu->gpr[index] >> 8) & 0xFFu : cpu->gpr[index] & 0xFFFFu;
    }
    if (index >= EXEC_R8 && index <= EXEC_R15) {
        return cpu->gpr[index - EXEC_R8 + 8];
    }
    if (index >= EXEC_CS && index <= EXEC_SS) {
        return cpu->seg[index - EXEC_CS];
    }
    if (index == EXEC_IP) {
        return cpu->ip;
    }
    if (index == EXEC_FLAGS) {
        return cpu->flags;
    }
    return 0;
}

void exec_reg_set(ExecCpu *cpu, int index, int high_byte, uint64_t value) {
    if (index >= 0 && index < 8) {
        if (high_byte) {
            cpu->gpr[index] = (cpu->gpr[index] & 0x00FFu) | ((uint16_t)(value & 0xFFu) << 8);
        } else {
            cpu->gpr[index] = value & 0xFFFFu;
        }
    } else if (index >= EXEC_R8 && index <= EXEC_R15) {
        cpu->gpr[index - EXEC_R8 + 8] = value;
    } else if (index >= EXEC_CS && index <= EXEC_SS) {
        cpu->seg[index - EXEC_CS] = (uint16_t)value;
    } else if (index == EXEC_IP) {
        cpu->ip = (uint16_t)value;
    } else if (index == EXEC_FLAGS) {
        cpu->flags = (uint16_t)value;
    }
}

const char *exec_reg_name(int index, int bits, int high_byte) {
    static const char *names16[] = {"AX", "CX", "DX", "BX", "SP", "BP", "SI", "DI"};
    static const char *names32[] = {"EAX", "ECX", "EDX", "EBX", "ESP", "EBP", "ESI", "EDI"};
    static const char *names64[] = {"RAX", "RCX", "RDX", "RBX", "RSP", "RBP", "RSI", "RDI"};
    static const char *high16[] = {"AH", "CH", "DH", "BH"};

    if (index >= 0 && index < 8) {
        if (high_byte && index < 4) {
            return high16[index];
        }
        return bits == 64 ? names64[index] : bits == 32 ? names32[index] : names16[index];
    }
    if (index >= EXEC_R8 && index <= EXEC_R15) {
        static char ext[8][8];
        static int used = 0;
        int i = index - EXEC_R8;
        if (!used) {
            for (i = 0; i < 8; i++) {
                snprintf(ext[i], sizeof ext[i], "R%d", i + 8);
            }
            used = 1;
        }
        i = index - EXEC_R8;
        return ext[i];
    }
    switch (index) {
    case EXEC_CS:
        return "CS";
    case EXEC_DS:
        return "DS";
    case EXEC_ES:
        return "ES";
    case EXEC_SS:
        return "SS";
    case EXEC_IP:
        return bits == 64 ? "RIP" : bits == 32 ? "EIP" : "IP";
    case EXEC_FLAGS:
        return bits == 64 ? "RFLAGS" : bits == 32 ? "EFLAGS" : "FLAGS";
    default:
        return "?";
    }
}
