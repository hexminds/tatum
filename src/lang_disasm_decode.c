/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_disasm_internal.h"

/* lang_disasm_decode.c: 候选索引、前缀/ModRM/SIB 解码、宽度与立即数长度。 */

/* ================================================================
 * 候选索引：按 (class, map, opc) 分桶，桶内保持表序（ADR-0053 D1）
 * ================================================================ */

/* FIXED 形式在数据表里的 map/opc 都是 0，真字节在 fix[] 里（生成器如此）。
 * 索引时要按解码器的切分口径算出「它落在哪个桶」：`0F xx` 是 map=1，
 * `0F 38/3A xx` 是 map=2/3，其余是 map=0。返回解码器已吃掉的
 * 操作码字节数（1/2/3），供校验时跳过。 */
/* 固定的字节串可以以**前缀字节**开头（`FIXED.F390` 的 pause、
 * `FIXED.m64.4898` 的 cdqe/cqo）：这些字节在解码时已经被 scan_prefixes
 * 吃掉了，模式里那一个字节要跟实际前缀逐一比，不能当操作码。返回开头
 * 前缀字节的个数（0/1/2）。 */
int fixed_pfx_count(const InsnForm *f) {
    int k = 0;
    while (k < (int)f->nfix && k < 2) {
        unsigned char b = f->fix[k];
        if (b == 0x66 || b == 0xF2 || b == 0xF3 || (b >= 0x40 && b <= 0x4F)) {
            k++;
            continue;
        }
        break;
    }
    return k;
}

/* 返回的字节数**含**被跳过的前缀字节，调用方据此继续校验剩余固定字节。 */
int fixed_split(const InsnForm *f, int *map, int *opc) {
    *map = 0;
    *opc = 0;
    int k = fixed_pfx_count(f);
    if ((int)f->nfix <= k) {
        return k;
    }
    const unsigned char *p = &f->fix[k];
    int n = (int)f->nfix - k;
    if (p[0] == 0x0F && n >= 2) {
        if (n >= 3 && (p[1] == 0x38 || p[1] == 0x3A)) {
            *map = p[1] == 0x38 ? 2 : 3;
            *opc = p[2];
            return k + 3;
        }
        *map = 1;
        *opc = p[1];
        return k + 2;
    }
    *opc = p[0];
    return k + 1;
}

static InsnIndex g_idx;

static int form_keys(const InsnForm *f, int *maps, int *opcs) {
    int bmap = f->map;
    int bopc = f->opc;
    if (f->kind == 2) {
        (void)fixed_split(f, &bmap, &bopc);
    } else if (f->kind == 3) {
        /* x87 的**操作码是转义字节** D8–DF，opc 是 ModRM 里的组号。 */
        bmap = 0;
        bopc = f->esc;
    }
    int n = 0;
    maps[n] = bmap;
    opcs[n] = bopc;
    n++;
    if (f->kind == 5 && f->opc2) {
        maps[n] = 0;
        opcs[n] = f->opc2;
        n++;
    }
    if (f->kind == 4 && f->modrm == 4) {
        int base = bopc & ~7;
        for (int r = 0; r < 8 && n < FORM_MAX_KEYS; r++) {
            if (base + r == bopc) {
                continue;
            }
            maps[n] = bmap;
            opcs[n] = base + r;
            n++;
        }
    }
    return n;
}

/* kind → 索引分类：0 传统、1 VEX/XOP、2 EVEX、3 3DNow!、4 APX REX2。
 * 3DNow! 单独一类是因为它的 (map=1, opc=0x0F) 与传统映射的 `0F 0F`
 * 在字节上重叠，靠 class 区分而不是靠 opc。XOP 与 VEX 同类：两者的
 * map 值域（1–3 与 8–10）不重叠，桶本身就能分开。 */
static int kind_class(unsigned kind) {
    switch (kind) {
    case 0:
        return 1;
    case 6:
        return 2;
    case 10:
        return 3;
    case 11:
        return 1;
    case 12:
        return 4;
    case 13:
        return 5;
    default:
        return 0;
    }
}

