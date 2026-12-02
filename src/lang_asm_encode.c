#include "lang_asm_internal.h"

/* lang_asm_encode.c: 统一模式引擎：操作数匹配、形式选择与基础编码原语。 */


/* 地址尺寸（bit）由操作数决定，模式只提供默认值（ADR-0023 D1）：
 * 有基址取基址宽度、无基址取变址宽度（VSIB 的向量变址不参与）、
 * 都没有则取模式默认（bits 16 → 16，bits 32 → 32，bits 64 → 64）。 */
static int mode_addr_bits(const Asm *a) {
    return a->bits == 16 ? 16 : (a->bits == 32 ? 32 : 64);
}

static int mem_addr_bits(const Asm *a, const Operand *m) {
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
                            &sec_idx, acc, m->rip_rel, &me->reloc_wrt)) {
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
static bool resolve_rip_fixes(Asm *a, SBuf *b, int pfx_len) {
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
                            &sec_idx, fx->acc, true, &wrt)) {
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


/* ================================================================
 * 指令模式引擎（tools/insns.dat 驱动）
 *
 * 模式数据由生成的 lang_insn_tables.h 提供。引擎按声明顺序尝试助记
 * 符的各形式，第一条完全匹配者胜出；全部失败时报告匹配进展最深的
 * 形式的失败原因。
 * ================================================================ */

/* 单个操作数的匹配结果。 */
#define MATCH_OK 0

#define MATCH_KIND 1        /* 操作数种类/类型不符 */

#define MATCH_WIDTH 2       /* 向量宽度或内存显式宽度不符 */

#define MATCH_NEED_SIZE 3   /* 内存操作数缺少必需的显式宽度 */


/* gpr 族类型词匹配（kind=OPK_GPATH）。语义由 InsnOpDesc 驱动：
 * 新增类型词只需在生成器词汇表中登记，本函数无需改动。 */
static int match_gpr_desc(const Operand *op, const InsnOpDesc *d, int *gw) {
    if (op->kind == OP_MEM) {
        /* VSIB 变址只属于 gather/scatter 的专用类型词；GPR 形式拿到
         * `[ymm0]` 这类操作数会把它当普通 SIB 编出另一个寄存器。 */
        if (op->vsib) {
            return MATCH_KIND;
        }
        /* gpr 族的内存操作数没有远指针形式：写了 far 的写法由
         * emit_insn_form 统一拒绝（那里能给出一句准确的文案，
         * 在匹配阶段拒绝只会退化成「操作数必须是 al」这类噪声）。 */
        if (d->flags & OPF_REG_ONLY) {
            return MATCH_KIND;
        }
        if (op->width == 0) {
            if ((d->flags & OPF_MEM_REQ) || (d->flags & OPF_FIXED_SRC)) {
                return MATCH_NEED_SIZE;
            }
            /* 宽度由形式唯一确定的类型词（`r8/m8`）：把声明的宽度补进
             * 共享宽度。不补的话发射阶段 width == 0，`setz [rax]` 会报
             * `operand size required`——与 `setz al` 的寄存器分支不一致。
             * 现有 GPATH 类型词的 mem_w 全是 0，所以这一支只服务新词。 */
            if (d->mem_w > 0) {
                *gw = d->mem_w;
            }
            return MATCH_OK;
        }
        if (op->width != 1 && op->width != 2 && op->width != 4 &&
            op->width != 8) {
            return MATCH_WIDTH;
        }
        if (d->reg_w && op->width != d->reg_w) {
            return MATCH_WIDTH;
        }
        if (!d->reg_w && (d->flags & OPF_NO_BYTE) && op->width == 1) {
            return MATCH_WIDTH;
        }
        if (!(d->flags & OPF_FIXED_SRC)) {
            if (*gw && *gw != op->width) {
                return MATCH_WIDTH;
            }
            *gw = op->width;
        }
        return MATCH_OK;
    }
    if (op->kind == OP_REG) {
        if ((d->flags & OPF_MEM_ONLY) || !reg_is_gpr(op->reg)) {
            return MATCH_KIND;
        }
        int w = op->reg->width;
        if (d->reg_w) {
            if (w != d->reg_w) {
                return MATCH_WIDTH;
            }
        } else if ((d->flags & OPF_NO_BYTE) && w == 1) {
            return MATCH_WIDTH;
        }
        if (!(d->flags & OPF_FIXED_SRC)) {
            if (*gw && *gw != w) {
                return MATCH_WIDTH;
            }
            *gw = w;
        }
        return MATCH_OK;
    }
    return MATCH_KIND;
}


/* 寄存器/内存类型词匹配（kind=OPK_VPATH）：向量族与 r 族共用。 */
static int match_vpath_desc(const Operand *op, const InsnOpDesc *d, int *vw,
                            int *gw) {
    if (op->kind == OP_MEM) {
        /* 广播词（m32bcst/m64bcst）与 {1toN} 装饰符互为前提：
         * 装饰过的内存不匹配普通向量词，广播词不匹配裸内存。 */
        if ((op->bcst != 0) != ((d->flags & OPF_BCST) != 0)) {
            return MATCH_KIND;
        }
        /* 远内存词要求源码里写 far：`jmp [bx]` 是近间接跳转（FF /4），
         * 不能静默落到 FF /5 上。反方向（写了 far 却落到普通词）由
         * emit_insn_form 统一拒绝。 */
        if ((d->flags & OPF_FAR) && !op->far) {
            return MATCH_KIND;
        }
        /* VSIB 词与向量变址互为前提：普通内存词不接受 `[rax+xmm2]`，
         * VSIB 词也不接受 `[rax+rbx]` / `[rax]`（NASM 同样拒绝）。 */
        if (d->idx_w) {
            if (!op->vsib || !op->index || op->index->width != d->idx_w) {
                return MATCH_KIND;
            }
        } else if (op->vsib) {
            return MATCH_KIND;
        }
        if (d->mem_w == 0) {
            return MATCH_KIND;
        }
        /* 远内存（OPF_MEM_MODE）：宽度随模式，且显式宽度可覆盖
         * （`far dword [bx]` 在 16 位是 m16:32）。唯一能在这里否掉的是
         * 8 位——远指针没有 byte 形式。模式合法性要 `a->bits`，留给
         * 发射阶段判（ADR-0024 §8.3）。 */
        if (d->flags & OPF_MEM_MODE) {
            return op->width == 1 ? MATCH_WIDTH : MATCH_OK;
        }
        if (d->mem_w == -2) { /* 任意内存宽度 */
            return MATCH_OK;
        }
        /* 远指针装载源（`les`/`lds`，mem_w = -3）：宽度由目的寄存器定，
         * 显式宽度词必须与它一致（ADR-0030 D2）。目的寄存器在前，
         * 匹配到此处时 *gw 已就位。 */
        if (d->mem_w == -3) {
            if (op->width && op->width != 2 && op->width != 4) {
                return MATCH_WIDTH;
            }
            if (op->width && *gw && op->width != *gw) {
                return MATCH_WIDTH;
            }
            return MATCH_OK;
        }
        if (d->mem_w < 0) { /* 随 L：无显式宽度，或共享宽度为 16 时的 16 */
            if (op->width && op->width != 16) {
                return MATCH_WIDTH;
            }
            if (op->width == 16) {
                if (*vw && *vw != 16) {
                    return MATCH_WIDTH;
                }
                *vw = 16;
            }
            return MATCH_OK;
        }
        if ((d->flags & OPF_MEM_REQ) && op->width == 0) {
            return MATCH_NEED_SIZE;
        }
        if (op->width && op->width != d->mem_w) {
            return MATCH_WIDTH;
        }
        /* 固定宽度内存（m8/m16/m32/m64 等）为 GPR 形式提供共享宽度。
         * m16:16（OPF_NOSHARE）是例外：4 字节宽度只做校验，操作数宽度
         * 由另一个操作数（les/lds 的 r16）或 D16 决定。 */
        if (d->flags & OPF_NOSHARE) {
            return MATCH_OK;
        }
        if (*gw && *gw != d->mem_w) {
            return MATCH_WIDTH;
        }
        *gw = d->mem_w;
        return MATCH_OK;
    }
    if (d->reg_w < 0) { /* 仅内存 */
        return MATCH_KIND;
    }
    if (d->flags & OPF_VEC_ANY) {
        /* vzx 族：xmm/ymm/zmm，同一形式内等宽 */
        if (!is_vec_reg_any(op)) {
            return MATCH_KIND;
        }
        if (d->reg_w == 0) {
            if (*vw && op->reg->width != *vw) {
                return MATCH_WIDTH;
            }
            *vw = op->reg->width;
            return MATCH_OK;
        }
        return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
    }
    if (d->flags & OPF_VEC) {
        if (!is_vec_reg(op)) {
            return MATCH_KIND;
        }
        if (d->reg_w == 0) { /* vx 族：共享宽度 */
            if (*vw && op->reg->width != *vw) {
                return MATCH_WIDTH;
            }
            *vw = op->reg->width;
            return MATCH_OK;
        }
        return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
    }
    if (!reg_is_gpr(op->reg)) {
        return MATCH_KIND;
    }
    return op->reg->width == d->reg_w ? MATCH_OK : MATCH_WIDTH;
}


/* 绝对地址内存类型词匹配（kind=OPK_MOFFS）：`mov al, [0x1234]` 走
 * A0–A3，偏移直接跟在操作码后、没有 ModRM。只接受「无基址、无变址、
 * 无 rip 相对」的绝对地址；偏移可以是符号——16 位模式下偏移恒为 2 字节，
 * 第一趟未知按 0、第二趟求真值，两趟长度一致（ADR-0016）。
 * 模式边界由数据行的 B16 承担：`MOFFS` 只有 16 位四条行，
 * `bits != 16` 时它们在匹配阶段已被跳过。 */
static int match_moffs_desc(const Operand *op, const InsnOpDesc *d) {
    if (op->kind != OP_MEM || op->base || op->index || op->vsib ||
        op->rip_rel || !op->disp) {
        return MATCH_KIND;
    }
    if (op->width && op->width != d->mem_w) {
        return MATCH_WIDTH;
    }
    return MATCH_OK;
}


/* 匹配单个操作数与类型词；*vw 为形式内共享的向量宽度（0 表示未定，
 * 由首个向量寄存器确定），*gw 为形式内共享的通用寄存器宽度。
 * 语义全部由 INSN_OP_DESCS（生成于 lang_insn_tables.h）驱动。 */
static int match_insn_op(const Operand *op, int type, int *vw, int *gw) {
    const InsnOpDesc *d = &INSN_OP_DESCS[type];

    switch (d->kind) {
    case OPK_IMM:
        return op->kind == OP_IMM ? MATCH_OK : MATCH_KIND;
    case OPK_ST:
        return op->kind == OP_ST ? MATCH_OK : MATCH_KIND;
    case OPK_ST0:
        return op->kind == OP_ST && op->st == 0 ? MATCH_OK : MATCH_KIND;
    case OPK_FIXREG:
        return op->kind == OP_REG && reg_is_gpr(op->reg) &&
                       op->reg->width == d->reg_w &&
                       op->reg->code == d->reg_code
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_KREG:
        /* 掩码寄存器：宽度 0 的特殊寄存器（k0..k7），可作 ModRM.reg、
         * ModRM.rm 与 VEX.vvvv 源（掩码指令为 VEX 编码）。
         * 必须排除 tmm：tile 寄存器同为宽度 0，但属于另一个编码域。 */
        return op->kind == OP_REG && op->reg && op->reg->width == 0 &&
                       !op->reg->mmx && !op->reg->tmm && op->reg->code <= 7
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_TMM:
        /* tile 寄存器 tmm0..tmm7（AMX，ADR-0159）：宽度 0 且带 tmm 标志，
         * 与 k/mm 同域，只能靠标志区分。 */
        return (op->kind == OP_REG && op->reg && op->reg->tmm) ? MATCH_OK
                                                               : MATCH_KIND;
    case OPK_MMX:
        /* MMX 寄存器 mm0..mm7：宽度 0 但带 mmx 标志（与 k 同域，必须靠
         * 标志区分）。mm/m64 允许 64 位内存，其余形式只收寄存器。 */
        if (op->kind == OP_REG) {
            return op->reg && op->reg->mmx ? MATCH_OK : MATCH_KIND;
        }
        if (op->kind == OP_MEM && d->mem_w > 0) {
            if (op->width && op->width != d->mem_w) {
                return MATCH_WIDTH;
            }
            return MATCH_OK;
        }
        return MATCH_KIND;
    case OPK_SREG:
        /* 段寄存器：宽度同为 2，但要靠 sreg 标志与通用寄存器区分。
         * 段寄存器固有 16 位宽度，因此参与形式内的共享宽度——否则
         * `mov ax, es` / `mov word [bx], es` 会因另一操作数不提供宽度
         * 而落到「operand size required」。
         * 但它是**回填**而不是**强制**：`8C` 方向的写出宽度由 r/m 决定
         * （`mov eax, es` = `8C C0`、`mov rax, es` = `48 8C C0`），另一
         * 操作数已经给了宽度时就按它来——判 `!= 2` 会把这些写法误判成
         * 宽度冲突。内存目的不靠这里约束：`8C` 的 m 侧恒为 `m16`
         * （TC-068 硬件实测，三种前缀都只写 2 字节），`dword` / `qword`
         * 标注由类型词的 `mem_w` 在匹配阶段挡掉。 */
        if (op->kind != OP_REG || !op->reg || !op->reg->sreg) {
            return MATCH_KIND;
        }
        if (!*gw) {
            *gw = 2;
        }
        return MATCH_OK;
    case OPK_SFIX:
        return op->kind == OP_REG && op->reg && op->reg->sreg &&
                       op->reg->code == d->reg_code
                   ? MATCH_OK
                   : MATCH_KIND;
    case OPK_FARPTR:
        /* 远指针立即数（seg:off）只匹配 ptr1616，普通立即数也不匹配
         * 它——两种操作数在语法层就是不同种类。 */
        return op->kind == OP_FARPTR ? MATCH_OK : MATCH_KIND;
    case OPK_MOFFS:
        return match_moffs_desc(op, d);
    /* 控制/调试/测试寄存器（ADR-0022）：只认各自那一族的寄存器名，
     * 且**不碰共享宽度**（`gw`）——它们的宽度由指令隐含（16/32 位模式即 32 位、
     * 长模式即 64 位），操作数宽度只能来自 GPR 侧。 */
    case OPK_CREG:
        return (op->kind == OP_REG && op->reg && op->reg->creg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_DREG:
        return (op->kind == OP_REG && op->reg && op->reg->dreg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_TREG:
        return (op->kind == OP_REG && op->reg && op->reg->treg) ? MATCH_OK
                                                                : MATCH_KIND;
    case OPK_GPATH:
        return match_gpr_desc(op, d, gw);
    default:
        return match_vpath_desc(op, d, vw, gw);
    }
}


/* x87 形式：可选 WAIT 前缀 + 转义字节 + ModRM。
 * /m（x87mode=0）以组号作 ModRM.reg、内存操作数作 rm；
 * +st（x87mode=1）以 <基字节>+st(i).code 直接构成 ModRM。 */
static bool emit_x87_form(Asm *a, SBuf *b, const InsnForm *f,
                          OperandList *ol, int line, int col) {
    if (f->x87mode == 1) {
        unsigned idx = 0;
        for (unsigned i = 0; i < f->nops; i++) {
            if (f->ops[i] == INSN_OP_ST) {
                idx = ol->ops[i].st;
                break;
            }
        }
        if (f->wait) {
            put8(b, 0x9B);
        }
        put8(b, f->esc);
        put8(b, (unsigned)(f->opc + idx));
        return true;
    }

    const Operand *m = &ol->ops[0];
    MemEnc         me;
    bool           use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me, 0, op_access(a, m))) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, f->opc, m, use_me ? &me : NULL, NULL, 0, line, col,
                   &rex, &need)) {
        return false;
    }
    if (f->wait) {
        put8(b, 0x9B);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, f->esc);
    return emit_modrm(a, b, m, f->opc, use_me ? &me : NULL, line, col);
}


/* 立即数后缀编码（与生成器 tools/gen_insn_tables.py 的 IMM_CODES 一致）。
 * ibs=符号扩展 imm8 短形式；n1=隐式 1，操作数写 1 但不发射立即数字节
 * （8086 的 D0/D1 移位，见 ADR-0010）。 */
#define IMM_IBS 3

#define IMM_IZ  7

#define IMM_N1  9

/* 零扩展的 32 位立即数（ADR-0032 D1）：4 字节、不做符号扩展、不发
 * REX.W。只有 `mov gpr64,imm` 的 `B8+r id` 用它——写 32 位目的寄存器，
 * 硬件零扩展进 r64，于是 0..0xFFFFFFFF 的常量比符号扩展形式短 1–5 字节。 */
#define IMM_IDZ 10


/* 通用寄存器形式：宽度由操作数共享推导。宽度 2 发射 0x66（N66 形式
 * 除外），宽度 8 发射 REX.W；D64（push/pop 等默认 64 位形式）不发射
 * REX.W，并在缺少显式宽度时按 64 位处理。 */
