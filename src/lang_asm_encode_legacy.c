#include "lang_asm_internal.h"

/* lang_asm_encode_legacy.c: 手写编码路径：字符串、in/out、描述符与 VEX/EVEX 前缀。 */

bool enc_string(Asm *a, OperandList *ol, const StrInsnDef *d, SBuf *b,
                       int line, int col) {
    if (!expect_nops(a, d->mn, ol->n, 0, line, col)) {
        return false;
    }
    /* 操作数大小前缀随模式：默认 16 位时 movsw 无需前缀、movsd 需要
     * 0x66；默认 32/64 位时相反。movsq 在 16 位模式不存在。 */
    if (d->width == 2) {
        if (a->bits != 16) {
            put8(b, 0x66);
        }
    } else if (d->width == 4) {
        if (a->bits == 16) {
            put8(b, 0x66);
        }
    } else if (d->width == 8) {
        if (a->bits != 64) {
            diag_error_c_at("AS168", a->file, line, col,
                            "64-bit string instruction '%s' is not available "
                            "in %d-bit mode",
                            d->mn, a->bits);
            return false;
        }
        put8(b, 0x48);
    }
    put8(b, d->opc);
    return true;
}


/* ================================================================
 * 浮点指令编码：SSE 标量 / 打包逻辑
 * ================================================================ */

/* xmm/m 形式的 SSE 编码：强制前缀 + REX + 1..3 字节操作码 + ModRM。 */

/* ---------------- SSE4.1：插入/提取 ---------------- */

/* 提取 8 位立即数并校验范围；成功时 *v 为值。 */
bool sse_imm8_operand(Asm *a, const Operand *imm, int line, int col,
                             int64_t *v) {
    if (lang_fmt_is_obj(a->format) && imm->kind == OP_IMM &&
        expr_has_symbol(a, imm->imm)) {
        diag_error_c_at("AS177", a->file, imm->line, imm->col,
                        "symbol reference is not allowed in an 8-bit immediate");
        return false;
    }
    if (imm->kind != OP_IMM) {
        diag_error_c_at("AS096", a->file, imm->line, imm->col,
                        "instruction requires an 8-bit immediate operand");
        return false;
    }
    if (!eval_maybe_symbol(a, imm->imm, v, REF_ACC_ADDR) ||
        !check_value(a, *v, 8, false, line, col, "immediate")) {
        return false;
    }
    return true;
}


/* 提取 32 位立即数（XOP 的 +id，TBM bextr）并校验范围；成功时 *v 为值。
 * 对象格式下拒绝符号引用，与 VEX/XOP 的 +ib 口径一致（AS199 的文案不
 * 绑定立即数宽度）；常量按无符号 32 位值域检查。 */
bool xop_imm32_operand(Asm *a, const Operand *imm, const char *mn,
                              int line, int col, int64_t *v) {
    if (lang_fmt_is_obj(a->format) && imm->kind == OP_IMM &&
        expr_has_symbol(a, imm->imm)) {
        diag_error_c_at("AS199", a->file, imm->line, imm->col,
                        "symbol reference is not allowed in the immediate "
                        "operand of '%s'", mn);
        return false;
    }
    if (!eval_maybe_symbol(a, imm->imm, v, REF_ACC_ADDR) ||
        !check_value(a, *v, 32, false, line, col, "immediate")) {
        return false;
    }
    return true;
}


/* ================================================================
 * 整数扩展指令编码
 * ================================================================ */

/* 判断助记符是否以前缀开头（大小写不敏感），返回后缀起始位置。 */

/* cmovcc/setcc 的条件码：复用 jcc 的条件表。 */