static void index_build(void) {
    if (g_idx.built) {
        return;
    }
    int n = (int)(sizeof INSN_FORMS / sizeof INSN_FORMS[0]);
    int maps[FORM_MAX_KEYS], opcs[FORM_MAX_KEYS];

    /* 第一遍：数出边数，边表一次分配到位。 */
    int nedges = 0;
    for (int i = 0; i < n; i++) {
        if (INSN_FORMS[i].no_disasm) {
            continue; /* ASMONLY 别名不进反汇编索引（ADR-0204） */
        }
        int nk = form_keys(&INSN_FORMS[i], maps, opcs);
        for (int k = 0; k < nk; k++) {
            if (maps[k] >= 0 && maps[k] < BUCKET_MAPS && opcs[k] >= 0 && opcs[k] < 256) {
                nedges++;
            }
        }
    }

    int nbuckets = BUCKET_CLASSES * BUCKET_MAPS * 256;
    g_idx.head = (int32_t *)malloc(sizeof(int32_t) * (size_t)nbuckets);
    g_idx.edge_form = (int32_t *)malloc(sizeof(int32_t) * (size_t)(nedges + 1));
    g_idx.edge_next = (int32_t *)malloc(sizeof(int32_t) * (size_t)(nedges + 1));
    g_idx.form_def = (int32_t *)malloc(sizeof(int32_t) * (size_t)(n > 0 ? n : 1));
    if (!g_idx.head || !g_idx.edge_form || !g_idx.edge_next || !g_idx.form_def) {
        free(g_idx.head);
        free(g_idx.edge_form);
        free(g_idx.edge_next);
        free(g_idx.form_def);
        g_idx.head = NULL;
        g_idx.edge_form = NULL;
        g_idx.edge_next = NULL;
        g_idx.form_def = NULL;
        g_idx.nedges = 0;
        g_idx.nforms = 0;
        g_idx.built = true;
        return;
    }
    for (int i = 0; i < nbuckets; i++) {
        g_idx.head[i] = -1;
    }

    /* 第二遍：逆序插入链头 = 桶内正序，保证「表序第一个」这条裁决成立。 */
    int e = 0;
    for (int i = n - 1; i >= 0; i--) {
        const InsnForm *f = &INSN_FORMS[i];
        if (f->no_disasm) {
            continue;
        }
        int cls = kind_class(f->kind);
        int nk = form_keys(f, maps, opcs);
        for (int k = 0; k < nk; k++) {
            if (maps[k] < 0 || maps[k] >= BUCKET_MAPS || opcs[k] < 0 || opcs[k] >= 256) {
                continue;
            }
            int slot = ((cls * BUCKET_MAPS + maps[k]) * 256) + opcs[k];
            g_idx.edge_form[e] = i;
            g_idx.edge_next[e] = g_idx.head[slot];
            g_idx.head[slot] = e;
            e++;
        }
    }
    g_idx.nedges = e;
    g_idx.nforms = n;

    /* 形式 → def：`INSN_DEFS` 的 `first_form`/`n_forms` 已经是「每个 def
     * 占一段连续形式」，反过来铺一张平坦表即可。表比边表小（2462 项），
     * 放在同一趟建好，免得 `def_of_form()` 再去扫。 */
    for (int i = 0; i < n; i++) {
        g_idx.form_def[i] = -1;
    }
    {
        int ndefs = (int)(sizeof INSN_DEFS / sizeof INSN_DEFS[0]);
        for (int i = 0; i < ndefs; i++) {
            int lo = INSN_DEFS[i].first_form;
            int hi = lo + (int)INSN_DEFS[i].n_forms;
            if (lo < 0) {
                continue;
            }
            if (hi > n) {
                hi = n;
            }
            for (int k = lo; k < hi; k++) {
                g_idx.form_def[k] = i;
            }
        }
    }
    g_idx.built = true;
}

/* 取桶首边；沿 edge_next 走。 */
int bucket_head(int cls, int map, int opc) {
    index_build();
    if (!g_idx.head || cls < 0 || cls >= BUCKET_CLASSES || map < 0 || map >= BUCKET_MAPS ||
        opc < 0 || opc >= 256) {
        return -1;
    }
    return g_idx.head[((cls * BUCKET_MAPS + map) * 256) + opc];
}

int bucket_next(int edge) {
    if (!g_idx.edge_next || edge < 0 || edge >= g_idx.nedges) {
        return -1;
    }
    return g_idx.edge_next[edge];
}

int edge_form_at(int edge) {
    if (!g_idx.edge_form || edge < 0 || edge >= g_idx.nedges) {
        return -1;
    }
    return g_idx.edge_form[edge];
}

/* form 下标 → 助记符（InsnForm 自身不带 mn）。
 *
 * TC-090：走 `index_build()` 建好的 `form_def` 平坦表，一次 load 出结果。
 * 之前这里是「单条缓存 + 从 `INSN_DEFS[0]` 顺序扫」，而候选边循环对**每条
 * 边**都调一次（`!d` 只是防御，连马上会被 `(c->reg & 7) != (f->ext & 7)`
 * 拒掉的边也先扫一遍表）；组扩展族一个桶里 8 条边各属不同 def，缓存条条
 * 失效，实测 3038–4986 步/指令（TC-089 隔离实验，`design-disassembler.md`
 * §8.5）。
 *
 * 这里**不调 `index_build()`**：唯一调用点在候选边循环里，而它前面刚经过
 * `bucket_head()`，索引必已建好。多这一次调用实测让 `known-repeat`
 * （单 def、每指令只查一次）慢 1–3%。万一以后有别的调用点抢在建索引之前
 * 用，`form_def` 还是 NULL，会自然退到下面的扫描——**慢，但不会错**。
 *
 * `form_def` 为 NULL 只可能是 `index_build()` 分配失败：那时同样退回扫描，
 * **慢但不失效**。这条回退不是死代码——`index_build()` 的约定就是
 * 「分配失败置空指针、由各调用方降级」，别删。 */
