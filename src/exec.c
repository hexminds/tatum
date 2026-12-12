/* 16 位离线整数执行引擎（ADR-0112 / docs/design-execution-engine.md）。
 *
 * 操作码语义取 SDM Vol.2 各指令页的 Operation / Flags Affected；
 * 字节布局与 NASM 3.02 对拍。译码只读、执行只写：每个分支先用 NEED
 * 确认全部字节可读，再写任何状态，保证失败路径的 CPU 快照逐字段不变。 */

#include "exec.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/* ================================================================
 * 状态与寄存器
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

static uint16_t reg16(const ExecCpu *c, int r) { return (uint16_t)c->gpr[r & 7]; }

static void setreg16(ExecCpu *c, int r, uint16_t v) { c->gpr[r & 7] = v; }

/* ModRM 的 reg 字段 0..3 对应 AL/CL/DL/BL，4..7 对应 AH/CH/DH/BH。 */
static uint8_t reg8(const ExecCpu *c, int r) {
    r &= 7;
    return r < 4 ? (uint8_t)c->gpr[r] : (uint8_t)(c->gpr[r - 4] >> 8);
}

static void setreg8(ExecCpu *c, int r, uint8_t v) {
    r &= 7;
    if (r < 4) {
        c->gpr[r] = (c->gpr[r] & 0xFF00u) | v;
    } else {
        c->gpr[r - 4] = (c->gpr[r - 4] & 0x00FFu) | ((uint16_t)v << 8);
    }
}

static uint8_t mem8(const ExecCpu *c, uint16_t a) { return c->mem[a & 0xFFFF]; }

static void putmem8(ExecCpu *c, uint16_t a, uint8_t v) { c->mem[a & 0xFFFF] = v; }

static uint16_t mem16(const ExecCpu *c, uint16_t a) {
    return (uint16_t)(mem8(c, a) | ((uint16_t)mem8(c, (uint16_t)(a + 1)) << 8));
}

static void putmem16(ExecCpu *c, uint16_t a, uint16_t v) {
    putmem8(c, a, (uint8_t)v);
    putmem8(c, (uint16_t)(a + 1), (uint8_t)(v >> 8));
}