/* in/out：累加器固定为 al/ax/eax，端口为 dx 或 8 位立即数。 */
bool enc_in_out(Asm *a, OperandList *ol, const char *mn, SBuf *b,
                       int line, int col) {
    bool is_in = strcasecmp(mn, "in") == 0;

    if (!expect_nops(a, mn, ol->n, 2, line, col)) {
        return false;
    }
    Operand *acc = is_in ? &ol->ops[0] : &ol->ops[1];
    Operand *port = is_in ? &ol->ops[1] : &ol->ops[0];

    if (acc->kind != OP_REG || !reg_is_gpr(acc->reg) ||
        acc->reg->code != 0 || acc->reg->high8 ||
        (acc->reg->width != 1 && acc->reg->width != 2 &&
         acc->reg->width != 4)) {
        diag_error_c_at("AS178", a->file, acc->line, acc->col,
                        "'%s' accumulator must be al, ax or eax", mn);
        return false;
    }
    int w = acc->reg->width;

    if (width_needs_i386(a, w)) {
        diag_error_c_at("AS179", a->file, acc->line, acc->col,
                        "32-bit operand of '%s' requires 80386 or later", mn);
        return false;
    }
    /* 累加器的操作数尺寸前缀（ADR-0020 D1）：16 位模式下用 eax 要发
     * 0x66，32/64 位模式下用 ax 要发 0x66。rax 不存在（见上方宽度校验）。 */
    int size_pfx = want_size_prefix(a, w);

    if (port->kind == OP_REG) {
        if (!reg_is_gpr(port->reg) || port->reg->code != 2 ||
            port->reg->width != 2) {
            diag_error_c_at("AS180", a->file, port->line, port->col,
                            "'%s' port register must be dx", mn);
            return false;
        }
        if (size_pfx) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xEC : 0xED)
                      : (w == 1 ? 0xEE : 0xEF));
        return true;
    }
    if (port->kind == OP_IMM) {
        if (lang_fmt_is_obj(a->format) && expr_has_symbol(a, port->imm)) {
            diag_error_c_at("AS177", a->file, port->line, port->col,
                            "symbol reference is not allowed in an 8-bit "
                            "immediate");
            return false;
        }
        int64_t v;
        if (!eval_maybe_symbol(a, port->imm, &v, REF_ACC_ADDR)) {
            return false;
        }
        if (!check_value(a, v, 8, false, line, col, "an 8-bit port number")) {
            return false;
        }
        if (size_pfx) {
            put8(b, 0x66);
        }
        put8(b, is_in ? (w == 1 ? 0xE4 : 0xE5)
                      : (w == 1 ? 0xE6 : 0xE7));
        put_le(b, (uint64_t)v, 1);
        return true;
    }
    diag_error_c_at("AS181", a->file, port->line, port->col,
                    "'%s' port operand must be dx or an 8-bit immediate", mn);
    return false;
}


/* sgdt/sidt/lgdt/lidt/invlpg：0F 01 /ext，仅内存操作数。
 * feat 是「除 80286 之外的额外能力要求」（invlpg 属 80386），0 表示无。 */