const InsnDef *def_of_form(int form) {
    if (g_idx.form_def && form >= 0 && form < g_idx.nforms) {
        int i = g_idx.form_def[form];
        return (i >= 0) ? &INSN_DEFS[i] : NULL;
    }
    if (g_idx.form_def) {
        return NULL; /* 表在，但 form 越界：与原实现一样当「没有归属」 */
    }
    int n = (int)(sizeof INSN_DEFS / sizeof INSN_DEFS[0]);
    for (int i = 0; i < n; i++) {
        int lo = INSN_DEFS[i].first_form;
        int hi = lo + (int)INSN_DEFS[i].n_forms;
        if (form >= lo && form < hi) {
            return &INSN_DEFS[i];
        }
    }
    return NULL;
}

int rd8(Ctx *c) {
    if (c->i < c->avail) {
        return c->buf[c->i++];
    }
    c->oob = true;
    return -1;
}

/* 读小端 n 字节（n ≤ 8）；不足时返回 false 且不推进游标。 */
bool rd_le(Ctx *c, int n, uint64_t *v) {
    if (c->i + (size_t)n > c->avail) {
        c->oob = true;
        return false;
    }
    uint64_t x = 0;
    for (int k = 0; k < n; k++) {
        x |= (uint64_t)c->buf[c->i + (size_t)k] << (8 * k);
    }
    c->i += (size_t)n;
    *v = x;
    return true;
}

bool rex_w(const Ctx *c) { return c->rex >= 0 && (c->rex & 8) != 0; }

/* REX 扩展位：B 影响 rm/opcode 寄存器，X 影响 SIB.index，R 影响 reg。 */
int rex_b(const Ctx *c) { return (c->rex >= 0 && (c->rex & 1)) ? 8 : 0; }

static int rex_x(const Ctx *c) { return (c->rex >= 0 && (c->rex & 2)) ? 8 : 0; }

static int rex_r(const Ctx *c) { return (c->rex >= 0 && (c->rex & 4)) ? 8 : 0; }

/* ================================================================
 * ModRM / SIB / 内存操作数
 * ================================================================ */

/* 解析 ModRM（含 SIB 与位移），结果放进 c->mem_*；寄存器编号已含 REX 扩展。 */
bool decode_modrm(Ctx *c) {
    size_t modrm_start = c->i;
    int m = rd8(c);
    if (m < 0) {
        return false;
    }
    anat_record(c, LANG_DISASM_ANAT_MODRM, modrm_start, c->i);
    c->has_modrm = true;
    c->mod = (m >> 6) & 3;
    /* EVEX 的第五位：R̄' 补 ModRM.reg 的 bit4；寄存器直连时 X̄ 补 rm 的
     * bit4（内存形式里 rm 是基址寄存器，只有 4 位，不能加这一位）。 */
    c->reg = ((m >> 3) & 7) | rex_r(c) | c->ext4_r;
    c->rm = (m & 7) | rex_b(c);
    if (c->mod == 3) {
        c->rm |= c->ext4_x;
        return true;
    }

    c->mem = true;
    c->mem_disp = 0;
    int rm_low = m & 7;

    if (c->adsz == 16) {
        /* 16 位地址：rm 直接选组合，没有 SIB。 */
        static const int base_tbl[8] = {3, 3, 5, 5, 6, 7, 5, 3};
        static const int idx_tbl[8] = {6, 7, 6, 7, -1, -1, -1, -1};
        if (c->mod == 0 && rm_low == 6) {
            size_t disp_start = c->i;
            uint64_t d = 0;
            if (!rd_le(c, 2, &d)) {
                return false;
            }
            anat_record(c, LANG_DISASM_ANAT_DISP, disp_start, c->i);
            c->mem_disp = (int64_t)d;
            return true;
        }
        c->mem_base = base_tbl[rm_low];
        c->mem_has_base = true;
        if (idx_tbl[rm_low] >= 0) {
            c->mem_index = idx_tbl[rm_low];
            c->mem_scale = 1;
            c->mem_has_index = true;
        }
        if (c->mod == 1) {
            size_t disp_start = c->i;
            int d = rd8(c);
            if (d < 0) {
                return false;
            }
            anat_record(c, LANG_DISASM_ANAT_DISP, disp_start, c->i);
            c->mem_disp = (int64_t)(int8_t)d * c->disp8_scale;
        } else if (c->mod == 2) {
            size_t disp_start = c->i;
            uint64_t d = 0;
            if (!rd_le(c, 2, &d)) {
                return false;
            }
            anat_record(c, LANG_DISASM_ANAT_DISP, disp_start, c->i);
            c->mem_disp = (int16_t)(uint16_t)d;
        }
        /* mod=1/2 且位移为 0 时也要写出来：否则重编会选更短的形式。 */
        return true;
    }

    /* 32 / 64 位地址。 */
    bool have_disp = false;
    bool rip = false;
    if (rm_low == 4) {
        size_t sib_start = c->i;
        int sib = rd8(c);
        if (sib < 0) {
            return false;
        }
        anat_record(c, LANG_DISASM_ANAT_SIB, sib_start, c->i);
        int ss = (sib >> 6) & 3;
        int idx_low = (sib >> 3) & 7;
        int base_low = sib & 7;
        if (idx_low != 4 || rex_x(c) || c->vsib || c->mem_index4) {
            /* VSIB（gather/scatter）的索引可以是 zmm16–31，第 5 位来自
             * EVEX.V'（与 vvvv 共用同一个位）。REX2 的 GPR 变址用 X4。 */
            c->mem_index = idx_low | rex_x(c) | c->vsib_idx4 | c->mem_index4;
            c->mem_scale = 1 << ss;
            c->mem_has_index = true;
        }
        if (base_low == 5 && c->mod == 0) {
            /* SIB base=101 + disp32 是绝对地址，基址位无处可放；带 B4
             * 的字节重编会丢掉这一位，直接拒解（ADR-0184 D5）。 */
            if (c->mem_base4) {
                return false;
            }
            have_disp = true;
        } else {
            c->mem_base = base_low | rex_b(c) | c->mem_base4;
            c->mem_has_base = true;
        }
    } else if (rm_low == 5 && c->mod == 0) {
        /* mod=00 rm=101 是 RIP 相对（64 位）或绝对 disp32，B4 无位可放。 */
        if (c->mem_base4) {
            return false;
        }
        if (c->bits == 64) {
            rip = true;
        }
        have_disp = true;
    } else {
        c->mem_base = c->rm | c->mem_base4;
        c->mem_has_base = true;
    }

    if (c->mod == 1) {
        size_t disp_start = c->i;
        int d = rd8(c);
        if (d < 0) {
            return false;
        }
        anat_record(c, LANG_DISASM_ANAT_DISP, disp_start, c->i);
        c->mem_disp = (int64_t)(int8_t)d * c->disp8_scale;
    } else if (c->mod == 2 || have_disp) {
        /* 64 位地址模式的位移仍然是 disp32（按符号扩展），不是 8 字节：
         * `8A 04 25 34 12 00 00` 只有 4 字节位移。 */
        int n = (c->adsz == 16) ? 2 : 4;
        size_t disp_start = c->i;
        uint64_t d = 0;
        if (!rd_le(c, n, &d)) {
            return false;
        }
        anat_record(c, LANG_DISASM_ANAT_DISP, disp_start, c->i);
        if (n == 4) {
            c->mem_disp = (int32_t)(uint32_t)d;
        } else {
            c->mem_disp = (int64_t)d;
        }
    }
    if (rip) {
        c->rip_rel = true;
    }
    return true;
}