static bool emit_gpr_form(Asm *a, SBuf *b, const InsnDef *d,
                          const InsnForm *f, OperandList *ol, int gw, int line,
                          int col) {
    int imm_idx = -1, rm_idx = -1, reg_idx = -1, opc_idx = -1;
    int last = (int)f->nops - 1;

    if (f->imm) {
        imm_idx = (int)f->nops - 1;
        last--;
    }
    /* 末尾的 cl（shld/shrd 的 0F A5/0F AD）与立即数一样不进 ModRM：
     * 它是寄存器源，但编码上没有字段——生成器的 /s 校验早就按
     * 「跳过 imm/cl」定下 reg_idx 契约（gen_insn_tables.py），发射端
     * 必须一致，否则 /s 会把 cl 当成 reg 字段（code=1）编出错的 ModRM。 */
    if (last >= 0 && (int)f->ops[last] == (int)INSN_OP_CL) {
        last--;
    }
    if (f->modrm == 1) { /* /r */
        reg_idx = 0;
        rm_idx = last;
    } else if (f->modrm == 3) { /* /s */
        rm_idx = 0;
        reg_idx = last;
    } else if (f->modrm == 2) { /* /N：rm 恒为第一操作数 */
        rm_idx = 0;
    }

    int width = gw;
    /* `8C` 的寄存器目的宽度由 r/m 侧决定，段寄存器只「回填、不覆盖」共享
     * 宽度（`OPK_SREG` 在 gw 已有时不写 2）。共享宽度最终由段寄存器给出 2 时
     * 要在这里改成 r/m 的类型词宽度：`mov eax, es` 是 4（不发 66）、
     * `mov rax, es` 是 8（发 REX.W）。`8E` 方向不受影响——它的 r/m 侧
     * 是源，位宽不改变编码，宽度仍取 2（`N66` 不发 66）。
     * 内存目的（modrm != 3）不走这里：`8C` 的 m 侧恒 m16，宽度 2 就是真值
     * （TC-068 硬件实测三种前缀都只写 2 字节）。
     * 判据取「reg 侧是段寄存器且 rm 侧的类型词自带宽度」，不做助记符特判。 */
    if (f->modrm == 3 && reg_idx >= 0 && rm_idx >= 0 &&
        INSN_OP_DESCS[f->ops[reg_idx]].kind == OPK_SREG) {
        const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[rm_idx]];
        if (rd->kind == 0 && rd->reg_w > 0 && rd->mem_w > 0) {
            width = rd->reg_w;
        }
    }
    if (width == 0 && f->modrm == 5) {
        /* /f：操作码完全固定、没有 ModRM，操作数只参与匹配。操作数宽度
         * 由固定寄存器操作数给出（al=1、ax=2），只用于宽度校验与
         * 「16 位模式不接受 32/64 位操作数」的判断。 */
        for (unsigned i = 0; i < f->nops; i++) {
            if (ol->ops[i].kind == OP_REG && ol->ops[i].reg &&
                reg_is_gpr(ol->ops[i].reg)) {
                width = ol->ops[i].reg->width;
                break;
            }
        }
    }
    /* 远内存（OPF_MEM_MODE，`jmp far [mem]` 一类）：显式宽度优先，
     * 缺省取模式默认（bits 16 → m16:16、bits 32 → m16:32、
     * bits 64 → m16:64）。显式宽度的合法性按模式判：`qword` 只在
     * 64 位模式、`word` 不在 64 位模式（SDM：长模式只有 m16:32 与
     * m16:64；`far dword` 在长模式发无 REX.W 的 FF /5，与 NASM 3.02
     * 一致）——ADR-0024 §8.3。 */
    if (width == 0) {
        for (unsigned i = 0; i < f->nops; i++) {
            if (!(INSN_OP_DESCS[f->ops[i]].flags & OPF_MEM_MODE)) {
                continue;
            }
            const Operand *m = &ol->ops[i];
            int w = (m->kind == OP_MEM && m->width)
                        ? m->width
                        : (a->bits == 16 ? 2 : (a->bits == 32 ? 4 : 8));
            if (w == 2 && a->bits == 64) {
                diag_error_c_at("AS196", a->file, m->line, m->col,
                                "far pointer operand 'word' is not available "
                                "in 64-bit mode");
                return false;
            }
            if (w == 8 && a->bits != 64) {
                diag_error_c_at("AS197", a->file, m->line, m->col,
                                "far pointer operand 'qword' requires 64-bit "
                                "mode");
                return false;
            }
            width = w;
            break;
        }
    }
    if (width == 0 && f->d64) {
        width = 8;
    }
    /* D16：操作数宽度不由操作数给出（`m16` 的裸内存形式）。
     * NASM 方言取**模式默认宽度**（`bits 16/32/64` → 2/4/8）：`push [eax]`
     * 在 32 位下推 dword（NASM 出 `FF 30`），不是 tatum 方言的 16 位。 */
    if (width == 0 && f->d16) {
        width = a->nasm ? (a->bits == 16 ? 2 : (a->bits == 32 ? 4 : 8)) : 2;
    }
    /* iz：立即数宽度本身就是模式默认（`push imm` 的 `68` /n 形式没有
     * 操作数可供推导宽度）。按模式补上，`iz` 的 len/bits 随之正确——
     * bits 16 发 2 字节、bits 32/64 发 4 字节符号扩展（ADR-0025 D3）。 */
    if (width == 0 && f->imm == 7) {
        width = imm_target_width(a, 0);
    }
    if (width == 0 && ((f->modrm != 0 && f->modrm != 5) || f->imm == 7 ||
                       f->imm == 8)) {
        if (a->nasm) {
            /* NASM 方言：歧义尺寸按 **byte**（NASM 3.02 实测：`mov [eax],1`
             * → `C6 00 01`、`add [eax],1` → `80 00 01`、`inc [eax]` →
             * `FE 00`）。模式默认的 form（push/call/jmp）已在上面的 d16/
             * d64 分支取过宽度，不会落到这里。 */
            width = 1;
        } else {
            diag_error_c_at("AS198", a->file, line, col,
                            "operand size required for '%s' (add byte/word/dword/"
                            "qword)",
                            d->mn);
            return false;
        }
    }
    /* 64 位操作数在 16 位模式没有编码路径；32 位操作数由 0x66 承载
     * （ADR-0020 D2），宽度本身不再在这里拦。 */
    if (a->bits != 64 && width == 8) {
        diag_error_c_at("AS185", a->file, line, col,
                        "64-bit operand is not available in %d-bit mode",
                        a->bits);
        return false;
    }
    /* 32 位操作数是 80386 起才有的能力：`0x66` 在 8086/286 上根本不是
     * 前缀，静默发出去就是错码（判据见 width_needs_i386）。 */
    if (width_needs_i386(a, width)) {
        diag_error_c_at("AS179", a->file, line, col,
                        "32-bit operand of '%s' requires 80386 or later",
                        d->mn);
        return false;
    }

    /* elf64：mov r64, sym 强制 movabs（REX.W+B8+rd+imm64），
     * 不用 C7 imm32sx；两趟长度一致（10 字节）。内存目的操作数不满足
     * “r64” 条件，落到下方立即数符号检查（D7 报错）。 */
    if (lang_fmt_is_obj(a->format) && f->imm == 7 && width == 8 &&
        ol->ops[0].kind == OP_REG && strcasecmp(d->mn, "mov") == 0 &&
        !ol->ops[imm_idx].strict &&
        ol->ops[imm_idx].kind == OP_IMM &&
        expr_has_symbol(a, ol->ops[imm_idx].imm)) {
        const RegDef *r = ol->ops[0].reg;
        /* ADR-0180 D2：REX2 只换前缀，B8+rd 与 8 字节字段/重定位不变。
         * payload 的 W=1（写 64 位目的），B3/B4 取寄存器号 bit3/bit4。 */
        if (a->enc_rex2 || r->code >= 16) {
            if (!f->r2ok) {
                diag_error_c_at("AS269", a->file, line, col,
                                "register use requires an APX REX2 form of '%s'",
                                d->mn);
                return false;
            }
            unsigned payload = 0x08;
            if (r->code & 8) {
                payload |= 0x01;
            }
            if (r->code & 16) {
                payload |= 0x10;
            }
            put8(b, 0xD5);
            put8(b, payload);
        } else {
            put8(b, (unsigned)(0x48 | ((r->code & 8) ? 1 : 0)));
        }
        put8(b, (unsigned)(0xB8 | (r->code & 7)));
        if (a->pass == 2) {
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[imm_idx].imm, &field, &has_reloc,
                            &name, &sec_idx, REF_ACC_ADDR, false, &wrt)) {
                return false;
            }
            uint32_t rtype   = LANG_R_X86_64_64;
            int64_t  raddend = field;
            if (wrt) {
                /* 64 位字段口径（ADR-0092 D2–D5）：`..gotpc`/`..plt` 只有
                 * 32 位字段语义，在此一律拒绝；`..gotoff`/`..got`/`..sym`
                 * 走 8 字节重定位。 */
                if (!wrt_field(a, wrt, false, 8, false, field, 0, &rtype,
                               &field, &raddend, ol->ops[imm_idx].line,
                               ol->ops[imm_idx].col)) {
                    return false;
                }
            }
            if (has_reloc) {
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               rtype, name, sec_idx, raddend, line, col)) {
                    return false;
                }
            }
            put_le(b, (uint64_t)field, 8);
        } else {
            put_le(b, 0, 8);
        }
        return true;
    }

    int            reg_field = 0;
    const Operand *rmop = NULL;
    if (f->modrm == 1 || f->modrm == 3) {
        reg_field = ol->ops[reg_idx].reg->code;
        rmop = &ol->ops[rm_idx];
    } else if (f->modrm == 2) {
        reg_field = f->ext & 7;
        rmop = &ol->ops[rm_idx];
    } else if (f->modrm == 4) { /* /o：寄存器在操作码低 3 位 */
        /* 寄存器号来自**声明为 gpr 族**的那个操作数，不是恒取 ops[0]：
         * `xchg ax, gpr16` 的 ax 是固定寄存器（OPK_FIXREG），编码的是
         * 另一个操作数。单操作数 /o 形式（push/bswap/mov imm）不变。 */
        for (unsigned i = 0; i < f->nops; i++) {
            if (INSN_OP_DESCS[f->ops[i]].kind == OPK_GPATH) {
                opc_idx = (int)i;
                break;
            }
        }
        rmop = &ol->ops[opc_idx];
    } else if (f->modrm == 5) { /* /f：操作码固定，无 ModRM */
        rmop = NULL;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rmop && rmop->kind == OP_MEM && !rmop->rip_rel) {
        if (!mem_analyze(a, rmop, &me, 0, op_access(a, rmop))) {
            return false;
        }
        use_me = true;
    }

    int  rex = 0;
    bool need = false;
    /* ADR-0177 D5：`{rex2}` 或 EGPR（r16–r31）时把 REX 前缀换成 APX REX2
     * （`D5 payload`）。匹配阶段已只放行 R2OK 形式，这里再复查一次，
     * 保证任何未来新增路径都不会把 EGPR 静默截成 r8。 */
    bool egpr = false;
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && reg_is_gpr(op->reg) &&
            op->reg->code >= 16) {
            egpr = true;
        }
        /* ADR-0184 D3：内存基址/变址里的 EGPR 同样走 REX2（B4/X4）。 */
        if (op->kind == OP_MEM) {
            const RegDef *cand[2] = {op->base, op->index};
            for (int j = 0; j < 2; j++) {
                if (cand[j] && reg_is_gpr(cand[j]) &&
                    cand[j]->code >= 16) {
                    egpr = true;
                }
            }
        }
    }
    bool rex2 = a->enc_rex2 || egpr;
    if (rex2) {
        if (!f->r2ok) {
            diag_error_c_at("AS269", a->file, line, col,
                            "register use requires an APX REX2 form of '%s'",
                            d->mn);
            return false;
        }
        if (a->bits != 64) {
            diag_error_c_at("AS270", a->file, line, col,
                            "'{rex2}' requires 64-bit mode");
            return false;
        }
        /* REX2 与 REX 一样会夺走 ah/ch/dh/bh；即使没有 W/R/X/B 位也必须
         * 报错，不能发出语义已变的字节（ADR-0177 D5）。 */
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind == OP_REG && op->reg && op->reg->high8) {
                diag_error_c_at("AS166", a->file, line, col,
                                "high-byte register '%s' cannot be used with "
                                "a REX prefix",
                                op->reg->name);
                return false;
            }
        }
    }
    /* REX.W 由操作数宽度给，但 idz 例外：它写的是**32 位目的寄存器**，
     * REX.W 一旦发出语义就变成「64 位目的 + 4 字节符号扩展立即数」
     * （ADR-0032 D1）。REX.B 仍按寄存器号发，`mov r8, 1` = `41 B8 …`。 */
    if (!build_rex(a, width == 8 && !f->d64 && f->imm != IMM_IDZ, reg_field,
                   rmop, use_me ? &me : NULL, ol->ops, (int)ol->n, line, col,
                   &rex, &need)) {
        return false;
    }

    /* 操作数尺寸前缀（ADR-0020 D1）：宽度不等于本模式默认尺寸时发
     * 0x66。N66 是描述符类指令的「宽度 2 也不发」豁免，语义见 ADR-0018。
     * REX2 与 REX 的先后也按 NASM：66 在 D5 之前（ADR-0177 §2）。 */
    if (!f->no66 && want_size_prefix(a, width)) {
        put8(b, 0x66);
    }
    if (rex2) {
        unsigned payload = 0;
        if (width == 8 && !f->d64 && f->imm != IMM_IDZ) {
            payload |= 0x08; /* W */
        }
        if (f->map != 0) {
            payload |= 0x80; /* M0：0F 映射（本批仅 add 的 map0，防御） */
        }
        if ((f->modrm == 1 || f->modrm == 3) && (reg_field & 8)) {
            payload |= 0x04; /* R3 */
        }
        if ((f->modrm == 1 || f->modrm == 3) && (reg_field & 16)) {
            payload |= 0x40; /* R4 */
        }
        if (rmop && rmop->kind == OP_REG && rmop->reg) {
            if (rmop->reg->code & 8) {
                payload |= 0x01; /* B3 */
            }
            if (rmop->reg->code & 16) {
                payload |= 0x10; /* B4 */
            }
        } else if (use_me) {
            /* 低 3 位在 ModRM/SIB，bit3/bit4 分别进 B3/X3 与 B4/X4
             * （ADR-0184 D2）。不能用 me.rex_b/rex_x：它们只表示
             * code >= 8，对 r16–r31 会把 bit3 误置成 1。 */
            const RegDef *mb = rmop ? rmop->base : NULL;
            const RegDef *mx = rmop ? rmop->index : NULL;
            if (mb && (mb->code & 8)) {
                payload |= 0x01; /* B3 */
            }
            if (mx && (mx->code & 8)) {
                payload |= 0x02; /* X3 */
            }
            if (mb && (mb->code & 16)) {
                payload |= 0x10; /* B4 */
            }
            if (mx && (mx->code & 16)) {
                payload |= 0x20; /* X4 */
            }
        }
        put8(b, 0xD5);
        put8(b, payload);
    } else if (need) {
        put8(b, (unsigned)rex);
    }
    if (f->map == 1 && !rex2) {
        put8(b, 0x0F);
    }
    unsigned opc = f->opc;
    if (f->modrm == 4) {
        opc = (opc & ~7u) | (unsigned)(ol->ops[opc_idx].reg->code & 7);
    }
    put8(b, opc);

    if (f->modrm == 1 || f->modrm == 2 || f->modrm == 3) {
        if (!emit_modrm(a, b, rmop, reg_field, use_me ? &me : NULL, line,
                        col)) {
            return false;
        }
    }

    /* n1（隐式 1）：末尾操作数已经参与匹配与可选性判定，但它没有
     * 立即数字节——D0/D1 的操作码本身就是「移位 1 位」。 */
    if (f->imm && f->imm != IMM_N1) {
        const Operand *iop = &ol->ops[imm_idx];
        bool sym_imm = lang_fmt_is_obj(a->format) && iop->kind == OP_IMM &&
                       expr_has_symbol(a, iop->imm);
        if (sym_imm) {
            /* 仅 mov r64（B8 io）与 mov r32（B8 id）允许符号立即数，
             * 产生绝对重定位；其余指令一律拒绝（D7）。 */
            bool is_mov = strcasecmp(d->mn, "mov") == 0 ||
                          strcasecmp(d->mn, "movabs") == 0;
            bool allowed = is_mov && ((width == 8 && f->imm == 8) ||
                                      (width == 4 && f->imm == 5));
            if (!allowed) {
                diag_error_c_at("AS199", a->file, iop->line, iop->col,
                                "symbol reference is not allowed in the "
                                "immediate operand of '%s'",
                                d->mn);
                return false;
            }
            int len = width == 8 ? 8 : 4;
            if (a->pass == 2) {
                int64_t     field = 0;
                bool        has_reloc = false;
                const char *name = NULL;
                const char *wrt = NULL;
                int         sec_idx = -1;
                if (!eval_write(a, iop->imm, &field, &has_reloc, &name,
                                &sec_idx, REF_ACC_ADDR, false, &wrt)) {
                    return false;
                }
                uint32_t off = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
                if (has_reloc && wrt) {
                    /* `wrt` 立即数（ADR-0090 D3、ADR-0092 D2–D6）：宽度由
                     * 指令形式决定，合法性统一交给 wrt_field。 */
                    uint32_t type   = 0;
                    int64_t  addend = 0;
                    if (!wrt_field(a, wrt, false, width, false, field, off,
                                   &type, &field, &addend, iop->line,
                                   iop->col)) {
                        return false;
                    }
                    if (!reloc_add(a, a->cur, off, type, name, sec_idx, addend,
                                   iop->line, iop->col)) {
                        return false;
                    }
                } else if (has_reloc) {
                    if (!reloc_add(a, a->cur, off,
                                   width == 8 ? LANG_R_X86_64_64
                                              : LANG_R_X86_64_32,
                                   name, sec_idx, field, iop->line,
                                   iop->col)) {
                        return false;
                    }
                } else if (!check_value(a, field, width * 8, false,
                                        iop->line, iop->col, d->mn)) {
                    /* 同节差消解为常量：与纯常量路径一样保持值域检查 */
                    return false;
                }
                put_le(b, (uint64_t)field, (unsigned)len);
            } else {
                put_le(b, 0, (unsigned)len);
            }
            return true;
        }
        int64_t        v;
        if (!eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR)) {
            return false;
        }
        /* 与 insn_imm_selectable 的 ADR-0031 D2 判据同源：64 位操作数的
         * 32 位立即数字段是符号扩展写入的，值必须能从 int32 往返。含符号
         * 引用的立即数在匹配阶段不判（值未知），由这里兜底。 */
        if (width == 8 && (f->imm == 5 || f->imm == 6 || f->imm == 7) &&
            (int64_t)(int32_t)v != v) {
            diag_error_c_at("AS200", a->file, iop->line, iop->col,
                            "value %" PRId64
                            " out of range for '%s': a 64-bit operand takes a "
                            "sign-extended 32-bit immediate",
                            v, d->mn);
            return false;
        }
        int  len = 0, bits = 0;
        bool sgn = false;
        bool skip_check = false;
        switch (f->imm) {
        case 1: /* ib */
            len = 1;
            bits = 8;
            break;
        case 2: /* ibu：1 字节且非负（移位计数） */
            len = 1;
            bits = 8;
            if (a->pass == 2 && v < 0) {
                diag_error_c_at("AS201", a->file, iop->line, iop->col,
                                "shift count %" PRId64 " out of range", v);
                return false;
            }
            break;
        case 3: /* ibs：符号扩展 imm8 短形式（83 /N、6A、6B） */
            len = 1;
            /* 值域不是 -128..127，而是「imm8 符号扩展可还原」（ADR-0025
             * D2）；判据与 insn_imm_selectable 同源，两趟结论一致。 */
            if (!imm8_ext_fits(v, imm_target_width(a, width))) {
                diag_error_c_at("AS023", a->file, iop->line, iop->col,
                                "value %" PRId64 " out of range for %s", v,
                                d->mn);
                return false;
            }
            skip_check = true;
            break;
        case 4: /* iw */
            len = 2;
            bits = 16;
            break;
        case 5: /* id */
            len = 4;
            bits = 32;
            break;
        case 6: /* is：有符号 32 位 */
            len = 4;
            bits = 32;
            sgn = true;
            break;
        case 7: /* iz：随操作数宽度（16 位或 32 位） */
            len = width == 2 ? 2 : 4;
            bits = width == 2 ? 16 : (width == 8 ? 32 : width * 8);
            /* 按位模式写入的字段：`0xFFFFFFFF` 与 `-1` 是同一串字节，
             * 长模式的 `68 imm32` 同样如此（ADR-0025 D3）。原先只有
             * width == 8 时放宽，`push 0x80000000` 因此被拒。 */
            sgn = false;
            break;
        case IMM_IDZ: /* idz：32 位字段、零扩展写入 32 位目的寄存器 */
            len = 4;
            bits = 32;
            sgn = false;
            break;
        default: /* io：操作数宽度（1/2/4/8 字节） */
            len = width;
            bits = width * 8;
            break;
        }
        if (!skip_check &&
            !check_value(a, v, bits, sgn, iop->line, iop->col, d->mn)) {
            return false;
        }
        put_le(b, (uint64_t)v, (unsigned)len);
    }
    return true;
}

