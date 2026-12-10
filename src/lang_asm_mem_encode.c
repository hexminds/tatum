#include "lang_asm_internal.h"

/* lang_asm_mem_encode.c: 内存寻址编码与 0x67 地址前缀
 * （TC-272 从 lang_asm_encode.c 拆出）。 */

/* 地址尺寸（bit）由操作数决定，模式只提供默认值（ADR-0023 D1）：
 * 有基址取基址宽度、无基址取变址宽度（VSIB 的向量变址不参与）、
 * 都没有则取模式默认（bits 16 → 16，bits 32 → 32，bits 64 → 64）。 */
int mode_addr_bits(const Asm *a) {
    return a->bits == 16 ? 16 : (a->bits == 32 ? 32 : 64);
}

int mem_addr_bits(const Asm *a, const Operand *m) {
    if (m->base) {
        return m->base->width * 8;
    }
    if (m->index && !m->vsib) {
        return m->index->width * 8;
    }
    return mode_addr_bits(a);
}


/* 地址尺寸前缀（0x67）的判据与 want_size_prefix 同构：地址尺寸不等于
 * 本模式的默认地址尺寸。注意两者默认值不同——操作数尺寸在 64 位模式
 * 默认 32，地址尺寸在 64 位模式默认 64，故 0x67 只由 32 位地址触发。 */
static bool want_addr_prefix(const Asm *a, int abits) {
    return abits != mode_addr_bits(a);
}


/* 解析 [base + index*scale + disp]，确定 ModRM/SIB 形态与位移长度。
 * 含符号引用的位移固定使用 32 位，保证两趟长度一致。 */
/* disp8_scale：disp8 的缩放系数（EVEX disp8×N 压缩元组；0 表示该形式
 * 不做压缩，传统/VEX 路径与无元组的 EVEX 行都传 0）。选择 disp8 时
 * 位移值必须能被 N 整除且商落在有符号 8 位。 */