bool enc_desc_mem(Asm *a, OperandList *ol, const char *mn, int ext,
                         CpuFeat feat, int want_width, SBuf *b, int line,
                         int col) {
    /* 手写编码器不经过模式数据库，映射级门控抓不到，须在入口判一次
     * （见 enc_insn_db 的同名规则）。0F 双字节空间本身是 80286 才有的，
     * 故 I286 恒判一次；invlpg 另需 80386——只在 I286 之上判 386 会把
     * 8086 的文案退化成「缺 i386」（BUG-022）。 */
    if (!cpu_allows(a, CPU_FEAT_I286, mn, line, col)) {
        return false;
    }
    if (!cpu_feat_is_zero(feat) && !cpu_allows(a, feat, mn, line, col)) {
        return false;
    }
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *m = &ol->ops[0];
    if (m->kind != OP_MEM) {
        diag_error_c_at("AS182", a->file, m->line, m->col,
                        "'%s' requires a memory operand", mn);
        return false;
    }
    if (m->width && want_width && m->width != want_width) {
        diag_error_c_at("AS120", a->file, line, col,
                        "operand size mismatch in '%s'",
                        mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (!m->rip_rel) {
        if (!mem_analyze(a, m, &me, 0, op_access(a, m))) {
            return false;
        }
        use_me = true;
    }
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, false, ext, m, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, 0x01);
    return emit_modrm(a, b, m, ext, use_me ? &me : NULL, line, col);
}


/* sldt/str/lldt/ltr/verr/verw（0F 00 /ext）与 smsw/lmsw（0F 01 /ext）。 */
bool enc_desc_rm(Asm *a, OperandList *ol, const char *mn, bool map01,
                        int ext, bool allow_wide, SBuf *b, int line, int col) {
    /* 同 enc_desc_mem：手写路径的 0F 映射级门控。 */
    if (!cpu_allows(a, CPU_FEAT_I286, mn, line, col)) {
        return false;
    }
    if (!expect_nops(a, mn, ol->n, 1, line, col)) {
        return false;
    }
    Operand *op = &ol->ops[0];
    int      w = 2;

    if (op->kind == OP_REG) {
        if (!reg_is_gpr(op->reg)) {
            diag_error_c_at("AS183", a->file, op->line, op->col,
                            "'%s' requires a 16-bit register or memory operand",
                            mn);
            return false;
        }
        w = op->reg->width;
        if (w != 2 && !(allow_wide && (w == 4 || w == 8))) {
            diag_error_c_at("AS184", a->file, op->line, op->col,
                            allow_wide
                            ? "'%s' requires a 16-, 32- or 64-bit register"
                            : "'%s' requires a 16-bit register",
                            mn);
            return false;
        }
        /* 16 位模式没有 r64 形式；缺这道检查会静默按 r/m16 编码。 */
        if (w == 8 && a->bits != 64) {
            diag_error_c_at("AS185", a->file, op->line, op->col,
                            "64-bit operand is not available in %d-bit mode",
                            a->bits);
            return false;
        }
        /* 32 位形式是 80386 才有的（sldt/str/smsw 的 0x66 版）。 */
        if (width_needs_i386(a, w)) {
            diag_error_c_at("AS179", a->file, op->line, op->col,
                            "32-bit operand of '%s' requires 80386 or later", mn);
            return false;
        }
    } else if (op->kind == OP_MEM) {
        if (op->width && op->width != 2) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'", mn);
            return false;
        }
    } else {
        diag_error_c_at("AS183", a->file, op->line, op->col,
                        "'%s' requires a 16-bit register or memory operand", mn);
        return false;
    }

    MemEnc me;
    bool   use_me = false;
    if (op->kind == OP_MEM && !op->rip_rel) {
        if (!mem_analyze(a, op, &me, 0, op_access(a, op))) {
            return false;
        }
        use_me = true;
    }
    /* 操作数大小前缀（ADR-0011）：sldt/str/smsw 的寄存器目的宽度随
     * 0x66 变化（16/32/64 三种形式），故寄存器目的在「宽度 != 模式
     * 默认宽度」时发 0x66；内存形式的宽度由操作码固定为 r/m16，
     * 66 不改语义，照 NASM 不发。0x66 是 legacy 前缀，必须在 REX 之前。 */
    bool size_pfx = allow_wide && op->kind == OP_REG &&
                    want_size_prefix(a, w);
    int  rex = 0;
    bool need = false;
    if (!build_rex(a, w == 8, ext, op, use_me ? &me : NULL, ol->ops, 1, line,
                   col, &rex, &need)) {
        return false;
    }
    if (size_pfx) {
        put8(b, 0x66);
    }
    if (need) {
        put8(b, rex);
    }
    put8(b, 0x0F);
    put8(b, map01 ? 0x01 : 0x00);
    return emit_modrm(a, b, op, ext, use_me ? &me : NULL, line, col);
}


/* setcc：0F 90+cc /r，目标为 8 位寄存器或内存；内存需显式宽度。 */

/* ================================================================
 * 浮点指令编码：AVX/AVX2（VEX）
 * ================================================================ */

/* 向量寄存器：xmm（16 字节）或 ymm（32 字节）。 */
/* 向量寄存器（含 zmm：16/32/64 位）。 */
bool is_vec_reg_any(const Operand *op) {
    return op->kind == OP_REG && op->reg &&
           (op->reg->width == 16 || op->reg->width == 32 ||
            op->reg->width == 64);
}

bool is_vec_reg(const Operand *op) {
    return op->kind == OP_REG &&
           (op->reg->width == 16 || op->reg->width == 32);
}


/* VEX 与 legacy SSE 的 ModRM.rm 只有 REX.B 一位扩展，只能寻址 0..15 号
 * 向量寄存器；xmm16-31 / ymm16-31 是 AVX-512（EVEX）专有。缺这道检查
 * 时 bit4 会被悄悄丢掉，编成另一个寄存器——RISK-01 那一类静默错误。 */
