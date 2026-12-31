/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_disasm_internal.h"

/* lang_disasm_render.c: 寄存器名、各 kind 渲染、VEX/EVEX 装饰符与文本输出。 */

/* ================================================================
 * 寄存器名
 *
 * 编码域与名字的对应是 x86 架构常数（不是可配置数据），所以直接给表；
 * 名字与 tools/regs.dat 一致，单测里有一条比对（见 test_lang_disasm.c）。
 * ================================================================ */

static const char *const GPR8_LEGACY[8] = {"al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"};

static const char *const GPR8_REX[8] = {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"};

static const char *const GPR16[8] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};

static const char *const GPR32[8] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};

static const char *const GPR64[8] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi"};

static const char *const SREG[8] = {"es", "cs", "ss", "ds", "fs", "gs", "?", "?"};

/* 段前缀字节 → 段寄存器名（默认段不写进文本）。 */
static const char *const SEG_PREFIX_NAME[6] = {"es", "cs", "ss", "ds", "fs", "gs"};

/* 把寄存器渲染成名字。返回 false 表示编码非法（如 32 位模式下的 code>=8）。 */
static bool render_reg(Out *o, const RegRef *r, int bits) {
    if (r->code >= 8 && bits != 64 && r->cls != 6 && r->cls != 7 && r->cls != 10) {
        return false; /* 16/32 位模式没有扩展寄存器（SSE 只有 xmm0-7） */
    }
    switch (r->cls) {
    case 0:
        if (r->code > 15) {
            return false; /* GPR 只有 0..15；EVEX.V' 不能把它扩到 31 */
        }
        if (r->width == 1) {
            if (r->code < 8) {
                out_str(o, r->rex ? GPR8_REX[r->code] : GPR8_LEGACY[r->code]);
            } else {
                out_fmt(o, "r%db", r->code);
            }
        } else if (r->width == 2) {
            if (r->code < 8) {
                out_str(o, GPR16[r->code]);
            } else {
                out_fmt(o, "r%dw", r->code);
            }
        } else if (r->width == 4) {
            if (r->code < 8) {
                out_str(o, GPR32[r->code]);
            } else {
                out_fmt(o, "r%dd", r->code);
            }
        } else if (r->width == 8) {
            if (r->code < 8) {
                out_str(o, GPR64[r->code]);
            } else {
                out_fmt(o, "r%d", r->code);
            }
        } else {
            return false;
        }
        return true;
    case 1:
        if (r->code >= 8) {
            return false;
        }
        out_str(o, SREG[r->code]);
        return true;
    case 2:
        out_fmt(o, "cr%d", r->code);
        return true;
    case 3:
        out_fmt(o, "dr%d", r->code);
        return true;
    case 4:
        if (r->code < 3) {
            return false; /* 只有 tr3–tr7 存在；tr0 不是可重编的文本 */
        }
        out_fmt(o, "tr%d", r->code);
        return true;
    case 5:
        out_fmt(o, "mm%d", r->code);
        return true;
    case 6:
        out_fmt(o, "xmm%d", r->code);
        return true;
    case 7:
        out_fmt(o, "ymm%d", r->code);
        return true;
    case 8:
        out_fmt(o, "st%d", r->code);
        return true;
    case 9:
        out_fmt(o, "k%d", r->code);
        return true;
    case 10:
        out_fmt(o, "zmm%d", r->code);
        return true;
    case 11:
        if (r->code >= 8) {
            return false; /* tmm0–tmm7：只到 7 */
        }
        out_fmt(o, "tmm%d", r->code);
        return true;
    default:
        return false;
    }
}

/* APX 上下文的 GPR 渲染（ADR-0172 D4 / ADR-0187 D3 / ADR-0188 D3）：
 * R16–R31 是 EGPR，只在 apx 相关编码里合法，其它路径仍按 render_reg()
 * 的 0..15 口径拒绝。64 位名字渲染 `r<code>`；32 位名字（ADR-0187）
 * 渲染 `r<code>d`，同时承担 `0x67` 下的地址基址/变址；16/8 位名字
 * （ADR-0188）渲染 `r<code>w` / `r<code>b`。 */
static bool render_reg_apx(Out *o, const RegRef *r, int bits) {
    if (r->cls != 0 || r->code <= 15) {
        return render_reg(o, r, bits);
    }
    if (bits != 64 || r->code > 31) {
        return false;
    }
    if (r->width == 8) {
        out_fmt(o, "r%d", r->code);
        return true;
    }
    if (r->width == 4) {
        out_fmt(o, "r%dd", r->code);
        return true;
    }
    if (r->width == 2) {
        out_fmt(o, "r%dw", r->code);
        return true;
    }
    if (r->width == 1) {
        out_fmt(o, "r%db", r->code);
        return true;
    }
    return false;
}

/* 渲染内存操作数（不含宽度词）。返回 false 表示当前模式/组合不可表达。 */
static bool render_mem(Ctx *c, Out *o) {
    /* 段前缀原样写回：汇编器对显式 `ds:` 也会发 3E（实测），所以照抄
     * 才能往返；不写反而丢字节。 */
    if (c->seg >= 0) {
        out_fmt(o, "%s:", SEG_PREFIX_NAME[c->seg]);
    }
    out_str(o, "[");
    bool need_plus = false;
    if (c->mem_has_base) {
        RegRef r = {c->mem_base, c->adsz / 8, 0, c->rex >= 0};
        /* REX2 的 EGPR 基址（r16–r31）走 APX 渲染（ADR-0184 D5）。 */
        if (!(c->rex2 ? render_reg_apx(o, &r, c->bits) : render_reg(o, &r, c->bits))) {
            return false;
        }
        need_plus = true;
    }
    if (c->mem_has_index) {
        if (need_plus) {
            out_str(o, "+");
        }
        /* VSIB（gather/scatter）的变址是向量寄存器，宽度由类型词给。
         * REX2 的 GPR 变址同样可以是 EGPR。 */
        RegRef r = {c->mem_index, c->vsib ? c->vsib_w : c->adsz / 8, 0, c->rex >= 0};
        if (c->vsib) {
            r.cls = (c->vsib_w == 64) ? 10 : (c->vsib_w == 32 ? 7 : 6);
            r.width = c->vsib_w;
            if (!render_reg(o, &r, c->bits)) {
                return false;
            }
        } else if (!(c->rex2 ? render_reg_apx(o, &r, c->bits) : render_reg(o, &r, c->bits))) {
            return false;
        }
        if (c->mem_scale != 1) {
            out_fmt(o, "*%d", c->mem_scale);
        }
        need_plus = true;
    }
    /* 无基址只有变址（`[zmm2*4]`）时 SIB 已强制 disp32，位移 0 不必写出
     * ——写了是 `+0x0`，重编字节一样，但读起来像有偏移。 */
    bool bare_index = !c->mem_has_base && c->mem_has_index && c->mem_disp == 0;
    if ((c->mem_disp != 0 || !c->mem_has_base) && !bare_index) {
        if (c->mem_disp < 0) {
            out_fmt(o, "-0x%" PRIx64, (uint64_t)(-c->mem_disp));
        } else if (need_plus) {
            out_fmt(o, "+0x%" PRIx64, (uint64_t)c->mem_disp);
        } else {
            out_fmt(o, "0x%" PRIx64, (uint64_t)c->mem_disp);
        }
    }
    out_str(o, "]");
    return true;
}

/* ================================================================
 * 宽度与立即数
 * ================================================================ */

/* 累加器短形式（`{p+5}`/`A8`/`A9` 一类）靠固定寄存器区分宽度：
 * `al`/`ax`/`eax`/`rax` 四行同编码。它们是**尺寸承载者**，要算进宽度；
 * `cl`（移位计数）与段寄存器不是（`shl eax, cl` 的宽度来自目的、
 * `push es` 与操作数尺寸无关），算进去会让它们被宽度校验挡掉。 */
bool is_acc_fixreg(unsigned op) {
    return op == INSN_OP_AL || op == INSN_OP_AX || op == INSN_OP_EAX || op == INSN_OP_RAX;
}

/* 渲染立即数：按字节数读出并按有符号打印（与汇编器的值域判定一致）。
 *
 * `strict <w>` 的必要性（TC-070 / ADR-0054 D8）：汇编器给同一语句挑最短的
 * 立即数形式（ADR-0025 择优），所以 `48 05 05 00 00 00`（`05 id`）解成
 * `add rax, 0x5` 之后，重编会落到 `83 C0 05`，字节不等。`f->imm_short`
 * 表示「同助记符下存在能接住 int8 值的 `ibs` 形式」——这类长立即数必须
 * 标 strict，汇编器才会留在原宽度上。值超出 int8 时不可能被接走（表里
 * 的 `ibs` 是符号扩展），不标——否则 `mov eax, 5` 之类全被噪音淹没。 */