/* 形式隐含的操作数宽度（字节）。gprW 一类「随宽度」的返回 0，由调用方
 * 用 opsz 补。 */
int form_width(const InsnForm *f) {
    if (f->d64) {
        return 8;
    }
    if (f->d16) {
        return 2;
    }
    for (unsigned i = 0; i < f->nops; i++) {
        const InsnOpDesc *d = &INSN_OP_DESCS[f->ops[i]];
        /* `OPF_NO_SHARE`（`rm16s` 一族）声明「宽度可省略、不参与共享宽度」：
         * `lar gprW, rm16s` 的形式宽度由**目的寄存器**决定（`0F 02 C3` 是
         * `lar eax, bx`、带 REX.W 才是 `lar rax, bx`），拿源的 2 字节当形式
         * 宽度会要求 0x66，整条退成 `db`。 */
        if (d->flags & 1024) {
            continue;
        }
        if ((d->kind == 0 || d->kind == 1) && d->reg_w > 0) {
            return d->reg_w;
        }
        if (is_acc_fixreg(f->ops[i]) && d->reg_w > 0) {
            /* 累加器行的立即数是 `iw`（恒 2 字节），不校验尺寸就会在
             * 64 位模式下抢先匹配：`05 2C 01 00 00` 被解成
             * `add ax, 0x12c` 再加两条残渣。 */
            return d->reg_w;
        }
    }
    return 0;
}

/* 0x66 与 REX.W 是否与形式宽度自洽。宽度 1 的形式不吃 0x66。 */
bool width_ok(const Ctx *c, const InsnForm *f, int w) {
    if (w == 1) {
        return !c->has66 && !rex_w(c);
    }
    if (w == 2) {
        /* `N66`（`8E`/`arpl`）：源只取低 16 位，位宽**不改变编码**，
         * 16/32/64 位下都不发 0x66。按「默认操作数尺寸不是 16 就要 66」
         * 判会让 `8E C0`、`63 CB` 整条退成 `db`。 */
        bool need66 = c->bits != 16 && !f->no66;
        return c->has66 == need66 && !rex_w(c);
    }
    if (w == 4) {
        bool need66 = c->bits == 16;
        return c->has66 == need66 && !rex_w(c);
    }
    if (w == 8) {
        if (c->bits != 64) {
            return false;
        }
        /* `0x66` 与 64 位操作数互斥：它能压过的只有 32/16 位缺省尺寸。
         * 少了这一条，`66 8E C0`（`8E` 的 `r64/m16` 行不发 REX.W）会被认成
         * `mov es, rax`，重编却吐出 `8E C0`。 */
        if (c->has66) {
            return false;
        }
        /* d64 的 64 位形式默认就是 8 字节，不发 REX.W。 */
        return f->d64 ? !rex_w(c) : rex_w(c);
    }
    return false;
}