static bool emit_branch_form(Asm *a, SBuf *b, const InsnForm *f,
                             const InsnDef *d, OperandList *ol, int line,
                             int col) {
    bool is_call = f->br == 3;
    /* 只有 rel8 形式的分支：jcxz/loop 一族，以及代码写了 `short` 的
     * jmp/jcc。两者都不参与松弛、布局恒为 2 字节。 */
    bool short_only = f->br == 4 || (!is_call && ol->ops[0].br_dist == 1);
    /* `near` 是编码强制：锁定近分支形式，既不松弛也不记录。 */
    bool near_only = !is_call && (ol->ops[0].br_dist == 2);
    /* ia：指令级地址尺寸（ADR-0024 D5）。`E3` 数哪个计数寄存器由地址
     * 尺寸决定，与模式默认值不一致时要发 0x67（`bits 32` 的 `jcxz` =
     * `67 E3`）。这类形式没有内存操作数，语句级的 emit_addr_prefix
     * 恒不发 0x67，两处不会撞车；前缀写在操作码之前，与前缀组序一致。 */
    if (f->ia && f->ia != mode_addr_bits(a)) {
        /* 64 位模式只有 64 与 32 两种地址尺寸，`67 E3` 在那里是 jecxz；
         * 16 位之外的 `jrcxz` 同样无法用 0x67 拼出来。 */
        if (f->ia == 16 && a->bits == 64) {
            diag_error_c_at("AS202", a->file, line, col,
                            "instruction '%s' is not available in 64-bit mode",
                            d->mn);
            return false;
        }
        if (f->ia == 64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        put8(b, 0x67);
    }
    /* ASM86 相位布局（ADR-0162 D3，仅 --compat asm86）：前向普通 `JMP`
     * 在第一趟固定占 3 字节；第二趟同 PROC 段内可缩成 `EB rel8 90`，跨
     * PROC 则用 `E9 rel16`。`branch_near` 的 3 专门表示这个相位槽（0/1/2
     * 仍是默认松弛的长度）。显式 `SHORT`/`NEAR` 不参与。 */
    const char *phase_name = NULL;
    bool        phase_force = false;
    /* 只对**普通**前向 `JMP` 做相位补长：显式 `SHORT`/`NEAR` 是源程序的
     * 明确要求，原 ROM 里 `JMP SHORT` 始终 2 字节、不补 `nop`。目标已经
     * 以标签或 EQU 的形式定义过时，第一趟就已知距离，不进入相位表。 */
    if (a->compat_asm86 && f->br == 1 && ol->ops[0].br_dist == 0 &&
        ol->ops[0].imm && ol->ops[0].imm->kind == LANG_EXPR_IDENT) {
        const char *nm = ol->ops[0].imm->u.text;
        int64_t     cv;
        if (asm86_epoch_find(a, nm) < 0 && !asm_equ_find(a, nm, &cv)) {
            phase_name = nm;
            phase_force = (a->pass == 1);
        }
    }
    int  bmode = (!is_call && a->branch_near) ? a->branch_near[a->cur_index] : 0;
    bool phase_slot = phase_force || bmode == 3;

    /* 布局模式：0 = rel8，1 = 近分支（rel16/rel32），2 = 展开
     * （`7x 03 E9 <rel16>`，仅 16 位模式且目标 cpu 无 386），
     * 3 = ASM86 相位槽（3 字节，第二趟再定形）。 */
    int mode = 1;
    if (phase_slot) {
        mode = 3;
    } else if (short_only) {
        mode = 0; /* 不参与松弛，布局恒为 2 字节 */
    } else if (near_only) {
        mode = 1; /* `near` 强制近分支，跳过松弛表 */
    } else if (!is_call && a->branch_near) {
        mode = a->branch_near[a->cur_index];
        if (mode == 2 && (a->bits != 16 || f->br != 2)) {
            /* 松弛只在「16 位模式 + 条件分支 + cpu 缺 i386」时选展开；
             * 其它组合真出现就退回近分支（`jmp` 的 rel16 是 8086 原生
             * 编码，没有展开形态）。 */
            mode = 1;
        }
    } else if (f->br == 2 && !cpu_has(a, CPU_FEAT_I386)) {
        /* 关掉松弛解析（--branch-relax none）时 jcc 只能走 386 的
         * `0F 8x`，在 8086/286 上是非法字节——宁可报错也不能静默产错码。 */
        diag_error_c_at("AS204", a->file, line, col,
                        "conditional branch on cpu '%s' needs branch relaxation: "
                        "'0F 8x' (Jcc rel16) requires 386 or later",
                        a->cpu_name);
        return false;
    }
    /* 近分支/调用的位移宽度随模式：16 位模式为 rel16，其余为 rel32；
     * 相位槽固定是 rel16 宽度（3 字节）。 */
    int rel = (mode == 0) ? 1 : (mode == 3 ? 2 : (a->bits == 16 ? 2 : 4));

    if (is_call) {
        put8(b, f->opc);
    } else if (f->br == 4) {
        /* BR.sjmp 只有一种操作码，登记在 opc（opc2 为 0）。注意判据是
         * f->br 而不是 short_only：`jmp short .l` 也走 rel8，但它的短
         * 操作码在 opc2（EB），用 opc 会发出近形式的 E9/F8+cc。 */
        put8(b, f->opc);
    } else if (mode == 0) {
        put8(b, f->opc2);
    } else if (mode == 2) {
        /* 展开形态：取反条件的短跳越过紧随的 jmp rel16（NASM 同形，
         * `je far` → `75 03 E9 <rel16>`）。短跳操作码与条件码同源，
         * 低位置 1 即取反；03 = E9 + rel16 的长度。 */
        put8(b, (unsigned)(f->opc2 ^ 0x01));
        put8(b, 0x03);
        put8(b, 0xE9);
    } else if (mode == 3) {
        /* ASM86 相位槽：第一趟只占 3 字节（E9 + 2），第二趟定形。 */
        if (a->pass == 1) {
            put8(b, 0xE9);
            put_le(b, 0, 2);
            if (phase_force) {
                if (a->n_phase == a->cap_phase) {
                    size_t ncap = a->cap_phase ? a->cap_phase * 2 : 8;
                    a->phase = (void *)xrealloc(
                        a->phase, ncap * sizeof *a->phase);
                    a->cap_phase = ncap;
                }
                a->phase[a->n_phase].stmt = a->cur_index;
                a->phase[a->n_phase].name =
                    lang_pool_intern(a->pool, phase_name, strlen(phase_name));
                a->phase[a->n_phase].epoch = a->proc_epoch;
                a->n_phase++;
            }
            return true;
        }
        /* 第二趟：目标是已定义的本地标签，先算短跳位移再定形。 */
        int64_t target;
        if (!asm_eval(a, ol->ops[0].imm, &target, REF_ACC_ADDR)) {
            return false;
        }
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        int64_t  short_disp = target - (int64_t)(insn_addr + 2);
        if (value_fits(short_disp, 8, true)) {
            put8(b, f->opc2);
            put_le(b, (uint64_t)short_disp, 1);
            put8(b, 0x90); /* 补足近分支长度，保持第一趟的地址 */
            return true;
        }
        int64_t near_disp = target - (int64_t)(insn_addr + 3);
        if (!value_fits(near_disp, 16, true)) {
            diag_error_c_at("AS205", a->file, line, col,
                            "branch target out of range");
            return false;
        }
        put8(b, f->opc);
        put_le(b, (uint64_t)near_disp, 2);
        return true;
    } else {
        if (f->map == 1) {
            put8(b, 0x0F);
        }
        put8(b, f->opc);
    }

    int64_t disp = 0;
    if (a->pass == 2) {
        bool     has_sym = expr_has_symbol(a, ol->ops[0].imm);
        uint64_t insn_addr = a->org_base + a->secs[a->cur].file_off +
                             a->secs[a->cur].bytes.len;
        /* NASM 方言额外要求：**同节本地标签不产生重定位**，位移当场算出来。
         * tatum 默认方言把本地标签也交给链接器（本地标签同样发 PC32/PLT32），
         * 链接结果一致但 .text 字节不同——与 NASM 逐字节对拍时这是最大的一
         * 类差异。只在本方言内收敛，默认方言行为不动（ADR-0074 D3）。 */
        bool local_target = a->nasm && has_sym &&
                            !expr_refs_extern(a, ol->ops[0].imm);
        if (lang_fmt_is_obj(a->format) && rel == 4 && has_sym && !local_target) {
            /* 引用符号的 near 分支：交给链接器（PLT32，加数 = 字段值
             * − 4）；本地标签同样产生重定位，不在此消解。 */
            int64_t     field = 0;
            bool        has_reloc = false;
            const char *name = NULL;
            const char *wrt = NULL;
            int         sec_idx = -1;
            if (!eval_write(a, ol->ops[0].imm, &field, &has_reloc, &name,
                            &sec_idx, REF_ACC_ADDR, true, &wrt)) {
                return false;
            }
            if (has_reloc && wrt) {
                /* `call/jmp sym wrt ..*`：PC 相对 32 位（ADR-0090 D3、
                 * ADR-0092 D3–D4），加数 = 字段值 − 4；符号要求已在
                 * eval_write 收口。 */
                uint32_t type   = 0;
                int64_t  addend = 0;
                if (!wrt_field(a, wrt, true, 4, false, field, 0, &type, &field,
                               &addend, line, col)) {
                    return false;
                }
                disp = field;
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               type, name, sec_idx, addend, line, col)) {
                    return false;
                }
            } else if (has_reloc) {
                disp = field;
                if (!reloc_add(a, a->cur,
                               (uint32_t)(a->secs[a->cur].bytes.len + b->len),
                               LANG_R_X86_64_PLT32, name, sec_idx, field - 4,
                               line, col)) {
                    return false;
                }
            } else {
                int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
                disp = field - next;
                if (!value_fits(disp, 32, true)) {
                    diag_error_c_at("AS205", a->file, line, col,
                                    "branch target out of range");
                    return false;
                }
            }
        } else {
            int64_t target;
            if (!asm_eval(a, ol->ops[0].imm, &target, REF_ACC_ADDR)) {
                return false;
            }
            int64_t next = (int64_t)insn_addr + (int64_t)b->len + rel;
            disp = target - next;
            if (!value_fits(disp, rel * 8, true)) {
                diag_error_c_at("AS205", a->file, line, col,
                                "branch target out of range");
                return false;
            }
        }
    }
    put_le(b, (uint64_t)disp, rel);

    if (a->pass == 1 && a->collect_branches && !is_call && !short_only &&
        !near_only) {
        if (a->n_branches == a->cap_branches) {
            size_t ncap = a->cap_branches ? a->cap_branches * 2 : 8;
            a->branches = (BranchRec *)xrealloc(
                a->branches, ncap * sizeof *a->branches);
            a->cap_branches = ncap;
        }
        BranchRec *rec = &a->branches[a->n_branches++];
        rec->stmt = a->cur_index;
        rec->cc = f->br == 2 ? (int)(f->opc & 0x0F) : -1;
        rec->target = ol->ops[0].imm;
        ol->ops[0].imm = NULL; /* 所有权转移给 BranchRec */
        rec->sec = a->cur;
        rec->off = a->secs[a->cur].size;
        rec->size = (uint32_t)b->len;
        /* 判据取 cpu 能力而不是数据行的 feature：jcc 的 rel8 与 rel16 是
         * **同一行**的两种形态（BR.jcc:8x:7x），给行标 i386 会把 rel8
         * 也一起挡掉。展开只在 16 位模式下成立（rel16），而且只对条件
         * 分支有意义——`jmp` 的 rel16 是 8086 原生编码（E9），不需要
         * 也不需要「短跳 + jmp」这层。 */
        rec->expand = f->br == 2 && a->bits == 16 &&
                      !cpu_has(a, CPU_FEAT_I386);
    }
    return true;
}


/* 形式的有效向量长度：0 = 128 位，1 = 256 位，2 = 512 位。
 * f->l 固定（如标量形式的 L0）时直接采用，否则按第一个源/目的
 * 向量寄存器宽度推导，推导不出来时按 128 位。发射与 AVX512VL
 * 门控共用本函数，避免两处推导漂移。 */
static int form_ll(const InsnForm *f, const OperandList *ol, int vw) {
    if (f->l != 0xFF) {
        return f->l;
    }
    const Operand *lref = &ol->ops[f->store ? f->nops - 1 - f->ib : 0];
    int w0 = vw ? vw
                : (lref->kind == OP_REG && is_vec_reg_any(lref)
                       ? lref->reg->width
                       : 0);
    return w0 == 64 ? 2 : (w0 == 32 ? 1 : 0);
}


/* 形式是否带 VSIB 内存操作数（gather/scatter）。VSIB 形式的 EVEX.V'
 * 被借去承载索引寄存器 bit4，因此 vvvv 必须是保留值，也没有零合并。 */
static bool form_is_vsib(const InsnForm *f) {
    for (int i = 0; i < (int)f->nops; i++) {
        if (INSN_OP_DESCS[f->ops[i]].idx_w) {
            return true;
        }
    }
    return false;
}


/* 发射形式末尾的立即数操作数：`+ib` 一个 imm8、`+ib2` 两个 imm8
 * （SSE4a 的 EXTRQ/INSERTQ 连续两个立即数）、`+id` 一个 imm32（XOP
 * 的 TBM bextr）。宽度取 f->ibw；多个立即数按操作数书写顺序发出。
 * kind=6 的 APX 算术立即数（ADR-0176）用 f->imm 区分语义：`ibs` 写
 * 1 字节并要求符号扩展可还原；`iz` 按操作数宽度写 2/4 字节。 */
static bool emit_trailing_imm(Asm *a, const InsnForm *f, OperandList *ol,
                              int gw, SBuf *b, const char *mn, int line,
                              int col) {
    if (f->imm == IMM_N1) {
        return true; /* 隐式 1：操作数参与匹配，但没有立即数字节 */
    }
    int first = (int)f->nops - (int)f->ib;
    int w = f->ibw ? (int)f->ibw : 1;
    for (int i = 0; i < (int)f->ib; i++) {
        int64_t         imm;
        const Operand *op = &ol->ops[first + i];
        if (f->imm == IMM_IBS) {
            if (!eval_maybe_symbol(a, op->imm, &imm, REF_ACC_ADDR)) {
                return false;
            }
            if (!imm8_ext_fits(imm, imm_target_width(a, gw))) {
                diag_error_c_at("AS023", a->file, op->line, op->col,
                                "value %" PRId64 " out of range for %s", imm,
                                mn);
                return false;
            }
            put8(b, (unsigned)imm);
            continue;
        }
        if (f->imm == IMM_IZ) {
            int bytes = imm_target_width(a, gw) == 2 ? 2 : 4;
            if (!eval_maybe_symbol(a, op->imm, &imm, REF_ACC_ADDR)) {
                return false;
            }
            if (gw == 8 && (int64_t)(int32_t)imm != imm) {
                diag_error_c_at("AS200", a->file, op->line, op->col,
                                "value %" PRId64 " out of range for '%s': a "
                                "64-bit operand takes a sign-extended 32-bit "
                                "immediate",
                                imm, mn);
                return false;
            }
            if (!check_value(a, imm, bytes == 2 ? 16 : 32, false, op->line,
                             op->col, mn)) {
                return false;
            }
            put_le(b, (uint64_t)imm, (unsigned)bytes);
            continue;
        }
        if (w == 4) {
            if (!xop_imm32_operand(a, op, mn, line, col, &imm)) {
                return false;
            }
        } else if (!sse_imm8_operand(a, op, line, col, &imm)) {
            return false;
        }
        put_le(b, (uint64_t)imm, w);
    }
    return true;
}


/* 发射匹配成功的形式。VEX 角色约定：/r 时 ModRM.reg=第一操作数，
 * /N 时 ModRM.reg=N；/s 时 ModRM.reg=最后一个非立即数操作数、
 * ModRM.rm=第一操作数；/n 时无 ModRM（零操作数形式）。NDS/NDD 时
 * vvvv=第二/第一操作数，NDS3 时 vvvv=第三操作数且 ModRM.rm 前移到
 * 第二操作数（BMI2 的 BZHI/SARX/SHLX/SHRX 形状）；否则 vvvv 为保留值。
 * kind=2 直接发射固定字节序列，kind=3 交由 emit_x87_form，kind=4 交由
 * emit_gpr_form，kind=7 交由 emit_far_form，kind=8 交由 emit_moffs_form。 */
/* 远指针立即跳转（FAR.<opc>）：opcode + off + seg16。
 * 偏移宽度随模式（bits 16 两字节、bits 32 四字节），段恒两字节
 * （ADR-0024 §8.2）。段必须是常量（语法层已拒符号），偏移可以是含符号的
 * 表达式——求值为绝对地址，两趟定长，越界在第二趟报（ADR-0027 D1/D4）。 */
static bool emit_far_form(Asm *a, SBuf *b, const InsnForm *f,
                          const OperandList *ol) {
    const Operand *op = &ol->ops[0];
    /* 源码写法是 <segment>:<offset>，编码顺序是偏移在前、段在后。 */
    LangExpr      *exprs[2] = {op->fp_off, op->fp_seg};
    static const char *const what[2] = {"offset", "segment"};
    const int off_w = a->bits == 16 ? 2 : 4;

    put8(b, f->opc);
    for (int k = 0; k < 2; k++) {
        int64_t v = 0;
        if (!eval_maybe_symbol(a, exprs[k], &v, REF_ACC_ADDR)) {
            return false;
        }
        int bytes = k == 0 ? off_w : 2;
        if (bytes == 2 && (v < 0 || v > 0xFFFF)) {
            diag_error_c_at("AS206", a->file, op->line, op->col,
                            "far pointer %s out of 16-bit range (0..0xFFFF)",
                            what[k]);
            return false;
        }
        if (bytes == 4 && (v < 0 || v > 0xFFFFFFFFLL)) {
            diag_error_c_at("AS207", a->file, op->line, op->col,
                            "far pointer %s out of 32-bit range "
                            "(0..0xFFFFFFFF)",
                            what[k]);
            return false;
        }
        put_le(b, (uint64_t)v, bytes);
    }
    return true;
}


/* 绝对地址内存形式（MOFFS.<opc>）：操作码 + 偏移（小端）。
 * 段超越前缀已由 enc_insn_db 在调用前发射（`mov ax, es:[0x1234]` =
 * 26 A1 34 12）。偏移宽度随模式：bits 16 两字节、bits 32 四字节
 * （ADR-0024 §8.1）；bits 64 的行带 n64，在匹配阶段已被排除。
 * 偏移可以为符号：第一趟 eval_maybe_symbol 取 0 定长，第二趟求真值并
 * 检查值域，因此两趟长度一致。值域检查失败时报错而不是回退 ModRM
 * ——绝对地址形式的值域是编码的硬边界（ADR-0016 D3）。
 * 0x66 由 want_size_prefix() 单点判定（ADR-0020 D1）：`moffs16`
 * 在 bits 32 得 `66`、`moffs32` 在 bits 16 也得 `66`。 */
static bool emit_moffs_form(Asm *a, SBuf *b, const InsnForm *f,
                            const OperandList *ol) {
    const Operand *op = NULL;
    const int      off_w = a->bits == 16 ? 2 : 4;
    int            mem_w = 0;

    for (int i = 0; i < (int)ol->n; i++) {
        if (ol->ops[i].kind == OP_MEM) {
            op = &ol->ops[i];
            mem_w = INSN_OP_DESCS[f->ops[i]].mem_w;
            break;
        }
    }
    if (!op || !op->disp) {
        diag_error_c_at("AS208", a->file, ol->ops[0].line, ol->ops[0].col,
                        "absolute address form requires a constant offset");
        return false;
    }
    int64_t     v = 0;
    bool        has_reloc = false;
    const char *rname = NULL;
    const char *wrt = NULL;
    int         rsec = -1;
    if (lang_fmt_is_obj(a->format) && a->pass == 2 && expr_has_symbol(a, op->disp)) {
        /* 对象格式下绝对地址可以直接指向符号（`mov eax,[g]` 在 bits 32
         * 命中 A1，32 位模式没有 RIP-relative，ADR-0048 D3）。常量部分
         * 写进偏移字段，符号由重定位补齐——与 `dd g` 同口径。 */
        if (!eval_write(a, op->disp, &v, &has_reloc, &rname, &rsec,
                        op_access(a, op), false, &wrt)) {
            return false;
        }
    } else if (!eval_maybe_symbol(a, op->disp, &v, op_access(a, op))) {
        return false;
    }
    if (want_size_prefix(a, mem_w)) {
        put8(b, 0x66);
    }
    put8(b, f->opc);
    /* 偏移字段在节内的起点：此刻 b 里已有前缀与操作码。 */
    uint32_t roff = (uint32_t)(a->secs[a->cur].bytes.len + b->len);
    uint32_t rtype = 0;
    int64_t  raddend = v;
    if (has_reloc && wrt) {
        /* `wrt` 的绝对地址字段（ADR-0090 D3、ADR-0092 D2–D6）：宽度由
         * 地址尺寸决定，合法性统一交给 wrt_field。 */
        if (!wrt_field(a, wrt, false, off_w, false, v, roff, &rtype, &v,
                       &raddend, op->line, op->col)) {
            return false;
        }
    } else if (has_reloc) {
        rtype = reloc_type_for_width(off_w);
    }
    if (!disp_fits(v, off_w * 8)) {
        diag_error_c_at("AS209", a->file, op->line, op->col,
                        "offset %" PRId64 " out of range for the %d-bit "
                        "absolute address form",
                        v, off_w * 8);
        return false;
    }
    put_le(b, (uint64_t)v, off_w);
    if (has_reloc) {
        if (!reloc_add(a, a->cur, roff, rtype, rname, rsec, raddend,
                       op->line, op->col)) {
            return false;
        }
    }
    return true;
}