static bool render_imm(Ctx *c, Out *o, int n, const InsnForm *f) {
    if (n == 0) {
        return false;
    }
    uint64_t v = 0;
    size_t start = c->i;
    if (!rd_le(c, n, &v)) {
        c->i = start;
        return false;
    }
    /* idz 是零扩展：`D5 10 B8 FF FF FF FF` 必须打印 0xffffffff 才能重编
     * 回同一条 idz 行（打印 -0x1 会落到 C7 的符号扩展形式，字节不同）。 */
    if (f->imm == 10) {
        out_fmt(o, "0x%" PRIx64, (uint64_t)(uint32_t)v);
        return true;
    }
    int64_t sv = (n == 1) ? (int8_t)v : (n == 2) ? (int16_t)v : (n == 4) ? (int32_t)v : (int64_t)v;
    bool need_strict = f->imm_short && n > 1 && sv >= -128 && sv <= 127;
    if (f->stk && c->has66) {
        /* ADR-0215 D3：`0x66` 表示非模式默认的操作数尺寸，必须写出尺寸词，
         * 否则重编会丢前缀。值放得进 int8 时 6A 会更短，68 得用 strict 钉
         * 住字段宽度；两种前缀只写一次，尺寸按 opsz 而不是立即数长度
         * （`66 6A` 的 n 是 1，但操作数尺寸是 2 或 4）。 */
        bool word = (c->opsz == 16);
        if (need_strict) {
            out_str(o, word ? "strict word " : "strict dword ");
        } else {
            out_str(o, word ? "word " : "dword ");
        }
    } else if (need_strict) {
        out_str(o, n == 2 ? "strict word " : n == 4 ? "strict dword " : "strict qword ");
    }
    if (sv < 0) {
        out_fmt(o, "-0x%" PRIx64, (uint64_t)(-sv));
    } else {
        out_fmt(o, "0x%" PRIx64, (uint64_t)sv);
    }
    return true;
}

/* ================================================================
 * 各 kind 的渲染入口
 * ================================================================ */

/* 该类型词是不是「不占 ModRM 的立即数类」。`int imm` 是 `/n+ib` 但只有
 * 一个立即数操作数——此时 `/n` 只是「操作码固定」，没有 ModRM 字节。 */
static bool op_is_imm_like(unsigned t) {
    unsigned k = INSN_OP_DESCS[t].kind;
    return k == 5 || k == 10 || k == 11;
}

/* 末尾固定寄存器（cl/xmm0 等）不占 ModRM：ADR-0206，按 kind 判定，
 * 与生成器 TRAILING_NO_MODRM 及 emit_gpr_form 同口径。
 * 2/16 是 K_FIXREG/K_FIXVEC 的数值（见 tools/gen_insn_tables.py）；
 * 反汇编不引入 lang_asm_internal.h，故在此就地注明，不复制第二份枚举。 */
static bool op_is_trailing_fixed(unsigned op) {
    int kind = INSN_OP_DESCS[op].kind;
    return kind == 2 || kind == 16;
}

static Roles roles_of(const InsnForm *f) {
    Roles r = {-1, -1, -1, -1, (int)f->nops - 1};
    if (f->imm) {
        r.imm = (int)f->nops - 1;
        r.last--;
    }
    /* 末尾的 cl/xmm0 与立即数一样不进 ModRM（与 emit_gpr_form 同口径）。 */
    while (r.last >= 0 && op_is_trailing_fixed(f->ops[r.last])) {
        r.last--;
    }
    switch (f->modrm) {
    case 1:
        r.reg = 0;
        r.rm = r.last;
        break;
    case 3:
        r.rm = 0;
        r.reg = r.last;
        break;
    case 2:
        r.rm = 0;
        break;
    case 0:
        r.rm = 0;
        break;
    case 4:
        for (unsigned i = 0; i < f->nops; i++) {
            if (INSN_OP_DESCS[f->ops[i]].kind == 1 /* OPK_GPATH */) {
                r.opcreg = (int)i;
                break;
            }
        }
        break;
    default:
        break;
    }
    return r;
}

/* 单个操作数（寄存器或内存）的渲染。width 为 0 时按 mem_w/reg_w 推。 */
static bool render_reg_or_mem(Ctx *c, Out *o, const InsnForm *f, int idx, int rm_code,
                              int width_hint, bool is_rm) {
    const InsnOpDesc *d = &INSN_OP_DESCS[f->ops[idx]];
    bool is_mem = is_rm && c->mem;

    if (is_mem) {
        /* 宽度优先取该类型词自己的 mem_w；gpr 族的固定宽度源（`rm8`/`rm16`/
         * `rm32`）在表里 mem_w = 0（mem_w 只服务向量族），宽度记在 reg_w 上
         * ——不看它就会拿调用方给的共享宽度：`movzx rax, byte [rax]` 会被写
         * 成 `qword`（G6），`pextrb byte [rax], xmm0` 会写成 `dword`（G10）。 */
        int w =
            d->mem_w > 0 ? d->mem_w : (d->reg_w > 0 ? d->reg_w : (width_hint > 0 ? width_hint : 0));
        /* 汇编器只对 m8/m16/m32/m64/m 一类要求宽度词；带 far 的另说。 */
        if (d->kind == 11 /* OPK_MOFFS 由调用方处理 */) {
            return false;
        }
        if (d->flags & 512 /* OPF_FAR：`far word [..]` */) {
            out_str(o, "far ");
        }
        if (w == 1) {
            out_str(o, "byte ");
        } else if (w == 2) {
            out_str(o, "word ");
        } else if (w == 4) {
            out_str(o, "dword ");
        } else if (w == 8) {
            out_str(o, "qword ");
        } else if (w == 10) {
            out_str(o, "tword ");
        }
        return render_mem(c, o);
    }

    RegRef r;
    r.code = rm_code;
    r.rex = c->rex >= 0;
    /* 仅内存的类型词没有寄存器形式：`0F 38 F0 /r` 的 mod=3 不是
     * `movbe eax, eax`（那种编码不存在），得让整条退成 db。 */
    if (d->flags & 4 /* OPF_MEM_ONLY */) {
        return false;
    }
    /* 向量寄存器（xmm/ymm/zmm）在数据表里既有 kind=0 也有 kind=6/7，
     * 必须先按 flags 判，否则 xmm 会掉进 gpr 分支。
     * 类型词 `vx`/`mvx` 的宽度随 VEX.L / EVEX.LL：0=128、1=256、2=512。 */
    /* 64 是「向量含 zmm」：`vzx`/`mvzx`/`zmm` 只带这一位不带 1，
     * 漏掉就会掉进 gpr 分支（`vaddps zmm1` 解不出来）。 */
    if (d->flags & (1 | 64)) {
        int vw = d->reg_w;
        if (vw == 0) {
            vw = (c->vl == 1) ? 32 : (c->vl == 2 ? 64 : 16);
        }
        r.cls = (vw == 32) ? 7 : (vw == 64 ? 10 : 6);
        r.width = vw;
        return render_reg(o, &r, c->bits);
    }
    switch (d->kind) {
    case 0: /* 寄存器/内存 */
        r.cls = 0;
        r.width = d->reg_w > 0 ? d->reg_w : (width_hint > 0 ? width_hint : 0);
        break;
    case 1: /* gpr 族 */
        r.cls = 0;
        r.width = d->reg_w > 0 ? d->reg_w : width_hint;
        break;
    case 2: /* 固定寄存器 */
        r.cls = 0;
        r.width = d->reg_w;
        r.code = d->reg_code;
        break;
    case 8: /* sreg */
        r.cls = 1;
        r.width = 2;
        break;
    case 9: /* 固定段寄存器 */
        r.cls = 1;
        r.width = 2;
        r.code = d->reg_code;
        break;
    case 7: /* MMX */
        r.cls = 5;
        r.width = 0;
        break;
    case 15: /* tile 寄存器（AMX，ADR-0159） */
        r.cls = 11;
        r.width = 0;
        break;
    case 6: /* 掩码寄存器 */
        r.cls = 9;
        r.width = 0;
        break;
    /* 控制/调试/测试寄存器（`mov rax, cr0`、`0F 21`、`0F 24`）：编号就在
     * ModRM.reg 里（`REX.R` 管 cr8），宽度由指令隐含、不参与共享宽度。
     * 漏了这三档，`0F 20` 整族会退成 `db`。 */
    case 12: /* cr */
        r.cls = 2;
        r.width = 0;
        break;
    case 13: /* dr */
        r.cls = 3;
        r.width = 0;
        break;
    case 14: /* tr */
        r.cls = 4;
        r.width = 0;
        break;
    default:
        return false;
    }
    if (r.width == 0 && r.cls == 0) {
        return false;
    }
    /* APX EVEX map4 的 GPR 可以是 EGPR（r16–r31，ADR-0172 D4）；
     * 通用 REX2 同样可用 bit4 扩展（ADR-0177 D6）。 */
    return (c->map == 4 || c->rex2) ? render_reg_apx(o, &r, c->bits) : render_reg(o, &r, c->bits);
}