/* 立即数字节数；-1 表示未识别。 */
int imm_len(const Ctx *c, const InsnForm *f, int w) {
    (void)w;
    switch (f->imm) {
    case 0:
        return 0;
    case 1: /* ib */
    case 2: /* ibu */
    case 3: /* ibs */
    case 9: /* n1 */
        return f->imm == 9 ? 0 : 1;
    case 4:
        return 2; /* iw */
    case 5:
        return 4; /* id */
    case 6:
        return 4; /* is：16 位 2 字节、32/64 位 4 字节 */
    case 7:
        return c->opsz == 16 ? 2 : 4; /* iz */
    case 8:
        return c->opsz / 8; /* io */
    case 10:
        return 4; /* idz（ADR-0180 D3） */
    default:
        return -1;
    }
}

/* 传统 SSE（kind 1）：ModRM 恒存在，pp 已由外层匹配。 */
/* ================================================================
 * VEX（kind 0，ADR-0053 D7 第二批）
 * ================================================================ */

/* 解析 VEX 前缀并读出操作码。返回 false 表示「不是 VEX」：16 位模式的
 * `C4`/`C5` 是 LES/LDS，32 位模式下次字节高两位不是 11 的同样是 LES/LDS
 * （Intel SDM 的判别规则，汇编器侧 `emit_vex_prefix` 保证合法 VEX 满足它）。 */
bool parse_vex(Ctx *c, int lead) {
    size_t start = c->i;
    int b2 = rd8(c);
    if (b2 < 0) {
        return false;
    }
    if (c->bits == 16) {
        c->i = start;
        return false;
    }
    if (c->bits == 32 && (b2 & 0xC0) != 0xC0) {
        c->i = start;
        return false;
    }

    int map = 1, w = 0, r, x = 0, b = 0, vvvv, l, pp;
    if (lead == 0xC5) {
        /* C5：R̄ vvvv L pp（只有 0F 映射、W=0、无 X/B） */
        r = (b2 & 0x80) ? 0 : 1;
        vvvv = (~b2 >> 3) & 0xF;
        l = (b2 >> 2) & 1;
        pp = b2 & 3;
    } else {
        /* C4：R̄X̄B̄ mmmmm | W vvvv L pp */
        int b3 = rd8(c);
        if (b3 < 0) {
            c->i = start;
            return false;
        }
        r = (b2 & 0x80) ? 0 : 1;
        x = (b2 & 0x40) ? 0 : 1;
        b = (b2 & 0x20) ? 0 : 1;
        map = b2 & 0x1F;
        if (!((map >= 1 && map <= 3) || map == 5 || map == 6 || map == 7)) {
            c->i = start;
            return false;
        }
        w = (b3 >> 7) & 1;
        vvvv = (~b3 >> 3) & 0xF;
        l = (b3 >> 2) & 1;
        pp = b3 & 3;
    }
    int opc = rd8(c);
    if (opc < 0) {
        c->i = start;
        return false;
    }

    c->vex = true;
    c->map = map;
    c->opc = opc;
    c->pp = pp;
    c->vl = l;
    c->vvvv = vvvv;
    /* 把 R/X/B/W 合成为一个假 REX，让 rex_w/rex_r/rex_x/rex_b 三个既有
     * 助手在 VEX 上照样成立——VEX 的扩展位与 REX 同义，只是取反存。 */
    c->rex = 0x40 | (w << 3) | (r << 2) | (x << 1) | b;
    anat_record(c, LANG_DISASM_ANAT_VEX, start - 1, c->i - 1);
    return true;
}

/* XOP 前缀（3 字节：8F R̄X̄B̄|map | W vvvv L pp）。判别规则：0x8F 的第二
 * 字节低 5 位（map）为 8/9/10 时按 XOP 解析；`pop r/m` 的 ModRM.reg 恒为
 * 0（唯一合法组号），低 5 位因而恒在 0–7，不会误判（ADR-0153）。NASM
 * 实测 XOP 在 16/32/64 位模式都可用，故不做模式门控。 */
bool parse_xop(Ctx *c) {
    size_t start = c->i;
    int b2 = rd8(c);
    if (b2 < 0) {
        c->i = start;
        return false;
    }
    int map = b2 & 0x1F;
    if (map < 8 || map > 10) {
        c->i = start;
        return false;
    }
    int b3 = rd8(c);
    int opc = rd8(c);
    if (b3 < 0 || opc < 0) {
        c->i = start;
        return false;
    }
    int r = (b2 & 0x80) ? 0 : 1;
    int x = (b2 & 0x40) ? 0 : 1;
    int b = (b2 & 0x20) ? 0 : 1;
    int w = (b3 >> 7) & 1;
    int vvvv = (~b3 >> 3) & 0xF;
    int l = (b3 >> 2) & 1;
    int pp = b3 & 3;

    c->vex = true;
    c->map = map;
    c->opc = opc;
    c->pp = pp;
    c->vl = l;
    c->vvvv = vvvv;
    c->rex = 0x40 | (w << 3) | (r << 2) | (x << 1) | b;
    anat_record(c, LANG_DISASM_ANAT_XOP, start - 1, c->i - 1);
    return true;
}