/* 双立即数形式（ENTER.<opc>）：操作码 + 16 位立即数 + 8 位立即数。
 * `enter imm16, imm8`（C8 iw ib）——帧大小与嵌套层数。两个立即数的
 * 宽度由编码形状隐含，不由签名表达（ADR-0019 D2）。
 * 帧大小允许符号引用：第一趟 eval_maybe_symbol 取 0 定长、第二趟求真
 * 值并检查值域，两趟恒为 3 字节（与 emit_moffs_form 同构）。嵌套层数
 * 走 sse_imm8_operand：拒绝符号引用、值域 0..255。
 * 越界报错而不像 NASM 那样 warning + 截断——截断属静默错码（D3）。 */
static bool emit_enter_form(Asm *a, SBuf *b, const InsnForm *f,
                            const OperandList *ol) {
    const Operand *frame = &ol->ops[0];
    int64_t        v     = 0;
    int64_t        level = 0;

    if (!eval_maybe_symbol(a, frame->imm, &v, REF_ACC_ADDR)) {
        return false;
    }
    if (v < -0x8000 || v > 0xFFFF) {
        diag_error_c_at("AS210", a->file, frame->line, frame->col,
                        "frame size %" PRId64 " out of range for the 16-bit "
                        "immediate", v);
        return false;
    }
    if (!sse_imm8_operand(a, &ol->ops[1], ol->ops[1].line, ol->ops[1].col,
                          &level)) {
        return false;
    }
    put8(b, f->opc);
    put_le(b, (uint64_t)(v & 0xFFFF), 2);
    put8(b, (unsigned)level);
    return true;
}


/* APX REX2（ADR-0171 D3 / ADR-0172 D3）：`D5 <payload> <base|reg3>`。
 * payload 的 bit3 是 W（恒 1），bit0 是寄存器号的 bit3，bit4 是 R'，
 * 即寄存器号的 bit4——EGPR 批次起放开到 R16–R31（`18/19`）。 */
static bool emit_rex2_form(SBuf *b, const InsnForm *f,
                           const OperandList *ol) {
    if (ol->n != 1 || ol->ops[0].kind != OP_REG || !ol->ops[0].reg) {
        return false;
    }
    int code = ol->ops[0].reg->code;
    if (code < 0 || code > 31) {
        return false;
    }
    put8(b, 0xD5);
    put8(b, (unsigned)(0x08 | ((code >> 3) & 1) | ((code >> 4) & 1) << 4));
    put8(b, (unsigned)(f->opc | (code & 7)));
    return true;
}

static bool emit_insn_form(Asm *a, const InsnDef *d, const InsnForm *f,
                           OperandList *ol, int vw, int gw, SBuf *b, int line,
                           int col) {
    /* 当前指令的操作数表与访问串（ADR-0065 D4）：内存操作数的位移在
     * `mem_analyze()` 里求值，那里只有操作数指针，靠这里记下的表还原
     * 序号；`asm_stmt_inner()` 每条语句开头清空。 */
    a->cur_ol = ol;
    a->cur_acc = f->acc;
    /* ASM86 前向 `OFFSET` 相位（TC-222 后续）：`MOV <非 AX 寄存器>,
     * OFFSET <前向标签>` 后多写一个 `nop`。1981 BIOS 的
     * `MOV SI,OFFSET J17` 与 1982 BIOS 的 `MOV SI/DI/BP/SP,OFFSET …`
     * 都有该字节；`MOV AX,OFFSET D11` 与内存目的 `MOV var,OFFSET …`
     * 没有。判据用 `MOV r16,imm16` 的操作码段 B8–BF，不比对助记符。 */
    if (a->compat_asm86 && a->pass == 1 && f->opc >= 0xB8 &&
        f->opc <= 0xBF && ol->n == 2 && ol->ops[0].kind == OP_REG &&
        ol->ops[0].reg && ol->ops[0].reg->code != 0 &&
        ol->ops[1].kind == OP_IMM &&
        asm86_expr_forward_offset(a, ol->ops[1].imm)) {
        a->nop_after = 1;
    }
    /* n64：16/32 位合法、64 位拒绝。原本只属于 FIXED（push/pop 段寄存器
     * 的单字节形式 06/07/0E/16/17/1E/1F），ADR-0020 D3 把它扩到 GPR
     * 形式——`push eax`/`jmp eax` 的 32 位行在 64 位模式不可编码
     * （`50` 在那里是 `push rax`，静默编错）。判据用 bits == 64 而不是
     * 「列出 16 与 32」，因为 64 位是唯一让这些形式非法的模式；
     * bits 32 落地后这些行天然放行，不必再改这里。 */
    if (f->n64 && a->bits == 64) {
        diag_error_c_at("AS202", a->file, line, col,
                        "instruction '%s' is not available in 64-bit mode",
                        d->mn);
        return false;
    }
    /* `far` 只能落在接受远指针的操作数上（mfar/mfarld 与 ptr1616）。
     * 少了这条检查，`mov far word [bx], ax` 与 `jmp far dword [bx]` 会把
     * far 丢掉、静默编成近传送/近跳转（ADR-0020）。 */
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        if (!ol->ops[i].far) {
            continue;
        }
        const InsnOpDesc *od = &INSN_OP_DESCS[f->ops[i]];
        if (od->kind == OPK_FARPTR ||
            (od->flags & (OPF_FAR | OPF_FAR_OK))) {
            continue;
        }
        diag_error_c_at("AS211", a->file, ol->ops[i].line, ol->ops[i].col,
                        "'far' is only valid for far pointer operands; "
                        "'%s' has no far form for this operand",
                        d->mn);
        return false;
    }
    /* 16/32 位模式没有 REX：编号 ≥ 8 的寄存器（r8–r15、xmm8–xmm15、zmm16+…）
     * 与必须 REX 的低 8 位（spl/bpl/sil/dil）在那个模式下不可编码。
     *
     * 校验放在这里而不是 `build_rex`：那是唯一的形式发射入口，GPR / SSE /
     * MMX / AVX / x87 / FIXED 全都经过；而 `build_rex` 只有 GPR 路径调用，
     * 且调用点传的操作数个数不一致（1 或 0），SSE 形式的 reg 字段因此完全
     * 没被校验——`bits 32` 的 `pmovmskb r12d, xmm0` 静默编出 `66 0F D7 E0`
     * （R12D 当 ESP），产物是有效机器码、只是操作数换了人（ADR-0041）。 */
    if (a->bits != 64) {
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind != OP_REG) {
                continue;
            }
            if (op->reg->code >= 8 || op->reg->force_rex) {
                diag_error_c_at("AS212", a->file, op->line, op->col,
                                "register '%s' is not available in %d-bit mode",
                                op->reg->name, a->bits);
                return false;
            }
        }
    }
    /* kind=1 的 ia（ADR-0126）：操作数即地址的 umonitor / movdir64b /
     * enqcmd(s) 由数据行的 A16/A32/A64 指定地址尺寸。
     *   ① 16 位地址在长模式不可用，64 位地址在 16/32 位模式不可用
     *      （与 BR 的 ia 同口径，AS202/AS203）。
     *   ② 有内存操作数时，地址寄存器宽度必须等于 ia——否则 ModRM 的
     *      同一个编码在 67 前后会解出不同基址（NASM 在 bits 16 的
     *      `movdir64b eax, [bx]` 就编成了 [edi]，本仓用 AS258 拒绝）。
     *   ③ 没有内存操作数（umonitor）时，ia 与模式默认不同就在指令体
     *      首部补 0x67；有内存操作数时语句级 emit_addr_prefix 已按
     *      地址寄存器宽度发过，两处不会重复。 */
    if (f->kind == 1 && f->ia) {
        bool has_mem = false;

        if (f->ia == 16 && a->bits == 64) {
            diag_error_c_at("AS202", a->file, line, col,
                            "instruction '%s' is not available in 64-bit mode",
                            d->mn);
            return false;
        }
        if (f->ia == 64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        for (unsigned i = 0; i < (unsigned)ol->n; i++) {
            const Operand *op = &ol->ops[i];
            if (op->kind != OP_MEM) {
                continue;
            }
            has_mem = true;
            int abits = mem_addr_bits(a, op);
            if (abits != f->ia) {
                const char *rn = ol->ops[0].reg ? ol->ops[0].reg->name : "?";
                diag_error_c_at("AS258", a->file, op->line, op->col,
                                "'%s' with '%s' requires %d-bit address "
                                "operands, but the memory operand uses "
                                "%d-bit addressing",
                                d->mn, rn, f->ia, abits);
                return false;
            }
        }
        if (!has_mem && f->ia != mode_addr_bits(a)) {
            if (width_needs_i386(a, f->ia / 8)) {
                diag_error_c_at("AS230", a->file, line, col,
                                "32-bit addressing requires 80386 or later");
                return false;
            }
            put8(b, 0x67);
        }
    }
    if (f->kind == 7) {
        return emit_far_form(a, b, f, ol);
    }
    if (f->kind == 8) {
        return emit_moffs_form(a, b, f, ol);
    }
    if (f->kind == 9) {
        return emit_enter_form(a, b, f, ol);
    }
    if (f->kind == 12) {
        return emit_rex2_form(b, f, ol);
    }
    if (f->kind == 2) {
        /* FIXED：忽略操作数（如 ax），按序发射固定字节。
         * o16/o32 是操作数大小限定：o16 形式在默认 32/64 位操作数的
         * 模式下需要 0x66，o32 形式在默认 16 位操作数的模式下需要。 */
        if (f->only64 && a->bits != 64) {
            diag_error_c_at("AS203", a->file, line, col,
                            "instruction '%s' is only available in 64-bit mode",
                            d->mn);
            return false;
        }
        /* n64 已提到函数入口统一判定（ADR-0020 D3）。 */
        if (f->op16 && a->bits != 16) {
            put8(b, 0x66);
        }
        if (f->op32 && a->bits == 16) {
            put8(b, 0x66);
        }
        if (a->enc_rex2) {
            /* ADR-0186：R2OK FIXED 的 REX2 前缀替换。payload 的 M0 位表示
             * 0x0F 映射；固定字节里不再出现 0F。匹配过滤已保证只有 r2ok
             * 形式能走到这里。`66`（若有）已在上面发出，仍在 D5 之前。 */
            unsigned skip = (f->nfix > 0 && f->fix[0] == 0x0F) ? 1u : 0u;
            put8(b, 0xD5);
            put8(b, skip ? 0x80u : 0x00u);
            for (unsigned i = skip; i < f->nfix; i++) {
                put8(b, f->fix[i]);
            }
            return true;
        }
        for (unsigned i = 0; i < f->nfix; i++) {
            put8(b, f->fix[i]);
        }
        return true;
    }
    if (f->kind == 3) {
        return emit_x87_form(a, b, f, ol, line, col);
    }
    if (f->kind == 4) {
        return emit_gpr_form(a, b, d, f, ol, gw, line, col);
    }
    if (f->kind == 5) {
        return emit_branch_form(a, b, f, d, ol, line, col);
    }
    if (f->nops == 0 && !f->r0) {
        /* /n：无 ModRM，直接发射前缀与操作码。 */
        if (f->kind == 11) {
            emit_xop_prefix(b, f->map, f->pp, f->w != 0, f->l, 0, false,
                            false, false);
        } else {
            emit_vex_prefix(b, f->map, f->pp, f->w != 0, f->l, 0, false,
                            false, false);
        }
        put8(b, f->opc);
        return true;
    }
    if (f->r0) {
        /* R0（ADR-0159 D4）：ModRM 固定 mod=11、rm=0。tilezero 的
         * reg=op0；tilerelease 没有操作数，reg=0（ModRM=C0）。 */
        int l = form_ll(f, ol, vw);
        int reg_field = 0;
        if (f->nops > 0) {
            if (ol->ops[0].kind != OP_REG || !ol->ops[0].reg) {
                return false;
            }
            reg_field = ol->ops[0].reg->code;
            if (reg_field < 0 || reg_field > 7) {
                diag_error_c_at("AS187", a->file, line, col,
                                "invalid VEX register encoding");
                return false;
            }
        }
        emit_vex_prefix(b, f->map, f->pp, f->w != 0, l, 0, false, false,
                        false);
        put8(b, f->opc);
        put8(b, (unsigned)(0xC0 | (reg_field << 3)));
        return true;
    }

    int last = f->nops - 1 - f->ib;
    /* 末尾的 cl（移位计数）不占 ModRM：rm 向前挪一格。与
     * emit_gpr_form 的 modrm == 2 判定和生成器的「跳过 imm/cl」同口径。 */
    int rm_last = last;
    if (!f->store && rm_last >= 0 &&
        (int)f->ops[rm_last] == (int)INSN_OP_CL) {
        rm_last--;
    }
    /* NDS3：第三操作数进 vvvv，ModRM.rm 因此从末尾前移到第二操作数。
     * is4：W 位选操作数顺序——W0 时 rm=第三、第四进 imm8[7:4]；W1 时相反。 */
    int is4_idx = -1;
    int rm_idx;
    if (f->store) {
        rm_idx = 0;
    } else if (f->is4) {
        rm_idx = f->w ? last : last - 1;
        is4_idx = f->w ? last - 1 : last;
    } else {
        /* NDS3 与 NDM 都把 ModRM.rm 从「末位」前移一格：前者末位进
         * vvvv，后者末位进 ModRM.reg（ADR-0175 D1/D2）。 */
        rm_idx = (f->role == 3 || f->role == 5) ? last - 1 : rm_last;
    }
    /* NDD3（role 4）：vvvv = op0、reg = op1、rm = op2；
     * NDM  （role 5）：vvvv = op0、rm = op1、reg = op2。 */
    int reg_idx = f->store            ? last
                  : f->role == 4      ? 1
                  : f->role == 5      ? last
                                      : 0;

    int l = form_ll(f, ol, vw);
    int vvvv = f->role == 1 ? ol->ops[1].reg->code
               : (f->role == 2 || f->role == 4 || f->role == 5)
                   ? ol->ops[0].reg->code
               : f->role == 3 ? ol->ops[2].reg->code
                              : 0;
    int reg_field = f->store ? ol->ops[reg_idx].reg->code
                    : f->ext == 0xFF ? ol->ops[reg_idx].reg->code
                                     : f->ext;

    const Operand *rm = &ol->ops[rm_idx];
    int rm_type = f->ops[rm_idx];
    const InsnOpDesc *rmd = &INSN_OP_DESCS[rm_type];
    int rm_mem_w = rmd->mem_w < 0 ? 0 : rmd->mem_w;
    int rm_vec_w = 0;
    if (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) {
        int rw = rmd->reg_w;
        rm_vec_w = rw == 0 ? (vw ? vw : (l == 0 ? 16 : (l == 1 ? 32 : 64)))
                           : rw;
    }
    unsigned char opc[1] = {f->opc};

    if (f->kind == 10) {
        /* 3DNow!：`0F 0F /r` 之后跟一个**固定**后缀字节（指令身份），
         * 它排在 ModRM/SIB/disp **之后**，所以既不能走 +ib（那是操作数），
         * 也不能走 emit_trailing_imm（它从操作数取值）。`0F 0F` 就是
         * 「0F 转义 + 操作码 0F」，因此 ModRM 发射直接复用 SSE 那条路径，
         * 这里只补后缀一个字节。REX 不会发射（mm 只有 0–7），0x66 也不会
         * 发射（pp=NP）。ADR-0043。 */
        if (!emit_legacy_modrm(a, b, 1, 0, false, reg_field, 0x0F, rm,
                               (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                               rmd->kind == OPK_MMX, rm_vec_w, rm_mem_w,
                               d->mn, line, col)) {
            return false;
        }
        put8(b, f->suffix);
        return true;
    }

    if (f->kind == 1) {
        /* 传统 SSE 形式：reg/rm 角色与 VEX 的 /r、/N、/s 相同。 */
        if (!emit_legacy_modrm(a, b, f->map, f->pp, f->w != 0, reg_field,
                               f->opc, rm,
                               (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                               rmd->kind == OPK_MMX, rm_vec_w, rm_mem_w,
                               d->mn, line, col)) {
            return false;
        }
        return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
    }

    if (f->kind == 6) {
        /* EVEX 形式：LL 随 l（0/1/2）；{k}/{z} 装饰符只允许出现在
         * 目标操作数上（Intel 约定），内存 disp8 按元组 N 压缩。 */
        /* 部分 EVEX 形式（VPMOVM2* / VPMOV*2M / VCOMIS* / VCVT*2SI）
         * 不支持掩码，EVEX.aaa 等字段必须为保留值；数据行以 NM 标志
         * 声明。NM 只管掩码与广播，舍入/SAE 另由 ER/SAE 单独授权——
         * VCOMISS 与 VCVTSI2SS 都是「无掩码但可 {sae}/{rn-sae}」的
         * 组合，两者不能合成一个开关。 */
        if (f->nomask) {
            for (int i = 0; i < (int)ol->n; i++) {
                if (ol->ops[i].mask || ol->ops[i].zeroing ||
                    ol->ops[i].bcst) {
                    diag_error_c_at("AS213",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "instruction '%s' does not accept mask "
                                    "or broadcast decorators",
                                    d->mn);
                    return false;
                }
            }
        }
        /* vvvv 源必须是向量寄存器。掩码指令是 VEX 编码（k 源走 VEX
         * 路径），EVEX 形式不把掩码寄存器放在 vvvv。 */
        if (f->role >= 1 && f->role <= 5) {
            int vsrc = f->role == 3 ? 2 : (f->role == 1 ? 1 : 0);
            if (ol->ops[vsrc].kind != OP_REG ||
                (!is_vec_reg_any(&ol->ops[vsrc]) &&
                 !reg_is_gpr(ol->ops[vsrc].reg))) {
                diag_error_c_at("AS214",
                                a->file, ol->ops[vsrc].line, ol->ops[vsrc].col,
                                "VVVV source of '%s' must be an xmm, ymm or "
                                "zmm register",
                                d->mn);
                return false;
            }
        }
        /* 目的操作数：/s 存储形式的目的在 ModRM.rm（第一操作数），
         * 其余形式在 ModRM.reg（第一操作数）。{k}/{z} 只允许挂在
         * 目的上。 */
        int dest_idx = f->store  ? rm_idx
                       : (f->role == 2 || f->role == 4 || f->role == 5)
                           ? 0
                           : reg_idx;
        /* 掩码目的（比较/测试类）：{z} 无意义，与 NASM 一致拒绝。 */
        if (ol->ops[dest_idx].kind == OP_REG &&
            ol->ops[dest_idx].reg->width == 0 &&
            !ol->ops[dest_idx].reg->mmx &&
            ol->ops[dest_idx].zeroing) {
            diag_error_c_at("AS215", a->file, ol->ops[dest_idx].line,
                            ol->ops[dest_idx].col,
                            "'{z}' is not valid with a mask destination");
            return false;
        }
        /* `{nf}`（ADR-0174）：APX 的 No Flags 落在 EVEX.aaa 的 bit2，
         * 低两位仍是掩码位、必须为 0（NM 已保证操作数上不会挂掩码）。 */
        int  mask = a->enc_nf ? 4 : 0;
        bool z = false;
        for (int i = 0; i < (int)ol->n; i++) {
            if (ol->ops[i].mask || ol->ops[i].zeroing) {
                if (i != dest_idx) {
                    diag_error_c_at("AS216",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "mask decorator is only allowed on the "
                                    "destination operand");
                    return false;
                }
                /* 零合并只对寄存器目的有效（内存目的写回无零合并
                 * 语义），与 NASM 一致拒绝。 */
                if (ol->ops[i].zeroing && ol->ops[i].kind == OP_MEM) {
                    diag_error_c_at("AS217",
                                    a->file, ol->ops[i].line, ol->ops[i].col,
                                    "'{z}' is not valid with a memory "
                                    "destination");
                    return false;
                }
                mask = ol->ops[i].mask;
                z = ol->ops[i].zeroing;
            }
        }
        /* 装饰符位置：舍入/SAE 只允许「被舍入的数据操作数」，广播只允许
         * ModRM.rm 的内存操作数。挂错位置的装饰符不能静默忽略（NASM
         * 同样拒绝）。
         *
         * 舍入位的两个候选：一般形式是目的（ModRM.reg），存储形式（/s）
         * 的目的在 rm、被转换的数据源在 ModRM.reg——VCVTPS2PH 就属后者：
         * NASM 要求把 {sae} 写成 imm8 之前的独立组，解析期摘下来后只能
         * 落到目的位上，若只认目的位就会把 b 位静默丢掉。取值时以
         * reg 位优先（存储形式的舍入语义确实作用在该操作数上）。 */
        int rnd_idx = ol->ops[reg_idx].rc ? reg_idx : dest_idx;
        for (int i = 0; i < (int)ol->n; i++) {
            if (ol->ops[i].rc && i != dest_idx && i != reg_idx) {
                diag_error_c_at("AS218", a->file, ol->ops[i].line, ol->ops[i].col,
                                "rounding decorator is only allowed on the "
                                "destination operand");
                return false;
            }
            if (ol->ops[i].bcst && i != rm_idx) {
                diag_error_c_at("AS219", a->file, ol->ops[i].line, ol->ops[i].col,
                                "broadcast decorator is only allowed on the "
                                "source operand");
                return false;
            }
        }
        if (form_is_vsib(f)) {
            /* gather/scatter：VVVV 是保留值（EVEX.V' 已借给索引 bit4），
             * 且没有零合并语义（SDM 无 z 行为，NASM 报 unsupported
             * mode decorator）。 */
            if (f->role != 0) {
                diag_error_c_at("AS220", a->file, line, col,
                                "'%s' uses VSIB and has no vvvv source", d->mn);
                return false;
            }
            if (z) {
                diag_error_c_at("AS221", a->file, line, col,
                                "'{z}' is not valid with '%s'", d->mn);
                return false;
            }
        }
        /* 舍入/SAE 装饰符：权限由数据行声明（`ER`/`SAE`），不按 LL
         * 猜。规则三条：
         *   1. `{rn,rd,ru,rz}-sae` 要求形式标了 ER；裸 `{sae}` 要求标了
         *      SAE——两者不是一回事（VMAXSS 只接受 `{sae}`，VADDSS 只
         *      接受带舍入模式的形式，VRANGESS 两者都不接受）。
         *   2. 打包形式只有 512 位能把舍入模式编码进 LL；128/256 位
         *      没有空间（NASM：unsupported mode decorator）。
         *   3. 源必须是寄存器——EVEX.b 已被舍入占用，不能再表示广播
         *      （NASM：embedded rounding is available only with
         *      register-register operations）。存储形式被转换的数据在
         *      ModRM.reg，而 rm 侧是目的内存，判据因此按 rnd_idx
         *      指向的操作数取，不能一律看 rm。 */
        int     rcv = ol->ops[rnd_idx].rc;
        Operand *rnd_op = &ol->ops[rnd_idx];
        if (rcv) {
            bool er = rcv >= 1 && rcv <= 4;
            if (er && !f->er) {
                diag_error_c_at("AS222", a->file, rnd_op->line, rnd_op->col,
                                "'%s' does not accept embedded rounding", d->mn);
                return false;
            }
            if (!er && !f->sae) {
                diag_error_c_at("AS223", a->file, rnd_op->line, rnd_op->col,
                                "'%s' does not accept a bare '{sae}'", d->mn);
                return false;
            }
            if (!f->lig && l != 2) {
                diag_error_c_at("AS224", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' requires a 512-bit "
                                "or scalar form",
                                d->mn);
                return false;
            }
            if ((f->store ? &ol->ops[reg_idx] : rm)->kind == OP_MEM) {
                diag_error_c_at("AS225", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' is available only "
                                "with a register source",
                                d->mn);
                return false;
            }
            /* 内存目的与舍入/SAE 不相容：EVEX.b 落在内存操作数上表示广播，
             * 而存储形式的目的正在 rm 侧。NASM 会接受这类写法，但它的
             * disp8 刻度取自 disp8.h 里标着「XXX: consider RC/SAE here?!」
             * 的未处理分支（清 RC 时把 LL 一并清成 0，HVM 的 N 从 32 掉到
             * 8），iced-x86 则直接把该编码判为非法。两侧都没有可信字节，
             * 故明确拒绝（比 NASM 严格）。 */
            if (ol->ops[dest_idx].kind == OP_MEM) {
                diag_error_c_at("AS226", a->file, rnd_op->line, rnd_op->col,
                                "embedded rounding of '%s' is not valid with a "
                                "memory destination",
                                d->mn);
                return false;
            }
        }
        if (rm->bcst && !f->bcst) {
            /* {1toN}：N × 元素字节数必须等于形式向量宽度。半宽转换的
             * 广播行源宽度≠向量宽度，校验公式不同，由数据行的 BC<N>
             * 在匹配期确定数量（f->bcst），此处不重复推导。 */
            int elem = rmd->mem_w > 0 ? rmd->mem_w : 0;
            if (elem <= 0 || rm->bcst * elem != (16 << l)) {
                diag_error_c_at("AS227", a->file, rm->line, rm->col,
                                "invalid broadcast count '{%dto%d}' for "
                                "'%s' (vector width %d, element %d bytes)",
                                rm->bcst ? 1 : 0, rm->bcst, d->mn, 16 << l,
                                elem);
                return false;
            }
        }
        {
            /* {rn-sae}..{rz-sae}：b=1，LL 位编码舍入模式；{sae}：
             * b=1，LL=00。 */
            int  rc = rcv;
            int  ll = rc ? (rc >= 5 ? 0 : rc - 1) : l;
            /* B1（APX）：EVEX.b 固定为 1，但不是广播/舍入。 */
            bool br = rm->bcst != 0 || rc != 0 || f->evexb != 0;
            /* SCC 形式的 GPR 内存宽度由 reg_w 表达（gprm* 的 mem_w=0 是
             * "共享宽度"）；EVEX 路径的 mem_w==0 分支按向量宽度解释，
             * 这里补成实际 GPR 宽度，避免 word/dword/qword 被误判。 */
            int eff_mem_w = rm_mem_w;
            if (f->scc && eff_mem_w == 0) {
                eff_mem_w = rmd->reg_w;
            }
            if (!emit_evex_modrm(a, b, f->map, f->pp, f->w != 0, ll, vvvv,
                                 reg_field, opc, 1, rm,
                                 (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                                 f->ops[rm_idx] == INSN_OP_K, rm_vec_w,
                                 eff_mem_w, f->tuple, z, mask, br, d->mn, line,
                                 col, f->scc ? a->enc_scc : -1, a->enc_dfv)) {
                return false;
            }
        }
        return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
    }

    if (!emit_vex_modrm(a, b, f->map, f->pp, f->w != 0, l, vvvv, reg_field,
                        opc, 1, rm,
                        (rmd->flags & (OPF_VEC | OPF_VEC_ANY)) != 0,
                        f->ops[rm_idx] == INSN_OP_K,
                        f->ops[rm_idx] == INSN_OP_TMM, rm_vec_w,
                        rm_mem_w < 0 ? 0 : rm_mem_w, f->kind == 11,
                        (rmd->flags & OPF_SIB) != 0, d->mn,
                        line, col)) {
        return false;
    }
    if (f->is4) {
        /* XOP /is4：尾随 imm8 的高 4 位是第四个寄存器号，低 4 位保留为 0。
         * 非 EVEX 的 XOP 只有 0–15 号寄存器，第五位寄存器不能静默截断。 */
        int code = ol->ops[is4_idx].reg->code;
        if (code < 0 || code > 15) {
            diag_error_c_at("AS187", a->file, ol->ops[is4_idx].line,
                            ol->ops[is4_idx].col,
                            "invalid VEX register encoding");
            return false;
        }
        put8(b, (unsigned)(code << 4));
        return true;
    }
    return emit_trailing_imm(a, f, ol, gw, b, d->mn, line, col);
}

static void report_match_error(Asm *a, const InsnDef *d,
                               const OperandList *ol, int best_pos,
                               int best_tag, int best_type, int best_vw,
                               int line, int col);


/* 立即数后缀 -> 编码字节宽度；io 随操作数宽度，返回 -1。
 * n1 是隐式 1：操作数仍写在源码里，但没有立即数字节，宽度为 0。 */
static int imm_code_width(int imm) {
    switch (imm) {
    case 1: /* ib */
    case 2: /* ibu */
    case 3: /* ibs */
        return 1;
    case 4: /* iw */
        return 2;
    case 5: /* id */
    case 6: /* is */
    case 7: /* iz */
    case IMM_IDZ: /* idz：与 id 同宽，差别只在扩展方向与 REX.W */
        return 4;
    case IMM_N1: /* n1 */
        return 0;
    default: /* io */
        return -1;
    }
}


/* 立即数形式是否可选。语义见 docs/syntax-v0.1.md：
 * - strict byte/word/dword/qword 只匹配对应宽度的立即数形式；
 * - ibs 短形式仅当立即数为常量且值域满足时匹配，含符号引用一律
 *   跳过（两趟长度稳定；宽形式恒可用）；
 * - n1 要求末尾操作数是**可求值的常量 1**：符号引用与其他常量一律
 *   跳过，落回带立即数字节的宽形式（C1），两趟长度同样稳定。 */
/* 操作数里是否出现 16..31 号向量寄存器。VEX 与 legacy SSE 只有 REX
 * 的三位扩展，寻址不了这些寄存器；这类输入必须交给 EVEX 形式（NASM
 * 同样按寄存器号自动选择 EVEX，`vaddps xmm16,xmm1,xmm2` 编出 62 前缀）。 */
static bool ol_uses_high_vec(const OperandList *ol) {
    for (int i = 0; i < (int)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && op->reg->code > 15 &&
            (op->reg->width == 16 || op->reg->width == 32 ||
             op->reg->width == 64)) {
            return true;
        }
        if (op->kind == OP_MEM && op->index && op->index->code > 15) {
            return true;
        }
    }
    return false;
}


/* 立即数形式在当前操作数下是否可选。三种结果：
 *   IMM_SEL_OK      —— 可选；
 *   IMM_SEL_BLOCKED —— 被 strict/隐式 1/imm8 值域挡掉（不改变报错口径）；
 *   IMM_SEL_RANGE   —— 形状匹配、只有**值域**放不下（ADR-0031 D2），
 *                      全部形式落空时要报值域错误而不是「无匹配形式」。 */
#define IMM_SEL_OK      0

#define IMM_SEL_BLOCKED 1

#define IMM_SEL_RANGE   2

static int insn_imm_selectable(Asm *a, const InsnForm *f,
                               const OperandList *ol, int gw, int64_t *range_v) {
    if (f->ib && !f->imm) {
        /* +ib/+ib2（SSE 的尾随 imm8）：宽度由 f->ibw 给出。APX 的
         * +ibs/+iz（f->imm != 0）走下面的 GPR 立即数判据（ADR-0176 D3）。 */
        int w = f->ibw ? (int)f->ibw : 1;
        for (int i = (int)f->nops - f->ib; i < (int)f->nops; i++) {
            const Operand *p = &ol->ops[i];
            if (p->kind == OP_IMM && p->strict && p->width != w) {
                return IMM_SEL_BLOCKED;
            }
        }
        return IMM_SEL_OK;
    }
    int imm = f->imm;
    if (imm == 0) {
        return IMM_SEL_OK;
    }
    const Operand *iop = &ol->ops[f->nops - 1];
    if (iop->kind != OP_IMM) {
        return IMM_SEL_OK; /* 类型匹配已保证不会发生 */
    }
    int w = imm == 8 ? gw : imm_code_width(imm);
    if (f->kind == 6 && imm == IMM_IZ) {
        /* APX 的 iz 随操作数宽度（ADR-0176 D5）：16 位操作数上是 2 字节，
         * 32/64 位上是 4 字节，所以 `strict word` 只该在 16 位档成立。
         * GPR 的 81/iz 保持原判据（其 16 位 `strict word` 缺口不在本批
         * 范围）。 */
        w = gw == 2 ? 2 : 4;
    }
    if (iop->strict) {
        return w == iop->width ? IMM_SEL_OK : IMM_SEL_BLOCKED;
    }
    /* NASM 方言（ADR-0074 D3）：byte/word/dword/qword 写在立即数上是**宽度
     * 声明**而不是 strict——只收窄候选形式，不禁止更短的优化编码：
     *     add eax, byte 1   → 83 C0 01（只有 imm8 字段接受 byte 声明）
     *     add eax, dword 1  → 83 C0 01（imm8 符号扩展形式仍可选，NASM 同）
     *     mov ecx, word 1   → 无匹配形式（mov r32 没有 imm16 字段，NASM 报
     *                         invalid operand sizes）
     * 声明为 byte 时只认 1 字节字段；更宽的声明接受「精确宽度」或「imm8
     * 符号扩展」两种字段，后者的值域由下面的 ibs/id 逻辑判。 */
    if (iop->decl_w) {
        int dw = w < 0 ? 8 : w; /* io（8 字节立即数）在 imm_code_width 里是 -1 */
        if (iop->decl_w == 1 ? dw != 1 : (dw != 1 && dw != iop->decl_w)) {
            return IMM_SEL_BLOCKED;
        }
    }
    if (imm == IMM_N1) {
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR)) {
            return IMM_SEL_BLOCKED;
        }
        return v == 1 ? IMM_SEL_OK : IMM_SEL_BLOCKED;
    }
    if (imm == IMM_IBS) {
        /* ASM86 兼容偏好（ADR-0162 D3）：逻辑组（OR/AND/XOR）一律用全宽
         * `81 /x`，从不使用符号扩展的 `83 /x`（`AND DX,0EH`、`AND DI,30H`
         * 在原 5150 ROM 里都是 `81`）；算术/比较组（ADD/ADC/SBB/SUB/CMP）
         * 在数值立即数放得下时用 `83`（`ADD BX,4`、`CMP DI,30H`，内存目的
         * 亦然，如 `CMP WORD PTR [6EH],18H`）。符号立即数已由下面的
         * `expr_has_symbol` 分支排除。组号来自数据行的 `ext`，不按助记符
         * 字符串判断。 */
        if (a->compat_asm86 && f->kind == 4 && f->map == 0 &&
            f->opc == 0x83) {
            unsigned ext = f->ext & 7u;
            if (ext == 1u /* or */ || ext == 4u /* and */ ||
                ext == 6u /* xor */) {
                return IMM_SEL_BLOCKED;
            }
            /* 累加器 AX 目的：原汇编器优先 `05/0D/…/3D iw` 短形
             * （`CMP AX,20H` → `3D 20 00`，不是 `83 F8 20`）。跳过 83
             * 后形式表里的 `ax,imm` 行正好排在 `81` 之前。 */
            if (ol->ops[0].kind == OP_REG && ol->ops[0].reg &&
                ol->ops[0].reg->code == 0 && ol->ops[0].reg->width == 2) {
                return IMM_SEL_BLOCKED;
            }
        }
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) ||
            !imm8_ext_fits(v, imm_target_width(a, gw))) {
            return IMM_SEL_BLOCKED;
        }
    }
    /* 零扩展的 32 位立即数（ADR-0032 D1）：只接受 0..0xFFFFFFFF 的常量。
     * 含符号引用一律 BLOCKED（两趟长度一致，`mov r64, sym` 仍落回 C7 的
     * movabs 路径）；值域不符也是 BLOCKED 而不是 RANGE——负数该由符号
     * 扩展形式接住、超界的正数该落到 io，两者都不是错误。 */
    if (imm == IMM_IDZ) {
        int64_t v;
        if (expr_has_symbol(a, iop->imm) ||
            !eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) || v < 0 ||
            (uint64_t)v > 0xFFFFFFFFu) {
            return IMM_SEL_BLOCKED;
        }
        return IMM_SEL_OK;
    }
    /* 64 位操作数的 32 位立即数字段是**符号扩展**写入的（id/is/iz，
     * ADR-0031 D2）：值必须能从 int32 往返，否则编出来的值与源码不同
     * ——`mov rax, 0xFFFFFFFF` 会变成 `mov rax, -1`。含符号引用时不判
     * （值未知，两趟长度一致），由发射阶段的值域检查兜底。 */
    if (gw == 8 && (imm == 5 || imm == 6 || imm == 7) &&
        !expr_has_symbol(a, iop->imm)) {
        int64_t v;
        if (eval_maybe_symbol(a, iop->imm, &v, REF_ACC_ADDR) &&
            (int64_t)(int32_t)v != v) {
            if (range_v) {
                *range_v = v;
            }
            return IMM_SEL_RANGE;
        }
    }
    return IMM_SEL_OK;
}