static bool check_vec_rm_range(Asm *a, const Operand *rm, const char *mn) {
    if (!rm->reg || rm->reg->code <= 15) {
        return true;
    }
    diag_error_c_at("AS186", a->file, rm->line, rm->col,
                    "register '%s' is not encodable by '%s': xmm/ymm 16-31 "
                    "require an EVEX form",
                    rm->reg->name, mn);
    return false;
}


/* 发射 VEX 前缀（2 或 3 字节）。r/x/bl 分别为 ModRM.reg、SIB.index、
 * ModRM.rm/base 的高位。 */
void emit_vex_prefix(SBuf *b, int map, int pp, bool w, int l,
                            int vvvv, bool r, bool x, bool bl) {
    if (map == 1 && !w && !x && !bl) {
        /* 2 字节 VEX：C5 R̄ vvvv L pp */
        put8(b, 0xC5);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    } else {
        /* 3 字节 VEX：C4 R̄X̄B̄ mmmmm | W vvvv L pp */
        put8(b, 0xC4);
        put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((x ? 0 : 1) << 6) |
                           ((bl ? 0 : 1) << 5) | (map & 0x1F)));
        put8(b, (unsigned)((w ? 0x80 : 0) | ((~vvvv & 0xF) << 3) |
                           (l << 2) | pp));
    }
}


/* 发射 XOP 前缀（3 字节：8F R̄X̄B̄|map | W v̄vvv L pp）。字段语义与 VEX
 * 三字节形式相同，只是首字节为 0x8F、map 取 8/9/10（ADR-0153）。 */
void emit_xop_prefix(SBuf *b, int map, int pp, bool w, int l,
                            int vvvv, bool r, bool x, bool bl) {
    put8(b, 0x8F);
    put8(b, (unsigned)(((r ? 0 : 1) << 7) | ((x ? 0 : 1) << 6) |
                       ((bl ? 0 : 1) << 5) | (map & 0x1F)));
    put8(b, (unsigned)((w ? 0x80 : 0) | ((~vvvv & 0xF) << 3) |
                       (l << 2) | pp));
}


/* VEX 前缀 + 可选操作码 + ModRM。
 *
 * map：1=0F、2=0F38、3=0F3A；pp：0、1=66、2=F3、3=F2。
 * l：0=128 位、1=256 位；vvvv：第二源寄存器（无第二源时传 0xF）。
 * reg_field：ModRM.reg；rm：ModRM.rm 操作数。
 * vec_rm：rm 必须是向量寄存器；kreg_rm：rm 必须是掩码寄存器；
 * tmm_rm：rm 必须是 tile 寄存器；force_sib：内存操作数强制带 SIB
 * （m512sib，AMX）。三者都为 false 时 rm 必须是通用寄存器。
 * rm_vec_w：向量 rm 的期望宽度（0 表示随 l）；mem_w：内存期望宽度
 * （0 表示随向量宽度，-1 表示不检查）。xop 为真时发射 XOP 前缀（map 8/9/10）。 */