/* GPR 族（kind 4）：/r、/s、/N、/n、/o、/f 六路。 */
static bool render_kind4(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    /* 模式限定：`push r32`/`jmp m32` 在长模式没有对应编码（N64），
     * `push m64` 只在长模式有（B64 由 width_ok 挡掉）。漏了这一段，
     * `41 50` 会解成 `push r8d`、`41 FF 20` 会解成 `jmp dword [r8]`（G5）。 */
    if (f->n64 && c->bits == 64) {
        return false;
    }
    if (f->only64 && c->bits != 64) {
        return false;
    }
    if (f->b16 && c->bits != 16) {
        return false;
    }
    if (f->b32 && c->bits != 32) {
        return false;
    }
    if (f->b64 && c->bits != 64) {
        return false;
    }
    /* F2/F3 在 GPR 形式上没有 rep 语义——它们是**别的指令**的强制前缀
     * （`F2 0F 38 F1` 是 crc32，`0F 38 F1` 才是 movbe；`F3 0F B8` 的
     * popcnt 同理）。rep 前缀本身只属于字符串指令（try_string_insn 走的是
     * 另一条路，不经过这里）。 */
    if (c->rep || c->repne) {
        return false;
    }
    Roles r = roles_of(f);
    int w = form_width(f);
    bool width_free = (w == 0);
    if (width_free) {
        w = c->opsz / 8;
        /* 远指针装载源（`lfs`/`lss`/`lgs`/`les`/`lds` 的 mfarld，
         * mem_w = -3）只接受 16/32 位目的：`48 0F B4` 在长模式没有编码，
         * 解成 `lfs rax, qword [rbx]` 后汇编器直接拒收（G9）。 */
        for (unsigned i = 0; i < f->nops; i++) {
            if (INSN_OP_DESCS[f->ops[i]].mem_w == -3 && w > 4) {
                return false;
            }
        }
    }
    /* idz（`B8+rd id`）只在 REX2 下可达：非 REX2 的 `B8` 由 gpr32 行接住、
     * `REX.W B8` 是 io 的 8 字节立即数。REX2 下 W 必须为 0（目的写 64 位
     * 寄存器名，靠硬件零扩展），且不能有 0x66（ADR-0180 D3）。 */
    if (f->imm == 10) {
        if (!c->rex2 || c->has66 || rex_w(c)) {
            return false;
        }
    } else if (!width_free && !width_ok(c, f, w)) {
        return false;
    }

    /* /o：寄存器号在操作码低 3 位，没有 ModRM。桶是按**具体**操作码挂的
     * （`90`–`97` 八条边），所以这里还要校验高 5 位与形式声明一致。 */
    int opcreg = -1;
    if (f->modrm == 4) {
        if (r.opcreg < 0) {
            return false;
        }
        if ((c->opc & ~7) != (f->opc & ~7)) {
            return false;
        }
        /* bit4 来自 REX2 payload.B4（EGPR 在操作码里）；REX 只有 bit3。 */
        opcreg = (c->opc & 7) | rex_b(c) | (c->rex2 ? (c->rex2_payload & 0x10) : 0);
    }
    /* ModRM 存在时解析：/r、/N、/s 恒有；/n 只有在 rm 位置真放了一个
     * 非立即数操作数时才有（`int imm` 的 `/n` 是操作码固定、无 ModRM）。 */
    bool need_modrm = (f->modrm >= 1 && f->modrm <= 3) ||
                      (f->modrm == 0 && r.rm >= 0 && !op_is_imm_like(f->ops[r.rm]));
    if (need_modrm) {
        if (!decode_modrm(c)) {
            return false;
        }
        /* /n 与 /N 的 reg 字段是组号，必须与形式声明一致。 */
        if ((f->modrm == 0 || f->modrm == 2) && (c->reg & 7) != (f->ext & 7)) {
            return false;
        }
        /* /s 的 reg 字段是最后操作数，编号 ≥8 在非 64 位模式非法，
         * 交给 render_reg 处理；这里不额外校验。 */
    }

    /* 通用 REX2 的文本必须能重编回同字节：即使操作数全是 r0–r15，也要
     * 带 `{rex2}`；有 EGPR 时其实可省，但恒带更确定（ADR-0177 D6）。
     * B4/X4 的 EGPR 内存基址/变址已由 decode_modrm 解出，可重编。 */
    if (c->rex2) {
        out_str(o, "{rex2} ");
    }

    out_str(o, d->mn);

    /* 立即数先算长度，避免「先渲染再发现越界」把文本写脏。 */
    int ilen = f->imm ? imm_len(c, f, w) : 0;
    if (ilen < 0) {
        return false;
    }

    int imm_at = r.imm;
    for (unsigned i = 0; i < f->nops; i++) {
        if (i == (unsigned)imm_at) {
            continue;
        }
        out_str(o, i == 0 ? " " : ", ");
        int code;
        if ((int)i == r.opcreg) {
            code = opcreg;
        } else if ((int)i == r.reg) {
            code = c->reg;
        } else if ((int)i == r.rm) {
            code = c->rm;
        } else {
            /* /N 的 reg 是固定组号，不作为操作数出现。 */
            code = c->reg;
        }
        if (!render_reg_or_mem(c, o, f, (int)i, code, w, (int)i == r.rm)) {
            return false;
        }
    }
    if (imm_at >= 0) {
        if (f->nops > 1) {
            out_str(o, ", ");
        } else {
            out_str(o, " ");
        }
        /* `n1`（`D0/D1` 一族的移位）：立即数 1 是**编在操作码里**的，没有
         * 立即数字节。此时必须写出 `, 1`——拿 0 字节喂 render_imm 会让整条
         * 退成 db（`48 D1 E0` 曾解不出来），写了别的值又与原字节不等。 */
        if (ilen == 0) {
            out_str(o, "1");
            return true;
        }
        size_t before = c->i;
        if (!render_imm(c, o, ilen, f)) {
            c->i = before;
            return false;
        }
    }
    return true;
}