/* EVEX 前缀（4 字节：62 P0 P1 P2）。位域紧贴编码器 emit_evex_prefix()：
 *   P0 = R̄X̄B̄R̄' 0 mmm    mmm 3 位（1=0F、2=0F38、3=0F3A、5=MAP5、6=MAP6、
 *                        7=MAP7（MSR imm32，ADR-0205）；0/4 非法，
 *                        bit3 仍必须为 0，ADR-0133）
 *   P1 = W vvvv 1 pp       bit2 是 AVX-512 固定位，必须为 1
 *   P2 = z L'L b V' aaa    b 在 bit4，V' 在 bit3；b = 0 时 LL=11 非法，
 *                          b = 1 时 LL 改编码舍入方式（见 render_kind6）
 * 16/32 位模式下 0x62 不是 EVEX（那是 BOUND/非法），先判模式再读字节。 */
bool parse_evex(Ctx *c) {
    if (c->bits != 64) {
        /* 长模式里 0x62 只能是 EVEX；16/32 位模式它是传统指令（BOUND），
         * 这里一个字节都没读，游标仍停在 0x62 之后，交给传统映射即可。 */
        return false;
    }
    size_t start = c->i;
    int p0 = rd8(c), p1 = rd8(c), p2 = rd8(c);
    int opc = rd8(c);
    if (p0 < 0 || p1 < 0 || p2 < 0 || opc < 0) {
        return false; /* 截断：已读字节按 db 整体输出 */
    }
    int mm = p0 & 7;
    int ll = (p2 >> 5) & 3;
    /* APX map4（ADR-0172 D2）把 P0 bit3 借作 rm 的 bit4（B4 补码），
     * 其它映射下它仍是必须为 0 的保留位。 */
    bool apx_m4 = mm == 4;
    if (mm == 0 || mm == 7 || (!apx_m4 && (p0 & 0x08) != 0) || (p1 & 0x04) == 0) {
        /* 不是合法 EVEX（mm=0/7 / P0 保留位 / P1 固定位）。mm=4 是 APX
         * EVEX map4（PUSH2/POP2，ADR-0170），不是保留值。游标留在
         * 前缀+操作码之后，让上层把「62 + 前缀 + 操作码」整体按 db 输出。 */
        return false;
    }
    /* `LL = 11` 不能在这里判死：`P2.b = 1` 且 rm 是寄存器时 LL 被借去当
     * 舍入码（`62 F1 6E 78` = `{rz-sae}`）。留给 render_kind6 判——那里
     * 已经解出 rm 是内存还是寄存器。 */

    /* 四个补码位：R̄/X̄/B̄ 是常规的 bit3 扩展，R̄' 补 reg 的 bit4；
     * 寄存器直连时 X̄ 改去补 rm 的 bit4（见 decode_modrm）；APX map4
     * 改由 P0 bit3 补 rm 的 bit4（ADR-0172 D2）。 */
    int r3 = (p0 & 0x80) ? 0 : 4;                                      /* REX.R */
    int x3 = (p0 & 0x40) ? 0 : 2;                                      /* REX.X */
    int b3 = (p0 & 0x20) ? 0 : 1;                                      /* REX.B */
    int x5 = apx_m4 ? ((p0 & 0x08) ? 16 : 0) : ((p0 & 0x40) ? 0 : 16); /* 寄存器直连 rm 的 bit4 */
    int r5 = (p0 & 0x10) ? 0 : 16;                                     /* reg 的 bit4 */
    int w = (p1 >> 7) & 1;
    int vvvv = (~p1 >> 3) & 0xF;
    int v4 = (p2 & 0x08) ? 0 : 16;

    c->vex = true;
    c->evex = true;
    c->map = mm;
    c->opc = opc;
    c->pp = p1 & 3;
    c->vl = ll;
    c->vvvv = vvvv | v4;
    c->evex_aaa = p2 & 7;
    c->evex_z = (p2 & 0x80) != 0;
    c->evex_b = (p2 & 0x10) != 0;
    c->evex_dfv = (p1 >> 3) & 0xF;
    c->evex_scc = p2 & 0xF;
    c->evex_scc_ok = (p2 & 0xF0) == 0;
    c->ext4_r = r5;
    c->ext4_x = x5;
    c->vsib_idx4 = 0;
    c->rex = 0x40 | (w << 3) | r3 | x3 | b3;
    anat_record(c, LANG_DISASM_ANAT_EVEX, start - 1, c->i - 1);
    return true;
}

/* 形式要求的 L / LL。编码器（`form_ll`）的口径：形式写了 L0/L1/L2
 * 就用它；否则看**被记宽度的那个操作数**（存储形式看最后一个，其余看
 * 第一个）的寄存器宽度——`vpermd ymm,ymm,ymm/m256` 这类行没有 L 标志，
 * 宽度只能由类型词给。返回 -1 表示宽度随 L（`vx`/`vzx`），不校验。 */