bool mem_analyze(Asm *a, const Operand *m, MemEnc *me,
                        int disp8_scale, RefAccess acc) {
    memset(me, 0, sizeof *me);
    bool pass2 = a->pass == 2;
    bool has_sym = m->disp && m->disp_has_symbol;
    /* ASM86 V2.0（ADR-0163）：第一趟就尝试求值符号位移，值已知且能压
     * 成 disp8 时按 disp8 布局，保证两趟长度一致。 */
    bool v2_sym_known = false;
    int64_t v = 0;

    if (m->disp) {
        if (lang_fmt_is_obj(a->format) && pass2 && has_sym) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, m->disp, &field, &has_reloc, &name,
                            &sec_idx, acc, m->rip_rel, &me->reloc_wrt,
                            NULL)) {
                return false;
            }
            v = field;
            if (has_reloc) {
                me->has_reloc = true;
                me->reloc_name = name;
                me->reloc_sec_idx = sec_idx;
            }
        } else if (!has_sym || pass2) {
            if (!asm_eval(a, m->disp, &v, acc)) {
                return false;
            }
        } else if (a->compat_asm86 >= 2 && !lang_fmt_is_obj(a->format)) {
            /* V2.0：第一趟求值后向符号；前向符号求值失败则保留 disp16。 */
            int64_t probe = 0;
            if (asm_eval(a, m->disp, &probe, acc)) {
                v = probe;
                v2_sym_known = true;
            }
        }
    }

    me->rex_b = m->base && m->base->code >= 8;
    me->rex_x = m->index && m->index->code >= 8;

    int abits = mem_addr_bits(a, m);

    if (abits == 16) {
        /* 16 位寻址（SDM 表 2-2）：无 SIB、无比例，rm 由基址/变址的
         * 组合决定；[bp] 的 mod=00 被「disp16 绝对地址」占用，故必须
         * 编成 mod=01 + disp8=0。 */
        int b3 = m->base ? (m->base->code & 7) : -1;
        int i3 = m->index ? (m->index->code & 7) : -1;
        int rm;
        bool bp_based = false;

        if (b3 < 0 && i3 < 0) {
            rm = 6; /* [disp16] 绝对地址 */
        } else if (i3 < 0) {
            rm = b3 == 3 ? 7 : (b3 == 5 ? 6 : (b3 == 6 ? 4 : 5));
            bp_based = b3 == 5;
        } else if (b3 < 0) {
            rm = i3 == 6 ? 4 : 5;
        } else {
            int c0 = b3, c1 = i3;
            if (c0 > c1) {
                int t = c0;
                c0 = c1;
                c1 = t;
            }
            /* mod=00 的「被 disp16 占用」例外只针对 [bp] 单寄存器；
             * [bp+si]/[bp+di] 可以不带位移。 */
            rm = c0 == 3 ? (c1 == 6 ? 0 : 1) : (c1 == 6 ? 2 : 3);
        }
        me->rm = rm;
        me->has_sib = false;
        if (b3 < 0 && i3 < 0) {
            me->mod = 0;
            me->disp_len = 2;
            me->disp = (uint64_t)v;
            if (!me->has_reloc && (pass2 || !has_sym) &&
                !value_fits(v, 16, false)) {
                diag_error_c_at("AS076", a->file, m->line, m->col,
                                "address %" PRId64 " is not 16-bit", v);
                return false;
            }
            return true;
        }
        int dl;
        /* 含符号位移：仅 ASM86 V2.0 + bin 且值已知时才允许 disp8；
         * 其余情况（含 V1.0 与对象格式）仍固定 disp16（ADR-0163）。 */
        if (has_sym &&
            !(a->compat_asm86 >= 2 && !lang_fmt_is_obj(a->format) &&
              (pass2 || v2_sym_known))) {
            dl = 2;
        } else if (v == 0 && !bp_based) {
            dl = 0;
        } else if (value_fits(v, 8, true)) {
            dl = 1;
        } else {
            dl = 2;
        }
        if (dl == 2 && !me->has_reloc && (!has_sym || pass2) &&
            !disp_fits(v, 16)) {
            diag_error_c_at("AS077", a->file, m->line, m->col,
                            "displacement %" PRId64 " out of range for disp16",
                            v);
            return false;
        }
        me->disp_len = dl;
        me->mod = dl == 0 ? 0 : (dl == 1 ? 1 : 2);
        me->disp = (uint64_t)v;
        return true;
    }

    if (!m->base) {
        /* NASM 方言：无基址也无变址时用 `mod=00 rm=101 + disp32`（绝对
         * 地址，7 字节），不必绕 SIB——SIB 那套只为了表达变址或 64 位的
         * 「相对 disp32 占位」，白白长一个字节。长模式里 rm=101 是
         * RIP-relative，绝对地址仍要走 SIB。ADR-0074 D3 */
        if (a->nasm && a->bits != 64 && !m->index && !m->rip_rel) {
            me->mod = 0;
            me->rm = 5;
            me->has_sib = false;
            me->disp_len = 4;
            me->disp = (uint64_t)v;
            if (!me->has_reloc && (pass2 || !has_sym) &&
                !value_fits(v, 32, true)) {
                diag_error_c_at("AS078", a->file, m->line, m->col,
                                "address %" PRId64 " is not 32-bit", v);
                return false;
            }
            return true;
        }
        /* 无基址：SIB base=101 + disp32（绝对地址） */
        me->mod = 0;
        me->rm = 4;
        me->has_sib = true;
        me->sib_base = 5;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
        me->disp_len = 4;
        me->disp = (uint64_t)v;
        if (!me->has_reloc && (pass2 || !has_sym)) {
            if (!value_fits(v, 32, true)) {
                diag_error_c_at("AS078", a->file, m->line, m->col,
                                "address %" PRId64 " is not 32-bit", v);
                return false;
            }
        }
        return true;
    }

    int b3 = m->base->code & 7;
    int dl;
    bool compress = disp8_scale > 0;
    int64_t q = compress ? v / disp8_scale : v;
    bool fits8 = compress
                     ? (v % disp8_scale == 0 && value_fits(q, 8, true))
                     : value_fits(v, 8, true);
    if (has_sym || m->addr_force32) {
        dl = 4;
    } else if (b3 == 5) {
        /* rbp/r13 的 mod=00 表示 RIP 相对，必须显式位移 */
        dl = fits8 ? 1 : 4;
    } else if (v == 0) {
        dl = 0;
    } else if (fits8) {
        dl = 1;
    } else {
        dl = 4;
    }

    if (dl == 1 && !fits8) {
        diag_error_c_at("AS079", a->file, m->line, m->col,
                        "displacement %" PRId64 " out of range for disp8", v);
        return false;
    }
    if (dl == 4 && !me->has_reloc && (!has_sym || pass2) &&
        !value_fits(v, 32, true)) {
        diag_error_c_at("AS080", a->file, m->line, m->col,
                        "displacement %" PRId64 " out of range for disp32", v);
        return false;
    }

    me->disp_len = dl;
    me->mod = dl == 0 ? 0 : (dl == 1 ? 1 : 2);
    me->has_sib = (m->index != NULL) || b3 == 4;
    if (me->has_sib) {
        me->rm = 4;
        me->sib_base = b3;
        me->sib_index = m->index ? (m->index->code & 7) : 4;
        me->sib_scale = m->scale ? m->scale : 1;
    } else {
        me->rm = b3;
    }
    /* disp8×N：写入的是压缩后的商（v 在 disp_len==4 时保持原值）。 */
    me->disp = (dl == 1 && compress) ? (uint64_t)q : (uint64_t)v;
    return true;
}