/* 段超越前缀：整条指令最多一个，发在指令最前——rep/lock 之后、0x66 与
 * REX 之前，与 NASM 的前缀组序一致（`mov eax, es:[bx]` → 26 66 8B 07）。
 * 语法层已保证它只挂在内存操作数上；16/32 位六个段都可超越，64 位只剩
 * fs/gs（ADR-0031 D5，语法层已拦掉其余四个）。 */
/* 16/32 位寻址里默认段为 SS 的基址/变址（BP/SP 家族）。 */
static bool reg_is_stack_pointer(const RegDef *r) {
    if (!r) {
        return false;
    }
    size_t l = strlen(r->name);
    return l >= 2 && (strcasecmp(r->name + l - 2, "bp") == 0 ||
                      strcasecmp(r->name + l - 2, "sp") == 0);
}

static bool emit_seg_prefix(Asm *a, const OperandList *ol, SBuf *b) {
    const Operand *hit = NULL;

    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (!op->seg) {
            continue;
        }
        if (hit) {
            diag_error_c_at("AS228", a->file, op->line, op->col,
                            "at most one segment override is allowed per "
                            "instruction");
            return false;
        }
        hit = op;
    }
    if (!hit) {
        return true;
    }
    /* ASM86 省略与默认段相同的显式段超越：`ADD AL,DS:[BX]` 与
     * `ADD AL,[BX]` 编成同一串字节（1982 BIOS）。默认段由寻址用的
     * 基址/变址是否为 BP/SP 家族决定：是则 SS，否则 DS。 */
    if (a->asm86 && (hit->seg->code == 2 || hit->seg->code == 3)) {
        int def = (reg_is_stack_pointer(hit->base) ||
                   reg_is_stack_pointer(hit->index))
                      ? 2
                      : 3;
        if ((int)hit->seg->code == def) {
            return true;
        }
    }
    /* 段寄存器编码 0..5 依次为 es/cs/ss/ds/fs/gs，前缀字节
     * 26/2E/36/3E/64/65。不能写成 `0x26 + code * 8`：那个算式在
     * fs(4)/gs(5) 上会绕回 26/2E，静默换成 ES/CS（ADR-0017 D4）。 */
    static const unsigned SEG_BYTE[] = {0x26, 0x2E, 0x36, 0x3E, 0x64, 0x65};
    unsigned              code = (unsigned)hit->seg->code;
    if (code >= sizeof SEG_BYTE / sizeof SEG_BYTE[0]) {
        diag_error_c_at("AS229", a->file, hit->line, hit->col,
                        "segment register '%s' has no prefix encoding",
                        hit->seg->name);
        return false;
    }
    put8(b, SEG_BYTE[code]);
    return true;
}


/* 地址尺寸前缀（0x67）：整条指令最多一个，发在段前缀之后、0x66 与 REX
 * 之前（ADR-0023 D2，顺序 `26 67 66 8B` 与 NASM 一致）。判据只有一句：
 * 内存操作数的地址尺寸不等于模式默认。段前缀同样在语句级发射，故这里
 * 不需要知道是数据表路径还是手写路径。 */