int form_l_expected(const InsnForm *f) {
    if (f->l != 0xFF) {
        return (int)f->l;
    }
    if (f->nops == 0) {
        return -1;
    }
    int last = (int)f->nops - 1 - (int)f->ib;
    int idx = f->store ? last : 0;
    if (idx < 0 || idx >= (int)f->nops) {
        return -1;
    }
    const InsnOpDesc *d = &INSN_OP_DESCS[f->ops[idx]];
    if (!(d->flags & (1 | 64)) || d->reg_w <= 0) {
        return -1;
    }
    return d->reg_w == 64 ? 2 : (d->reg_w == 32 ? 1 : 0);
}

/* 形式的任何操作数是不是 VSIB 变址（gather/scatter）。 */
bool form_has_vsib(const InsnForm *f) {
    for (unsigned i = 0; i < f->nops; i++) {
        if (INSN_OP_DESCS[f->ops[i]].idx_w) {
            return true;
        }
    }
    return false;
}

/* 该类型词是否接受内存操作数。与汇编器侧 match_gpr_desc / match_vpath_desc
 * 同口径：**gpr 族的 mem_w 只当宽度**（`rm8` 的 mem_w = 0 仍可以是内存），
 * 向量族的 `mem_w == 0` 才是「不允许内存」（`r32` 用于 pextrb 的寄存器形式，
 * 同一个 opc 上还有 `m8` 行）；仅内存的词（reg_w < 0）当然允许。 */
static bool op_allows_mem(const InsnOpDesc *d) {
    if (d->flags & 2 /* OPF_REG_ONLY */) {
        return false;
    }
    if (d->kind == 1 /* gpr 族 */) {
        return true;
    }
    return d->mem_w != 0;
}

/* rm 位置的操作数是寄存器还是内存。数据表把两种情况写成**两行同编码的
 * 形式**（`vpmovdb xmm,zmm` 与 `vpmovdb m128,zmm`；`vmovsd xmm,xmm,xmm`
 * 与 `vmovsd xmm,m64`），靠操作数个数分不开，只能按描述符判：仅内存
 * （`OPF_MEM_ONLY`）的形式碰上寄存器字节不匹配，仅寄存器（有寄存器宽度、
 * 没有内存宽度）的形式碰上内存字节也不匹配。新旧映射共用。 */
bool form_rm_ok(const InsnForm *f, int rm_idx, bool mem) {
    if (rm_idx < 0) {
        return true;
    }
    const InsnOpDesc *d = &INSN_OP_DESCS[f->ops[rm_idx]];
    if (mem) {
        return op_allows_mem(d);
    }
    if (d->flags & 4) { /* 仅内存（flags bit2 = OPF_MEM_ONLY） */
        return false;
    }
    return true;
}

/* ================================================================
 * 入口
 * ================================================================ */

/* 段前缀字节 → 下标；非段前缀返回 -1。 */
static int seg_prefix_index(int b) {
    switch (b) {
    case 0x26:
        return 0;
    case 0x2E:
        return 1;
    case 0x36:
        return 2;
    case 0x3E:
        return 3;
    case 0x64:
        return 4;
    case 0x65:
        return 5;
    default:
        return -1;
    }
}

/* APX REX2（ADR-0171 D4 / ADR-0172 D3）：D5 之后还有 payload 与
 * base|reg3 两个字节。payload 只认 08/09（R0–15）与 18/19（R16–31）：
 * bit0 = 寄存器号 bit3，bit4 = bit4，bit3 是 W 恒 1，其余位本批仍要求
 * 为 0（X/B 只服务双寄存器形式，留白）。操作码必须是 50–57 / 58–5F；
 * 不满足就把游标退回 D5 之后，让上层按未知字节 db 输出。c->opc 改存
 * **基**操作码，便于按桶匹配。 */
bool parse_rex2(Ctx *c) {
    size_t save = c->i;
    if (c->bits != 64) {
        return false;
    }
    int payload = rd8(c);
    int opc = rd8(c);
    if (payload < 0 || opc < 0) {
        c->i = save;
        return false;
    }
    /* M0=1 表示 0F 映射（ADR-0182 D3）：payload 后直接跟 0F 映射的操作码，
     * 没有 0x0F 字节。其余 payload 位仍按通用 REX2 合成。 */
    c->rex2 = true;
    c->rex2_payload = payload;
    c->rex2_reg = (opc & 7) | ((payload & 1) << 3) | (payload & 0x10);
    /* kind 12（pushp/popp）形状：W=1，只有 B3/B4 可动，操作码 50–5F。
     * 形状不符时按通用 REX2 走传统桶（ADR-0177 D6）。 */
    c->rex2_kind12 = (payload & 0x08) != 0 && (payload & ~(0x08 | 0x01 | 0x10)) == 0 &&
                     ((opc & 0xF8) == 0x50 || (opc & 0xF8) == 0x58);
    /* kind 13（ADR-0201）：payload 为 0（无寄存器、W=0）且操作码 A1，
     * 后面固定跟 8 字节绝对地址。只用于 `jmpabs`。 */
    c->rex2_kind13 = payload == 0x00 && opc == 0xA1;
    c->map = (payload & 0x80) ? 1 : 0;
    c->opc = c->rex2_kind12 ? (opc & 0xF8) : opc;
    /* 合成 REX：W/R3/X3/B3 与 REX 的低 4 位一一对应；R4/B4 放进
     * ext4_r/ext4_x，沿用既有 decode_modrm/宽度/渲染路径。内存基址与
     * SIB 变址的 bit4 另存，供 ADR-0184 的 EGPR 地址使用。 */
    c->rex = 0x40 | (payload & 0x0F);
    c->ext4_r = (payload & 0x40) ? 16 : 0;
    c->ext4_x = (payload & 0x10) ? 16 : 0;
    c->mem_base4 = (payload & 0x10) ? 16 : 0;
    c->mem_index4 = (payload & 0x20) ? 16 : 0;
    anat_record(c, LANG_DISASM_ANAT_REX2, save - 1, c->i - 1);
    return true;
}