/* ================================================================
 * 基础编码工具
 * ================================================================ */

void put8(SBuf *b, unsigned v) {
    sbuf_putc(b, (char)(v & 0xFF));
}

void put_le(SBuf *b, uint64_t v, int n) {
    for (int i = 0; i < n; i++) {
        sbuf_putc(b, (char)((v >> (8 * i)) & 0xFF));
    }
}

bool expect_nops(Asm *a, const char *mn, int got, int want, int line,
                        int col) {
    if (got == want) {
        return true;
    }
    diag_error_c_at("AS081", a->file, line, col,
                    "instruction '%s' expects %d operand%s, got %d", mn, want,
                    want == 1 ? "" : "s", got);
    return false;
}


/* 计算 REX 字节并判断是否需要写出。 */
bool build_rex(Asm *a, bool w, int reg_field, const Operand *rmop,
                      const MemEnc *me, const Operand *ops, int nops, int line,
                      int col, int *rex_out, bool *need_out) {
    if (a->bits != 64) {
        /* 16/32 位模式都没有 REX。寄存器可用性（编号 ≥ 8 与 spl/dil 一类）
         * 已在 `emit_insn_form` 入口统一校验（ADR-0041）——本函数是唯一
         * 发射入口之下的编码器，不再重复判。 */
        *rex_out = 0;
        *need_out = false;
        return true;
    }

    bool r = reg_field >= 8;
    bool x = false, b = false;
    if (rmop && rmop->kind == OP_MEM && me) {
        x = me->rex_x;
        b = me->rex_b;
    }
    if (rmop && rmop->kind == OP_REG && rmop->reg->code >= 8) {
        b = true;
    }
    bool        need = w || r || x || b;
    bool        high8 = false;
    const char *high_name = NULL;

    for (int i = 0; i < nops; i++) {
        const Operand *op = &ops[i];
        if (op->kind != OP_REG) {
            continue;
        }
        if (op->reg->high8) {
            high8 = true;
            high_name = op->reg->name;
        }
        if (op->reg->force_rex) {
            need = true;
        }
        if (op->reg->code >= 8) {
            need = true;
        }
    }
    if (high8 && need) {
        diag_error_c_at("AS166", a->file, line, col,
                        "high-byte register '%s' cannot be used with a REX "
                        "prefix",
                        high_name ? high_name : "?");
        return false;
    }
    *rex_out = 0x40 | (w ? 8 : 0) | (r ? 4 : 0) | (x ? 2 : 0) | (b ? 1 : 0);
    *need_out = need;
    return true;
}