/* FIXED（kind 2）：固定字节序列，无 ModRM。 */
static bool render_kind2(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    /* ADR-0186：REX2 只替换前缀，候选过滤之外的兜底——非 R2OK 的 FIXED
     * 形式不能吃 D5 开头的字节。 */
    if (c->rex2 && !f->r2ok) {
        return false;
    }
    if (f->only64 && c->bits != 64) {
        return false;
    }
    if (f->n64 && c->bits == 64) {
        return false;
    }
    /* 模式开头的前缀字节逐一与实际前缀核对；模式里**没写**的前缀一律不接受：
     * 这些行在汇编器侧前面不会出现任何前缀（`pause` 的 F3、cdqe 的 48 都写
     * 在模式里），出现即说明字节属于另一条指令——`66 9C` 是 `pushfw`、
     * `41 90` 是 `xchg r8d, eax`、`F3 90` 是 `pause`。0x66 另由 o16/o32
     * 两个标志表达（pushf/pushfw/pushfd/pushfq 四行同字节）。 */
    bool p66 = false, pf2 = false, pf3 = false, prex = false;
    for (int k = 0; k < fixed_pfx_count(f); k++) {
        unsigned char b = f->fix[k];
        bool ok;
        if (b == 0x66) {
            p66 = true;
            ok = c->has66;
        } else if (b == 0xF3) {
            pf3 = true;
            ok = c->rep;
        } else if (b == 0xF2) {
            pf2 = true;
            ok = c->repne;
        } else {
            prex = true;
            ok = c->rex == (int)b;
        }
        if (!ok) {
            return false;
        }
    }
    if (!p66 && !f->op16 && !f->op32 && c->has66) {
        return false;
    }
    if (!pf3 && c->rep) {
        return false;
    }
    if (!pf2 && c->repne) {
        return false;
    }
    /* ADR-0249：残余 REX.W（0x48，R/X/B=0）且行标记 O64OK、长模式下放行，
     * 回显 `o64 `；其余残余 REX 保持拒绝——`48 90` 仍归 xchg rax,rax。 */
    bool o64 = false;
    if (!prex && c->rex >= 0 && !c->rex2) {
        if (f->o64ok && c->bits == 64 && c->rex == 0x48) {
            o64 = true;
        } else {
            return false; /* REX2 的合成 REX 由 payload 校验，不按 0x4x 前缀比 */
        }
    }
    /* o16/o32 决定 0x66 的存在与否：编码器在模式与形式宽度不一致时才发，
     * 所以这里按「实际有没有 0x66」反查。**`REX.W` 优先于 `0x66`**，
     * 带 W 时这两档都不成立——不然 `48 98`（cdqe）会被 `cwde`（`98`）
     * 抢先，`48 99`（cqo）同理。 */
    if (f->op16 && (c->has66 != (c->bits != 16) || rex_w(c))) {
        return false;
    }
    if (f->op32 && (c->has66 != (c->bits == 16) || rex_w(c))) {
        return false;
    }
    int map = 0, opc = 0;
    int n_opc = fixed_split(f, &map, &opc);
    /* ADR-0186：REX2 的 payload 必须正好是「M0=映射、其余位为 0」：
     * 0F 映射为 0x80，单字节操作码为 0x00。W/R/X/B 非 0 时不是这批
     * 段寄存器 push/pop 的形状，退 db 交给别的候选。 */
    if (c->rex2) {
        int want = (map == 1) ? 0x80 : 0x00;
        if (c->rex2_payload != want) {
            return false;
        }
    }
    if (n_opc == 0 || map != c->map || opc != c->opc) {
        return false;
    }
    /* 操作码字节已由外层吃掉，这里只校验它后面剩下的固定字节。 */
    for (int i = n_opc; i < (int)f->nfix; i++) {
        int b = rd8(c);
        if (b < 0) {
            return false;
        }
        if ((unsigned char)b != f->fix[i]) {
            return false;
        }
    }
    /* REX2 文本恒带 `{rex2}`，保证重编字节不变（ADR-0186）。 */
    if (c->rex2) {
        out_str(o, "{rex2} ");
    }
    /* `o64` 前缀（ADR-0249）：残余 REX.W 已在上面放行，回显保证重编
     * 字节不变（`48 0F 07` → `o64 sysret` → `48 0F 07`）。 */
    if (o64) {
        out_str(o, "o64 ");
    }
    out_str(o, d->mn);
    /* FIXED 形式的操作数编在固定字节里，文本上大多可省（`fnstsw` 与
     * `fnstsw ax` 同字节）。**段寄存器的 push/pop 例外**：`push` 后面
     * 没有操作数汇编器直接拒收，`0F A0` 因此必须写成 `push fs`。 */
    for (unsigned i = 0; i < f->nops; i++) {
        const InsnOpDesc *od = &INSN_OP_DESCS[f->ops[i]];
        if (od->kind != 8 && od->kind != 9) {
            continue; /* sreg / 固定段寄存器 */
        }
        RegRef r = {od->reg_code, 2, 1, false};
        out_str(o, i == 0 ? " " : ", ");
        if (!render_reg(o, &r, c->bits)) {
            return false;
        }
    }
    return true;
}

/* 分支（kind 5）：EB/E9/E8/70+cc，目标渲染成绝对地址。 */
static bool render_kind5(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    /* 计数寄存器（jcxz 一族）的地址尺寸：与实际不同则本形式不匹配。 */
    if (f->ia && f->ia != c->adsz) {
        return false;
    }
    /* 短/长形式：短操作码在 opc2 且无 0F 转义；长形式必须走声明的 map。 */
    bool is_short;
    if (f->br == 4) {
        /* sjmp（jcxz/loop 一族）：只有 rel8 形式，opc2 为空。 */
        if (c->map != f->map || c->opc != f->opc) {
            return false;
        }
        is_short = true;
    } else if (c->map == 0 && c->opc == f->opc2 && f->opc2) {
        is_short = true;
    } else if (c->map == f->map && c->opc == f->opc) {
        is_short = false;
    } else {
        return false;
    }
    /* 位移宽度：rel8 是短形式；长形式随操作数宽度（16 位 2、32/64 位 4）。 */
    int wlen = is_short ? 1 : (c->opsz == 16 ? 2 : 4);
    uint64_t raw = 0;
    if (!rd_le(c, wlen, &raw)) {
        return false;
    }
    int64_t rel = (wlen == 1) ? (int8_t)raw : (wlen == 2) ? (int16_t)raw : (int32_t)raw;
    int64_t target = (int64_t)c->base + (int64_t)c->i + rel;
    out_fmt(o, "%s 0x%" PRIx64, d->mn, (uint64_t)target);
    return true;
}

/* MOFFS（kind 8）：A0–A3，后跟 addr-size 宽的绝对地址。 */
static bool render_kind8(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (f->nops != 2) {
        return false;
    }
    /* 两个操作数里哪一个是 moffs（kind=11）。 */
    int mem_idx = (INSN_OP_DESCS[f->ops[0]].kind == 11) ? 0 : 1;
    int rw = INSN_OP_DESCS[f->ops[mem_idx]].mem_w;
    if (rw <= 0) {
        rw = c->opsz / 8;
    }
    /* A1/A3 的三个宽度形式共用操作码，靠 0x66 区分（moffs16 与 moffs32
     * 的差别只在 mem_w）——不校验前缀就会永远选表里排在前面的 moffs32。 */
    if (f->n64 && c->bits == 64) {
        return false;
    }
    if (!width_ok(c, f, rw)) {
        return false;
    }
    uint64_t addr = 0;
    if (!rd_le(c, c->adsz / 8, &addr)) {
        return false;
    }
    out_str(o, d->mn);
    out_str(o, " ");
    RegRef r = {0, rw, 0, false};
    const char *seg = (c->seg >= 0) ? SEG_PREFIX_NAME[c->seg] : NULL;
    if (mem_idx == 0) {
        if (seg) {
            out_fmt(o, "%s:", seg);
        }
        out_fmt(o, "[0x%" PRIx64 "], ", addr);
        return render_reg(o, &r, c->bits);
    }
    if (!render_reg(o, &r, c->bits)) {
        return false;
    }
    if (seg) {
        out_fmt(o, ", %s:", seg);
    } else {
        out_str(o, ", ");
    }
    out_fmt(o, "[0x%" PRIx64 "]", addr);
    return true;
}

/* ENTER（kind 9）：opcode + imm16 + imm8。 */
static bool render_kind9(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    (void)f;
    uint64_t a = 0, b = 0;
    if (!rd_le(c, 2, &a) || !rd_le(c, 1, &b)) {
        return false;
    }
    out_fmt(o, "%s 0x%" PRIx64 ", 0x%" PRIx64, d->mn, a, b);
    return true;
}

/* VEX / XOP 形式（kind 0 / 11）：前缀已解析，操作数按 role/store 定位。
 * XOP 的字段语义与 VEX 相同（只换前缀字节与 map 值域），故共用本函数。
 *
 * 位置规则来自编码器（`enc_vex_form`，design-disassembler.md §7.2）：
 *   role 0    → 无 vvvv，reg = 第一个、rm = 最后一个非立即数
 *   NDS(1)    → vvvv = 第二个；reg = 第一个、rm = 末位
 *   NDD(2)    → vvvv = 第一个；reg 取固定 ext、rm = 末位
 *   NDS3(3)   → vvvv = 第三个；reg = 第一个、rm = 倒数第二个
 *   /s(store) → rm = 第一个、reg = 末位
 * 向量宽度由该操作数类型词的 reg_w 给（xmm 16 / ymm 32），VEX 只有 0–15 号。 */