/* 前缀扫描。返回 false 表示字节不足以构成指令。 */
bool scan_prefixes(Ctx *c) {
    c->seg = -1;
    c->rex = -1;
    c->npfx = 0;
    size_t pfx_start = c->i;
    int first_rex = -1;
    for (;;) {
        if (c->i >= c->avail) {
            return false;
        }
        int b = c->buf[c->i];
        int s = seg_prefix_index(b);
        if (s >= 0) {
            c->seg = s;
            c->i++;
            continue;
        }
        switch (b) {
        case 0x66:
            c->has66 = true;
            if (c->npfx < 2) {
                c->pfx[c->npfx++] = 1;
            }
            c->i++;
            continue;
        case 0x67:
            c->has67 = true;
            c->i++;
            continue;
        case 0xF0:
            c->lock = true;
            c->i++;
            continue;
        case 0xF2:
            c->repne = true;
            if (c->npfx < 2) {
                c->pfx[c->npfx++] = 3;
            }
            c->i++;
            continue;
        case 0xF3:
            c->rep = true;
            if (c->npfx < 2) {
                c->pfx[c->npfx++] = 2;
            }
            c->i++;
            continue;
        default:
            break;
        }
        if (c->bits == 64 && b >= 0x40 && b <= 0x4F) {
            if (first_rex < 0) {
                first_rex = (int)c->i;
            }
            c->rex = b;
            c->i++;
            continue;
        }
        break;
    }
    if (c->i < c->avail) {
        if (first_rex < 0) {
            anat_record(c, LANG_DISASM_ANAT_LEGACY_PREFIX, pfx_start, c->i);
        } else {
            anat_record(c, LANG_DISASM_ANAT_LEGACY_PREFIX, pfx_start, (size_t)first_rex);
            anat_record(c, LANG_DISASM_ANAT_REX, (size_t)first_rex, c->i);
        }
        return true;
    }
    return false;
}

/* 按前缀算出生效的操作数/地址宽度。 */
void compute_widths(Ctx *c) {
    int opsz = c->bits;
    if (c->has66) {
        opsz = (c->bits == 16) ? 32 : 16;
    } else if (rex_w(c)) {
        /* REX.W 把默认宽度抬到 64——漏了这条，`48 83 F8 00` 会解成
         * `cmp eax, 0x0`（宽度取的是模式默认 32）。 */
        opsz = 64;
    } else if (c->bits == 64) {
        opsz = 32;
    }
    c->opsz = opsz == 64 ? 64 : opsz;
    int adsz = c->bits;
    if (c->has67) {
        adsz = (c->bits == 16) ? 32 : (c->bits == 32 ? 16 : 32);
    }
    c->adsz = adsz;
}

/* 形式能解码 ≠ tatum 语法能重编。`/s`（存储到 r/m）的内存目的若类型词
 * 的寄存器宽度与内存宽度不同，源码只能二选一：写寄存器宽度会把共享宽度
 * 带到那一边（`mov dword [rax], es` 被 `mem_w` 拒收），写内存宽度又编码
 * 不出「寄存器侧更宽」的字节。`8C` 的 `r32/m16` / `r64/m16` 就是这种：
 * `8C 00` / `48 8C 00` 在硬件上只写 2 字节（TC-068 实测），而 tatum 汇编
 * 不出这两条编码——按 `db` 输出，与 `66 8E C0` 同类处理。
 * 判据不特判助记符，但**必须排除向量类型词**：`movss xmm/m32, xmm` 的
 * 两侧宽度也不等（16 / 4），可它的宽度由 `F3` 与 `m32` 定、`gw` 不参与，
 * `movss [rax], xmm0` 照常可往返。`mm/m64` 之类两侧相等，自然不触发。 */
bool store_mem_width_differs(const Ctx *c, const InsnForm *f) {
    if (f->modrm != 3 || !c->mem || c->mod == 3 || f->nops < 1) {
        return false;
    }
    const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[0]];
    /* flags 的 bit0 / bit6 = OPF_VEC / OPF_VEC_ANY（与 lang_asm.c 的枚举
     * 同值；本文件按既有写法用字面量）。 */
    return rd->kind == 0 && rd->reg_w > 0 && rd->mem_w > 0 && !(rd->flags & (1 | 64)) &&
           rd->reg_w != rd->mem_w;
}