/* 该操作数宽度在本模式下是否需要 0x66（ADR-0020 D1）。
 *
 * 判据只有一句：宽度不等于本模式的默认操作数尺寸。默认尺寸是
 * 16（bits 16）或 32（bits 32/64），故 16 位模式下 32 位要发、64 位
 * 模式下 16 位要发；8 位与 REX.W 与这里无关。`bits 32` 尚未实现，
 * 但写成这个形式后 S5 落地时这一处不需要再改。
 *
 * 描述符类指令的 N66（「宽度 2 也不发 66」）不在这里表达，由调用方
 * 在判据之后单独排除（ADR-0018 已固定 8C/8E 两行的取值）。 */
bool want_size_prefix(const Asm *a, int width) {
    if (width == 1 || width == 8) {
        return false;
    }
    return (a->bits == 16) ? (width == 4) : (width == 2);
}


/* 写出 ModRM/SIB/位移。me 为 NULL 表示操作数是寄存器或 RIP 相对。 */
bool emit_modrm(Asm *a, SBuf *b, const Operand *rmop, int reg_field,
                       const MemEnc *me, int line, int col) {
    if (rmop->kind == OP_REG) {
        put8(b, 0xC0 | ((reg_field & 7) << 3) | (rmop->reg->code & 7));
        return true;
    }
    if (rmop->rip_rel) {
        put8(b, 0x05 | ((reg_field & 7) << 3));
        if (a->pass == 2) {
            /* 指令总长此时未知（尾随立即数、指令体外的 lock/rep 前缀
             * 都尚未写入），记录回填项，由 resolve_rip_fixes 在指令
             * 完整拼装后统一求值并写入 disp32。 */
            if (a->n_rip_fixes == a->cap_rip_fixes) {
                size_t  ncap = a->cap_rip_fixes ? a->cap_rip_fixes * 2 : 4;
                RipFix *nv =
                    (RipFix *)xrealloc(a->rip_fixes, ncap * sizeof *nv);
                a->rip_fixes = nv;
                a->cap_rip_fixes = ncap;
            }
            RipFix *fx = &a->rip_fixes[a->n_rip_fixes++];
            fx->expr = rmop->disp;
            ((Operand *)rmop)->disp = NULL; /* 所有权转移给回填项 */
            fx->off = b->len; /* disp32 在指令体内的起始偏移 */
            fx->line = rmop->line;
            fx->col = rmop->col;
            fx->acc = op_access(a, rmop);
        }
        put_le(b, 0, 4);
        return true;
    }
    put8(b, (me->mod << 6) | ((reg_field & 7) << 3) | (me->rm & 7));
    if (me->has_sib) {
        int ss = me->sib_scale == 1   ? 0
                 : me->sib_scale == 2 ? 1
                 : me->sib_scale == 4 ? 2
                                      : 3;
        put8(b, (ss << 6) | ((me->sib_index & 7) << 3) |
                    (me->sib_base & 7));
    }
    /* disp 字段在节内的起点：此刻 b 里还没有位移字节。 */
    uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
    uint64_t dispv = me->disp;
    if (me->has_reloc && me->reloc_wrt) {
        /* `wrt` 的绝对位移（ADR-0090 D3、ADR-0092 D2–D6）：字段值与加数
         * 都先按公式改写，再写字节。 */
        uint32_t type   = 0;
        int64_t  addend = 0;
        int64_t  field  = (int64_t)me->disp;
        if (!wrt_field(a, me->reloc_wrt, false, me->disp_len, true, field, off,
                       &type, &field, &addend, line, col)) {
            return false;
        }
        dispv = (uint64_t)field;
        if (!reloc_add(a, a->cur, off, type, me->reloc_name,
                       me->reloc_sec_idx, addend, line, col)) {
            return false;
        }
    }
    put_le(b, dispv, me->disp_len);
    if (me->has_reloc && !me->reloc_wrt) {
        /* [abs sym]：disp32 绝对 → R_X86_64_32S，加数 = 字段值 */
        if (!reloc_add(a, a->cur, off, LANG_R_X86_64_32S, me->reloc_name,
                       me->reloc_sec_idx, (int64_t)me->disp, line, col)) {
            return false;
        }
    }
    return true;
}