static bool render_kind0(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (!c->vex) {
        return false; /* 传统映射的同名 opc 不是 VEX 形式 */
    }
    if (f->pp != c->pp) {
        return false;
    }
    int want_l = form_l_expected(f);
    if (want_l >= 0 && want_l != c->vl) {
        return false;
    }
    /* VEX.W 是形式的一部分（`vpermq` 只有 W1、`vpshufb` 只有 W0），
     * 位对不上就不是这条形式——`C4` 的 W 位不能当 WIG 忽略。 */
    if (f->w != (rex_w(c) ? 1 : 0)) {
        return false;
    }
    /* B64：仅长模式可编码（AMX 全部形式，ADR-0159）。 */
    if (f->b64 && c->bits != 64) {
        return false;
    }
    if (f->r0) {
        /* R0（ADR-0159 D4）：ModRM 固定 mod=11、rm=0；reg=op0 的编码
         * （无操作数时为 0，即 tilerelease 的 C0）。 */
        if (!decode_modrm(c)) {
            return false;
        }
        if (c->mem || c->rm != 0 || c->reg > 7) {
            return false;
        }
        if (f->nops == 0) {
            if (c->reg != 0) {
                return false;
            }
            out_str(o, d->mn);
            return true;
        }
        if (f->nops != 1) {
            return false;
        }
        out_str(o, d->mn);
        out_str(o, " ");
        return render_reg_or_mem(c, o, f, 0, c->reg, 0, false);
    }
    if (f->nops == 0) {
        out_str(o, d->mn);
        return true;
    }

    int n_imm = (int)f->ib;
    int last = f->imm_lead ? (int)f->nops - 1 : (int)f->nops - 1 - n_imm;
    if (last < 0) {
        return false;
    }
    if (!decode_modrm(c)) {
        return false;
    }

    /* VEX/XOP /is4：ModRM 之后还有一个 imm8，高 4 位是 is4 寄存器号（低 4 位
     * 保留为 0）。低 4 位非 0 的字节无法用 tatum 语法重编，按不解处理。 */
    int is4_val = -1;
    if (f->is4) {
        is4_val = rd8(c);
        if (is4_val < 0 || (is4_val & 0x0F) != 0) {
            return false;
        }
    }

    int reg_idx = -1;
    int rm_idx;
    int is4_idx = -1;
    /* `/s` 的 ext 也是 0，所以必须先判 store 再判组号，否则 `vmovss m32,xmm`
     * 会被组号校验(reg==0)挡掉。 */
    if (f->store) {
        reg_idx = last;
        rm_idx = 0;
    } else if (f->ext != 0xFF) {
        /* /[0-7]：reg 是固定组号，不进文本。 */
        if ((c->reg & 7) != (f->ext & 7)) {
            return false;
        }
        rm_idx = (f->role == 3) ? last - 1 : last;
    } else {
        reg_idx = 0;
        if (f->is4) {
            rm_idx = f->w ? last : last - 1;
            is4_idx = f->w ? last - 1 : last;
        } else {
            rm_idx = (f->role == 3) ? last - 1 : last;
        }
    }
    int vvvv_idx = (f->role == 1) ? 1 : (f->role == 2 ? 0 : (f->role == 3 ? 2 : -1));
    if (vvvv_idx >= 0 && f->role != 0 && c->vvvv < 0) {
        return false;
    }
    if (rm_idx < 0 || rm_idx > last || reg_idx > last) {
        return false;
    }
    if (!form_rm_ok(f, rm_idx, c->mem)) {
        return false; /* `vmovss m32,xmm` 与 `vmovss xmm,xmm,xmm` 同编码 */
    }

    /* ILEAD（`uwrmsr imm32,r64`）：立即数写在首操作数，ModRM.rm 是第二
     * 操作数。通用路径假定立即数尾随，这里单独渲染以免往返改字节。 */
    if (f->imm_lead) {
        out_str(o, d->mn);
        out_str(o, " ");
        for (int k = 0; k < n_imm; k++) {
            if (k) {
                out_str(o, ", ");
            }
            if (!render_imm(c, o, f->ibw ? (int)f->ibw : 1, f)) {
                return false;
            }
        }
        out_str(o, ", ");
        return render_reg_or_mem(c, o, f, rm_idx, c->rm, 0, true);
    }

    out_str(o, d->mn);
    for (int i = 0; i <= last; i++) {
        out_str(o, i == 0 ? " " : ", ");
        int code = (i == reg_idx)    ? c->reg
                   : (i == rm_idx)   ? c->rm
                   : (i == vvvv_idx) ? c->vvvv
                   : (i == is4_idx)  ? (is4_val >> 4)
                                     : c->reg;
        if (!render_reg_or_mem(c, o, f, i, code, 0, i == rm_idx)) {
            return false;
        }
    }
    for (int k = 0; k < n_imm; k++) {
        out_str(o, ", ");
        /* +ib/+ib2 是 1 字节，+id（VEX MAP7 / XOP 的 imm32）是 4 字节。 */
        if (!render_imm(c, o, f->ibw ? (int)f->ibw : 1, f)) {
            return false;
        }
    }
    return true;
}

static const char *const RC_NAME[4] = {"rn", "rd", "ru", "rz"};

/* EVEX 形式（kind 6）：role/store 定位与 VEX 相同，另加四件事——
 * 第五位寄存器、`disp8 × N`（在 decode_modrm 前设 scale）、装饰符、
 * 以及「舍入把 LL 借走」后的宽度还原。
 *
 * 装饰符位置必须与编码器的接受面一一对应（design-disassembler.md §7.2）：
 *   aaa != 0            → `{kN}` 紧跟目的操作数
 *   P2.z                → `{z}` 紧随掩码（目的必须是寄存器、必须有掩码）
 *   b && rm 是内存      → `{1toN}`，N 取数据行的 `BC<N>`（没标才按
 *                         「向量宽度 / 元素宽度」算），形式须是广播操作数
 *   b && rm 是寄存器    → `{rn-sae}`..`{rz-sae}`（形式标 er）或 `{sae}`
 *                         （标 sae）；位置取 ModRM.reg 优先、否则目的
 *                         （VCVTPS2PH 这类存储形式的舍入作用在 reg 侧） */
/* APX SCC 的规范后缀（ADR-0196）：值与 NASM scc 表一致；p/np/pe/po
 * 不在 SCC 集合里，0xA/0xB 是 t/f。反汇编选这些基础名，别名收在汇编器。 */
static const char *const SCC_NAME[16] = {
    "o", "no", "c", "nc", "z", "nz", "na", "a", "s", "ns", "t", "f", "l", "nl", "ng", "g",
};

/* `{dfv=...}`：位序 OF,SF,ZF,CF；0 输出 `{dfv=}`。 */
static void out_scc_dfv(Out *o, int dfv) {
    static const char *const NAME[4] = {"cf", "zf", "sf", "of"};
    out_str(o, "{dfv=");
    bool first = true;
    for (int b = 0; b < 4; b++) {
        if (dfv & (1 << b)) {
            if (!first) {
                out_str(o, ",");
            }
            out_str(o, NAME[b]);
            first = false;
        }
    }
    out_str(o, "}");
}