/* ================================================================
 * 标志（SDM Vol.1 §3.4.3）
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

static void add_flags(ExecCpu *c, uint32_t a, uint32_t b, uint32_t sum, int width) {
    uint32_t mask = width == 1 ? 0xFFu : 0xFFFFu;
    uint32_t sign = width == 1 ? 0x80u : 0x8000u;
    uint32_t r = sum & mask;

    set_flag(c, EXEC_F_CF, (sum & ~mask) != 0);
    set_flag(c, EXEC_F_OF, ((~(a ^ b) & (a ^ r)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (r & sign) != 0);
    set_flag(c, EXEC_F_ZF, r == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)r));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ r) & 0x10u) != 0);
}

static void sub_flags(ExecCpu *c, uint32_t a, uint32_t b, uint32_t diff, int width) {
    uint32_t mask = width == 1 ? 0xFFu : 0xFFFFu;
    uint32_t sign = width == 1 ? 0x80u : 0x8000u;
    uint32_t r = diff & mask;

    set_flag(c, EXEC_F_CF, a < b);
    set_flag(c, EXEC_F_OF, (((a ^ b) & (a ^ r)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (r & sign) != 0);
    set_flag(c, EXEC_F_ZF, r == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)r));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ r) & 0x10u) != 0);
}

static int bit(ExecCpu *c, int b) { return (c->flags & (1u << b)) != 0; }

/* SDM Vol.2 `Jcc` 的条件表（cc = op & 0xF）。 */
static int jcc_taken(ExecCpu *c, int cc) {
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
 * 取指与 16 位 ModRM
 * ================================================================ */

static int in_image(const ExecCpu *c, uint16_t ip, int n) {
    uint32_t off = (uint16_t)(ip - c->image_start);
    return (int)off + n <= (int)c->image_len;
}

#define NEED(n)                                                                                    \
    do {                                                                                           \
        if (!in_image(c, ip, (n))) {                                                               \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto done;                                                                             \
        }                                                                                          \
    } while (0)

#define FETCH8(v)                                                                                  \
    do {                                                                                           \
        (v) = c->mem[ip & 0xFFFF];                                                                 \
        ip = (uint16_t)(ip + 1);                                                                   \
    } while (0)

#define FETCH16(v)                                                                                 \
    do {                                                                                           \
        uint8_t lo_ = 0, hi_ = 0;                                                                  \
        NEED(1);                                                                                   \
        FETCH8(lo_);                                                                               \
        NEED(1);                                                                                   \
        FETCH8(hi_);                                                                               \
        (v) = (uint16_t)(lo_ | ((uint16_t)hi_ << 8));                                              \
    } while (0)

typedef struct {
    int mod;       /* 0..3；3 = 寄存器直接寻址 */
    int reg;       /* reg 字段 0..7 */
    int rm;        /* rm 字段 0..7 */
    uint16_t addr; /* mod != 3 时的有效地址 */
} ModRM;

/* 16 位 ModRM 内存表（SDM Vol.2 §2.1.5）：mod=00,rm=110 是 disp16 直接地址。 */
/* 返回 1 表示 disp 超出镜像（截断）。 */
static int decode_modrm(const ExecCpu *c, uint16_t *ip, uint8_t byte, ModRM *m) {
    uint16_t base = 0;
    uint16_t d = 0;

    m->mod = (byte >> 6) & 3;
    m->reg = (byte >> 3) & 7;
    m->rm = byte & 7;
    m->addr = 0;

    if (m->mod == 3) {
        return 0;
    }

    switch (m->rm) {
    case 0:
        base = (uint16_t)(reg16(c, EXEC_BX) + reg16(c, EXEC_SI));
        break;
    case 1:
        base = (uint16_t)(reg16(c, EXEC_BX) + reg16(c, EXEC_DI));
        break;
    case 2:
        base = (uint16_t)(reg16(c, EXEC_BP) + reg16(c, EXEC_SI));
        break;
    case 3:
        base = (uint16_t)(reg16(c, EXEC_BP) + reg16(c, EXEC_DI));
        break;
    case 4:
        base = reg16(c, EXEC_SI);
        break;
    case 5:
        base = reg16(c, EXEC_DI);
        break;
    case 6:
        base = reg16(c, EXEC_BP);
        break;
    default:
        base = reg16(c, EXEC_BX);
        break;
    }

    if (m->mod == 0 && m->rm == 6) {
        /* disp16 直接地址，无基址。 */
        if (!in_image(c, *ip, 2)) {
            return 1;
        }
        {
            uint8_t lo = c->mem[*ip & 0xFFFF];
            uint8_t hi = c->mem[(*ip + 1) & 0xFFFF];
            d = (uint16_t)(lo | ((uint16_t)hi << 8));
            *ip = (uint16_t)(*ip + 2);
        }
        m->addr = d;
        return 0;
    }
    if (m->mod == 1) {
        if (!in_image(c, *ip, 1)) {
            return 1;
        }
        d = (uint16_t)(int16_t)(int8_t)c->mem[*ip & 0xFFFF];
        *ip = (uint16_t)(*ip + 1);
    } else if (m->mod == 2) {
        if (!in_image(c, *ip, 2)) {
            return 1;
        }
        {
            uint8_t lo = c->mem[*ip & 0xFFFF];
            uint8_t hi = c->mem[(*ip + 1) & 0xFFFF];
            d = (uint16_t)(lo | ((uint16_t)hi << 8));
            *ip = (uint16_t)(*ip + 2);
        }
    }
    m->addr = (uint16_t)(base + d);
    return 0;
}

/* 读/写一个 ModRM 指定的 8/16 位操作数。 */
static uint32_t rm_read(const ExecCpu *c, const ModRM *m, int width) {
    if (m->mod == 3) {
        return width == 1 ? reg8(c, m->rm) : reg16(c, m->rm);
    }
    return width == 1 ? mem8(c, m->addr) : mem16(c, m->addr);
}

static void rm_write(ExecCpu *c, const ModRM *m, int width, uint32_t v) {
    if (m->mod == 3) {
        if (width == 1) {
            setreg8(c, m->rm, (uint8_t)v);
        } else {
            setreg16(c, m->rm, (uint16_t)v);
        }
    } else if (width == 1) {
        putmem8(c, m->addr, (uint8_t)v);
    } else {
        putmem16(c, m->addr, (uint16_t)v);
    }
}

/* ================================================================
 * 单步
 * ================================================================ */

static ExecResult exec_step16(ExecCpu *cpu) {
    const ExecCpu *c = cpu;
    ExecResult r = EXEC_OK;
    uint16_t ip;
    uint8_t op = 0;

    if (cpu->bits != 16) {
        return EXEC_ERR_BITS;
    }
    if (cpu->halted) {
        return EXEC_ERR_HALTED;
    }

    ip = (uint16_t)cpu->ip;
    NEED(1);
    FETCH8(op);

    switch (op) {
    case 0x90: /* NOP */
        break;

    case 0xF4: /* HLT */
        cpu->halted = true;
        break;

    /* MOV r8/r16, imm —— B0..BF（16 位的 B4..B7 是 AH..BH） */
    case 0xB0:
    case 0xB1:
    case 0xB2:
    case 0xB3:
    case 0xB4:
    case 0xB5:
    case 0xB6:
    case 0xB7: {
        uint8_t imm = 0;
        NEED(1);
        FETCH8(imm);
        setreg8(cpu, op & 7, imm);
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
        uint16_t imm = 0;
        FETCH16(imm);
        setreg16(cpu, op & 7, imm);
        break;
    }

    /* MOV r/m, r 与 MOV r, r/m：88/8A（8 位）、89/8B（16 位） */
    case 0x88:
    case 0x8A:
    case 0x89:
    case 0x8B: {
        int width = (op & 1) ? 2 : 1;
        int to_rm = (op & 2) == 0;
        uint8_t mbyte = 0;
        ModRM m;
        NEED(1);
        FETCH8(mbyte);
        if (decode_modrm(c, &ip, mbyte, &m)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        if (to_rm) {
            rm_write(cpu, &m, width, width == 1 ? reg8(c, m.reg) : reg16(c, m.reg));
        } else {
            uint32_t v = rm_read(c, &m, width);
            if (width == 1) {
                setreg8(cpu, m.reg, (uint8_t)v);
            } else {
                setreg16(cpu, m.reg, (uint16_t)v);
            }
        }
        break;
    }

    /* MOV r/m, imm：C6 /0（8 位）、C7 /0（16 位） */
    case 0xC6:
    case 0xC7: {
        int width = op == 0xC6 ? 1 : 2;
        uint8_t mbyte = 0;
        ModRM m;
        uint32_t imm = 0;
        NEED(1);
        FETCH8(mbyte);
        if (decode_modrm(c, &ip, mbyte, &m)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        if (m.reg != 0) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        if (width == 1) {
            uint8_t v8 = 0;
            NEED(1);
            FETCH8(v8);
            imm = v8;
        } else {
            uint16_t v16 = 0;
            FETCH16(v16);
            imm = v16;
        }
        rm_write(cpu, &m, width, imm);
        break;
    }

    /* ADD/SUB/CMP：00/01/02/03、28/29/2A/2B、38/39/3A/3B；
     * 累加器立即数 04/05、2C/2D、3C/3D（奇数 opcode 是 16 位）。 */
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
    case 0x3B: {
        int width = (op & 1) ? 2 : 1;
        int to_rm = (op & 2) == 0;
        int kind = op >= 0x38 ? 2 : (op >= 0x28 ? 1 : 0); /* 0 add 1 sub 2 cmp */
        uint8_t mbyte = 0;
        ModRM m;
        uint32_t a, b, out;

        NEED(1);
        FETCH8(mbyte);
        if (decode_modrm(c, &ip, mbyte, &m)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        a = to_rm ? rm_read(c, &m, width) : (width == 1 ? reg8(c, m.reg) : reg16(c, m.reg));
        b = to_rm ? (width == 1 ? reg8(c, m.reg) : reg16(c, m.reg)) : rm_read(c, &m, width);
        out = kind == 0 ? a + b : a - b;
        if (width == 1) {
            if (kind == 0)
                add_flags(cpu, a, b, out, 1);
            else
                sub_flags(cpu, a, b, out, 1);
        } else {
            if (kind == 0)
                add_flags(cpu, a, b, out, 2);
            else
                sub_flags(cpu, a, b, out, 2);
        }
        if (kind != 2 && to_rm) {
            rm_write(cpu, &m, width, out);
        } else if (kind != 2) {
            if (width == 1)
                setreg8(cpu, m.reg, (uint8_t)out);
            else
                setreg16(cpu, m.reg, (uint16_t)out);
        }
        break;
    }
    case 0x04:
    case 0x05:
    case 0x2C:
    case 0x2D:
    case 0x3C:
    case 0x3D: {
        int width = (op & 1) ? 2 : 1;
        int kind = op >= 0x3C ? 2 : (op >= 0x2C ? 1 : 0);
        uint32_t a = width == 1 ? reg8(c, 0) : reg16(c, 0);
        uint32_t b, out;

        if (width == 1) {
            uint8_t v = 0;
            NEED(1);
            FETCH8(v);
            b = v;
        } else {
            uint16_t v = 0;
            FETCH16(v);
            b = v;
        }
        out = kind == 0 ? a + b : a - b;
        if (width == 1) {
            if (kind == 0)
                add_flags(cpu, a, b, out, 1);
            else
                sub_flags(cpu, a, b, out, 1);
        } else {
            if (kind == 0)
                add_flags(cpu, a, b, out, 2);
            else
                sub_flags(cpu, a, b, out, 2);
        }
        if (kind != 2) {
            if (width == 1)
                setreg8(cpu, 0, (uint8_t)out);
            else
                setreg16(cpu, 0, (uint16_t)out);
        }
        break;
    }

    /* INC/DEC r16 短形：40..4F；INC/DEC r/m：FE /0,/1 与 FF /0,/1 */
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
        int is_inc = (op & 8) == 0;
        int i = op & 7;
        uint16_t a = reg16(c, i);
        uint16_t old_cf = (uint16_t)(cpu->flags & (1u << EXEC_F_CF));
        uint32_t out = is_inc ? (uint32_t)a + 1u : (uint32_t)a - 1u;

        if (is_inc)
            add_flags(cpu, a, 1, out, 2);
        else
            sub_flags(cpu, a, 1, out, 2);
        cpu->flags = (uint16_t)((cpu->flags & ~(uint16_t)(1u << EXEC_F_CF)) | old_cf);
        setreg16(cpu, i, (uint16_t)out);
        break;
    }
    case 0xFE:
    case 0xFF: {
        int width = op == 0xFE ? 1 : 2;
        int is_inc;
        uint8_t mbyte = 0;
        ModRM m;
        uint32_t a, out;
        uint16_t old_cf;

        NEED(1);
        FETCH8(mbyte);
        if (decode_modrm(c, &ip, mbyte, &m)) {
            r = EXEC_ERR_TRUNCATED;
            goto done;
        }
        if (m.reg > 1) {
            r = EXEC_ERR_UNSUPPORTED;
            goto done;
        }
        is_inc = m.reg == 0;
        a = rm_read(c, &m, width);
        out = is_inc ? a + 1u : a - 1u;
        old_cf = (uint16_t)(cpu->flags & (1u << EXEC_F_CF));
        if (is_inc)
            add_flags(cpu, a, 1, out, width);
        else
            sub_flags(cpu, a, 1, out, width);
        cpu->flags = (uint16_t)((cpu->flags & ~(uint16_t)(1u << EXEC_F_CF)) | old_cf);
        rm_write(cpu, &m, width, out);
        break;
    }

    /* JMP rel8 / rel16 */
    case 0xEB: {
        uint8_t d = 0;
        NEED(1);
        FETCH8(d);
        ip = (uint16_t)(ip + (int8_t)d);
        break;
    }
    case 0xE9: {
        uint16_t d = 0;
        FETCH16(d);
        ip = (uint16_t)(ip + (int16_t)d);
        break;
    }

    /* Jcc rel8：70..7F */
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
    case 0x7F: {
        uint8_t d = 0;
        NEED(1);
        FETCH8(d);
        if (jcc_taken(cpu, op & 0x0F)) {
            ip = (uint16_t)(ip + (int8_t)d);
        }
        break;
    }

    /* CALL rel16 / RET */
    case 0xE8: {
        uint16_t d = 0;
        uint16_t ret = 0;
        uint16_t sp = 0;
        FETCH16(d);
        ret = ip;
        sp = (uint16_t)(reg16(c, EXEC_SP) - 2);
        putmem16(cpu, sp, ret);
        setreg16(cpu, EXEC_SP, sp);
        ip = (uint16_t)(ip + (int16_t)d);
        break;
    }
    case 0xC3: {
        uint16_t sp = reg16(c, EXEC_SP);
        uint16_t target = mem16(c, sp);
        setreg16(cpu, EXEC_SP, (uint16_t)(sp + 2));
        ip = target;
        break;
    }

    /* PUSH/POP r16：50..57 / 58..5F */
    case 0x50:
    case 0x51:
    case 0x52:
    case 0x53:
    case 0x54:
    case 0x55:
    case 0x56:
    case 0x57: {
        uint16_t sp = (uint16_t)(reg16(c, EXEC_SP) - 2);
        putmem16(cpu, sp, reg16(c, op & 7));
        setreg16(cpu, EXEC_SP, sp);
        break;
    }
    case 0x58:
    case 0x59:
    case 0x5A:
    case 0x5B:
    case 0x5C:
    case 0x5D:
    case 0x5E:
    case 0x5F: {
        uint16_t sp = reg16(c, EXEC_SP);
        setreg16(cpu, op & 7, mem16(c, sp));
        setreg16(cpu, EXEC_SP, (uint16_t)(sp + 2));
        break;
    }

    default:
        r = EXEC_ERR_UNSUPPORTED;
        goto done;
    }

done:
    if (r == EXEC_OK) {
        cpu->ip = ip;
    }
    return r;
}

/* ================================================================
 * 32/64 位宽模式（TC-160）
 * ================================================================ */

typedef struct {
    uint64_t ip;
    int bits;  /* 16 / 32 / 64 */
    int width; /* 有效操作数宽度：1/2/4/8 */
    int rex;   /* REX 字节，0 = 无 */
    int rex_r, rex_x, rex_b, rex_w;
    int op66;
} WMode;

static int w_in_image(const ExecCpu *c, uint64_t ip, int n) {
    uint64_t off = ip - c->image_start;
    return off + n <= c->image_len;
}

#define WNEED(n)                                                                                   \
    do {                                                                                           \
        if (!w_in_image(c, ip, (n))) {                                                             \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto wdone;                                                                            \
        }                                                                                          \
    } while (0)

#define WFETCH8(v)                                                                                 \
    do {                                                                                           \
        (v) = c->mem[ip & 0xFFFF];                                                                 \
        ip++;                                                                                      \
    } while (0)

/* 取 n 字节小端立即数（n = 1/2/4/8）。 */
static uint64_t wget(const ExecCpu *c, uint64_t *ip, int n) {
    uint64_t v = 0;
    for (int i = 0; i < n; i++) {
        v |= (uint64_t)c->mem[(*ip + (uint64_t)i) & 0xFFFF] << (8 * i);
    }
    *ip += (uint64_t)n;
    return v;
}

static uint64_t wsext(uint64_t v, int bytes) {
    uint64_t sign;
    if (bytes >= 8) {
        return v;
    }
    sign = 1ULL << (bytes * 8 - 1);
    return (v ^ sign) - sign;
}

static uint64_t wmask(int w) {
    return w == 8 ? 0xFFFFFFFFFFFFFFFFULL : w == 4 ? 0xFFFFFFFFULL : w == 2 ? 0xFFFFULL : 0xFFULL;
}

static uint64_t wreg_get(const ExecCpu *c, int r, int w) {
    uint64_t v = c->gpr[r & 15];
    return w >= 8 ? v : v & wmask(w);
}

static void wreg_set(ExecCpu *c, int r, int w, uint64_t v) {
    uint64_t m = wmask(w);
    c->gpr[r & 15] = (c->gpr[r & 15] & ~m) | (v & m);
}

/* 8 位寄存器：无 REX 时 4..7 是 AH/CH/DH/BH，有 REX 时是低字节。 */
static uint64_t wreg8_get(const ExecCpu *c, int r, int rex) {
    r &= 15;
    if (r >= 4 && !rex) {
        return (c->gpr[r - 4] >> 8) & 0xFFu;
    }
    return c->gpr[r] & 0xFFu;
}

static void wreg8_set(ExecCpu *c, int r, int rex, uint64_t v) {
    r &= 15;
    if (r >= 4 && !rex) {
        c->gpr[r - 4] = (c->gpr[r - 4] & 0x00FFULL) | ((v & 0xFFULL) << 8);
    } else {
        c->gpr[r] = (c->gpr[r] & ~0xFFULL) | (v & 0xFFULL);
    }
}

static uint64_t wmem_get(const ExecCpu *c, uint64_t a, int w) {
    uint64_t v = 0;
    for (int i = 0; i < w; i++) {
        v |= (uint64_t)c->mem[(a + (uint64_t)i) & 0xFFFF] << (8 * i);
    }
    return v;
}

static void wmem_put(ExecCpu *c, uint64_t a, int w, uint64_t v) {
    for (int i = 0; i < w; i++) {
        c->mem[(a + (uint64_t)i) & 0xFFFF] = (uint8_t)(v >> (8 * i));
    }
}

static void wadd_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t sum, int w) {
    uint64_t m = wmask(w), sign = 1ULL << (w * 8 - 1), rv = sum & m;
    set_flag(c, EXEC_F_CF, w == 8 ? sum < a : (sum & ~m) != 0);
    set_flag(c, EXEC_F_OF, ((~(a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

static void wsub_flags(ExecCpu *c, uint64_t a, uint64_t b, uint64_t d, int w) {
    uint64_t m = wmask(w), sign = 1ULL << (w * 8 - 1), rv = d & m;
    set_flag(c, EXEC_F_CF, a < b);
    set_flag(c, EXEC_F_OF, (((a ^ b) & (a ^ rv)) & sign) != 0);
    set_flag(c, EXEC_F_SF, (rv & sign) != 0);
    set_flag(c, EXEC_F_ZF, rv == 0);
    set_flag(c, EXEC_F_PF, parity8((uint8_t)rv));
    set_flag(c, EXEC_F_AF, ((a ^ b ^ rv) & 0x10ULL) != 0);
}

typedef struct {
    int mod, reg, rm;
    uint64_t addr;
} WModRM;

/* 32/64 位 ModRM：SIB、disp8/disp32、RIP 相对（SDM Vol.2 §2.1.5/§2.1.7）。
 * 返回 1 表示位移字节超出镜像。 */
static int wmodrm(const ExecCpu *c, uint64_t *ip, uint8_t byte, const WMode *m, WModRM *out) {
    int rm_low = byte & 7, mod = (byte >> 6) & 3;
    int rex_r = m->rex_r, rex_b = m->rex_b;

    out->mod = mod;
    out->reg = ((byte >> 3) & 7) | (rex_r ? 8 : 0);
    out->rm = rm_low | (rex_b ? 8 : 0);
    out->addr = 0;
    if (mod == 3) {
        return 0;
    }

    uint64_t base = 0, index = 16; /* 16 = 无索引（非 SIB 时） */
    int scale = 1;
    if (rm_low == 4) {
        uint8_t sib;
        if (!w_in_image(c, *ip, 1)) {
            return 1;
        }
        sib = c->mem[*ip & 0xFFFF];
        (*ip)++;
        scale = 1 << (sib >> 6);
        index = ((sib >> 3) & 7) | (m->rex_x ? 8 : 0);
        if (index == 4 && !m->rex_x) {
            index = 16; /* 无索引 */
        }
        base = (sib & 7) | (rex_b ? 8 : 0);
        if (mod == 0 && (sib & 7) == 5) {
            base = 16; /* 无基址 */
        }
    } else {
        base = out->rm;
    }

    uint64_t disp = 0;
    int dbytes = 0;
    if (mod == 0 && rm_low == 5) {
        dbytes = 4;
        if (m->bits == 64) {
            base = 17; /* RIP 相对：目标 = 指令结束处 + disp32 */
        } else {
            base = 16; /* 绝对 disp32 */
        }
    } else if (mod == 1) {
        dbytes = 1;
    } else if (mod == 2) {
        dbytes = 4;
    }
    if (dbytes) {
        if (!w_in_image(c, *ip, dbytes)) {
            return 1;
        }
        uint64_t d = wget(c, ip, dbytes);
        disp = dbytes == 1 ? wsext(d, 1) : wsext(d, 4);
    }
    uint64_t ea = base == 16 ? 0 : base == 17 ? *ip : wreg_get(c, (int)base, 8);
    if (index < 16) {
        ea += wreg_get(c, (int)index, 8) * (uint64_t)scale;
    }
    out->addr = ea + disp;
    return 0;
}

static uint64_t wrm_get(const ExecCpu *c, const WModRM *m, int w, int rex, int width8) {
    if (m->mod == 3) {
        return width8 ? wreg8_get(c, m->rm, rex) : wreg_get(c, m->rm, w);
    }
    return wmem_get(c, m->addr, w);
}

static void wrm_put(ExecCpu *c, const WModRM *m, int w, int rex, uint64_t v, int width8) {
    if (m->mod == 3) {
        if (width8) {
            wreg8_set(c, m->rm, rex, v);
        } else {
            wreg_set(c, m->rm, w, v);
        }
    } else {
        wmem_put(c, m->addr, w, v);
    }
}

#define WMODRM()                                                                                   \
    do {                                                                                           \
        uint8_t mb_ = 0;                                                                           \
        WNEED(1);                                                                                  \
        WFETCH8(mb_);                                                                              \
        if (wmodrm(c, &ip, mb_, &m, &rm)) {                                                        \
            r = EXEC_ERR_TRUNCATED;                                                                \
            goto wdone;                                                                            \
        }                                                                                          \
    } while (0)

static ExecResult exec_step_wide(ExecCpu *cpu) {
    const ExecCpu *c = cpu;
    ExecResult r = EXEC_OK;
    uint64_t ip = cpu->ip;
    WMode m;
    uint8_t op = 0;
    int stack_w; /* 64 位模式的栈操作默认 64 位（SDM Vol.2 PUSH/POP） */

    memset(&m, 0, sizeof m);
    m.bits = cpu->bits;
    /* 前缀：66 切 16 位操作数；REX 仅在 64 位模式解释（32 位下 40..4F 是 INC/DEC）。 */
    for (;;) {
        WNEED(1);
        uint8_t p = c->mem[ip & 0xFFFF];
        if (p == 0x66) {
            ip++;
            m.width = 2;
            m.op66 = 1;
            continue;
        }
        if (cpu->bits == 64 && p >= 0x40 && p <= 0x4F) {
            ip++;
            m.rex = p;
            m.rex_w = (p & 8) != 0;
            m.rex_r = (p & 4) != 0;
            m.rex_x = (p & 2) != 0;
            m.rex_b = (p & 1) != 0;
            continue;
        }
        if (p == 0x67 || p == 0xF0 || p == 0xF2 || p == 0xF3) {
            r = EXEC_ERR_UNSUPPORTED;
            goto wdone;
        }
        break;
    }
    if (!m.width) {
        m.width = m.rex_w ? 8 : (cpu->bits == 32 ? 4 : 4);
    }
    if (m.rex_w) {
        m.width = 8;
    }
    m.ip = ip;
    stack_w = m.width == 2 || m.op66 ? 2 : cpu->bits == 64 ? 8 : m.width;
    WNEED(1);
    WFETCH8(op);

    switch (op) {
    case 0x90:
        break;
    case 0xF4:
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
        WNEED(1);
        v = wget(c, &ip, 1);
        wreg8_set(cpu, (op & 7) | (m.rex_b ? 8 : 0), m.rex, v);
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
        int nb = m.width == 8 ? 8 : m.width == 2 ? 2 : 4;
        uint64_t v;
        WNEED(nb);
        v = wget(c, &ip, nb);
        wreg_set(cpu, (op & 7) | (m.rex_b ? 8 : 0), m.width, v);
        break;
    }

    case 0x88:
    case 0x8A:
    case 0x89:
    case 0x8B: {
        int width8 = (op & 1) == 0;
        int to_rm = (op & 2) == 0;
        WModRM rm;
        WMODRM();
        if (to_rm) {
            wrm_put(cpu, &rm, m.width, m.rex,
                    width8 ? wreg8_get(c, rm.reg, m.rex) : wreg_get(c, rm.reg, m.width), width8);
        } else {
            uint64_t v = wrm_get(c, &rm, m.width, m.rex, width8);
            if (width8)
                wreg8_set(cpu, rm.reg, m.rex, v);
            else
                wreg_set(cpu, rm.reg, m.width, v);
        }
        break;
    }

    case 0xC6:
    case 0xC7: {
        int width8 = op == 0xC6;
        int nb = width8 ? 1 : (m.width == 2 ? 2 : 4);
        WModRM rm;
        uint64_t v;
        WMODRM();
        if (rm.reg != 0) {
            r = EXEC_ERR_UNSUPPORTED;
            goto wdone;
        }
        WNEED(nb);
        v = wget(c, &ip, nb);
        if (!width8 && m.width == 8)
            v = wsext(v, 4);
        wrm_put(cpu, &rm, m.width, m.rex, v, width8);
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
        int kind = op >= 0x38 ? 2 : (op >= 0x28 ? 1 : 0);
        int w = width8 ? 1 : m.width;
        WModRM rm;
        uint64_t a, b, out;

        if (imm) {
            int nb = width8 ? 1 : (m.width == 2 ? 2 : 4);
            uint64_t v;
            WNEED(nb);
            v = wget(c, &ip, nb);
            b = width8 ? v : (m.width == 8 ? wsext(v, 4) : v);
            a = wreg_get(c, 0, w);
            memset(&rm, 0, sizeof rm);
            rm.mod = 3;
            rm.reg = 0;
        } else {
            WMODRM();
            a = to_rm ? wrm_get(c, &rm, w, m.rex, width8)
                      : (width8 ? wreg8_get(c, rm.reg, m.rex) : wreg_get(c, rm.reg, w));
            b = to_rm ? (width8 ? wreg8_get(c, rm.reg, m.rex) : wreg_get(c, rm.reg, w))
                      : wrm_get(c, &rm, w, m.rex, width8);
        }
        out = kind == 0 ? a + b : a - b;
        if (w == 1) {
            if (kind == 0)
                wadd_flags(cpu, a, b, out, 1);
            else
                wsub_flags(cpu, a, b, out, 1);
        } else {
            if (kind == 0)
                wadd_flags(cpu, a, b, out, w);
            else
                wsub_flags(cpu, a, b, out, w);
        }
        if (kind != 2) {
            if (imm)
                wreg_set(cpu, 0, w, out);
            else if (to_rm)
                wrm_put(cpu, &rm, w, m.rex, out, width8);
            else if (width8)
                wreg8_set(cpu, rm.reg, m.rex, out);
            else
                wreg_set(cpu, rm.reg, w, out);
        }
        break;
    }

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
        if (cpu->bits != 32) {
            r = EXEC_ERR_UNSUPPORTED;
            goto wdone;
        }
        {
            int inc = (op & 8) == 0, idx = op & 7;
            uint64_t a = wreg_get(c, idx, 4);
            uint64_t cf = cpu->flags & (1u << EXEC_F_CF);
            uint64_t out = inc ? a + 1 : a - 1;
            if (inc)
                wadd_flags(cpu, a, 1, out, 4);
            else
                wsub_flags(cpu, a, 1, out, 4);
            cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
            wreg_set(cpu, idx, 4, out);
        }
        break;
    }
    case 0xFE:
    case 0xFF: {
        int width8 = op == 0xFE;
        int w = width8 ? 1 : m.width;
        WModRM rm;
        uint64_t a, out, cf;
        WMODRM();
        if (rm.reg > 1) {
            r = EXEC_ERR_UNSUPPORTED;
            goto wdone;
        }
        a = wrm_get(c, &rm, w, m.rex, width8);
        out = rm.reg == 0 ? a + 1 : a - 1;
        cf = cpu->flags & (1u << EXEC_F_CF);
        if (rm.reg == 0)
            wadd_flags(cpu, a, 1, out, w);
        else
            wsub_flags(cpu, a, 1, out, w);
        cpu->flags = (uint16_t)((cpu->flags & ~(1u << EXEC_F_CF)) | cf);
        wrm_put(cpu, &rm, w, m.rex, out, width8);
        break;
    }

    case 0xEB: {
        uint64_t d;
        WNEED(1);
        d = wsext(wget(c, &ip, 1), 1);
        ip = (uint64_t)((int64_t)ip + (int64_t)d);
        break;
    }
    case 0xE9: {
        uint64_t d;
        WNEED(4);
        d = wget(c, &ip, 4);
        ip = (uint64_t)((int64_t)ip + (int64_t)wsext(d, 4));
        break;
    }
    case 0x0F: {
        uint8_t cc;
        WNEED(2);
        WFETCH8(cc);
        if (cc < 0x80 || cc > 0x8F) {
            r = EXEC_ERR_UNSUPPORTED;
            goto wdone;
        }
        {
            uint64_t d;
            WNEED(4);
            d = wget(c, &ip, 4);
            if (jcc_taken(cpu, cc & 0x0F)) {
                ip = (uint64_t)((int64_t)ip + (int64_t)wsext(d, 4));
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
    case 0x7F: {
        uint64_t d;
        WNEED(1);
        d = wget(c, &ip, 1);
        if (jcc_taken(cpu, op & 0x0F)) {
            ip = (uint64_t)((int64_t)ip + (int64_t)wsext(d, 1));
        }
        break;
    }
    case 0xE8: {
        uint64_t d;
        int nb = m.width == 2 ? 2 : 4;
        WNEED(nb);
        d = wget(c, &ip, nb);
        if (m.width == 2)
            d = wsext(d, 2);
        else
            d = wsext(d, 4);
        {
            uint64_t step = (uint64_t)stack_w;
            uint64_t sp = wreg_get(c, EXEC_SP, 8) - step;
            wmem_put(cpu, sp, stack_w, ip);
            wreg_set(cpu, EXEC_SP, 8, sp);
        }
        ip = (uint64_t)((int64_t)ip + (int64_t)d);
        break;
    }
    case 0xC3: {
        uint64_t sp = wreg_get(c, EXEC_SP, 8);
        uint64_t target = wmem_get(c, sp, stack_w);
        wreg_set(cpu, EXEC_SP, 8, sp + (uint64_t)stack_w);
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
    case 0x57: {
        uint64_t step = (uint64_t)stack_w;
        uint64_t sp = wreg_get(c, EXEC_SP, 8) - step;
        wmem_put(cpu, sp, stack_w,
                 wreg_get(c, (op & 7) | (m.rex_b ? 8 : 0), stack_w == 8 ? 8 : m.width));
        wreg_set(cpu, EXEC_SP, 8, sp);
        break;
    }
    case 0x58:
    case 0x59:
    case 0x5A:
    case 0x5B:
    case 0x5C:
    case 0x5D:
    case 0x5E:
    case 0x5F: {
        uint64_t step = (uint64_t)stack_w;
        uint64_t sp = wreg_get(c, EXEC_SP, 8);
        wreg_set(cpu, (op & 7) | (m.rex_b ? 8 : 0), stack_w == 8 ? 8 : m.width,
                 wmem_get(c, sp, stack_w));
        wreg_set(cpu, EXEC_SP, 8, sp + step);
        break;
    }
    default:
        r = EXEC_ERR_UNSUPPORTED;
        goto wdone;
    }

wdone:
    if (r == EXEC_OK) {
        cpu->ip = (cpu->bits == 32) ? (ip & 0xFFFFFFFFULL) : ip;
    }
    return r;
}

ExecResult exec_step(ExecCpu *cpu) {
    if (!cpu || !cpu->mem) {
        return EXEC_ERR_UNSUPPORTED;
    }
    return cpu->bits == 16 ? exec_step16(cpu) : exec_step_wide(cpu);
}

/* ================================================================
 * 诊断文案与寄存器访问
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

/* 调试命令集的薄访问函数（ADR-0113 / TC-161）。 */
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
    char buf[8];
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
        /* AH/CH/DH/BH 与 AL/CL/DL/BL 归到对应 GPR，由 high 标记区分。 */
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