bool emit_vex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int l,
                           int vvvv, int reg_field, const unsigned char *opc,
                           int nopc, const Operand *rm, bool vec_rm,
                           bool kreg_rm, bool tmm_rm, int rm_vec_w, int mem_w,
                           bool xop, bool force_sib,
                           const char *mn, int line, int col) {
    if (reg_field < 0 || reg_field > 15 || vvvv < 0 || vvvv > 15) {
        diag_error_c_at("AS187", a->file, line, col,
                        "invalid VEX register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (kreg_rm) {
            if (!rm->reg || rm->reg->width != 0 || rm->reg->mmx ||
                rm->reg->code > 7) {
                diag_error_c_at("AS188", a->file, rm->line, rm->col,
                                "'%s' requires a mask register", mn);
                return false;
            }
        } else if (tmm_rm) {
            /* 类型匹配已保证是 tile 寄存器；这里只防内部错配。 */
            if (!rm->reg || !rm->reg->tmm) {
                return false;
            }
        } else if (vec_rm) {
            if (!is_vec_reg(rm)) {
                diag_error_c_at("AS189", a->file, rm->line, rm->col,
                                "'%s' requires an xmm or ymm register or memory "
                                "operand",
                                mn);
                return false;
            }
            if (!check_vec_rm_range(a, rm, mn)) {
                return false;
            }
            int want = rm_vec_w ? rm_vec_w : (l ? 32 : 16);
            if (rm->reg->width != want) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (!reg_is_gpr(rm->reg) || rm->reg->high8) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (mem_w > 0) {
            if (rm->width != 0 && rm->width != mem_w) {
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (mem_w == 0) {
            if (l == 0) {
                if (rm->width != 0 && rm->width != 16) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (rm->width != 0) {
                /* 256 位内存操作数没有对应的显式宽度前缀 */
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me, 0, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }
    /* AMX 的 m512sib（ADR-0159 D2）：即使没有变址也必须保留 SIB，
     * index=4 表示「步长 0」。mem_analyze 只在有变址或基址为 rsp
     * 时才置 has_sib；带基址的其余情况在这里补齐。 */
    if (force_sib && use_me && !me.has_sib && rm->base) {
        me.has_sib = true;
        me.rm = 4;
        me.sib_base = rm->base->code & 7;
        me.sib_index = rm->index ? (rm->index->code & 7) : 4;
        me.sib_scale = rm->scale ? rm->scale : 1;
    }

    bool ext_r = reg_field >= 8;
    bool ext_x = use_me && me.rex_x;
    bool ext_b = rm->kind == OP_REG ? rm->reg->code >= 8
                                    : (use_me && me.rex_b);
    if (xop) {
        emit_xop_prefix(b, map, pp, w, l, vvvv, ext_r, ext_x, ext_b);
    } else {
        emit_vex_prefix(b, map, pp, w, l, vvvv, ext_r, ext_x, ext_b);
    }
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}


/* EVEX 前缀（4 字节：62 P0 P1 P2）。
 * map：1=0F、2=0F38、3=0F3A、4=MAP4（APX，ADR-0170）、5=MAP5、6=MAP6
 * （与 InsnForm.map 一致，ADR-0133）；ll：0=128、1=256、2=512；
 * vvvv：NDS/NDD 源（无第二源传 0xF）。
 * p0_ext：P0 高四位（R3/X3/B3/R4 补码位，由调用方按操作数计算）；
 * v4：P2 bit3（V4）。常规形式是 vvvv 的 bit4 补码；VSIB 形式
 * （gather/scatter，vvvv 恒为保留值）改由索引寄存器的 bit4 占用；
 * b：EVEX.b（广播/SAE）；z：零合并；aaa：掩码 0..7。
 * P1 的 bit2 是 AVX-512 固定位，恒为 1（早期版本误把它当作索引
 * bit4 的补码位，见 design-insn-tables.md §4.1）。 */
static void emit_evex_prefix(SBuf *b, int map, int pp, bool w, int ll,
                             int vvvv, int p0_ext, bool v4, bool br, bool z,
                             int aaa) {
    /* P0 bit3 在常规 EVEX 里是保留位（必须为 0），只有 APX map4 把它
     * 借作 rm 的 bit4（B4 补码，ADR-0172 D2）。掩码按 map 分开取，
     * 其它映射的 bit3 恒不参与，字节与放宽前一致。 */
    int p0_mask = map == 4 ? 0xF8 : 0xF0;
    put8(b, 0x62);
    put8(b, (unsigned)((p0_ext & p0_mask) | (map & 0x0F)));
    put8(b, (unsigned)((w ? 0x80 : 0) | 0x04 | ((~vvvv & 0xF) << 3) |
                       (pp & 3)));
    put8(b, (unsigned)((z ? 0x80 : 0) | ((ll & 3) << 5) | (br ? 0x10 : 0x00) |
                       (v4 ? 0x08 : 0x00) | (aaa & 7)));
}


/* EVEX 前缀 + 操作码 + ModRM。disp8 按元组 N 压缩（N=0 时恒 disp32）。
 * vec_rm：rm 必须是向量寄存器；kreg_rm：rm 必须是掩码寄存器。 */
bool emit_evex_modrm(Asm *a, SBuf *b, int map, int pp, bool w, int ll,
                            int vvvv, int reg_field, const unsigned char *opc,
                            int nopc, const Operand *rm, bool vec_rm,
                            bool kreg_rm, int rm_vec_w, int mem_w, int tuple_n,
                            bool z, int aaa, bool br, const char *mn, int line,
                            int col, int scc, int dfv) {
    if (reg_field < 0 || reg_field > 31 || vvvv < 0 || vvvv > 31) {
        diag_error_c_at("AS192", a->file, line, col,
                        "invalid EVEX register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (kreg_rm) {
            /* 掩码寄存器 k0..k7 直接编码在 ModRM.rm 的 3 位中，无扩展位。 */
            if (!rm->reg || rm->reg->width != 0 || rm->reg->mmx ||
                rm->reg->code > 7) {
                diag_error_c_at("AS188", a->file, rm->line, rm->col,
                                "'%s' requires a mask register", mn);
                return false;
            }
        } else if (vec_rm) {
            if (!is_vec_reg_any(rm)) {
                diag_error_c_at("AS193", a->file, rm->line, rm->col,
                                "'%s' requires an xmm, ymm or zmm register or "
                                "memory operand",
                                mn);
                return false;
            }
            int want = rm_vec_w ? rm_vec_w
                                : (ll == 0 ? 16 : (ll == 1 ? 32 : 64));
            if (rm->reg->width != want) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (rm->reg && rm->reg->tmm && rm->reg->code <= 7) {
            /* AMX-AVX512（ADR-0161）：tmm 直接编码在 ModRM.rm 的 3 位中。 */
        } else if (!reg_is_gpr(rm->reg) || rm->reg->high8) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (rm->vsib) {
            /* VSIB（gather/scatter）：内存操作数没有显式宽度语义，NASM
             * 接受 `dword [rax+xmm2]` 但忽略它，字节与无前缀一致。 */
        } else if (mem_w > 0) {
            if (rm->width != 0 && rm->width != mem_w) {
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        } else if (mem_w == 0) {
            if (ll == 0) {
                if (rm->width != 0 && rm->width != 16) {
                    diag_error_c_at("AS120", a->file, line, col,
                                    "operand size mismatch in '%s'", mn);
                    return false;
                }
            } else if (rm->width != 0) {
                /* 256/512 位内存操作数没有对应的显式宽度前缀 */
                diag_error_c_at("AS120", a->file, line, col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        /* TFV：全向量元组，N 随形式宽度（128/256/512 -> 16/32/64）。
         * T1S（VSIB）在数据行里直接登记为元素字节数（T4/T8）。 */
        int n = tuple_n == 0xFF ? (16 << ll) : tuple_n;
        if (!mem_analyze(a, rm, &me, n, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }

    /* P0 高四位（均为"未占用该扩展位时置 1"）：
     *   R3 = reg 的 bit3，R4 = reg 的 bit4；
     *   B3 = rm/base 的 bit3；向量寄存器 rm 的 bit4（B4）占用 X3
     *   槽位；内存操作数的 X3 为索引 bit3。
     * 索引 bit4：常规 SIB 的 GPR 索引最大 15，该位恒为 0；VSIB 的向量
     * 索引可达 31，其 bit4 由 P2 的 V' 承载（见下）。 */
    int p0_ext = (reg_field & 8 ? 0x00 : 0x80) |
                 (reg_field & 16 ? 0x00 : 0x10);
    if (rm->kind == OP_REG) {
        /* APX map4（ADR-0172 D2）：rm 的 bit4 走 P0 bit3，且**不取补**
         * （NASM 实测：r16/r31 该位为 1，rax 为 0），也不占用向量形式的
         * X3（bit6）槽位。 */
        if (map == 4) {
            /* X3 槽位不参与（恒置 1），rm 的 bit4 直接落 P0 bit3。 */
            p0_ext |= 0x40 | (rm->reg->code & 8 ? 0x00 : 0x20) |
                      (rm->reg->code & 16 ? 0x08 : 0x00);
        } else {
            p0_ext |= (rm->reg->code & 8 ? 0x00 : 0x20) |
                      (rm->reg->code & 16 ? 0x00 : 0x40);
        }
    } else {
        p0_ext |= (rm->base && (rm->base->code & 8) ? 0x00 : 0x20) |
                  (rm->index && (rm->index->code & 8) ? 0x00 : 0x40);
    }
    /* VSIB：vvvv 是保留值，V' 被借用为索引寄存器的 bit4（补码）。 */
    bool vsib = rm->kind == OP_MEM && rm->vsib;
    bool v4 = vsib ? !(rm->index->code & 16) : !(vvvv & 16);

    if (scc >= 0) {
        /* APX SCC（ADR-0196）：P1 的 vvvv 是 DFV 直接值，P2 = 0b000 d ssss。
         * ND 恒 0，故 byte3 高 4 位全 0；LL/NF/aaa/V4 都不参与。 */
        put8(b, 0x62);
        put8(b, (unsigned)((p0_ext & 0xF8) | 4));
        put8(b, (unsigned)((w ? 0x80 : 0) | 0x04 |
                           ((dfv & 0x0F) << 3) | (pp & 3)));
        put8(b, (unsigned)(scc & 0x0F));
    } else {
        emit_evex_prefix(b, map, pp, w, ll, vvvv, p0_ext, v4, br, z, aaa);
    }
    for (int i = 0; i < nopc; i++) {
        put8(b, opc[i]);
    }
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}


/* 传统 SSE 前缀 + REX + 转义 + 操作码 + ModRM。
 *
 * map：1=0F、2=0F38、3=0F3A；pp：0、1=66、2=F3、3=F2（强制前缀）。
 * vec_rm：rm 必须是 xmm 寄存器（否则为通用寄存器）；rm_vec_w：向量 rm
 * 的期望宽度；mem_w：内存期望宽度（0 表示不检查）。 */
bool emit_legacy_modrm(Asm *a, SBuf *b, int map, int pp, bool w,
                              int reg_field, unsigned char opc,
                              const Operand *rm, bool vec_rm, bool mmx_rm,
                              int rm_vec_w, int mem_w, const char *mn,
                              int line, int col) {
    if (reg_field < 0 || reg_field > 15) {
        diag_error_c_at("AS194", a->file, line, col,
                        "invalid ModRM register encoding");
        return false;
    }
    if (rm->kind == OP_REG) {
        if (vec_rm) {
            if (!is_vec_reg(rm) || rm->reg->width != rm_vec_w) {
                diag_error_c_at("AS120", a->file, rm->line, rm->col,
                                "operand size mismatch in '%s'", mn);
                return false;
            }
            if (!check_vec_rm_range(a, rm, mn)) {
                return false;
            }
        } else if (mmx_rm) {
            if (!rm->reg || !rm->reg->mmx) {
                diag_error_c_at("AS195", a->file, rm->line, rm->col,
                                "'%s' requires an mm register", mn);
                return false;
            }
        } else if (!reg_is_gpr(rm->reg)) {
            diag_error_c_at("AS190", a->file, rm->line, rm->col,
                            "'%s' requires a general-purpose register or memory "
                            "operand",
                            mn);
            return false;
        }
    } else if (rm->kind == OP_MEM) {
        if (mem_w > 0 && rm->width != 0 && rm->width != mem_w) {
            diag_error_c_at("AS120", a->file, line, col,
                            "operand size mismatch in '%s'", mn);
            return false;
        }
    } else {
        diag_error_c_at("AS191", a->file, rm->line, rm->col,
                        "'%s' requires a register or memory operand", mn);
        return false;
    }

    MemEnc me = {0};
    bool   use_me = false;
    if (rm->kind == OP_MEM && !rm->rip_rel) {
        if (!mem_analyze(a, rm, &me, 0, op_access(a, rm))) {
            return false;
        }
        use_me = true;
    }

    static const unsigned char pfx[] = {0, 0x66, 0xF3, 0xF2};
    int pp1 = pp & 3;
    int pp2 = (pp >> 2) & 3;
    if (pfx[pp1] != 0) {
        put8(b, pfx[pp1]);
    }
    if (pfx[pp2] != 0) {
        put8(b, pfx[pp2]);
    }
    int  rex = 0;
    bool need_rex = false;
    if (!build_rex(a, w, reg_field, rm, use_me ? &me : NULL, rm, 1, line, col,
                   &rex, &need_rex)) {
        return false;
    }
    if (need_rex) {
        put8(b, (unsigned)rex);
    }
    put8(b, 0x0F);
    if (map >= 2) {
        put8(b, map == 2 ? 0x38 : 0x3A);
    }
    put8(b, opc);
    return emit_modrm(a, b, rm, reg_field, use_me ? &me : NULL, line, col);
}