static bool render_kind6(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (!c->evex) {
        return false;
    }
    if (f->pp != c->pp) {
        return false;
    }
    if (f->w != (rex_w(c) ? 1 : 0)) {
        return false;
    }
    if (f->evexb && !c->evex_b) {
        return false; /* APX B1 形式的 EVEX.b 必须为 1（ADR-0170） */
    }
    /* `LL = 11` 只在 `b = 1` 时合法（被借去当舍入码 11 = rz）。 */
    if (c->vl == 3 && !c->evex_b) {
        return false;
    }
    if (f->nops == 0) {
        if (c->evex_aaa || c->evex_z || c->evex_b) {
            return false;
        }
        /* 无操作数的 EVEX 短形式同样可能被同助记符的 VEX 行抢走。 */
        if (c->vl <= 1 && c->map != 4 && evex_vex_shadow(d, f, c->vl, -1, false)) {
            out_str(o, "{evex} ");
        }
        out_str(o, d->mn);
        return true;
    }

    int n_imm = (int)f->ib;
    int last = (int)f->nops - 1 - n_imm;
    if (last < 0) {
        return false;
    }
    /* 末尾的 cl（移位计数）不占 ModRM：rm 向前挪一格；渲染循环仍要
     * 覆盖到 cl，所以 last 保持原值。 */
    int rm_last = last;
    while (op_is_trailing_fixed(f->ops[rm_last])) {
        rm_last--;
    }
    /* APX SCC（ADR-0196）：P1 的 vvvv 是 DFV，不是第二源；下面所有
     * vvvv/aaa/LL/NF/广播规则都不适用，单独渲染。 */
    bool is_scc = f->scc != 0;

    /* 保留值：不用 vvvv 的形式，SDM 要求**原始字段**全 1，取反解码后
     * 就是 0（编码器对 role 0 传 vvvv = 0，存的就是 0xF）。VSIB 的 V'
     * 被借给索引寄存器的 bit4，低位仍是这样校验。 */
    if (!is_scc && f->role == 0 && (c->vvvv & 0xF) != 0) {
        return false;
    }
    if (form_has_vsib(f)) {
        if (f->role != 0) {
            return false; /* gather/scatter 没有 vvvv 源 */
        }
        c->vsib_idx4 = c->vvvv & 0x10;
    }

    /* 操作数位置先定下来（只看形式），因为 VSIB 与元组要在解 ModRM
     * **之前**告诉解码器。 */
    /* 位置与编码器同表（ADR-0175 D2/D6）：
     *   role 4（NDD3）：vvvv=op0、reg=op1、rm=op2
     *   role 5（NDM ）：vvvv=op0、rm=op1、reg=op2
     * NDS3 与 NDM 都把 ModRM.rm 从末位前移一格。 */
    int reg_idx = -1;
    int rm_idx;
    if (f->store) {
        reg_idx = last;
        rm_idx = 0;
    } else if (f->ext != 0xFF) {
        rm_idx = (f->role == 3 || f->role == 5) ? last - 1 : rm_last;
    } else {
        reg_idx = (f->role == 4) ? 1 : (f->role == 5 ? last : 0);
        rm_idx = (f->role == 3 || f->role == 5) ? last - 1 : rm_last;
    }
    int vvvv_idx = (f->role == 1)                                   ? 1
                   : (f->role == 2 || f->role == 4 || f->role == 5) ? 0
                   : (f->role == 3)                                 ? 2
                                                                    : -1;
    if (rm_idx < 0 || rm_idx > last || reg_idx > last) {
        return false;
    }

    /* `disp8 × N`：0 = 不压缩；255 是 `.TFV`（元组随整条向量），其余就是
     * 字节数。VSIB 的变址宽度也在这里交给 render_mem。 */
    c->disp8_scale = (f->tuple == 0) ? 1 : (f->tuple == 255) ? (16 << c->vl) : (int)f->tuple;
    if (form_has_vsib(f)) {
        c->vsib = true;
        c->vsib_w = INSN_OP_DESCS[f->ops[rm_idx]].idx_w;
    }
    if (!decode_modrm(c)) {
        return false;
    }
    /* /[0-7]：ModRM.reg 是固定组号，不进文本。`/s` 的 ext 也是 0，
     * 但那时 reg 放的是源寄存器，不能拿组号校（`[rcx]{k3}, zmm5` 会被挡）。 */
    if (!f->store && f->ext != 0xFF && (c->reg & 7) != (f->ext & 7)) {
        return false;
    }
    bool rm_mem = c->mem;
    /* ND 形式（APX，f->evexb）的 b 位是「新数据目的」而不是广播：
     * `add rax, [rbx], rcx`（`62 f4 fc 18 01 0b`）的 b=1 且 rm 是内存，
     * 按广播判会要求 `m64` 带 BC 标记而整条退成 db（ADR-0175 D6）。 */
    bool bcst = !is_scc && c->evex_b && rm_mem && !f->evexb;
    bool rnd = !is_scc && c->evex_b && !rm_mem && !f->evexb;

    if (!form_rm_ok(f, rm_idx, rm_mem)) {
        return false; /* 寄存器形式 / 内存形式同编码，按字节裁决 */
    }
    if (is_scc) {
        /* APX SCC：byte3 高 4 位必须为 0（ND=0，无 LL/NF/BCRC/aaa）。
         * SCC 值本身 0..15 全部合法，由字节直接决定后缀。 */
        if (!c->evex_scc_ok) {
            return false;
        }
    }
    if (rnd && !(f->er || f->sae || f->evexb)) {
        return false; /* b 位在寄存器形式上只能是舍入/SAE 或 APX B1 */
    }
    if (bcst && c->vl == 3) {
        return false; /* LL = 11 不是向量长度（只在舍入时有意义） */
    }
    bool nf = !is_scc && (c->evex_aaa & 4) != 0 && c->map == 4;
    if (!is_scc) {
        if (nf && !f->nfok) {
            return false;
        }
        if (f->nomask && ((c->evex_aaa & (nf ? 3 : 7)) != 0 || bcst)) {
            return false; /* NM 形式不收掩码与广播（舍入/SAE 另由 er/sae 授权） */
        }
        /* LL：舍入/SAE 把 LL 借去当舍入码、lig（标量）形式忽略它。 */
        if (!rnd && !f->lig) {
            int want_l = form_l_expected(f);
            if (want_l >= 0 && want_l != c->vl) {
                return false;
            }
        }
    }

    /* 广播权限看操作数声明（`m32bcst` 一类带 OPF_BCST），不看 f->bcst
     * （那个是匹配期要求的数量，0 表示不限）。 */
    if (bcst && !(INSN_OP_DESCS[f->ops[rm_idx]].flags & 128)) {
        return false;
    }

    /* 目的操作数：`/s` 在 rm；否则 reg 位；NDD 在 vvvv；role 0 + 固定组号
     * （`vgatherpf0dps vsibz` 这类单操作数形式）就是 rm 自己。 */
    int dest_idx = f->store                                         ? rm_idx
                   : (f->role == 2 || f->role == 4 || f->role == 5) ? vvvv_idx
                   : (reg_idx >= 0)                                 ? reg_idx
                   : (vvvv_idx >= 0)                                ? vvvv_idx
                                                                    : rm_idx;
    int rnd_idx = (f->store && reg_idx >= 0) ? reg_idx : dest_idx;
    if (dest_idx < 0 || dest_idx > last) {
        return false;
    }
    /* 零合并：必须有掩码，且目的不能是内存（写回无零合并语义）。 */
    if (c->evex_z && (c->evex_aaa == 0 || (rm_mem && dest_idx == rm_idx))) {
        return false;
    }

    /* 舍入/广播把 LL 借走后，向量宽度得按 512 还原（lig 标量按类型词）；
     * 舍入码在改宽度之前先存下来，否则 `{rz-sae}` 会被读成 `{ru-sae}`。 */
    int rc_mode = c->vl;
    if (rnd && !f->lig) {
        c->vl = 2;
    }

    /* 往返要求（ADR-0174 D6）：NF 形式写 `{nf}`（它隐含选 EVEX），其余
     * APX map4 的两操作数形式必须显式写 `{evex}`——字节与传统编码不同，
     * 不写就会重编成 `48 01 d8`。ND 形式靠操作数个数自选，不需要装饰符
     * （`push2` / `add rax, rbx, rcx`）。 */
    /* 高寄存器的 `xmm16`–`zmm31` 只能由 EVEX 编码，默认重编已经落 EVEX，
     * 不必再写装饰符（ADR-0195 D1 第 5 条）。 */
    bool high_reg = (reg_idx >= 0 && c->reg > 15) || (vvvv_idx >= 0 && c->vvvv > 15) ||
                    (!rm_mem && rm_idx >= 0 && c->rm > 15);
    if (is_scc) {
        /* SCC 形式不写 `{evex}`/`{nf}`：助记符本身只可能是 EVEX，且
         * DFV 必须显式写出才能重编。`{dfv=...}` 是第一个操作数位置，
         * 所以跟在助记符后缀之后。 */
        out_str(o, d->mn);
        out_str(o, SCC_NAME[c->evex_scc & 0xF]);
        out_str(o, " ");
        out_scc_dfv(o, c->evex_dfv);
    } else {
        if (nf) {
            out_str(o, "{nf} ");
        } else if (c->map == 4 && !f->evexb && f->nops <= 2) {
            out_str(o, "{evex} ");
        } else if (!c->evex_aaa && !c->evex_z && !c->evex_b && c->vl <= 1 && c->map != 4 &&
                   !high_reg && evex_vex_shadow(d, f, c->vl, rm_idx, rm_mem)) {
            /* EVEX 128/256 与同助记符的 VEX 行签名兼容时，不写 `{evex}` 会
             * 被汇编器首匹配到 VEX 行，字节改变（ADR-0195 D1）。 */
            out_str(o, "{evex} ");
        }
        out_str(o, d->mn);
    }
    for (int i = 0; i <= last; i++) {
        out_str(o, i == 0 ? " " : ", ");
        int code = (i == reg_idx)    ? c->reg
                   : (i == rm_idx)   ? c->rm
                   : (i == vvvv_idx) ? c->vvvv
                                     : c->reg;
        if (!render_reg_or_mem(c, o, f, i, code, 0, i == rm_idx)) {
            return false;
        }
        if (!is_scc && i == dest_idx && (c->evex_aaa & (nf ? 3 : 7))) {
            out_fmt(o, "{k%d}", c->evex_aaa & (nf ? 3 : 7));
            if (c->evex_z) {
                out_str(o, "{z}");
            }
        }
        if (bcst && i == rm_idx) {
            /* 数量以数据行的 BC<N> 为准（编码器把它记在 f->bcst 上）：
             * 半宽转换的 `zmm,m32bcst` 是 {1to8} 而不是 64/4 = 16。只有
             * 数据行没标 BC 时才退回「向量宽度 / 元素宽度」。 */
            int n = (int)f->bcst;
            if (n == 0) {
                int elem = INSN_OP_DESCS[f->ops[i]].mem_w;
                int vw = 16 << c->vl;
                if (elem <= 0 || vw % elem != 0) {
                    return false;
                }
                n = vw / elem;
            }
            out_fmt(o, "{1to%d}", n);
        }
        if (rnd && i == rnd_idx) {
            if (f->er) {
                out_fmt(o, "{%s-sae}", RC_NAME[rc_mode & 3]);
            } else {
                out_str(o, "{sae}");
            }
        }
    }
    for (int k = 0; k < n_imm; k++) {
        /* APX 尾随立即数：ibs 为 1 字节；iz 的字节数随形式宽度（pp=66
         * 为 2 字节，否则 4）；n1 是编在操作码里的隐式 1，没有字节。
         * 其余尾随立即数（SSE/XOP）沿用 1 字节。 */
        int iw = 1;
        if (f->imm == 7 /* iz */) {
            iw = (f->pp == 1) ? 2 : 4;
        } else if (f->imm == 9 /* n1 */) {
            iw = 0;
        }
        out_str(o, ", ");
        if (iw == 0) {
            out_str(o, "1"); /* 与 legacy 解码同口径 */
            continue;
        }
        if (!render_imm(c, o, iw, f)) {
            return false;
        }
    }
    return true;
}