/* 指令完整拼装后求值 RIP 相对位移并回填。b 为包含前缀与全部指令
 * 字节的最终缓冲，pfx_len 为指令体外的前缀字节数（lock/rep）。 */
bool resolve_rip_fixes(Asm *a, SBuf *b, int pfx_len) {
    for (size_t i = 0; i < a->n_rip_fixes; i++) {
        RipFix *fx = &a->rip_fixes[i];
        int64_t disp;
        uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len +
                                  (size_t)pfx_len + fx->off);
        if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, fx->expr)) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, fx->expr, &field, &has_reloc, &name,
                            &sec_idx, fx->acc, true, &wrt, NULL)) {
                return false;
            }
            if (has_reloc && wrt) {
                /* PC 相对形态（ADR-0090 D3、ADR-0092 D3–D4）：rip-relative
                 * 内存与 `call`/`jmp` 共用一套口径，加数 = 字段值 − 4。 */
                uint32_t type   = 0;
                int64_t  addend = 0;
                if (!wrt_field(a, wrt, true, 4, false, field, 0, &type, &field,
                               &addend, fx->line, fx->col)) {
                    return false;
                }
                if (!reloc_add(a, a->cur, off, type, name, sec_idx, addend,
                               fx->line, fx->col)) {
                    return false;
                }
                disp = field;
            } else if (has_reloc) {
                /* 字段写用户位移；加数 = 字段值 − 4。 */
                if (!reloc_add(a, a->cur, off, LANG_R_X86_64_PC32, name,
                               sec_idx, field - 4, fx->line, fx->col)) {
                    return false;
                }
                disp = field;
            } else {
                /* 纯常量 / 同节差消解：与旧路径一致按位移写出。 */
                uint64_t insn_addr = a->org_base +
                                     a->secs[a->cur].file_off +
                                     a->secs[a->cur].bytes.len;
                int64_t next = (int64_t)insn_addr + (int64_t)b->len;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_c_at("AS167", a->file, fx->line, fx->col,
                                    "RIP-relative displacement out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, fx->expr, &target, fx->acc)) {
                return false;
            }
            uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                                 a->secs[a->cur].bytes.len;
            int64_t next = (int64_t)insn_addr + (int64_t)b->len;
            disp = target - next;
            if (!value_fits(disp, 32, true)) {
                diag_error_c_at("AS167", a->file, fx->line, fx->col,
                                "RIP-relative displacement out of range");
                return false;
            }
        }
        size_t off2 = (size_t)pfx_len + fx->off;
        for (int k = 0; k < 4; k++) {
            b->data[off2 + (size_t)k] =
                (char)(((uint32_t)disp >> (8 * k)) & 0xFF);
        }
    }
    /* 已回填完毕，释放表达式并复位，避免下一条语句重复处理。 */
    for (size_t i = 0; i < a->n_rip_fixes; i++) {
        lang_expr_free(a->rip_fixes[i].expr);
    }
    a->n_rip_fixes = 0;
    return true;
}

/* 地址尺寸前缀（0x67）：整条指令最多一个，发在段前缀之后、0x66 与 REX
 * 之前（ADR-0023 D2，顺序 `26 67 66 8B` 与 NASM 一致）。判据只有一句：
 * 内存操作数的地址尺寸不等于模式默认。段前缀同样在语句级发射，故这里
 * 不需要知道是数据表路径还是手写路径。 */
bool emit_addr_prefix(Asm *a, const OperandList *ol, SBuf *b) {
    const Operand *hit = NULL;

    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind == OP_MEM && !op->rip_rel) {
            hit = op;
            break;
        }
    }
    if (!hit) {
        return true;
    }
    int abits = mem_addr_bits(a, hit);
    if (!want_addr_prefix(a, abits)) {
        return true;
    }
    /* 32 位地址在 16 位模式下就是 0x67，8086/286 没有这个前缀。
     * 64 位地址在 16 位模式已在解析层拒绝，走不到这里。 */
    if (width_needs_i386(a, abits / 8)) {
        diag_error_c_at("AS230", a->file, hit->line, hit->col,
                        "32-bit addressing requires 80386 or later");
        return false;
    }
    put8(b, 0x67);
    return true;
}