static bool emit_addr_prefix(Asm *a, const OperandList *ol, SBuf *b) {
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


/* 忽略宽度差异时，形式的各个操作数种类是否都对得上。用于「宽度冲突」
 * 诊断的取证：`mov dword [bx], cr0` 的 pos0 也会因 `m16` 报 MATCH_WIDTH，
 * 但真正写错的是 cr0（第 2 个操作数），不该抢成宽度消息。 */
static bool form_matches_kinds_only(const OperandList *ol, const InsnForm *f) {
    int vw = 0, gw = 0;
    for (unsigned p = 0; p < f->nops; p++) {
        int t = match_insn_op(&ol->ops[p], f->ops[p], &vw, &gw);
        if (t == MATCH_KIND || t == MATCH_NEED_SIZE) {
            return false;
        }
    }
    return true;
}


/* 首个 EGPR（r16–r31）操作数；没有则 NULL。只有 REX2 与 EVEX 路径能
 * 编码 bit4 扩展位（ADR-0172 / ADR-0177），传统 GPR 路径必须拒绝而不是
 * 静默截断成 r8。 */
static const Operand *egpr_operand(const OperandList *ol) {
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind == OP_REG && op->reg && reg_is_gpr(op->reg) &&
            op->reg->code >= 16) {
            return op;
        }
    }
    return NULL;
}


/* 内存操作数里的首个 EGPR（r16–r31）基址/变址；没有则 NULL。
 * 基址/变址的 bit4 由 REX2 payload 的 B4/X4 承载（ADR-0184 D2），
 * 而 EVEX 的内存基址只有 3 位，不能接住这类地址。 */
static const RegDef *mem_egpr_reg(const OperandList *ol,
                                  const Operand **at) {
    for (unsigned i = 0; i < (unsigned)ol->n; i++) {
        const Operand *op = &ol->ops[i];
        if (op->kind != OP_MEM) {
            continue;
        }
        const RegDef *cand[2] = {op->base, op->index};
        for (int j = 0; j < 2; j++) {
            const RegDef *r = cand[j];
            if (r && reg_is_gpr(r) && r->code >= 16) {
                if (at) {
                    *at = op;
                }
                return r;
            }
        }
    }
    return NULL;
}

static bool enc_insn_db(Asm *a, const InsnDef *d, OperandList *ol, SBuf *b,
                        int line, int col, bool force_vex,
                        int vex_line, int vex_col) {
    /* 诊断一律用用户写的助记符原文（APX SCC 的 `ccmpnz` 不能退回
     * `ccmp`）；只改本地副本的 mn，形式数据仍是同一份。 */
    InsnDef d_alias;
    if (a->enc_mn != NULL) {
        d_alias = *d;
        d_alias.mn = a->enc_mn;
        d = &d_alias;
    }
    int best_pos = -1, best_tag = MATCH_OK, best_type = 0, best_vw = 0;
    bool imm_blocked = false;
    /* 有形式形状全中、只是立即数值域放不下（ADR-0031 D2）。全部落空时
     * 报值域错误——比「无匹配形式」更贴近用户写错的地方。 */
    bool    imm_range = false;
    int64_t imm_range_v = 0;
    bool high_skip = false;   /* 有形式因 16..31 号向量寄存器被跳过 */
    bool mode_skip = false;   /* 有形式因模式门控（B16/B32/B64/n64）被跳过 */
    /* 有形式因 EGPR（r16–r31）没有 REX2 编码位被跳过（ADR-0177 D7）。 */
    bool egpr_skip = false;
    const Operand *egpr = egpr_operand(ol);
    /* 内存基址/变址里的 EGPR：只有 R2OK 传统 GPR 形式有 B4/X4 位
     * （ADR-0184 D1/D3）。EVEX/VEX 形式必须跳过，不能静默截断。 */
    const Operand *mem_egpr_at = NULL;
    const RegDef  *mem_egpr = mem_egpr_reg(ol, &mem_egpr_at);
    /* 首个「内存显式宽度与形式声明冲突」的候选。全部落空时报这条，
     * 而不是 best_pos 那条类型消息——`mov dword [rax], es` 若按 best_pos
     * 会报「操作数 2 必须是 16/32/64 位通用寄存器」（命中的是 `mov gprW,
     * imm` 一类在 pos 1 才失配的形式），与实际写错的地方完全无关
     * （ADR-0054 §8 诊断分级的最小落地）。 */
    const Operand *width_op = NULL;
    int width_got = 0, width_want = 0;
    bool high_vec = ol_uses_high_vec(ol);
    bool bcst_mismatch = false;
    /* 有形式操作数形状全中、只是当前 cpu 缺对应扩展。此时能力缺口比
     * 「操作数类型不对」更贴近真实原因（`cpu avx512f` 下写
     * `vaesenc zmm1, zmm2, zmm3`：形状对得上 EVEX 行，缺的是 vaes）。 */
    bool feat_full = false;
    int  bcst_got = 0;
    const Operand *bcst_op = NULL;
    /* 首个因能力缺口被跳过的形式要求。以助记符级要求为初值：全形式都
     * 落空时（例如操作数个数也不对）仍优先报能力缺口，与原行为一致。 */
    CpuFeat feat_blocked = cpu_has(a, d->feat) ? cpu_feat_zero() : d->feat;

    /* `{vex}` 要求本助记符至少有一条 VEX 形式（生成器里 VEX.* 的
     * `.kind == 0`）。没有就直接报前缀错误，不要让后面的通用匹配
     * 错误盖住真正原因，更不能在只有 EVEX 行时静默发 EVEX。ADR-0143 */
    if (force_vex) {
        bool has_vex = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            if (INSN_FORMS[d->first_form + k].kind == 0) {
                has_vex = true;
                break;
            }
        }
        if (!has_vex) {
            diag_error_c_at("AS259", a->file, vex_line, vex_col,
                            "'{vex}' requires a VEX-encoded form of '%s'",
                            d->mn);
            return false;
        }
    }

    /* `{evex}` / `{nf}`（ADR-0174）：先判「本助记符有没有可用形式」，让
     * 缺形式与缺操作数两种错误分开报，不让通用匹配错误盖住真正原因
     * （与 `{vex}` 同口径）。`{nf}` 隐含 `{evex}`，故只看 enc_evex。 */
    if (a->enc_evex) {
        bool has_evex = false, has_nf = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f0 = &INSN_FORMS[d->first_form + k];
            if (f0->kind != 6) {
                continue;
            }
            has_evex = true;
            if (f0->nfok) {
                has_nf = true;
            }
        }
        if (!has_evex) {
            diag_error_c_at("AS266", a->file, vex_line, vex_col,
                            "'{evex}' requires an EVEX-encoded form of '%s'",
                            d->mn);
            return false;
        }
        if (a->enc_nf && !has_nf) {
            diag_error_c_at("AS265", a->file, vex_line, vex_col,
                            "'{nf}' requires a form of '%s' that can "
                            "suppress flags",
                            d->mn);
            return false;
        }
    }

    /* `{rex2}`（ADR-0177 D3）：仅 64 位模式，并要求本助记符存在**同
     * 操作数个数**的 R2OK 传统形式。它与 `{vex}`/`{evex}`/`{nf}` 的冲突
     * 已由调用方 encode_insn 统一拦下（ADR-0190 D2），这里不再重复判定。
     * 先判这四项，避免落进 expect_nops 的静默零字节路径（BUG-021 同类）。 */
    if (a->enc_rex2) {
        if (a->bits != 64) {
            diag_error_c_at("AS270", a->file, line, col,
                            "'{rex2}' requires 64-bit mode");
            return false;
        }
        bool has_r2 = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f0 = &INSN_FORMS[d->first_form + k];
            if (f0->r2ok && f0->nops == ol->n) {
                has_r2 = true;
                break;
            }
        }
        if (!has_r2) {
            diag_error_c_at("AS267", a->file, line, col,
                            "'{rex2}' requires a REX2-encoded form of '%s' "
                            "with %u operands",
                            d->mn, ol->n);
            return false;
        }
        /* REX2 是 APX 编码；没有 apx 能力时按既有能力诊断报告。 */
        if (!cpu_has(a, CPU_FEAT_APX)) {
            cpu_allows(a, CPU_FEAT_APX, d->mn, line, col);
            return false;
        }
    }

    /* NASM 的可省略操作数（`insns.dat` 里打成 `xmmreg*` 的那一位）：省略时
     * 取第一个操作数的值——
     *     vpor     ymm0, ymm1   ≡ vpor ymm0, ymm0, ymm1
     *     vpsrldq  xmm6, 8      ≡ vpsrldq xmm6, xmm6, 8
     *     vpaddw   ymm2, [mem]  ≡ vpaddw ymm2, ymm2, [mem]
     * tatum 的数据表用 `role` 记 vvvv 归属（0=保留、1=NDS、2=NDD、3=NDS3），
     * 带 vvvv 的形式第二位正是 NASM 打 `*` 的那一位，所以这条规则不需要
     * 给数据表加标记。ADR-0074 D3 */
    if (a->nasm && ol->n >= 2 && ol->n < 4 && ol->ops[0].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops != ol->n + 1 || f->nops < 3 || f->role == 0 ||
                f->noopt) {
                continue;
            }
            for (int p = ol->n; p > 1; p--) {
                ol->ops[p] = ol->ops[p - 1];
            }
            ol->ops[1] = ol->ops[0];
            /* 装饰符只属于目的操作数，复制过来的那份必须清掉，否则
             * `vpor ymm0{k1}, ymm1` 会按「两个操作数都带 mask」去匹配。 */
            ol->ops[1].mask = 0;
            ol->ops[1].zeroing = false;
            ol->ops[1].bcst = 0;
            ol->ops[1].rc = 0;
            ol->n++;
            break;
        }
    }

    /* `--compat asm86`：`op reg,reg` 时原汇编器把目的寄存器编进
     * ModRM.reg（8B/2B/32 等「读」方向），而 tatum 形式表先列存储方向。
     * 两个操作数都是寄存器且存在「首操作数只收寄存器」的形式时，只考虑
     * 这类形式（ADR-0162 D3）。 */
    bool asm86_reg_first = false;
    if (a->compat_asm86 && ol->n == 2 && ol->ops[0].kind == OP_REG &&
        ol->ops[1].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops == 2 &&
                (INSN_OP_DESCS[f->ops[0]].flags & 2) &&
                form_matches_kinds_only(ol, f)) {
                asm86_reg_first = true;
                break;
            }
        }
    }
    /* 形式表里没有「首操作数只收寄存器」的变体时（如 `TEST gprmW,gprW`
     * 只有 `85 /r` 一个方向），ASM86 仍把**第一个**寄存器编进 ModRM.reg：
     * 两个操作数交换后交给 `rm,reg` 形式即可得到同一字节（`TEST AX,CX`
     * → `85 C1` 而非 `85 C8`）。TEST/XCHG 一类两个寄存器对称，交换不影响
     * 语义。 */
    if (a->compat_asm86 && !asm86_reg_first && ol->n == 2 &&
        ol->ops[0].kind == OP_REG && ol->ops[1].kind == OP_REG) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *f = &INSN_FORMS[d->first_form + k];
            if (f->nops == 2 &&
                !(INSN_OP_DESCS[f->ops[0]].flags & 2) &&
                (INSN_OP_DESCS[f->ops[1]].flags & 2) &&
                form_matches_kinds_only(ol, f)) {
                Operand t = ol->ops[0];
                ol->ops[0] = ol->ops[1];
                ol->ops[1] = t;
                break;
            }
        }
    }

    for (unsigned k = 0; k < d->n_forms; k++) {
        const InsnForm *f = &INSN_FORMS[d->first_form + k];
        if (asm86_reg_first && !(INSN_OP_DESCS[f->ops[0]].flags & 2)) {
            continue;
        }
        /* `{vex}` 只选生成器里 `VEX.*` 对应的 kind 0；EVEX/legacy
         * 行即使操作数匹配也不能参与首匹配（ADR-0143）。 */
        if (force_vex && f->kind != 0) {
            continue;
        }
        /* `{evex}`/`{nf}` 只选 EVEX 形式；`{nf}` 还要求该形式声明 NFOK。
         * SEL 标记的形式（APX 与同名传统形式同签名）反过来只在显式选择
         * 下可达——隐式匹配必须让给传统行，否则 `add rax, rbx` 会改用
         * EVEX 编码、字节与 NASM 不同（ADR-0174 D5）。 */
        if (a->enc_evex && f->kind != 6) {
            continue;
        }
        if (a->enc_nf && !f->nfok) {
            continue;
        }
        if (f->sel && !a->enc_evex) {
            continue;
        }
        /* ADR-0177 D4：`{rex2}` 只命中 R2OK 传统形式；出现 EGPR 时，
         * 非 EVEX 且非 R2OK 的形式没有 bit4 编码位，必须跳过（否则
         * emit_modrm 只会发 code & 7，静默编成 r8）。 */
        if (a->enc_rex2 && !f->r2ok) {
            continue;
        }
        if (egpr && !a->enc_evex && f->kind != 6 && f->kind != 12 &&
            !f->r2ok) {
            egpr_skip = true;
            continue;
        }
        /* 内存 EGPR 比寄存器 EGPR 更严：EVEX 的内存基址只有 3 位，
         * kind 6/12 也接不住，只有传统 GPR 形式的 B4/X4 可用。 */
        if (mem_egpr && !(f->kind == 4 && f->r2ok)) {
            egpr_skip = true;
            continue;
        }
        /* APX SCC（ADR-0196）：只有 ccmp/ctest 的助记符后缀能命中
         * `SCC` 形式；反过来，SCC 助记符只允许命中 SCC 形式。 */
        if (f->scc) {
            if (a->enc_scc < 0) {
                continue;
            }
        } else if (a->enc_scc >= 0) {
            continue;
        }
        if (f->nops != ol->n) {
            continue;
        }
        /* 模式限定的形式：push imm 的立即数长度跟着模式默认操作数尺寸
         * 走（bits 16 → iw、bits 32 → id、bits 64 → is），三个形式不能
         * 共用一行（ADR-0024 D3）。n64 是它的镜像
         * （ADR-0020 D3）：GPR 形式的 r32 必须在**匹配阶段**就排除，
         * 否则它会先接走 `jmp [rax]` 一类本应落到 rm64 的写法。
         * FIXED（kind 2）的 n64 仍留在发射阶段判——它没有操作数、
         * 接不走别的形式，而且「push es 在 64 位不可用」这句文案
         * 比「操作数必须是 16 位寄存器」准确得多（TC-014 冻结）。
         * MOFFS（kind 8）的 n64 也在匹配阶段排除：长模式的 A0–A3 是
         * 8 字节绝对地址，与 16/32 位的「偏移」不是一回事，且 NASM 在
         * 长模式也不走它，排除后回落 ModRM，字节不变（ADR-0024 §8.1）。 */
        if ((f->b16 && a->bits != 16) || (f->b32 && a->bits != 32) ||
            (f->b64 && a->bits != 64) ||
            (f->n64 && a->bits == 64 &&
             (f->kind == 4 || f->kind == 8)) ||
            /* 传统 SSE 的 `.W.` 就是 REX.W（kind 1 是唯一把 f->w 当
             * REX.W 用的种类；VEX/EVEX 的 W 位在 32 位模式下合法）。
             * 16/32 位模式没有 REX，build_rex 会静默丢掉这一位，
             * `fxsave64 [eax]` 于是编出与 `fxsave [eax]` 相同的字节
             * 且不报错（TC-047 实测）。必须在匹配阶段排除，
             * 才能落到下面「instruction ... not available in N-bit
             * mode」这句准确文案上。 */
            (f->kind == 1 && f->w && a->bits != 64) ||
            /* EVEX（kind 6）只存在于长模式：32/16 位模式下 0x62 是
             * BOUND 的操作码，绝不是前缀。此前没有这道门，`bits 32` 下
             * `vaesenc zmm1, zmm2, zmm3` 会静默编出 `62 …` 这种在实机上
             * 必然 #UD 的字节（TC-048 实测，连既有 AVX-512 行同病）。
             * VEX（kind 2/7）在 32 位模式合法，不受影响。 */
            (f->kind == 6 && a->bits != 64) ||
            /* REX2（kind 12）只在长模式成立：bits 16/32 下的 D5 不是前缀。 */
            (f->kind == 12 && a->bits != 64)) {
            mode_skip = true;
            continue;
        }
        /* {k}/{z} 装饰符只允许 EVEX 形式 */
        if (f->kind != 6) {
            bool decorated = false;
            for (int p = 0; p < (int)ol->n; p++) {
                if (ol->ops[p].mask || ol->ops[p].zeroing ||
                    ol->ops[p].bcst || ol->ops[p].rc) {
                    decorated = true;
                    break;
                }
            }
            if (decorated) {
                continue;
            }
        }
        if ((f->kind == 0 || f->kind == 1) && high_vec) {
            high_skip = true;
            continue;
        }
        int vw = 0, gw = 0, pos = 0, tag = MATCH_OK;
        for (; pos < f->nops; pos++) {
            tag = match_insn_op(&ol->ops[pos], f->ops[pos], &vw, &gw);
            if (tag != MATCH_OK) {
                break;
            }
        }
        if (tag == MATCH_OK) {
            /* 64 位通用寄存器在非 64 位模式下没有编码路径（`bits 32`/`16`
             * 没有 REX）。legacy/GPR 与 SSE 的发射路径已有自己的宽度/模式
             * 判定（AS185、AS105 等；`umonitor rax` 的 AS234 更具体），
             * 只有 VEX/EVEX/XOP 这条共用路径缺一道统一的模式门。只看
             * OP_REG：`m64` 内存操作数（`fld qword [eax]` 等）在 32 位
             * 模式合法，不能按 f->w 一刀切。 */
            if ((f->kind == 0 || f->kind == 6 || f->kind == 11) &&
                a->bits != 64) {
                for (int p = 0; p < (int)ol->n; p++) {
                    const Operand *op = &ol->ops[p];
                    if (op->kind == OP_REG && op->reg &&
                        reg_is_gpr(op->reg) && op->reg->width == 8) {
                        diag_error_c_at("AS185", a->file, op->line, op->col,
                                        "64-bit operand is not available in "
                                        "%d-bit mode",
                                        a->bits);
                        return false;
                    }
                }
            }
            int sel = insn_imm_selectable(a, f, ol, gw, &imm_range_v);
            if (sel != IMM_SEL_OK) {
                if (sel == IMM_SEL_RANGE) {
                    imm_range = true;
                } else {
                    imm_blocked = true;
                }
                continue;
            }
            /* 广播数量参与匹配：同一操作数签名下，半宽转换与 vfpclass 的
             * L0/L1/L2 广播行只差 {1toN} 的数量，靠行序无法区分，必须按
             * 数据行登记的 BC<N> 过滤。 */
            if (f->bcst) {
                bool bc_ok = false;
                for (int p = 0; p < (int)ol->n; p++) {
                    if (ol->ops[p].bcst == (int)f->bcst) {
                        bc_ok = true;
                        break;
                    }
                }
                if (!bc_ok) {
                    if (!bcst_mismatch) {
                        bcst_mismatch = true;
                        for (int p = 0; p < (int)ol->n; p++) {
                            if (ol->ops[p].bcst) {
                                bcst_got = ol->ops[p].bcst;
                                bcst_op = &ol->ops[p];
                            }
                        }
                    }
                    continue;
                }
            }
            /* 0F 及以上的操作码映射（0F / 0F38 / 0F3A）是 80286 才引入的
             * 空间，8086 上没有这些字节。按**映射级**规则挡，而不是逐行
             * 补 feature——42 条 0F 行漏标一条就漏放一条，将来新增的行
             * 也要重新记得标。分支形式例外：jcc 的近形式（0F 8x）与短
             * 形式（7x）共用一行（BR.jcc:8x:7x），在这里挡掉会把短形式
             * 也一起弄丢；8086/286 的长分支由 emit_branch_form 展开处理。 */
            if (f->map != 0 && f->br == 0 && !cpu_has(a, CPU_FEAT_I286)) {
                /* 覆盖已记录的行级要求：8086 上「整个 0F 空间不存在」
                 * 才是用户要先知道的事，比「movzx 要 386」更根本。 */
                feat_blocked = CPU_FEAT_I286;
                feat_full = true;
                continue;
            }
            /* 逐形式能力检查：同一助记符可混有 VEX/EVEX 等不同扩展
             * 要求的形式（InsnDef.feat 只登记首形式的最低要求）。
             * 这里**不能**立即报错返回：非 EVEX 形式对向量宽度只做
             * 「是不是向量寄存器」的形状匹配，xmm/ymm/zmm 都能命中，
             * 真正的宽度校验在后面的 emit 阶段。若在此返回，同一助记符
             * 的 EVEX 形式就永远轮不到——FMA 的 VEX 行要求 fma、EVEX
             * 行只要 avx512f，而 avx512f 的能力闭包（父级 avx2）不含
             * fma，`cpu avx512f` 会因此编不出任何 EVEX FMA。故记下首个
             * 能力缺口继续试后面的形式，全部落空时再报。 */
            if (!cpu_has(a, f->feat)) {
                if (cpu_feat_is_zero(feat_blocked)) {
                    feat_blocked = f->feat;
                }
                feat_full = true;
                continue;
            }
            /* AVX512VL：128/256 位的 EVEX 形式在硬件上属于 VL 扩展，
             * 即使数据行只登记了 avx512f 也必须再要求 avx512vl。
             * 例外是 LL 被忽略的标量形式（.LIG.，如 vaddss xmm1{rz-sae}），
             * 它们只属 AVX512F。无装饰符且存在 VEX 等价形式的输入在上一
             * 轮循环里已命中 VEX 形式，不会走到这里。 */
            if (f->kind == 6 && !f->lig && form_ll(f, ol, vw) < 2 &&
                !cpu_allows(a, CPU_FEAT_AVX512VL, d->mn, line, col)) {
                return false;
            }
            /* 段前缀与地址前缀都在语句级发射（ADR-0023 D2）：手写编码
             * 路径同样需要它们，放在这里不必每条路径各写一遍。 */
            return emit_insn_form(a, d, f, ol, vw, gw, b, line, col);
        }
        /* 同一失配位置上的两个候选里，「内存缺显式宽度」比「只收寄存器的
         * 类型不符」更贴近用户要补的东西（ADR-0120 D1）：`cvtsi2sd xmm0,
         * [eax]` 的首个形式是只收寄存器的 `r32`（报 KIND），同一助记符的
         * `m32!/m64!` 形式在问尺寸（报 NEED_SIZE）；严格大于会让行序在前的
         * 那条抢走诊断，把「补个 dword」说成「必须是通用寄存器」，而 VEX
         * 形态（没有同位的只收寄存器候选）一直报得对。行序属于语义
         * （INV-04），所以平局规则改在这里而不是重排数据行。 */
        bool better = pos > best_pos;
        if (!better && pos == best_pos && tag == MATCH_NEED_SIZE &&
            best_tag == MATCH_KIND && pos < (int)ol->n &&
            ol->ops[pos].kind == OP_MEM) {
            better = true;
        }
        if (better) {
            best_pos = pos;
            best_tag = tag;
            best_type = f->ops[pos];
            best_vw = vw;
        }
        /* 宽度冲突单独记一份：它比「最靠后的失配位置」更贴近用户写错
         * 的地方。只认内存的**显式**宽度（`op->width > 0`）与正数
         * `mem_w` 的对比；随 L / 不限 / 远指针源（负值）交给既有路径。 */
        if (tag == MATCH_WIDTH && !width_op && pos < (int)ol->n &&
            ol->ops[pos].kind == OP_MEM && ol->ops[pos].width > 0) {
            const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[pos]];
            if (rd->mem_w > 0 && rd->mem_w != ol->ops[pos].width &&
                form_matches_kinds_only(ol, f)) {
                width_op = &ol->ops[pos];
                width_got = ol->ops[pos].width;
                width_want = rd->mem_w;
            }
        }
    }

    /* 有形式只差广播数量时，报广播数量错误比报操作数类型错误更贴近
     * 实际写错的地方（类型是匹配的，错的是 {1toN} 的 N）。 */
    if (bcst_mismatch) {
        diag_error_c_at("AS231", a->file, bcst_op->line, bcst_op->col,
                        "invalid broadcast count '{%dto%d}' for '%s'", 1,
                        bcst_got, d->mn);
        return false;
    }

    /* 有形式形状全中、只缺扩展：优先报能力缺口，否则用户会看到
     * 「操作数必须是 xmm/ymm」这类误导性提示。 */
    if (feat_full) {
        cpu_allows(a, feat_blocked, d->mn, line, col);
        return false;
    }

    /* 全部形式失败。个数都不符时按首个形式的期望个数报告。 */
    if (best_pos < 0) {
        if (high_skip) {
            for (int p = 0; p < (int)ol->n; p++) {
                const Operand *op = &ol->ops[p];
                if (op->kind == OP_REG && op->reg && op->reg->code > 15) {
                    diag_error_c_at("AS186", a->file, op->line, op->col,
                                    "register '%s' is not encodable by '%s': "
                                    "xmm/ymm 16-31 require an EVEX form",
                                    op->reg->name, d->mn);
                    return false;
                }
            }
        }
        if (egpr_skip && (egpr || mem_egpr)) {
            if (mem_egpr) {
                /* 形式级拒收沿用 AS264：该形式没有能承载 EGPR 地址的
                 * B4/X4 位（ADR-0184 D1）。 */
                diag_error_c_at("AS264", a->file, mem_egpr_at->line,
                                mem_egpr_at->col,
                                "extended general-purpose register '%s' is not "
                                "usable as a memory base or index",
                                mem_egpr->name);
                return false;
            }
            diag_error_c_at("AS269", a->file, egpr->line, egpr->col,
                            "register '%s' is not encodable by '%s': "
                            "GPR 16-31 require an APX REX2 form",
                            egpr->reg->name, d->mn);
            return false;
        }
        if (!cpu_feat_is_zero(feat_blocked)) {
            cpu_allows(a, feat_blocked, d->mn, line, col);
            return false;
        }
        if (imm_blocked) {
            const Operand *iop = &ol->ops[ol->n - 1];
            diag_error_c_at("AS232", a->file, iop->line, iop->col,
                            "no immediate form of '%s' matches the strict %d-bit"
                            " operand", d->mn, iop->width * 8);
            return false;
        }
        /* 装饰符把同个数（且唯一同个数）的非 EVEX 形式全部过滤掉时，
         * expect_nops 会静默返回 true（got==want），导致语句不报错、
         * 零字节输出。此路径必须报装饰符错误。 */
        bool same_nops = false;
        for (unsigned k = 0; k < d->n_forms; k++) {
            if (INSN_FORMS[d->first_form + k].nops == ol->n) {
                same_nops = true;
                break;
            }
        }
        if (same_nops) {
            for (int p = 0; p < (int)ol->n; p++) {
                if (ol->ops[p].mask || ol->ops[p].zeroing ||
                    ol->ops[p].bcst || ol->ops[p].rc) {
                    diag_error_c_at("AS233",
                                    a->file, ol->ops[p].line, ol->ops[p].col,
                                    "decorator is only valid on EVEX forms; "
                                    "instruction '%s' has no matching EVEX "
                                    "form",
                                    d->mn);
                    return false;
                }
            }
        }
        /* 操作数个数对得上、却一个形式都没走到：只可能是模式门控
         * （B16/B32/B64）把该助记符的全部形式排除了（`bits 32` 的
         * `les`/`lds`、`bits 64` 的 `pusha` 一族）。少了这条，
         * expect_nops 会因 got == want 静默返回 true——语句零字节输出
         * 且不报错（BUG-021）。 */
        if (same_nops && mode_skip) {
            diag_error_c_at("AS234", a->file, line, col,
                            "instruction '%s' is not available in %d-bit mode",
                            d->mn, a->bits);
            return false;
        }
        return expect_nops(a, d->mn, ol->n,
                           INSN_FORMS[d->first_form].nops, line, col);
    }
    /* 内存显式宽度与形式声明冲突。与 imm_range 同理放在 `best_pos < 0`
     * 之外：其他形式的末位失配会留下针对**它自己**的提示，把真正的
     * 原因盖掉（`mov dword [rax], es` → 「操作数 2 必须是通用寄存器」）。 */
    if (width_op) {
        diag_error_c_at("AS235", a->file, width_op->line, width_op->col,
                        "operand %d of '%s' must be a %d-byte memory operand "
                        "(explicit size is %d bytes)",
                        (int)(width_op - ol->ops) + 1, d->mn, width_want,
                        width_got);
        return false;
    }
    /* 形状全中、只有值放不进 32 位字段（ADR-0031 D2）。这条必须放在
     * `best_pos < 0` 之外：否则其他形式（`mov gprmW,gprW` 之类）会先留下
     * 「操作数 2 必须是通用寄存器」这种**针对另一个形式**的提示，把真正
     * 的原因（值域）盖掉。 */
    if (imm_range) {
        const Operand *iop = &ol->ops[ol->n - 1];
        diag_error_c_at("AS200", a->file, iop->line, iop->col,
                        "value %" PRId64
                        " out of range for '%s': a 64-bit operand takes a "
                        "sign-extended 32-bit immediate",
                        imm_range_v, d->mn);
        return false;
    }
    /* 有形式只是因为「非 64 位模式才可编码」被排除（N64），且**操作数
     * 本身是匹配的**：真实原因是模式，不是操作数写错。此时报「64 位模式
     * 不可用」比报「必须是 16 位寄存器」更贴近用户意图。
     * 判据必须是「忽略 n64 重跑一遍匹配也成立」——只看「有没有 r32
     * 操作数」会把 `mov es, eax` 这类**形状**不对的写法也报成模式问题
     * （`mov` 的 cr 行同样是 n64 + 2 操作数）。 */
    if (a->bits == 64) {
        for (unsigned k = 0; k < d->n_forms; k++) {
            const InsnForm *nf = &INSN_FORMS[d->first_form + k];
            if (!nf->n64 || nf->nops != ol->n) {
                continue;
            }
            int  vw2 = 0, gw2 = 0;
            bool same = true;
            for (unsigned p = 0; p < (unsigned)ol->n; p++) {
                if (match_insn_op(&ol->ops[p], nf->ops[p], &vw2, &gw2) !=
                    MATCH_OK) {
                    same = false;
                    break;
                }
            }
            if (same && insn_imm_selectable(a, nf, ol, gw2, NULL) ==
                            IMM_SEL_OK) {
                diag_error_c_at("AS202", a->file, line, col,
                                "instruction '%s' is not available in 64-bit "
                                "mode",
                                d->mn);
                return false;
            }
        }
    }
    report_match_error(a, d, ol, best_pos, best_tag, best_type, best_vw, line,
                       col);
    return false;
}