/* 传统 SSE 形式的强制前缀：按**出现顺序与身份**逐位比对。表里
 * `F3+66`（popcnt r16）与 `66+F2`（crc32 r32,r16）的字节顺序不同，
 * 「有没有 66/F3/F2」这种集合比法会把 `F3 66 0F B8` 判给 pp=1 的行
 * （68 位宽形式），结果是整条退成 db。 */
bool pp_matches(const Ctx *c, const InsnForm *f) {
    /* TC-485 / BUG-078: mode-aware 0x66 operand-size override precedes mandatory pp. */
    int want[3] = {0, 0, 0};
    int m = 0;
    if ((f->op16 && c->bits != 16) || (f->op32 && c->bits == 16)) {
        want[m++] = 1;
    }
    int pp1 = f->pp & 3;
    int pp2 = (f->pp >> 2) & 3;
    if (pp1 != 0) {
        want[m++] = pp1;
    }
    if (pp2 != 0) {
        want[m++] = pp2;
    }
    if (m != c->npfx) {
        return false;
    }
    for (int i = 0; i < m; i++) {
        if (want[i] != (int)c->pfx[i]) {
            return false;
        }
    }
    return true;
}

static bool render_kind1(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    /* ia（ADR-0126）：umonitor / movdir64b / enqcmd(s) 的寄存器宽度由
     * 地址尺寸前缀选择。0x67 让 c->adsz 变成非默认值，只有 ia 与它相等
     * 的行能命中：64 位模式无 67 选 r64、有 67 选 r32；16 位模式反之。 */
    if (f->ia && f->ia != c->adsz) {
        return false;
    }
    /* W 位是形式的一部分：`popcnt r64,r64/m64` 与 `popcnt r32,...` 同编码，
     * 只差 REX.W；不比对就会永远选表里排在前面的 32 位行（G2）。 */
    if (f->w != (rex_w(c) ? 1 : 0)) {
        return false;
    }
    if (!decode_modrm(c)) {
        return false;
    }
    int n_imm = (int)f->ib;
    int last = (int)f->nops - 1 - n_imm;
    int reg_idx = -1;
    int rm_idx;
    /* 同 render_kind0：`/s` 的 ext 也是 0，store 必须排在组号校验之前
     * （`movss m32,xmm` 就是 /s 形式）。 */
    if (f->store) {
        reg_idx = last;
        rm_idx = 0;
    } else if (f->ext != 0xFF) {
        if ((c->reg & 7) != (f->ext & 7)) {
            return false;
        }
        rm_idx = 0;
    } else {
        reg_idx = 0;
        rm_idx = last;
    }

    /* 同一个 opc 上「寄存器形式」与「内存形式」是两行（`pextrb r32,xmm,imm8`
     * 在前、`pextrb m8,xmm,imm8` 在后），按描述符裁决。 */
    if (!form_rm_ok(f, rm_idx, c->mem)) {
        return false;
    }

    /* 向量宽度：由寄存器操作数的 reg_w 给，缺省 16（xmm）。 */
    int vw = 16;
    for (unsigned i = 0; i < f->nops; i++) {
        const InsnOpDesc *od = &INSN_OP_DESCS[f->ops[i]];
        if (od->reg_w > 0) {
            vw = od->reg_w;
            break;
        }
    }

    out_str(o, d->mn);
    for (int i = 0; i < last + 1; i++) {
        out_str(o, i == 0 ? " " : ", ");
        int code = (i == reg_idx) ? c->reg : c->rm;
        if (!render_reg_or_mem(c, o, f, i, code, vw, i == rm_idx)) {
            return false;
        }
    }
    for (int k = 0; k < n_imm; k++) {
        out_str(o, last < 0 ? " " : ", ");
        if (!render_imm(c, o, 1, f)) {
            return false;
        }
    }
    return true;
}

/* x87（kind 3）：D8–DF 转义后跟 ModRM。 */
static bool render_kind3(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    /* WAIT 变体（`fstenv`/`fstsw m16`）的 0x9B 不在本形式的字节里——它已经
     * 被当成独立的 `fwait` 吃掉了。解码时这两行永远不该命中：命中了就会把
     * `D9 30` 说成 `fstenv`，重编却吐出 `9B D9 30`（G8）。 */
    if (f->wait) {
        return false;
    }
    if (!decode_modrm(c)) {
        return false;
    }
    if (f->x87mode == 0) {
        /* /m：ModRM.reg 是组号，rm 必须是内存。 */
        if (c->mod == 3 || (c->reg & 7) != (f->opc & 7)) {
            return false;
        }
        int w = f->nops ? INSN_OP_DESCS[f->ops[0]].mem_w : 0;
        out_str(o, d->mn);
        out_str(o, " ");
        if (!render_reg_or_mem(c, o, f, 0, c->rm, w > 0 ? w : 0, true)) {
            return false;
        }
        return true;
    }
    /* +st：ModRM = C0 + st(i)，mod 必须是 3，reg 是固定组。 */
    if (c->mod != 3 || (c->reg & 7) != ((f->opc >> 3) & 7)) {
        return false;
    }
    int sti = c->rm & 7;
    out_str(o, d->mn);
    for (unsigned i = 0; i < f->nops; i++) {
        out_str(o, i == 0 ? " " : ", ");
        const InsnOpDesc *od = &INSN_OP_DESCS[f->ops[i]];
        if (od->kind == 4 /* st0 */) {
            out_str(o, "st0");
        } else if (od->kind == 3 /* st */) {
            out_fmt(o, "st%d", sti);
        } else {
            return false;
        }
    }
    return true;
}

/* 3DNow!（kind 10）：0F 0F /r，ModRM 之后是决定身份的 suffix 字节。 */
static bool render_kind10(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (!decode_modrm(c)) {
        return false;
    }
    int sfx = rd8(c);
    if (sfx < 0 || (unsigned char)sfx != f->suffix) {
        return false;
    }
    out_str(o, d->mn);
    for (unsigned i = 0; i < f->nops; i++) {
        out_str(o, i == 0 ? " " : ", ");
        int code = (i == 0) ? c->reg : c->rm;
        if (!render_reg_or_mem(c, o, f, (int)i, code, 8, i == 1)) {
            return false;
        }
    }
    return true;
}

/* 立即数远指针（kind 7）：opcode + offset(opsz/8) + segment(2)。 */
static bool render_kind7(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    (void)f;
    int n = c->opsz / 8;
    uint64_t off = 0, seg = 0;
    if (!rd_le(c, n, &off) || !rd_le(c, 2, &seg)) {
        return false;
    }
    out_fmt(o, "%s 0x%" PRIx64 ":0x%" PRIx64, d->mn, seg, off);
    return true;
}

/* 把 lock/rep/repne 前缀包到指令文本外层。 */
void apply_prefixes(const Ctx *c, const char *body, char *dst, size_t cap) {
    Out p;
    out_init(&p, dst, cap);
    if (c->lock) {
        out_str(&p, "lock ");
    }
    if (c->rep) {
        out_str(&p, "rep ");
    }
    if (c->repne) {
        out_str(&p, "repne ");
    }
    out_str(&p, body);
}

/* 字符串指令（movs/stos/lods/cmps/scas）不在 insns.dat 里——汇编器用的是
 * lang_asm.c 的手写表 STR_INSNS。这里镜像同一组操作码与宽度规则；
 * 改一处必须改另一处，往返测试会红（design-disassembler.md §7 记了这笔）。 */
bool try_string_insn(Ctx *c, char *dst, size_t cap) {
    if (c->map != 0) {
        return false;
    }
    const char *base = NULL;
    bool byte_op = false;
    switch (c->opc) {
    case 0xA4:
        base = "movs";
        byte_op = true;
        break;
    case 0xA5:
        base = "movs";
        break;
    case 0xA6:
        base = "cmps";
        byte_op = true;
        break;
    case 0xA7:
        base = "cmps";
        break;
    case 0xAA:
        base = "stos";
        byte_op = true;
        break;
    case 0xAB:
        base = "stos";
        break;
    case 0xAC:
        base = "lods";
        byte_op = true;
        break;
    case 0xAD:
        base = "lods";
        break;
    case 0xAE:
        base = "scas";
        byte_op = true;
        break;
    case 0xAF:
        base = "scas";
        break;
    default:
        return false;
    }
    int w;
    if (byte_op) {
        if (c->has66 || rex_w(c)) {
            return false;
        }
        w = 1;
    } else if (c->has66) {
        w = 2;
    } else if (rex_w(c)) {
        w = 8;
    } else {
        w = c->opsz / 8;
    }
    const char *suffix = w == 1 ? "b" : (w == 2 ? "w" : (w == 4 ? "d" : "q"));
    char body[32];
    snprintf(body, sizeof body, "%s%s", base, suffix);
    /* 重复前缀的**写法按族分**：movs/stos/lods 只接受 `rep`，cmps/scas 的
     * 重复前缀在汇编器里是 `repe`/`repne`（`rep cmpsb` 会被拒收）。两种
     * 写法不能通用，否则重编就对不上字节（G3）。 */
    bool cmp_like = (c->opc == 0xA6 || c->opc == 0xA7 || c->opc == 0xAE || c->opc == 0xAF);
    if (!cmp_like && c->repne) {
        return false; /* `repne movsb` 不存在 */
    }
    Out p;
    out_init(&p, dst, cap);
    if (c->lock) {
        out_str(&p, "lock ");
    }
    if (c->rep) {
        out_str(&p, cmp_like ? "repe " : "rep ");
    }
    if (c->repne) {
        out_str(&p, "repne ");
    }
    out_str(&p, body);
    return true;
}

/* in/out（EC–EF、E4–E7）：同样是手写族（enc_in_out）。累加器只能是
 * al/ax/eax——rax 不存在，所以 REX.W 在这里一律视为不匹配。 */
bool try_io_insn(Ctx *c, char *dst, size_t cap) {
    if (c->map != 0 || rex_w(c)) {
        return false;
    }
    bool is_in = (c->opc == 0xEC || c->opc == 0xED || c->opc == 0xE4 || c->opc == 0xE5);
    bool from_reg;
    bool byte_op;
    bool has_imm;
    switch (c->opc) {
    case 0xEC:
        from_reg = true;
        byte_op = true;
        has_imm = false;
        break;
    case 0xED:
        from_reg = true;
        byte_op = false;
        has_imm = false;
        break;
    case 0xEE:
        from_reg = true;
        byte_op = true;
        has_imm = false;
        break;
    case 0xEF:
        from_reg = true;
        byte_op = false;
        has_imm = false;
        break;
    case 0xE4:
        from_reg = false;
        byte_op = true;
        has_imm = true;
        break;
    case 0xE5:
        from_reg = false;
        byte_op = false;
        has_imm = true;
        break;
    case 0xE6:
        is_in = false;
        from_reg = false;
        byte_op = true;
        has_imm = true;
        break;
    case 0xE7:
        is_in = false;
        from_reg = false;
        byte_op = false;
        has_imm = true;
        break;
    default:
        return false;
    }
    if (byte_op && c->has66) {
        return false;
    }
    int w = 1;
    if (!byte_op) {
        w = (c->bits == 16) ? (c->has66 ? 4 : 2) : (c->has66 ? 2 : 4);
    }
    uint64_t port = 0;
    if (has_imm && !rd_le(c, 1, &port)) {
        return false;
    }
    char acc[8];
    const char *areg = w == 1 ? "al" : (w == 2 ? "ax" : "eax");
    snprintf(acc, sizeof acc, "%s", areg);
    char body[64];
    Out o;
    out_init(&o, body, sizeof body);
    if (is_in) {
        out_fmt(&o, "in %s, ", acc);
        if (from_reg) {
            out_str(&o, "dx");
        } else {
            out_fmt(&o, "0x%" PRIx64, port);
        }
    } else {
        out_str(&o, "out ");
        if (from_reg) {
            out_str(&o, "dx, ");
        } else {
            out_fmt(&o, "0x%" PRIx64 ", ", port);
        }
        out_str(&o, acc);
    }
    apply_prefixes(c, body, dst, cap);
    return true;
}

static const DescForm DESC_FORMS[] = {
    {0x00, 0, "sldt", DREG_WIDE},   {0x00, 1, "str", DREG_WIDE},  {0x00, 2, "lldt", DREG_16},
    {0x00, 3, "ltr", DREG_16},      {0x00, 4, "verr", DREG_16},   {0x00, 5, "verw", DREG_16},
    {0x01, 0, "sgdt", DMEM_ONLY},   {0x01, 1, "sidt", DMEM_ONLY}, {0x01, 2, "lgdt", DMEM_ONLY},
    {0x01, 3, "lidt", DMEM_ONLY},   {0x01, 4, "smsw", DREG_WIDE}, {0x01, 6, "lmsw", DREG_16},
    {0x01, 7, "invlpg", DMEM_ONLY},
};

bool try_desc_family(Ctx *c, char *dst, size_t cap) {
    if (c->map != 1 || (c->opc != 0x00 && c->opc != 0x01)) {
        return false;
    }
    Ctx t = *c;
    if (!decode_modrm(&t)) {
        return false;
    }
    int ext = t.reg & 7;
    const DescForm *df = NULL;
    for (size_t i = 0; i < sizeof DESC_FORMS / sizeof DESC_FORMS[0]; i++) {
        if (DESC_FORMS[i].map == c->opc && DESC_FORMS[i].ext == ext) {
            df = &DESC_FORMS[i];
            break;
        }
    }
    if (!df) {
        return false;
    }
    if (df->mode == DMEM_ONLY && t.mod == 3) {
        return false;
    }
    char body[192];
    Out o;
    out_init(&o, body, sizeof body);
    out_str(&o, df->mn);
    out_str(&o, " ");
    if (t.mod == 3) {
        if (df->mode == DMEM_ONLY) {
            return false;
        }
        int w = 2;
        if (df->mode == DREG_16) {
            /* 编码器对 16 位族永不发 0x66：字节里带 66/REX.W 就不是它。 */
            if (t.has66 || rex_w(&t)) {
                return false;
            }
        } else if (t.bits == 16) {
            w = t.has66 ? 4 : 2;
        } else if (rex_w(&t)) {
            w = 8;
        } else {
            w = t.has66 ? 2 : 4;
        }
        RegRef r = {t.rm, w, 0, t.rex >= 0};
        if (!render_reg(&o, &r, t.bits)) {
            return false;
        }
    } else {
        /* desc_mem 的 want_width 是 10、invlpg 是 1，两族都接受「不写宽度」；
         * 混合族的 r/m 固定 16 位，写 word 与 golden 源一致。 */
        if (df->mode != DMEM_ONLY) {
            out_str(&o, "word ");
        }
        if (!render_mem(&t, &o)) {
            return false;
        }
    }
    *c = t;
    apply_prefixes(&t, body, dst, cap);
    return true;
}

/* APX REX2（kind 12）：寄存器在 payload.R + 操作码低 3 位，没有 ModRM。 */
static bool render_kind12(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (!c->rex2 || !c->rex2_kind12 || c->bits != 64 || c->opc != f->opc) {
        return false;
    }
    RegRef r = {c->rex2_reg, 8, 0, true};
    out_str(o, d->mn);
    out_str(o, " ");
    return render_reg_apx(o, &r, c->bits);
}

/* APX REX2 立即数（kind 13，ADR-0201）：`D5 00 A1 <imm64>`，无 ModRM。 */
static bool render_kind13(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    if (!c->rex2 || !c->rex2_kind13 || c->bits != 64 || c->opc != f->opc) {
        return false;
    }
    uint64_t v;
    if (!rd_le(c, 8, &v)) {
        return false;
    }
    out_str(o, d->mn);
    out_str(o, " ");
    out_fmt(o, "0x%" PRIx64, v);
    return true;
}

/* 命中后的渲染分派。 */
bool render_form(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    switch (f->kind) {
    case 0:
        return render_kind0(c, f, d, o);
    case 1:
        return render_kind1(c, f, d, o);
    case 2:
        return render_kind2(c, f, d, o);
    case 3:
        return render_kind3(c, f, d, o);
    case 4:
        return render_kind4(c, f, d, o);
    case 5:
        return render_kind5(c, f, d, o);
    case 6:
        return render_kind6(c, f, d, o);
    case 7:
        return render_kind7(c, f, d, o);
    case 8:
        return render_kind8(c, f, d, o);
    case 9:
        return render_kind9(c, f, d, o);
    case 10:
        return render_kind10(c, f, d, o);
    case 11:
        return render_kind0(c, f, d, o);
    case 12:
        return render_kind12(c, f, d, o);
    case 13:
        return render_kind13(c, f, d, o);
    default:
        return false;
    }
}