/* 操作数类别不符的文案。MATCH_KIND 与 MATCH_WIDTH 各查一列诊断类别
 * （`err_kind` / `err_width`），文案只有这一份：宽度冲突额外需要「期望的
 * 向量宽度」（`want_vw`）与「别提内存」（`reg_only`——操作数已经确定是
 * 寄存器，`或是一个内存操作数` 那半句是噪音）。 */
static void report_operand_class(Asm *a, const InsnDef *d, int type,
                                 const Operand *op, int pos, int cls,
                                 int want_vw, bool reg_only) {
    const InsnOpDesc *bd = &INSN_OP_DESCS[type];
    switch (cls) {
    case OPE_IMM8:
        diag_error_c_at("AS096", a->file, op->line, op->col,
                        "instruction requires an 8-bit immediate operand");
        return;
    case OPE_ST:
        diag_error_c_at("AS097", a->file, op->line, op->col,
                        "operand %d of '%s' must be an x87 stack register",
                        pos + 1, d->mn);
        return;
    case OPE_ST0:
        diag_error_c_at("AS098", a->file, op->line, op->col,
                        "operand %d of '%s' must be st(0)", pos + 1, d->mn);
        return;
    case OPE_AX:
        diag_error_c_at("AS099", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'ax'", pos + 1, d->mn);
        return;
    case OPE_CL:
        diag_error_c_at("AS100", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'cl'", pos + 1, d->mn);
        return;
    case OPE_AL:
        diag_error_c_at("AS101", a->file, op->line, op->col,
                        "operand %d of '%s' must be 'al'", pos + 1, d->mn);
        return;
    case OPE_IMM:
        diag_error_c_at("AS102", a->file, op->line, op->col,
                        "operand %d of '%s' must be an immediate operand",
                        pos + 1, d->mn);
        return;
    case OPE_MEM:
        diag_error_c_at("AS103", a->file, op->line, op->col,
                        "operand %d of '%s' must be a memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_VEC_REGMEM:
        diag_error_c_at("AS104", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm or ymm register or "
                        "a memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_GPR:
        /* reg_w 的单位是字节，文案要的是位——漏了 * 8 会印出「2-bit」。 */
        diag_error_c_at("AS105", a->file, op->line, op->col,
                        "operand %d of '%s' must be a %d-bit general register",
                        pos + 1, d->mn, bd->reg_w * 8);
        return;
    case OPE_GPR_RANGE:
        diag_error_c_at("AS106", a->file, op->line, op->col,
                        "operand %d of '%s' must be a 16/32/64-bit general "
                        "register",
                        pos + 1, d->mn);
        return;
    case OPE_GPR_REGMEM:
    case OPE_GPR_REGMEM_RANGE:
    case OPE_GPR_REGMEM_EXPL: {
        /* 宽度冲突时操作数**已经**是通用寄存器，再补「或是一个内存操作数」
         * 只是噪音：这三档在宽度路径上只保留寄存器侧的宽度要求（`setz ax`
         * 的文案因此与 TC-069 一致）。类别不符时才提内存。 */
        const char *alt = reg_only
                              ? ""
                              : cls == OPE_GPR_REGMEM_EXPL
                                    ? " or a memory operand with an explicit "
                                      "size"
                                    : " or a memory operand";
        if (cls == OPE_GPR_REGMEM_RANGE) {
            diag_error_c_at("AS106", a->file, op->line, op->col,
                            "operand %d of '%s' must be a 16/32/64-bit general "
                            "register%s",
                            pos + 1, d->mn, alt);
        } else {
            diag_error_c_at("AS105", a->file, op->line, op->col,
                            "operand %d of '%s' must be a %d-bit general "
                            "register%s",
                            pos + 1, d->mn, bd->reg_w * 8, alt);
        }
        return;
    }
    case OPE_VEC_MEM:
        diag_error_c_at("AS107", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm register or a "
                        "memory operand",
                        pos + 1, d->mn);
        return;
    case OPE_VEC: { /* 期望宽度：描述符固定宽度优先，其次共享向量宽度 */
        int want = bd->reg_w ? bd->reg_w : want_vw;
        diag_error_c_at("AS108", a->file, op->line, op->col,
                        "operand %d of '%s' must be a %s register",
                        pos + 1, d->mn,
                        want == 64 ? "zmm" : (want == 32 ? "ymm" : "xmm"));
        return;
    }
    case OPE_VEC3:
        diag_error_c_at("AS109", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm, ymm or zmm "
                        "register",
                        pos + 1, d->mn);
        return;
    case OPE_KREG:
        diag_error_c_at("AS110", a->file, op->line, op->col,
                        "operand %d of '%s' must be a mask register",
                        pos + 1, d->mn);
        return;
    case OPE_SREG:
        diag_error_c_at("AS111", a->file, op->line, op->col,
                        "operand %d of '%s' must be a segment register "
                        "(es, cs, ss or ds)",
                        pos + 1, d->mn);
        return;
    case OPE_CREG:
        diag_error_c_at("AS112", a->file, op->line, op->col,
                        "operand %d of '%s' must be a control register "
                        "(cr0, cr2-cr4 or cr8)",
                        pos + 1, d->mn);
        return;
    case OPE_DREG:
        diag_error_c_at("AS113", a->file, op->line, op->col,
                        "operand %d of '%s' must be a debug register "
                        "(dr0-dr7)",
                        pos + 1, d->mn);
        return;
    case OPE_TREG:
        diag_error_c_at("AS114", a->file, op->line, op->col,
                        "operand %d of '%s' must be a test register "
                        "(tr3-tr7)",
                        pos + 1, d->mn);
        return;
    case OPE_MMX:
        diag_error_c_at("AS115", a->file, op->line, op->col,
                        "operand %d of '%s' must be an mm register or a %d-byte "
                        "memory operand",
                        pos + 1, d->mn, bd->mem_w > 0 ? bd->mem_w : 8);
        return;
    case OPE_VSIB:
        diag_error_c_at("AS116", a->file, op->line, op->col,
                        "operand %d of '%s' must be a memory operand with a "
                        "%s vector index (e.g. [rax+%s2])",
                        pos + 1, d->mn,
                        bd->idx_w == 64 ? "zmm"
                        : (bd->idx_w == 32 ? "ymm" : "xmm"),
                        bd->idx_w == 64 ? "zmm"
                        : (bd->idx_w == 32 ? "ymm" : "xmm"));
        return;
    case OPE_FARPTR:
        diag_error_c_at("AS117", a->file, op->line, op->col,
                        "operand %d of '%s' must be a '<segment>:<offset>' "
                        "far pointer",
                        pos + 1, d->mn);
        return;
    default:
        diag_error_c_at("AS118", a->file, op->line, op->col,
                        "operand %d of '%s' must be an xmm or ymm register",
                        pos + 1, d->mn);
        return;
    }
}


/* 报告匹配失败原因。文案由 INSN_OP_DESCS 的诊断类别驱动：新增类型词
 * 复用既有类别即可，不需要在这里增加分支。 */
static void report_match_error(Asm *a, const InsnDef *d, const OperandList *ol,
                               int best_pos, int best_tag, int best_type,
                               int best_vw, int line, int col) {
    const Operand    *op = &ol->ops[best_pos];
    const InsnOpDesc *bd = &INSN_OP_DESCS[best_type];

    if (best_tag == MATCH_NEED_SIZE) {
        const char *sizes = bd->size_hint == OPH_WORD    ? "word"
                            : bd->size_hint == OPH_TWORD ? "tword"
                            : bd->size_hint == OPH_BYTE  ? "byte"
                            : bd->size_hint == OPH_DWORD ? "dword"
                                                         : "dword or qword";
        diag_error_c_at("AS119", a->file, op->line, op->col,
                        "operand size required for '%s' (add %s)", d->mn,
                        sizes);
        return;
    }
    if (best_tag == MATCH_WIDTH) {
        if (op->kind == OP_MEM) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'",
                            d->mn);
            return;
        }
        /* 寄存器侧的宽度冲突：与类别不符同源，只换一列诊断类别，并把
         * 期望宽度交给 OPE_VEC（`reg_only` 去掉「或是一个内存操作数」）。 */
        report_operand_class(a, d, best_type, op, best_pos, bd->err_width,
                             best_vw, true);
        return;
    }
    report_operand_class(a, d, best_type, op, best_pos, bd->err_kind, 0, false);
}

static bool dispatch_insn(Asm *a, const char *mn, int mline, int mcol,
                          OperandList *ol, SBuf *b, bool force_vex,
                          int vex_line, int vex_col) {
    int line = mline, col = mcol;

    /* fs/gs 是 82386 起才有的（regs.dat 的 cpu 列）。在统一入口拦，
     * 一处覆盖数据库形式、FIXED 形式与手写路径——行级 feature 做不到：
     * `mov r16/m16, sreg` 是一行覆盖全部段寄存器（ADR-0017 D2）。 */
    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind == OP_REG &&
            !reg_cpu_allows(a, op->reg, op->line, op->col)) {
            return false;
        }
    }

    /* APX 扩展寄存器（r16–r31）作内存基址/变址的 bit4 由 REX2 payload 的
     * B4/X4 承载（ADR-0184 D2），因此不再在入口拒绝；cpu 未启用 APX 时
     * 按能力缺口报 AS085。形式级的放行由匹配阶段的 `r2ok` 过滤决定。 */
    for (int k = 0; k < (int)ol->n; k++) {
        const Operand *op = &ol->ops[k];
        if (op->kind != OP_MEM) {
            continue;
        }
        const RegDef *cand[2] = {op->base, op->index};
        for (int j = 0; j < 2; j++) {
            const RegDef *r = cand[j];
            if (r && reg_is_gpr(r) && r->code > 15 &&
                !reg_cpu_allows(a, r, op->line, op->col)) {
                return false;
            }
        }
    }

    /* 字符串指令属于基线能力，不受 cpu 限制；只接受无操作数形式。
     * movsd/cmpsd 带操作数时继续按同名 SSE 指令处理。 */
    const StrInsnDef *str = string_lookup(mn);
    if (str && (ol->n == 0 || (strcasecmp(mn, "movsd") != 0 &&
                               strcasecmp(mn, "cmpsd") != 0))) {
        return enc_string(a, ol, str, b, line, col);
    }

    /* APX 条件比较/测试（ADR-0196）：`ccmp<cc>`/`ctest<cc>` 按 SCC
     * 后缀换成基础助记符，SCC 值由语句级字段交给 EVEX 发射。 */
    int cc_scc = ccmp_alias_scc(mn);
    if (cc_scc >= 0) {
        a->enc_scc = cc_scc;
        a->enc_mn = mn;
        const InsnDef *base = insn_db_lookup(ccmp_base_mnemonic(mn));
        if (base) {
            return enc_insn_db(a, base, ol, b, line, col, force_vex, vex_line,
                               vex_col);
        }
        /* 不可达：insns.dat 必含基础助记符 ccmp/ctest。 */
    }

    /* TC-227 / ADR-0167：NASM 别名。宽度固定别名在匹配前把源操作数的
     * 宽度补上（等价于写 byte/word），并校验寄存器源；纯改名别名直接
     * 换成基础助记符。诊断一律用别名原文。 */
    const RenameAlias *ra = rename_alias_lookup(mn);
    if (ra) {
        if (ra->src_w != 0) {
            if (ol->n != 2) {
                return expect_nops(a, mn, ol->n, 2, line, col);
            }
            Operand *src = &ol->ops[1];
            if (src->kind == OP_MEM) {
                if (src->width == 0) {
                    src->width = ra->src_w;
                } else if (src->width != ra->src_w) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (src->kind == OP_REG) {
                if (!reg_is_gpr(src->reg) || src->reg->width != ra->src_w) {
                    diag_error_c_at(
                        "AS105", a->file, src->line, src->col,
                        "operand 2 of '%s' must be a %d-bit general register",
                        mn, ra->src_w * 8);
                    return false;
                }
            }
        }
        const InsnDef *base = insn_db_lookup(ra->base);
        if (base) {
            return enc_insn_db(a, base, ol, b, line, col, force_vex, vex_line,
                               vex_col);
        }
        /* 不可达：别名表只登记数据表中存在的基础助记符。 */
    }

    /* 别名：把隐含 imm8 注入操作数表后走基础指令的通用编码。
     * 两组来源——谓词比较（`cmp<token><type>`，ADR-0118）与
     * PCLMULQDQ（固定 imm8，ADR-0121）。
     * 注入的操作数留在 ol 里，随语句正常释放；诊断用别名原文。 */
    InsnAlias ca;
    if (cmp_alias_parse(mn, &ca) || pclmul_alias_parse(mn, &ca)) {
        /* VEX 族接受三操作数；省略中位（两操作数）是 NASM 方言特性，
         * 与基础 `vcmpps` 的接受口径保持一致。k-only 别名（`eq_oq`）
         * 只接受 `k, src, src` 三操作数（ADR-0191 D3）。 */
        bool nops_ok = ca.k_only
                           ? (ol->n == 3)
                           : (ca.vex ? (ol->n == 3 || (a->nasm && ol->n == 2))
                                     : (ol->n == 2));
        if (!nops_ok) {
            return expect_nops(a, mn, ol->n, ca.vex ? 3 : 2, line, col);
        }
        /* k-only：目的必须是掩码寄存器（判据同 OPK_KREG）。VEX 目的
         * （xmm/ymm）NASM 拒绝，这里沿用 AS121 保持改动前行为。 */
        if (ca.k_only) {
            const Operand *dst = &ol->ops[0];
            if (dst->kind != OP_REG || !dst->reg || dst->reg->width != 0 ||
                dst->reg->mmx || dst->reg->tmm || dst->reg->code > 7) {
                diag_error_c_at("AS121", a->file, line, col,
                                "unsupported instruction '%s'", mn);
                return false;
            }
        }
        const InsnDef *base = insn_db_lookup(ca.base);
        if (!base) {
            diag_error_c_at("AS121", a->file, line, col,
                            "unsupported instruction '%s'", mn);
            return false;
        }
        LangExpr *e = (LangExpr *)xmalloc(sizeof *e);
        memset(e, 0, sizeof *e);
        e->kind = LANG_EXPR_NUMBER;
        e->line = line;
        e->col = col;
        e->u.text = ca.imm; /* 借用静态串，lang_expr_free 不释放 */
        Operand *op = &ol->ops[ol->n++];
        memset(op, 0, sizeof *op);
        op->kind = OP_IMM;
        op->imm = e;
        op->line = line;
        op->col = col;
        return enc_insn_db(a, base, ol, b, line, col, force_vex,
                           vex_line, vex_col);
    }

    /* 已迁移至模式数据库（tools/insns.dat）的指令由通用引擎编码；
     * CPU 能力要求随模式数据一同登记。 */
    const InsnDef *idf = insn_db_lookup(mn);
    if (idf) {
        /* 能力检查下放到逐形式（enc_insn_db）里做。InsnDef.feat 只是
         * 首形式的要求，在这里拦截会把同一助记符的其它形式（尤其要求
         * 更低/不同的 EVEX 形式）一并封死：FMA 的 VEX 行要 fma、EVEX
         * 行只要 avx512f，而 avx512f 的闭包不含 fma。 */
        return enc_insn_db(a, idf, ol, b, line, col, force_vex,
                           vex_line, vex_col);
    }

    /* 其余手写指令均为基线能力，不做 cpu 限制。 */
    if (strcasecmp(mn, "in") == 0 || strcasecmp(mn, "out") == 0) {
        return enc_in_out(a, ol, mn, b, line, col);
    }
    if (strcasecmp(mn, "sgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 0, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "sidt") == 0) {
        return enc_desc_mem(a, ol, mn, 1, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "lgdt") == 0) {
        return enc_desc_mem(a, ol, mn, 2, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "lidt") == 0) {
        return enc_desc_mem(a, ol, mn, 3, cpu_feat_zero(), 10, b, line, col);
    }
    if (strcasecmp(mn, "invlpg") == 0) {
        return enc_desc_mem(a, ol, mn, 7, CPU_FEAT_I386, 1, b, line, col);
    }
    if (strcasecmp(mn, "sldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 0, true, b, line, col);
    }
    if (strcasecmp(mn, "str") == 0) {
        return enc_desc_rm(a, ol, mn, false, 1, true, b, line, col);
    }
    if (strcasecmp(mn, "lldt") == 0) {
        return enc_desc_rm(a, ol, mn, false, 2, false, b, line, col);
    }
    if (strcasecmp(mn, "ltr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 3, false, b, line, col);
    }
    if (strcasecmp(mn, "verr") == 0) {
        return enc_desc_rm(a, ol, mn, false, 4, false, b, line, col);
    }
    if (strcasecmp(mn, "verw") == 0) {
        return enc_desc_rm(a, ol, mn, false, 5, false, b, line, col);
    }
    if (strcasecmp(mn, "smsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 4, true, b, line, col);
    }
    if (strcasecmp(mn, "lmsw") == 0) {
        return enc_desc_rm(a, ol, mn, true, 6, false, b, line, col);
    }
    diag_error_c_at("AS121", a->file, mline, mcol,
                    "unsupported instruction '%s'",
                    mn);
    return false;
}

bool encode_insn(Asm *a, const LangIrStmt *s, size_t body, SBuf *b,
                        bool force_vex, int vex_line, int vex_col) {
    const LangTok *head = &s->v[body];
    PrefixKind     pfx = PFX_NONE;

    if (prefix_kind(head->text, &pfx)) {
        /* 段前缀词（`fs movsb`）：fs/gs 是 386 起才有的。 */
        if (is_seg_prefix(pfx) &&
            !reg_cpu_allows(a, reg_lookup(head->text), head->line,
                            head->col)) {
            return false;
        }
        if (body + 1 >= s->n || s->v[body + 1].kind != LANG_TOK_IDENT) {
            diag_error_c_at("AS236", a->file, head->line, head->col,
                            "'%s' must be followed by an instruction",
                            head->text);
            return false;
        }
        head = &s->v[body + 1];
        body++;
        PrefixKind nested;
        if (prefix_kind(head->text, &nested)) {
            diag_error_c_at("AS237", a->file, head->line, head->col,
                            "'%s' cannot follow instruction prefix '%s'",
                            head->text, prefix_name(pfx));
            return false;
        }
    }

    if (a->asm86) {
        a->asm86_branch = asm86_branch_mnemonic(head->text);
        a->asm86_no_width =
            strcasecmp(head->text, "lds") == 0 ||
            strcasecmp(head->text, "les") == 0;

        /* `XLAT CS:K11`：段超越 + 裸符号只取段前缀，不编 ModRM
         * （insns.dat 的 xlat 是无操作数形式，ADR-0162 D2）。 */
        if ((strcasecmp(head->text, "xlat") == 0 ||
             strcasecmp(head->text, "xlatb") == 0) &&
            s->n - body == 4 && s->v[body + 1].kind == LANG_TOK_IDENT &&
            is_punct(&s->v[body + 2], ":") &&
            s->v[body + 3].kind == LANG_TOK_IDENT) {
            const RegDef *sr = reg_lookup(s->v[body + 1].text);
            if (sr && sr->sreg && sr->code >= 0 && sr->code <= 3) {
                put8(b, (unsigned)(0x26 + sr->code * 8));
                put8(b, 0xD7);
                return true;
            }
        }

        /* MASM 的隐式串操作：`LODS sym` / `STOS sym` 等按符号宽度选
         * b/w/d 形式，不产生 ModRM（ADR-0162 D2）。 */
        {
            static const struct {
                const char *mn;
                unsigned    op8, op16;
            } STR[] = {
                {"lods", 0xAC, 0xAD}, {"stos", 0xAA, 0xAB},
                {"movs", 0xA4, 0xA5}, {"scas", 0xAE, 0xAF},
                {"cmps", 0xA6, 0xA7},
            };
            for (size_t si = 0; si < sizeof STR / sizeof STR[0]; si++) {
                if (strcasecmp(head->text, STR[si].mn) != 0) {
                    continue;
                }
                if (s->n - body != 2 ||
                    s->v[body + 1].kind != LANG_TOK_IDENT) {
                    break;
                }
                int w = asm86_width_find(a, s->v[body + 1].text);
                if (w != 1 && w != 2 && w != 4) {
                    w = 1;
                }
                if (w == 4) {
                    put8(b, 0x66);
                }
                put8(b, w == 1 ? STR[si].op8 : STR[si].op16);
                return true;
            }
        }


        if ((strcasecmp(head->text, "jmp") == 0 ||
             strcasecmp(head->text, "call") == 0) &&
            s->n - body == 2 && s->v[body + 1].kind == LANG_TOK_IDENT) {
            const char *tname = s->v[body + 1].text;
            int64_t     dummy = 0;
            const LangSymbol *sym =
                asm_equ_find(a, tname, &dummy)
                    ? NULL
                    : lang_symtab_find(&a->syms, tname);
            bool far_label = sym != NULL && asm86_far_find(a, tname);
            if (sym && sym->section >= 0 &&
                (sym->section != a->cur || far_label) &&
                a->secs[sym->section].absolute && a->cur >= 0 &&
                a->secs[a->cur].absolute) {
                put8(b, strcasecmp(head->text, "jmp") == 0 ? 0xEA : 0x9A);
                put_le(b, sym->offset, 2);
                put_le(b, a->secs[sym->section].abs_base >> 4, 2);
                return true;
            }
        }

        /* FAR 过程里的裸 `RET`/`RET n`：MASM 编成 RETF（CB/CA）。 */
        if (strcasecmp(head->text, "ret") == 0 && a->proc_depth > 0 &&
            a->proc[a->proc_depth - 1].far) {
            if (body + 1 >= s->n) {
                put8(b, 0xCB);
                return true;
            }
            LangExpr *e = NULL;
            if (!asm_parse_expr(a, s->v + body + 1, s->n - body - 1, &e)) {
                return false;
            }
            int64_t v = 0;
            bool    eok = asm_eval(a, e, &v, REF_ACC_ADDR);
            lang_expr_free(e);
            if (!eok) {
                return false;
            }
            put8(b, 0xCA);
            put_le(b, (uint64_t)v, 2);
            return true;
        }
    }

    OperandList ol;
    ol.n = 0;
    bool ok = parse_operands(a, s, body + 1, &ol);
    /* `{rex2}` 与 `{vex}`/`{evex}`/`{nf}` 三类编码选择装饰符互斥
     * （ADR-0190 D1）。判定放在操作数解析之后：`{rex2}` 既可写在语句
     * 头，也可紧邻助记符之后（后者由 parse_operands 的
     * extract_tail_decorator 记录），此时两个标志才都可靠；同时它也在
     * 数据库/手写/字符串指令全部分派之前，一处覆盖所有路径。冲突必须
     * 先于「本助记符有没有 VEX/REX2 形式」报告，否则 `{rex2} {vex} add`
     * 会落进 AS259、`{vex} vaddps {rex2}` 会落进 AS267。`{nf}` 已置
     * enc_evex，故只看 enc_evex。 */
    if (ok && a->enc_rex2 && (force_vex || a->enc_evex)) {
        int cline = vex_line ? vex_line : head->line;
        int ccol = vex_line ? vex_col : head->col;
        diag_error_c_at("AS268", a->file, cline, ccol,
                        "'{rex2}' cannot be combined with '{vex}', '{evex}' "
                        "or '{nf}'");
        ok = false;
    }
    /* APX SCC（ADR-0196）：助记符后缀给出 SCC，DFV 既可写
     * `{dfv=...}`（parse_operands 已摘），也可写成第一个 0..15 常量。
     * 常量在这里求值并从操作数表摘掉，使形式匹配仍按 2 个机器操作数
     * 进行；符号表达式必须在当前 pass 可解析（等价 NASM 的 spec4）。 */
    int scc = ok ? ccmp_alias_scc(head->text) : -1;
    if (ok && scc >= 0) {
        a->enc_scc = scc;
        a->enc_mn = head->text;
    }
    if (ok && scc >= 0 && !a->enc_dfv_set && ol.n > 0 &&
        ol.ops[0].kind == OP_IMM) {
        int64_t dfv = 0;
        if (!asm_eval(a, ol.ops[0].imm, &dfv, REF_ACC_ADDR)) {
            ok = false;
        } else if (dfv < 0 || dfv > 15) {
            diag_error_c_at("AS274", a->file, ol.ops[0].line, ol.ops[0].col,
                            "default flags value must be 0..15");
            ok = false;
        } else {
            a->enc_dfv = (unsigned char)dfv;
            a->enc_dfv_set = 1;
            operand_free(&ol.ops[0]);
            for (int k = 1; k < ol.n; k++) {
                ol.ops[k - 1] = ol.ops[k];
            }
            ol.n--;
            memset(&ol.ops[ol.n], 0, sizeof ol.ops[0]);
        }
    }
    if (ok && a->enc_dfv_set && scc < 0) {
        diag_error_c_at("AS272", a->file, head->line, head->col,
                        "'{dfv=...}' is only valid with ccmp/ctest");
        ok = false;
    }
    if (ok && scc >= 0 && !a->enc_dfv_set) {
        diag_error_c_at("AS273", a->file, head->line, head->col,
                        "ccmp/ctest require a default flags operand "
                        "('{dfv=...}' or 0..15 constant)");
        ok = false;
    }
    /* ASM86：`TEST reg,mem` 与 `TEST mem,reg` 是同一编码，tatum 的
     * 形式表只收后者；交换一次再匹配（ADR-0162 D2）。 */
    if (ok && a->asm86 && ol.n == 2 && strcasecmp(head->text, "test") == 0 &&
        ol.ops[0].kind == OP_REG && ol.ops[1].kind == OP_MEM) {
        Operand t = ol.ops[0];
        ol.ops[0] = ol.ops[1];
        ol.ops[1] = t;
    }
    /* 段超越是单条指令级的前缀：`mov es:[bx], ds:[si]` 这类两个段前缀
     * 的写法必须在这里拦掉（发射阶段才拦会给出一条匹配失败的错）。 */
    if (ok) {
        int nseg = 0;
        for (int k = 0; k < ol.n; k++) {
            if (ol.ops[k].seg) {
                nseg++;
            }
        }
        if (nseg > 1) {
            diag_error_c_at("AS228", a->file, ol.ops[0].line, ol.ops[0].col,
                            "at most one segment override is allowed per "
                            "instruction");
            ok = false;
        }
    }
    if (ok && pfx != PFX_NONE) {
        ok = validate_prefix(a, pfx, head, &ol, head->line, head->col);
    }

    SBuf tmp;
    sbuf_init(&tmp);
    Section *cur_sec = &a->secs[a->cur];
    size_t   reloc_base = cur_sec->n_relocs;
    size_t   body_base = b->len;
    if (ok) {
        ok = dispatch_insn(a, head->text, head->line, head->col, &ol, &tmp,
                           force_vex, vex_line, vex_col);
    }
    /* 指令体首字节是 0x9B（FWAIT）时要先发它：x87 的 WAIT 变体
     * （fstsw/fstcw/fstenv/fsave）编出来的是「FWAIT 指令 + 带前缀的指令」，
     * 而 `9B` 是独立指令、不是可被前缀修饰的操作码，所以它必须排在
     * 段超越与 0x67 之前——NASM 发 `9B 67 DD 38`，反过来的
     * `67 9B DD 38` 虽然等价解码但字节不同（BUG-032 / ADR-0122 D3）。
     * 无前缀时两种写法字节相同，因此剥离后统一按此顺序发出。 */
    size_t body_off = 0;
    if (ok && tmp.len > 0 && (unsigned char)tmp.data[0] == 0x9B) {
        put8(b, 0x9B);
        body_off = 1;
    }
    /* 前缀组：语句级 rep/lock → 段超越 → 0x67（ADR-0023 D2）。
     * 指令体在 tmp 里自己发 0x66/REX，所以这三行必须写在拼装之前。 */
    if (ok && pfx != PFX_NONE) {
        put8(b, prefix_byte(pfx));
    }
    if (ok) {
        ok = emit_seg_prefix(a, &ol, b);
    }
    if (ok) {
        ok = emit_addr_prefix(a, &ol, b);
    }
    /* 被剥掉的首字节也是「指令体位移」的一部分，但 `tmp` 内的重定位与
     * RIP 回填偏移都相对 tmp 起点，所以换算时要把它减掉。 */
    int body_shift = (int)(b->len - body_base) - (int)body_off;
    if (ok && body_shift > 0) {
        /* 指令体内记录的重定位偏移与 RIP 回填项都相对 tmp 起点。 */
        for (size_t k = reloc_base; k < cur_sec->n_relocs; k++) {
            cur_sec->relocs[k].offset += (uint64_t)body_shift;
        }
    }
    if (ok && tmp.len > body_off) {
        sbuf_putn(b, tmp.data + body_off, tmp.len - body_off);
    }
    if (ok) {
        ok = resolve_rip_fixes(a, b, body_shift);
    }
    sbuf_free(&tmp);
    for (int i = 0; i < ol.n; i++) {
        operand_free(&ol.ops[i]);
    }
    return ok;
}
