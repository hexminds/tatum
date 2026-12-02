/* 反汇编器：与汇编器共享 insns.dat 单一数据源（ADR-0053）。
 *
 * 方向与汇编器相反：输入字节、输出**能被 tatum 重新汇编出相同字节**的
 * 文本（往返判据，见 docs/design-disassembler.md §1）。因此这里的每一步
 * 都受「可重编」约束：数值一律 0x 十六进制、内存写 [base+index*scale+disp]、
 * 分支渲染成绝对地址、宽度词按汇编器的要求给。
 *
 * 永不失败：认不出的字节输出 `db 0xXX`（长度 1），前缀后截断输出已读
 * 字节的 db 序列。调用方不需要处理「错误」这种返回。
 *
 * 首批覆盖 kind 1/2/3/4/5/7/8/9/10（传统映射）；VEX/EVEX（kind 0/6）
 * 留第二批，遇到 C4/C5/62 一律按 db 序列处理，不静默跳过。
 */

#include "lang_disasm.h"

#include "lang_cpu_tables.h"
#include "lang_insn_tables.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 单条指令长度上限：x86 最坏 15 字节（SDM 2.3.11）。 */
#define DIS_MAX_LEN 15

/* 操作数在形式里的角色。 */
enum { ROLE_NONE = 0, ROLE_REG, ROLE_RM, ROLE_OPCREG, ROLE_IMM };

/* ================================================================
 * 输出缓冲：定长追加，溢出即截断（文本超长时宁可截断也不越界）
 * ================================================================ */

typedef struct {
    char  *p;
    size_t cap;
    size_t n;
} Out;

static void out_init(Out *o, char *buf, size_t cap) {
    o->p = buf;
    o->cap = cap;
    o->n = 0;
    if (cap) {
        buf[0] = '\0';
    }
}

static void out_str(Out *o, const char *s) {
    while (*s && o->n + 1 < o->cap) {
        o->p[o->n++] = *s++;
    }
    if (o->cap) {
        o->p[o->n] = '\0';
    }
}

static void out_fmt(Out *o, const char *fmt, ...) {
    if (o->n + 1 >= o->cap) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    int w = vsnprintf(o->p + o->n, o->cap - o->n, fmt, ap);
    va_end(ap);
    if (w > 0) {
        size_t add = (size_t)w;
        o->n = (o->n + add < o->cap) ? o->n + add : o->cap - 1;
    }
}

/* ================================================================
 * 寄存器名
 *
 * 编码域与名字的对应是 x86 架构常数（不是可配置数据），所以直接给表；
 * 名字与 tools/regs.dat 一致，单测里有一条比对（见 test_lang_disasm.c）。
 * ================================================================ */

static const char *const GPR8_LEGACY[8] = {"al", "cl", "dl",  "bl",
                                           "ah", "ch", "dh",  "bh"};
static const char *const GPR8_REX[8] = {"al", "cl", "dl", "bl",
                                        "spl", "bpl", "sil", "dil"};
static const char *const GPR16[8] = {"ax", "cx", "dx",  "bx",
                                     "sp", "bp", "si",  "di"};
static const char *const GPR32[8] = {"eax", "ecx", "edx",  "ebx",
                                     "esp", "ebp", "esi",  "edi"};
static const char *const GPR64[8] = {"rax", "rcx", "rdx",  "rbx",
                                     "rsp", "rbp", "rsi",  "rdi"};
static const char *const SREG[8] = {"es", "cs", "ss", "ds", "fs", "gs", "?", "?"};

/* 段前缀字节 → 段寄存器名（默认段不写进文本）。 */
static const char *const SEG_PREFIX_NAME[6] = {"es", "cs", "ss", "ds", "fs", "gs"};

typedef struct {
    int  code;   /* 0..15；APX 路径可到 31（EGPR，ADR-0172） */
    int  width;  /* 字节数；0 表示不是通用寄存器 */
    int  cls;    /* 0=gpr、1=sreg、2=cr、3=dr、4=tr、5=mm、6=xmm、7=ymm、8=st、9=k、
                  * 10=zmm、11=tmm */
    bool rex;    /* 本指令带 REX 前缀（影响 ah..bh 与 spl..dil 的取舍） */
} RegRef;

/* 把寄存器渲染成名字。返回 false 表示编码非法（如 32 位模式下的 code>=8）。 */
static bool render_reg(Out *o, const RegRef *r, int bits) {
    if (r->code >= 8 && bits != 64 && r->cls != 6 && r->cls != 7 &&
        r->cls != 10) {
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
    case 2: out_fmt(o, "cr%d", r->code); return true;
    case 3: out_fmt(o, "dr%d", r->code); return true;
    case 4:
        if (r->code < 3) {
            return false; /* 只有 tr3–tr7 存在；tr0 不是可重编的文本 */
        }
        out_fmt(o, "tr%d", r->code);
        return true;
    case 5: out_fmt(o, "mm%d", r->code); return true;
    case 6: out_fmt(o, "xmm%d", r->code); return true;
    case 7: out_fmt(o, "ymm%d", r->code); return true;
    case 8: out_fmt(o, "st%d", r->code); return true;
    case 9: out_fmt(o, "k%d", r->code); return true;
    case 10: out_fmt(o, "zmm%d", r->code); return true;
    case 11:
        if (r->code >= 8) {
            return false; /* tmm0–tmm7：只到 7 */
        }
        out_fmt(o, "tmm%d", r->code);
        return true;
    default: return false;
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
static int fixed_pfx_count(const InsnForm *f) {
    int k = 0;
    while (k < (int)f->nfix && k < 2) {
        unsigned char b = f->fix[k];
        if (b == 0x66 || b == 0xF2 || b == 0xF3 ||
            (b >= 0x40 && b <= 0x4F)) {
            k++;
            continue;
        }
        break;
    }
    return k;
}

/* 返回的字节数**含**被跳过的前缀字节，调用方据此继续校验剩余固定字节。 */
static int fixed_split(const InsnForm *f, int *map, int *opc) {
    *map = 0;
    *opc = 0;
    int k = fixed_pfx_count(f);
    if ((int)f->nfix <= k) {
        return k;
    }
    const unsigned char *p = &f->fix[k];
    int                 n = (int)f->nfix - k;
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

/* class 0 传统、1 VEX/XOP、2 EVEX、3 3DNow!、4 APX REX2（ADR-0171）。
 * REX2 的 50/58 与传统 push/pop 同操作码，必须单开一类，不能靠 map 区分。 */
#define BUCKET_CLASSES 5
/* map 0..10：合法值是 1/2/3（0F/0F38/0F3A）、5/6（MAP5/MAP6，ADR-0133）
 * 与 8/9/10（XOP，ADR-0153），4 与 7 保留；桶按 map 直接索引，故上限取 11。 */
#define BUCKET_MAPS 11

typedef struct {
    bool     built;
    int      nforms;
    int      nedges;
    int32_t *head;      /* [class][map][256] → 边下标；-1 为空 */
    int32_t *edge_form; /* [nedges] 边指向的形式 */
    int32_t *edge_next; /* [nedges] 同桶下一条边；-1 结束 */
    /* [nforms] 形式 → `INSN_DEFS` 下标；-1 表示没有归属。派生表，见
     * `def_of_form()`（TC-090）：组扩展族一个桶里 8 条边各属不同 def，
     * 靠 `INSN_DEFS` 线性扫的话每条指令要扫 3000–5000 步。 */
    int32_t *form_def;
} InsnIndex;

static InsnIndex g_idx;

/* 一个形式可能落在**多个**桶里：
 *   - `/o` 形式（`90+rd`、`B0+rb`、`B8+rd`）低 3 位是寄存器号，占 8 个连续
 *     操作码——只挂基址会让 `93` 查不到桶；
 *   - 分支的短形式（`EB` / `7x`）与长形式共用一行数据，短操作码在 opc2。
 * 所以索引不是「形式 → 一个桶」，而是「(形式, 桶) → 一条边」。
 * 早期版本用 `next[nforms]` 直接挂在形式上，多桶插入会互相覆盖 `next`，
 * 把整条链丢给另一个桶（E9 桶会跳到 EB 的链上）。 */
#define FORM_MAX_KEYS 9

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
    case 0: return 1;
    case 6: return 2;
    case 10: return 3;
    case 11: return 1;
    case 12: return 4;
    default: return 0;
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
        int nk = form_keys(&INSN_FORMS[i], maps, opcs);
        for (int k = 0; k < nk; k++) {
            if (maps[k] >= 0 && maps[k] < BUCKET_MAPS && opcs[k] >= 0 &&
                opcs[k] < 256) {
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
        int cls = kind_class(f->kind);
        int nk = form_keys(f, maps, opcs);
        for (int k = 0; k < nk; k++) {
            if (maps[k] < 0 || maps[k] >= BUCKET_MAPS || opcs[k] < 0 ||
                opcs[k] >= 256) {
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
static int bucket_head(int cls, int map, int opc) {
    index_build();
    if (!g_idx.head || cls < 0 || cls >= BUCKET_CLASSES || map < 0 ||
        map >= BUCKET_MAPS || opc < 0 || opc >= 256) {
        return -1;
    }
    return g_idx.head[((cls * BUCKET_MAPS + map) * 256) + opc];
}

static int bucket_next(int edge) {
    if (!g_idx.edge_next || edge < 0 || edge >= g_idx.nedges) {
        return -1;
    }
    return g_idx.edge_next[edge];
}

static int edge_form_at(int edge) {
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
static const InsnDef *def_of_form(int form) {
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

/* ================================================================
 * 解码上下文
 * ================================================================ */

typedef struct {
    const unsigned char *buf;
    size_t               avail;
    size_t               i;
    int                  bits; /* 16/32/64 */
    int                  opsz; /* 生效操作数宽度（位）：16/32/64 */
    int                  adsz; /* 生效地址宽度（位） */
    int                  seg;  /* 段前缀在 SEG_PREFIX_NAME 里的下标；-1 = 无 */
    bool                 lock;
    bool                 rep;   /* F3 */
    bool                 repne; /* F2 */
    bool                 has66;
    bool                 has67;
    /* 强制前缀的**出现顺序**：1=66、2=F3、3=F2。数据表里 `F3+66`（popcnt
     * r16）与 `66+F2`（crc32 r32,r16）的字节顺序不同，光看「有没有 66/F2/
     * F3」分不开这两族。最多两个（生成器限制）。 */
    unsigned char        pfx[2];
    int                  npfx;
    int                  rex;   /* -1 或 0x40..0x4F（VEX/EVEX 由前缀合成） */
    int                  map;
    int                  opc;
    /* VEX / EVEX / XOP 前缀（ADR-0053 D7 第二批，ADR-0153） */
    bool                 vex;
    bool                 evex;
    int                  pp;   /* 0、1=66、2=F3、3=F2 */
    int                  vl;   /* L / LL：0=128、1=256、2=512 */
    int                  vvvv; /* 第二源寄存器；-1 = 无 */
    bool                 rex2; /* APX REX2（D5）已识别（ADR-0171） */
    int                  rex2_payload; /* 通用 REX2 payload（ADR-0177） */
    int                  rex2_reg;     /* 由 payload.B4/B3 与操作码低 3 位还原 */
    bool                 rex2_kind12;  /* payload 形状属于 pushp/popp（kind 12） */
    int                  evex_aaa; /* EVEX.aaa：0 = 无掩码，否则 kN */
    bool                 evex_z;   /* EVEX.z：零合并 */
    bool                 evex_b;   /* EVEX.b：广播或舍入/SAE */
    /* APX SCC（ADR-0196）：map4 的 byte3 = 0b000 d ssss。
     * dfv 来自 P1 的 VEXDEST（直接值），scc 来自 byte3 低 4 位；
     * scc_ok 要求 byte3 高 4 位为 0（ND=0，无 LL/NF/BCRC/aaa）。 */
    int                  evex_dfv;
    int                  evex_scc;
    bool                 evex_scc_ok;
    int                  ext4_r;   /* R̄' 给出的 ModRM.reg 第 5 位（0 或 16） */
    int                  ext4_x;   /* X̄ 给出的寄存器直连 rm 第 5 位（0 或 16） */
    int                  mem_base4;/* REX2 payload.B4：内存基址第 5 位（0 或 16） */
    int                  mem_index4;/* REX2 payload.X4：SIB 变址第 5 位（0 或 16） */
    int                  vsib_idx4;/* VSIB：V' 给出的 SIB index 第 5 位 */
    bool                 vsib;     /* SIB 的 index 是向量寄存器 */
    int                  vsib_w;   /* VSIB 变址的宽度（字节） */
    int                  disp8_scale; /* disp8 的缩放（EVEX 元组；缺省 1） */
    /* ModRM */
    bool                 has_modrm;
    int                  mod, reg, rm;
    /* 解析后的内存操作数 */
    bool                 mem;
    int                  mem_base, mem_index, mem_scale;
    bool                 mem_has_base, mem_has_index;
    int64_t              mem_disp;
    bool                 rip_rel; /* 64 位 mod=0/rm=5：仅符号可编码 */
    uint64_t             base;    /* 镜像起始地址（org 语义） */
    /* 试解码时撞到输入末尾（ADR-0058 D2）：读不到的字节不等于「不认识的
     * 操作码」，两者要分开上报。只在候选全部失败后才会被读取。 */
    bool                 oob;
} Ctx;

static int rd8(Ctx *c) {
    if (c->i < c->avail) {
        return c->buf[c->i++];
    }
    c->oob = true;
    return -1;
}

/* 读小端 n 字节（n ≤ 8）；不足时返回 false 且不推进游标。 */
static bool rd_le(Ctx *c, int n, uint64_t *v) {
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

static bool rex_w(const Ctx *c) {
    return c->rex >= 0 && (c->rex & 8) != 0;
}

/* REX 扩展位：B 影响 rm/opcode 寄存器，X 影响 SIB.index，R 影响 reg。 */
static int rex_b(const Ctx *c) {
    return (c->rex >= 0 && (c->rex & 1)) ? 8 : 0;
}

static int rex_x(const Ctx *c) {
    return (c->rex >= 0 && (c->rex & 2)) ? 8 : 0;
}

static int rex_r(const Ctx *c) {
    return (c->rex >= 0 && (c->rex & 4)) ? 8 : 0;
}

/* ================================================================
 * ModRM / SIB / 内存操作数
 * ================================================================ */

/* 解析 ModRM（含 SIB 与位移），结果放进 c->mem_*；寄存器编号已含 REX 扩展。 */
static bool decode_modrm(Ctx *c) {
    int m = rd8(c);
    if (m < 0) {
        return false;
    }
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
            uint64_t d = 0;
            if (!rd_le(c, 2, &d)) {
                return false;
            }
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
            int d = rd8(c);
            if (d < 0) {
                return false;
            }
            c->mem_disp = (int64_t)(int8_t)d * c->disp8_scale;
        } else if (c->mod == 2) {
            uint64_t d = 0;
            if (!rd_le(c, 2, &d)) {
                return false;
            }
            c->mem_disp = (int16_t)(uint16_t)d;
        }
        /* mod=1/2 且位移为 0 时也要写出来：否则重编会选更短的形式。 */
        return true;
    }

    /* 32 / 64 位地址。 */
    bool have_disp = false;
    bool rip = false;
    if (rm_low == 4) {
        int sib = rd8(c);
        if (sib < 0) {
            return false;
        }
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
        int d = rd8(c);
        if (d < 0) {
            return false;
        }
        c->mem_disp = (int64_t)(int8_t)d * c->disp8_scale;
    } else if (c->mod == 2 || have_disp) {
        /* 64 位地址模式的位移仍然是 disp32（按符号扩展），不是 8 字节：
         * `8A 04 25 34 12 00 00` 只有 4 字节位移。 */
        int n = (c->adsz == 16) ? 2 : 4;
        uint64_t d = 0;
        if (!rd_le(c, n, &d)) {
            return false;
        }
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
        if (!(c->rex2 ? render_reg_apx(o, &r, c->bits)
                      : render_reg(o, &r, c->bits))) {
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
        RegRef r = {c->mem_index, c->vsib ? c->vsib_w : c->adsz / 8, 0,
                    c->rex >= 0};
        if (c->vsib) {
            r.cls = (c->vsib_w == 64) ? 10 : (c->vsib_w == 32 ? 7 : 6);
            r.width = c->vsib_w;
            if (!render_reg(o, &r, c->bits)) {
                return false;
            }
        } else if (!(c->rex2 ? render_reg_apx(o, &r, c->bits)
                             : render_reg(o, &r, c->bits))) {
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
static bool is_acc_fixreg(unsigned op) {
    return op == INSN_OP_AL || op == INSN_OP_AX || op == INSN_OP_EAX ||
           op == INSN_OP_RAX;
}

/* 形式隐含的操作数宽度（字节）。gprW 一类「随宽度」的返回 0，由调用方
 * 用 opsz 补。 */
static int form_width(const InsnForm *f) {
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
static bool width_ok(const Ctx *c, const InsnForm *f, int w) {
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
static int imm_len(const Ctx *c, const InsnForm *f, int w) {
    (void)w;
    switch (f->imm) {
    case 0: return 0;
    case 1: /* ib */
    case 2: /* ibu */
    case 3: /* ibs */
    case 9: /* n1 */
        return f->imm == 9 ? 0 : 1;
    case 4: return 2;  /* iw */
    case 5: return 4;  /* id */
    case 6: return 4;  /* is：16 位 2 字节、32/64 位 4 字节 */
    case 7: return c->opsz == 16 ? 2 : 4; /* iz */
    case 8: return c->opsz / 8;           /* io */
    case 10: return 4;                    /* idz（ADR-0180 D3） */
    default: return -1;
    }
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
    size_t   start = c->i;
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
    int64_t sv = (n == 1)   ? (int8_t)v
                 : (n == 2) ? (int16_t)v
                 : (n == 4) ? (int32_t)v
                            : (int64_t)v;
    if (f->imm_short && n > 1 && sv >= -128 && sv <= 127) {
        out_str(o, n == 2   ? "strict word "
                    : n == 4 ? "strict dword "
                             : "strict qword ");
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

/* 形式里各角色的操作数下标。 */
typedef struct {
    int imm, reg, rm, opcreg, last;
} Roles;

static Roles roles_of(const InsnForm *f) {
    Roles r = {-1, -1, -1, -1, (int)f->nops - 1};
    if (f->imm) {
        r.imm = (int)f->nops - 1;
        r.last--;
    }
    /* 末尾的 cl（shld/shrd）与立即数一样不进 ModRM（与 emit_gpr_form 同口径）。 */
    if (r.last >= 0 && f->ops[r.last] == INSN_OP_CL) {
        r.last--;
    }
    switch (f->modrm) {
    case 1: r.reg = 0; r.rm = r.last; break;
    case 3: r.rm = 0; r.reg = r.last; break;
    case 2: r.rm = 0; break;
    case 0: r.rm = 0; break;
    case 4:
        for (unsigned i = 0; i < f->nops; i++) {
            if (INSN_OP_DESCS[f->ops[i]].kind == 1 /* OPK_GPATH */) {
                r.opcreg = (int)i;
                break;
            }
        }
        break;
    default: break;
    }
    return r;
}

/* 单个操作数（寄存器或内存）的渲染。width 为 0 时按 mem_w/reg_w 推。 */
static bool render_reg_or_mem(Ctx *c, Out *o, const InsnForm *f, int idx,
                              int rm_code, int width_hint, bool is_rm) {
    const InsnOpDesc *d = &INSN_OP_DESCS[f->ops[idx]];
    bool              is_mem = is_rm && c->mem;

    if (is_mem) {
        /* 宽度优先取该类型词自己的 mem_w；gpr 族的固定宽度源（`rm8`/`rm16`/
         * `rm32`）在表里 mem_w = 0（mem_w 只服务向量族），宽度记在 reg_w 上
         * ——不看它就会拿调用方给的共享宽度：`movzx rax, byte [rax]` 会被写
         * 成 `qword`（G6），`pextrb byte [rax], xmm0` 会写成 `dword`（G10）。 */
        int w = d->mem_w > 0 ? d->mem_w
                             : (d->reg_w > 0 ? d->reg_w
                                             : (width_hint > 0 ? width_hint : 0));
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
    return (c->map == 4 || c->rex2) ? render_reg_apx(o, &r, c->bits)
                                    : render_reg(o, &r, c->bits);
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
    int   w = form_width(f);
    bool  width_free = (w == 0);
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
        opcreg = (c->opc & 7) | rex_b(c) |
                 (c->rex2 ? (c->rex2_payload & 0x10) : 0);
    }
    /* ModRM 存在时解析：/r、/N、/s 恒有；/n 只有在 rm 位置真放了一个
     * 非立即数操作数时才有（`int imm` 的 `/n` 是操作码固定、无 ModRM）。 */
    bool need_modrm = (f->modrm >= 1 && f->modrm <= 3) ||
                      (f->modrm == 0 && r.rm >= 0 &&
                       !op_is_imm_like(f->ops[r.rm]));
    if (need_modrm) {
        if (!decode_modrm(c)) {
            return false;
        }
        /* /n 与 /N 的 reg 字段是组号，必须与形式声明一致。 */
        if ((f->modrm == 0 || f->modrm == 2) &&
            (c->reg & 7) != (f->ext & 7)) {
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
        bool          ok;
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
    if (!prex && c->rex >= 0 && !c->rex2) {
        return false; /* REX2 的合成 REX 由 payload 校验，不按 0x4x 前缀比 */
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
    int64_t rel = (wlen == 1)   ? (int8_t)raw
                  : (wlen == 2) ? (int16_t)raw
                                : (int32_t)raw;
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
    RegRef      r = {0, rw, 0, false};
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

/* 传统 SSE（kind 1）：ModRM 恒存在，pp 已由外层匹配。 */
/* ================================================================
 * VEX（kind 0，ADR-0053 D7 第二批）
 * ================================================================ */

/* 解析 VEX 前缀并读出操作码。返回 false 表示「不是 VEX」：16 位模式的
 * `C4`/`C5` 是 LES/LDS，32 位模式下次字节高两位不是 11 的同样是 LES/LDS
 * （Intel SDM 的判别规则，汇编器侧 `emit_vex_prefix` 保证合法 VEX 满足它）。 */
static bool parse_vex(Ctx *c, int lead) {
    size_t start = c->i;
    int    b2 = rd8(c);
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
        if (!((map >= 1 && map <= 3) || map == 5 || map == 6)) {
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
    return true;
}

/* XOP 前缀（3 字节：8F R̄X̄B̄|map | W vvvv L pp）。判别规则：0x8F 的第二
 * 字节低 5 位（map）为 8/9/10 时按 XOP 解析；`pop r/m` 的 ModRM.reg 恒为
 * 0（唯一合法组号），低 5 位因而恒在 0–7，不会误判（ADR-0153）。NASM
 * 实测 XOP 在 16/32/64 位模式都可用，故不做模式门控。 */
static bool parse_xop(Ctx *c) {
    size_t start = c->i;
    int    b2 = rd8(c);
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
    return true;
}

/* EVEX 前缀（4 字节：62 P0 P1 P2）。位域紧贴编码器 emit_evex_prefix()：
 *   P0 = R̄X̄B̄R̄' 0 mmm    mmm 3 位（1=0F、2=0F38、3=0F3A、5=MAP5、6=MAP6；
 *                        0/4/7 非法，bit3 仍必须为 0，ADR-0133）
 *   P1 = W vvvv 1 pp       bit2 是 AVX-512 固定位，必须为 1
 *   P2 = z L'L b V' aaa    b 在 bit4，V' 在 bit3；b = 0 时 LL=11 非法，
 *                          b = 1 时 LL 改编码舍入方式（见 render_kind6）
 * 16/32 位模式下 0x62 不是 EVEX（那是 BOUND/非法），先判模式再读字节。 */
static bool parse_evex(Ctx *c) {
    if (c->bits != 64) {
        /* 长模式里 0x62 只能是 EVEX；16/32 位模式它是传统指令（BOUND），
         * 这里一个字节都没读，游标仍停在 0x62 之后，交给传统映射即可。 */
        return false;
    }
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
    if (mm == 0 || mm == 7 || (!apx_m4 && (p0 & 0x08) != 0) ||
        (p1 & 0x04) == 0) {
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
    int r3 = (p0 & 0x80) ? 0 : 4;  /* REX.R */
    int x3 = (p0 & 0x40) ? 0 : 2;  /* REX.X */
    int b3 = (p0 & 0x20) ? 0 : 1;  /* REX.B */
    int x5 = apx_m4 ? ((p0 & 0x08) ? 16 : 0)
                    : ((p0 & 0x40) ? 0 : 16); /* 寄存器直连 rm 的 bit4 */
    int r5 = (p0 & 0x10) ? 0 : 16; /* reg 的 bit4 */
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
    return true;
}

/* 形式要求的 L / LL。编码器（`form_ll`）的口径：形式写了 L0/L1/L2
 * 就用它；否则看**被记宽度的那个操作数**（存储形式看最后一个，其余看
 * 第一个）的寄存器宽度——`vpermd ymm,ymm,ymm/m256` 这类行没有 L 标志，
 * 宽度只能由类型词给。返回 -1 表示宽度随 L（`vx`/`vzx`），不校验。 */
static int form_l_expected(const InsnForm *f) {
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
static bool form_has_vsib(const InsnForm *f) {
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
static bool form_rm_ok(const InsnForm *f, int rm_idx, bool mem) {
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
    int last = (int)f->nops - 1 - n_imm;
    if (last < 0) {
        return false;
    }
    if (!decode_modrm(c)) {
        return false;
    }

    /* XOP /is4：ModRM 之后还有一个 imm8，高 4 位是第四寄存器号（低 4 位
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

    out_str(o, d->mn);
    for (int i = 0; i <= last; i++) {
        out_str(o, i == 0 ? " " : ", ");
        int code = (i == reg_idx) ? c->reg
                 : (i == rm_idx)  ? c->rm
                 : (i == vvvv_idx) ? c->vvvv
                 : (i == is4_idx)  ? (is4_val >> 4)
                                   : c->reg;
        if (!render_reg_or_mem(c, o, f, i, code, 0, i == rm_idx)) {
            return false;
        }
    }
    for (int k = 0; k < n_imm; k++) {
        out_str(o, ", ");
        /* +ib/+ib2 是 1 字节，+id（XOP 的 imm32）是 4 字节。 */
        if (!render_imm(c, o, f->ibw ? (int)f->ibw : 1, f)) {
            return false;
        }
    }
    return true;
}

static const char *const RC_NAME[4] = {"rn", "rd", "ru", "rz"};

/* ================================================================
 * `{evex}` 前缀：EVEX 128/256 位与 VEX 同签名时的往返（ADR-0195）
 *
 * 数据表把 VEX 行排在 EVEX 行之前，汇编器对无装饰符的输入首匹配 VEX；
 * 所以解码文本必须显式写 `{evex}` 才能回到 EVEX 字节。判定分两层：
 *   - 单个操作数：VEX 描述符接不接得住 EVEX 形式在同一位置渲染出的
 *     操作数（保守判定，宁可多写 `{evex}`）；
 *   - 整条形式：同一助记符下是否存在一条全部位置都接得住的 kind 0 行。
 * `InsnDef.first_form/n_forms` 已能枚举同组形式，不需要新增数据字段。
 * ================================================================ */

static bool evex_vex_op_ok(const InsnForm *vf, int i, const InsnForm *ef,
                           bool is_mem, int vec_w) {
    const InsnOpDesc *v = &INSN_OP_DESCS[vf->ops[i]];
    const InsnOpDesc *e = &INSN_OP_DESCS[ef->ops[i]];
    if (v->kind != e->kind) {
        return false; /* k 目标 / 立即数 / 固定寄存器族不同 */
    }
    if (is_mem) {
        return v->mem_w != 0; /* VEX 行必须收内存 */
    }
    if (v->flags & 4) {
        return false; /* 仅内存 */
    }
    if (e->flags & 1) { /* 向量寄存器 */
        int w = (e->reg_w > 0) ? e->reg_w : vec_w;
        if (!(v->flags & 1)) {
            return false;
        }
        return v->reg_w == 0 || v->reg_w == w;
    }
    if (e->reg_w > 0) { /* GPR 或固定寄存器 */
        return v->reg_w == e->reg_w && v->reg_code == e->reg_code;
    }
    return true; /* 立即数等不带寄存器的位置 */
}

/* 同一助记符里有没有一条**排在 EVEX 行之前**的 VEX 行能接住这些操作数
 * 文本。行序就是汇编器的首匹配次序（INV-04）：VEX 行在前时无装饰符的
 * 文本会先命中它，必须写 `{evex}`；EVEX 行在前（如 `vpdpbssd`）时默认
 * 已经选 EVEX，不写装饰符也能往返。 */
static bool evex_vex_shadow(const InsnDef *d, const InsnForm *ef, int vl,
                            int rm_idx, bool rm_mem) {
    int vec_w = 16 << vl;
    int ef_idx = (int)(ef - INSN_FORMS);
    for (unsigned k = 0; k < d->n_forms; k++) {
        int vi = (int)d->first_form + (int)k;
        if (vi >= ef_idx) {
            break; /* 同组形式按表序连续存放 */
        }
        const InsnForm *vf = &INSN_FORMS[vi];
        if (vf->kind != 0 || vf->nops != ef->nops || vf->ib != ef->ib ||
            vf->ibw != ef->ibw) {
            continue;
        }
        bool ok = true;
        for (int i = 0; i < (int)ef->nops && ok; i++) {
            ok = evex_vex_op_ok(vf, i, ef, i == rm_idx && rm_mem, vec_w);
        }
        if (ok) {
            return true;
        }
    }
    return false;
}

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
    "o", "no", "c", "nc", "z", "nz", "na", "a",
    "s", "ns", "t", "f", "l", "nl", "ng", "g",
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
        if (c->vl <= 1 && c->map != 4 &&
            evex_vex_shadow(d, f, c->vl, -1, false)) {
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
    if (f->ops[rm_last] == INSN_OP_CL) {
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
    int vvvv_idx = (f->role == 1) ? 1
                   : (f->role == 2 || f->role == 4 || f->role == 5) ? 0
                   : (f->role == 3) ? 2
                                    : -1;
    if (rm_idx < 0 || rm_idx > last || reg_idx > last) {
        return false;
    }

    /* `disp8 × N`：0 = 不压缩；255 是 `.TFV`（元组随整条向量），其余就是
     * 字节数。VSIB 的变址宽度也在这里交给 render_mem。 */
    c->disp8_scale = (f->tuple == 0)   ? 1
                     : (f->tuple == 255) ? (16 << c->vl)
                                         : (int)f->tuple;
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
    int dest_idx = f->store ? rm_idx
                   : (f->role == 2 || f->role == 4 || f->role == 5)
                       ? vvvv_idx
                   : (reg_idx >= 0)  ? reg_idx
                   : (vvvv_idx >= 0) ? vvvv_idx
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
    bool high_reg = (reg_idx >= 0 && c->reg > 15) ||
                    (vvvv_idx >= 0 && c->vvvv > 15) ||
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
        } else if (!c->evex_aaa && !c->evex_z && !c->evex_b && c->vl <= 1 &&
                   c->map != 4 && !high_reg &&
                   evex_vex_shadow(d, f, c->vl, rm_idx, rm_mem)) {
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
        if (!is_scc && i == dest_idx &&
            (c->evex_aaa & (nf ? 3 : 7))) {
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
static bool pp_matches(const Ctx *c, const InsnForm *f) {
    int want[2] = {f->pp & 3, (f->pp >> 2) & 3};
    int m = (want[1] != 0) ? 2 : (want[0] != 0 ? 1 : 0);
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
static void apply_prefixes(const Ctx *c, const char *body, char *dst,
                           size_t cap) {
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
static bool try_string_insn(Ctx *c, char *dst, size_t cap) {
    if (c->map != 0) {
        return false;
    }
    const char *base = NULL;
    bool        byte_op = false;
    switch (c->opc) {
    case 0xA4: base = "movs"; byte_op = true; break;
    case 0xA5: base = "movs"; break;
    case 0xA6: base = "cmps"; byte_op = true; break;
    case 0xA7: base = "cmps"; break;
    case 0xAA: base = "stos"; byte_op = true; break;
    case 0xAB: base = "stos"; break;
    case 0xAC: base = "lods"; byte_op = true; break;
    case 0xAD: base = "lods"; break;
    case 0xAE: base = "scas"; byte_op = true; break;
    case 0xAF: base = "scas"; break;
    default: return false;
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
    char        body[32];
    snprintf(body, sizeof body, "%s%s", base, suffix);
    /* 重复前缀的**写法按族分**：movs/stos/lods 只接受 `rep`，cmps/scas 的
     * 重复前缀在汇编器里是 `repe`/`repne`（`rep cmpsb` 会被拒收）。两种
     * 写法不能通用，否则重编就对不上字节（G3）。 */
    bool cmp_like = (c->opc == 0xA6 || c->opc == 0xA7 || c->opc == 0xAE ||
                     c->opc == 0xAF);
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
static bool try_io_insn(Ctx *c, char *dst, size_t cap) {
    if (c->map != 0 || rex_w(c)) {
        return false;
    }
    bool is_in = (c->opc == 0xEC || c->opc == 0xED || c->opc == 0xE4 ||
                  c->opc == 0xE5);
    bool from_reg;
    bool byte_op;
    bool has_imm;
    switch (c->opc) {
    case 0xEC: from_reg = true; byte_op = true; has_imm = false; break;
    case 0xED: from_reg = true; byte_op = false; has_imm = false; break;
    case 0xEE: from_reg = true; byte_op = true; has_imm = false; break;
    case 0xEF: from_reg = true; byte_op = false; has_imm = false; break;
    case 0xE4: from_reg = false; byte_op = true; has_imm = true; break;
    case 0xE5: from_reg = false; byte_op = false; has_imm = true; break;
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
    default: return false;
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
    Out  o;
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

/* 描述符类一族（`0F 00 /ext` 与 `0F 01 /ext`）也不在 insns.dat 里——
 * 汇编器走 lang_asm.c 的手写路径 enc_desc_rm / enc_desc_mem。这里镜像
 * 同一组 (map, ext, 助记符, 宽度规则)，改一处必须改另一处。
 *
 * 宽度规则（与 enc_desc_rm 对齐）：
 *   DREG_WIDE：寄存器目的可为 r16/r32/r64，0x66 在「与模式默认宽度不同」
 *              时由编码器发出；REX.W 走 64 位、不发 0x66。
 *   DREG_16  ：只有 r16，编码器永不发 0x66/REX.W。
 *   DMEM     ：只有内存操作数（sgdt/sidt/lgdt/lidt/invlpg），不带宽度词。
 *   word 前缀：寄存器/内存混合族的内存形式固定 r/m16。 */
enum { DREG_16 = 0, DREG_WIDE = 1, DMEM_ONLY = 2 };

typedef struct {
    int         map; /* 0x00 或 0x01 */
    int         ext; /* ModRM.reg */
    const char *mn;
    int         mode;
} DescForm;

static const DescForm DESC_FORMS[] = {
    {0x00, 0, "sldt", DREG_WIDE},
    {0x00, 1, "str", DREG_WIDE},
    {0x00, 2, "lldt", DREG_16},
    {0x00, 3, "ltr", DREG_16},
    {0x00, 4, "verr", DREG_16},
    {0x00, 5, "verw", DREG_16},
    {0x01, 0, "sgdt", DMEM_ONLY},
    {0x01, 1, "sidt", DMEM_ONLY},
    {0x01, 2, "lgdt", DMEM_ONLY},
    {0x01, 3, "lidt", DMEM_ONLY},
    {0x01, 4, "smsw", DREG_WIDE},
    {0x01, 6, "lmsw", DREG_16},
    {0x01, 7, "invlpg", DMEM_ONLY},
};

static bool try_desc_family(Ctx *c, char *dst, size_t cap) {
    if (c->map != 1 || (c->opc != 0x00 && c->opc != 0x01)) {
        return false;
    }
    Ctx t = *c;
    if (!decode_modrm(&t)) {
        return false;
    }
    int             ext = t.reg & 7;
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
    Out  o;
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

/* ================================================================
 * 入口
 * ================================================================ */

/* 段前缀字节 → 下标；非段前缀返回 -1。 */
static int seg_prefix_index(int b) {
    switch (b) {
    case 0x26: return 0;
    case 0x2E: return 1;
    case 0x36: return 2;
    case 0x3E: return 3;
    case 0x64: return 4;
    case 0x65: return 5;
    default: return -1;
    }
}

/* APX REX2（ADR-0171 D4 / ADR-0172 D3）：D5 之后还有 payload 与
 * base|reg3 两个字节。payload 只认 08/09（R0–15）与 18/19（R16–31）：
 * bit0 = 寄存器号 bit3，bit4 = bit4，bit3 是 W 恒 1，其余位本批仍要求
 * 为 0（X/B 只服务双寄存器形式，留白）。操作码必须是 50–57 / 58–5F；
 * 不满足就把游标退回 D5 之后，让上层按未知字节 db 输出。c->opc 改存
 * **基**操作码，便于按桶匹配。 */
static bool parse_rex2(Ctx *c) {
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
    c->rex2_kind12 = (payload & 0x08) != 0 &&
                     (payload & ~(0x08 | 0x01 | 0x10)) == 0 &&
                     ((opc & 0xF8) == 0x50 || (opc & 0xF8) == 0x58);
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
    return true;
}

/* 前缀扫描。返回 false 表示字节不足以构成指令。 */
static bool scan_prefixes(Ctx *c) {
    c->seg = -1;
    c->rex = -1;
    c->npfx = 0;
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
        case 0x67: c->has67 = true; c->i++; continue;
        case 0xF0: c->lock = true; c->i++; continue;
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
        default: break;
        }
        if (c->bits == 64 && b >= 0x40 && b <= 0x4F) {
            c->rex = b;
            c->i++;
            continue;
        }
        break;
    }
    return c->i < c->avail;
}

/* 按前缀算出生效的操作数/地址宽度。 */
static void compute_widths(Ctx *c) {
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
static bool store_mem_width_differs(const Ctx *c, const InsnForm *f) {
    if (f->modrm != 3 || !c->mem || c->mod == 3 || f->nops < 1) {
        return false;
    }
    const InsnOpDesc *rd = &INSN_OP_DESCS[f->ops[0]];
    /* flags 的 bit0 / bit6 = OPF_VEC / OPF_VEC_ANY（与 lang_asm.c 的枚举
     * 同值；本文件按既有写法用字面量）。 */
    return rd->kind == 0 && rd->reg_w > 0 && rd->mem_w > 0 &&
           !(rd->flags & (1 | 64)) && rd->reg_w != rd->mem_w;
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

/* 命中后的渲染分派。 */
static bool render_form(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o) {
    switch (f->kind) {
    case 0: return render_kind0(c, f, d, o);
    case 1: return render_kind1(c, f, d, o);
    case 2: return render_kind2(c, f, d, o);
    case 3: return render_kind3(c, f, d, o);
    case 4: return render_kind4(c, f, d, o);
    case 5: return render_kind5(c, f, d, o);
    case 6: return render_kind6(c, f, d, o);
    case 7: return render_kind7(c, f, d, o);
    case 8: return render_kind8(c, f, d, o);
    case 9: return render_kind9(c, f, d, o);
    case 10: return render_kind10(c, f, d, o);
    case 11: return render_kind0(c, f, d, o);
    case 12: return render_kind12(c, f, d, o);
    default: return false;
    }
}

int lang_disasm_one(const unsigned char *buf, size_t avail, int bits,
                    uint64_t base, LangDisasmInsn *out) {
    if (!buf || !out || avail == 0) {
        return 0;
    }
    if (bits != 16 && bits != 32 && bits != 64) {
        bits = 16;
    }
    out->text[0] = '\0';
    out->len = 0;
    out->known = 0;
    out->reason = LANG_DISASM_OK;
    out->rip_rel = 0;
    /* 「解码得出、汇编不出」的候选占用的字节数：整条退 `db` 时要用它，
     * 而不是操作码结束位置（否则 `8C 00` 只 db 掉 1 字节）。 */
    int unrep_len = 0;
    /* 读到一半撞上输入末尾（ADR-0058 D2 把「截断」与「未知」分开上报）。 */
    int truncated = 0;

    Ctx c;
    memset(&c, 0, sizeof c);
    c.buf = buf;
    c.avail = avail;
    c.bits = bits;
    c.base = base;
    c.has66 = false;
    c.has67 = false;
    c.disp8_scale = 1;

    if (!scan_prefixes(&c)) {
        /* 只有前缀、没有操作码：已读字节全部按 db 输出。 */
        out->reason = LANG_DISASM_PREFIX_ONLY;
        out->len = (int)(c.i ? c.i : 1);
        if (out->len > (int)avail) {
            out->len = (int)avail;
        }
        Out o;
        out_init(&o, out->text, sizeof out->text);
        for (int k = 0; k < out->len; k++) {
            out_fmt(&o, k ? ", 0x%02X" : "db 0x%02X", buf[k]);
        }
        return out->len;
    }

    compute_widths(&c);

    /* 操作码：0F → map 1；0F 38/0F 3A → map 2/3。 */
    int opc = rd8(&c);
    if (opc < 0) {
        out->reason = LANG_DISASM_TRUNCATED;
        return 0;
    }
    c.map = 0;
    c.opc = opc;
    c.vvvv = -1;
    if ((opc == 0xC5 || opc == 0xC4) && parse_vex(&c, opc)) {
        /* VEX 前缀已经吃掉了操作码，直接进候选循环。 */
    } else if (opc == 0x62 && parse_evex(&c)) {
        /* EVEX：四个前缀字节 + 操作码都在 parse_evex 里吃完。 */
    } else if (opc == 0x8F && parse_xop(&c)) {
        /* XOP：三字节前缀 + 操作码都在 parse_xop 里吃完；失败时回退到
         * 传统映射的 `pop r/m`（parse_xop 已把游标复位）。 */
    } else if (opc == 0xD5 && parse_rex2(&c)) {
        /* APX REX2：payload 与操作码都在 parse_rex2 里吃完（ADR-0171）。
         * payload.W 参与操作数宽度，合成 REX 后要重算一次（ADR-0177 D6）。 */
        compute_widths(&c);
    } else if (opc == 0x0F) {
        int b2 = rd8(&c);
        if (b2 < 0) {
            truncated = 1;
            goto trunc;
        }
        c.map = 1;
        c.opc = b2;
        if (b2 == 0x38 || b2 == 0x3A) {
            int b3 = rd8(&c);
            if (b3 < 0) {
                truncated = 1;
                goto trunc;
            }
            c.map = (b2 == 0x38) ? 2 : 3;
            c.opc = b3;
        }
    }

    {
        size_t opc_end = c.i;

        /* 字符串指令先试：它们没有数据表行，且没有操作数，代价近乎零。
         * REX2 下它们不在 R2OK 白名单里，跳过以免解出无法重编的文本。 */
        if (!c.rex2 && try_string_insn(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            return out->len;
        }
        /* 描述符族同样没有数据表行（手写分派），必须在两趟候选之前试：
         * `0F 00` 的 32 位形式要靠 0x66 与模式判定，走两趟会被 66 当
         * SSE 强制前缀剥掉。 */
        if (!c.rex2 && try_desc_family(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            return out->len;
        }
        /* in/out 也是手写族（enc_in_out），同样不在数据表里。 */
        if (!c.rex2 && try_io_insn(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            return out->len;
        }
        char   best[sizeof out->text];
        int    best_len = 0;
        int    best_rip = 0;
        int    best_rank = 99;
        int    best_kind = -1;
        unrep_len = 0;

        /* 两趟：先按强制前缀（SSE）匹配；**第一趟一无所获**时才把 66 当
         * 操作数宽度重试。第一趟已经认下的形式多半正是把 66 当宽度用的
         * （`66 90` 的 `xchg ax, ax`、`66 03 00` 的 `add ax, [rax]`），
         * 再跑第二趟会把它们换成丢掉 66 的同编码形式（`66 90` 曾经在
         * 第二趟变成 `nop`，重编回 `90`）。 */
        for (int pass = 0; pass < 2; pass++) {
            Ctx  t = c;
            if (pass == 1 && (best_rank != 99 ||
                              !(c.has66 || c.rep || c.repne))) {
                break;
            }
            if (pass == 1) {
                /* 退一步：66 当宽度、F2/F3 当 rep/repne。 */
                t.has66 = false;
                t.rep = c.rep;
                t.repne = c.repne;
                compute_widths(&t);
            }
            /* 3DNow! 的 (map=1, opc=0F) 与传统 `0F 0F` 字节重叠，靠 class
             * 分开（kind_class 已把 kind=10 归到 3）。 */
            int cls;
            if (t.rex2 && t.rex2_kind12) {
                /* pushp/popp 的 50/58 与传统 push/pop 重叠，靠 class 分开。 */
                cls = 4;
            } else if (t.rex2) {
                /* 通用 REX2 是传统形式的另一套前缀，走传统桶（ADR-0177 D6）。 */
                cls = 0;
            } else if (t.evex) {
                /* EVEX 的 map 1/2/3 与 VEX、传统映射同号但字节不同。 */
                cls = 2;
            } else if (t.vex) {
                /* VEX 的 map 1/2/3 与传统映射同号但字节不同，靠 class 分开。 */
                cls = 1;
            } else if (t.map == 1 && t.opc == 0x0F) {
                cls = 3;
            } else {
                cls = 0;
            }
            for (int e = bucket_head(cls, t.map, t.opc); e >= 0;
                 e = bucket_next(e)) {
                int             form = edge_form_at(e);
                const InsnForm *f = (form >= 0) ? &INSN_FORMS[form] : NULL;
                const InsnDef  *d = (form >= 0) ? def_of_form(form) : NULL;
                if (!f || !d) {
                    continue;
                }
                /* 通用 REX2 只允许 R2OK 传统形式参与；kind 12 走独立形状
                 * （ADR-0177 D6）。否则 `D5 00 50`（REX2 push rax）会被
                 * 传统 push 形式误认并渲染成无法重编的文本。 */
                if (t.rex2 && !t.rex2_kind12 && f->kind != 12 && !f->r2ok) {
                    continue;
                }
                /* 等价剪枝（TC-088）：一旦已经有 rank=1 的胜者，后续 rank=1
                 * 候选不可能替换它（下面 `rank < best_rank` 恒假），渲染纯属
                 * 白做；只有 FIXED（kind==2，rank=0）仍可能胜出，所以放行。
                 * 桶长 8 的 `83`/`C1`/`90` 因此从 8 次试渲染降到 1–2 次。
                 *
                 * 这不影响 `truncated` / `unrep_len` 的记账：那两个量只在
                 * 「无胜者」（`best_rank == 99`）时才被读取，而本剪枝只在
                 * 「已有 rank=1 胜者」时发生，两条路径不交叉。 */
                if (best_rank == 1 && f->kind != 2) {
                    continue;
                }
                /* VEX / XOP 形式只与前缀匹配；第二趟（66 当宽度）与它们无关。 */
                if (f->kind == 0 || f->kind == 6 || f->kind == 11) {
                    if (pass == 1) {
                        continue;
                    }
                } else
                /* 传统 SSE 形式的强制前缀必须与实际前缀一致（含顺序）。 */
                if (f->kind == 1) {
                    if (pass == 1 || !pp_matches(&c, f)) {
                        continue;
                    }
                } else if (pass == 1 && f->kind != 1) {
                    /* 第二趟只给传统形式（SSE 已经在第一趟试过）。 */
                } else if (f->pp != 0) {
                    continue;
                }
                /* 第二趟把 66 摘掉当「纯前缀」——但 `N66` 形式（`8E`/`arpl`）
                 * 的位宽不随 66 变，摘掉之后匹配是假匹配：`66 8E C0` 会解成
                 * `mov es, ax`，重编却吐出 `8E C0`。此时让 66 走 `db`。 */
                if (pass == 1 && c.has66 && f->no66) {
                    continue;
                }
                Ctx  trial = t;
                char tb[sizeof out->text];
                Out  o;
                out_init(&o, tb, sizeof tb);
                if (!render_form(&trial, f, d, &o)) {
                    /* 渲染失败时游标停在第一个读不到的字节上，或直接标了
                     * `oob`：这条指令「读不完」而不是「不认识」（`B8 01 00`
                     * 曾报成「没有形式匹配 0xB8」，ADR-0058 D2）。 */
                    if (trial.oob || trial.i >= (int)trial.avail) {
                        truncated = 1;
                    }
                    continue;
                }
                /* 解码成功但汇编不出同样的字节：退 `db`，别输出重编会变长
                 * 的假文本（见 store_mem_width_differs 的注释）。 */
                if (store_mem_width_differs(&trial, f)) {
                    if ((int)trial.i > unrep_len) {
                        unrep_len = (int)trial.i;
                    }
                    continue;
                }
                /* 固定字节序列（FIXED）比通配形式更贴合字节：`90` 同时能
                 * 解释成 `nop` 与 `xchg ax, ax`，取前者。 */
                int rank = (f->kind == 2) ? 0 : 1;
                if (rank < best_rank) {
                    memcpy(best, tb, sizeof best);
                    best_len = (int)trial.i;
                    best_rip = trial.rip_rel ? 1 : 0;
                    best_rank = rank;
                    best_kind = (int)f->kind;
                }
                if (rank == 0) {
                    break;
                }
            }
        }

        if (best_rank < 99 && best_len > 0) {
            /* 传统 SSE 的 pp 与 FIXED 的模式字节都已经把 0x66/F2/F3 当成
             * 编码的一部分吃掉了，不能再按 rep/repne 前缀写一遍（否则
             * `F2 0F 58 C1` 会出 `repne addsd xmm0, xmm1`、`F3 90` 会出
             * `rep pause` 这种不存在的写法）。 */
            if (best_kind == 1 || best_kind == 2) {
                c.rep = false;
                c.repne = false;
            }
            apply_prefixes(&c, best, out->text, sizeof out->text);
            out->len = best_len;
            out->known = 1;
            out->rip_rel = best_rip;
            return out->len;
        }
        c.i = opc_end;
    }

trunc:
    /* 认不出或截断：按 db 输出本可读的字节（至少 1 个）。
     *
     * 四类原因在这里定性（ADR-0058 D2）：`unrep_len` 只会在「解码成功但
     * 汇编不回原字节」时抬高，那时字节是够的，所以它优先于截断。 */
    out->reason = unrep_len > 0 ? LANG_DISASM_UNENCODABLE
                  : truncated   ? LANG_DISASM_TRUNCATED
                                : LANG_DISASM_UNKNOWN;
    {
        int n = (int)c.i;
        if (unrep_len > n) {
            n = unrep_len;
        }
        if (n <= 0) {
            n = 1;
        }
        if ((size_t)n > avail) {
            n = (int)avail;
        }
        Out o;
        out_init(&o, out->text, sizeof out->text);
        for (int k = 0; k < n; k++) {
            out_fmt(&o, k ? ", 0x%02X" : "db 0x%02X", buf[k]);
        }
        out->len = n;
        out->known = 0;
        return n;
    }
}

/* ================================================================
 * 输出行（两个出口共用）
 * ================================================================ */

int lang_disasm_addr_digits(int bits) {
    return bits == 16 ? 4 : (bits == 32 ? 8 : 16);
}

void lang_disasm_print_row(FILE *out, int digits, uint64_t addr,
                           const unsigned char *bytes, int len,
                           const LangDisasmInsn *ins) {
    /* 版式（ADR-0066 D3）：地址（小写、左补零到 `digits` 位）两空格、
     * 字节列（大写、空格分隔，前 8 字节补齐到 23 列）两空格、文本；
     * 更长的（MOFFS 的 10 字节）溢出到列宽之外：字节一个不少，只是文本
     * 顺着往后排——宁可错位也不截断字节。
     *
     * 整行先拼进栈缓冲再一次 `fwrite`：逐字节 `snprintf`（每字节 ~150–180
     * 周期）与三处 `fprintf` 是 `design-disassembler.md` §8.7 量到的
     * 74–91% 成本来源。
     *
     * 缓冲定长，但**行不定长**：`db` 退化行在前缀密集时会把整段并成一条
     * （`prefix-dense` 那档 16 MiB 只有一行），所以字节列尾巴按块刷出，
     * 不能假设 `len <= 15`——真按 15 字节定长会直接踩栈（TC-098 实测
     * `0xC0000409`）。指令行（≤15 字节）仍是一次 `fwrite`。 */
    enum {
        HEX_COLS  = 8,
        HEX_WIDTH = HEX_COLS * 3 - 1,
        /* 快速路径上界：地址 16 + 2 + 字节列 23 + 尾巴（15-8）×3 + 2 +
         * 文本 192 + 后缀 12 + 换行。 */
        LINE_CAP  = 16 + 2 + (HEX_COLS * 3 - 1) + 2 + (15 - HEX_COLS) * 3 +
                    2 + 192 + 16
    };
    static const char HEX_LO[] = "0123456789abcdef";
    static const char HEX_UP[] = "0123456789ABCDEF";
    static const char SUFFIX[] = "  ; rip-rel";
    char   line[LINE_CAP];
    size_t p = 0;

    /* 地址列：`%0*PRIx64` 的等价物。地址不超过位宽，列宽不会溢出。 */
    if (digits > 16) {
        digits = 16;
    }
    for (int k = digits - 1; k >= 0; k--) {
        line[p++] = HEX_LO[(addr >> (4 * k)) & 0xFu];
    }
    line[p++] = ' ';
    line[p++] = ' ';

    /* 字节列：前 8 个按 `%02X` 用单空格分隔。 */
    int shown = len < HEX_COLS ? len : HEX_COLS;
    for (int k = 0; k < shown; k++) {
        if (k) {
            line[p++] = ' ';
        }
        line[p++] = HEX_UP[(bytes[k] >> 4) & 0xFu];
        line[p++] = HEX_UP[bytes[k] & 0xFu];
    }
    /* 短于 8 字节时补齐到 23 列（即 `%-*s`）；正好 8 个时已经是 23 列。 */
    for (int w = shown > 0 ? shown * 3 - 1 : 0; w < HEX_WIDTH; w++) {
        line[p++] = ' ';
    }
    if (len > HEX_COLS) {
        /* 尾巴一个字节一组，单空格续接（`"%s "` + 一个个 `" %02X"`）。
         * 这一段的长度**没有上限**（`db` 退化行可以是整段输入），攒满就
         * 刷出去：刷出只是把已经拼好的字符写到流里，输出字节序列不变。 */
        line[p++] = ' ';
        for (int k = HEX_COLS; k < len; k++) {
            if (p + 3 > LINE_CAP) {
                (void)fwrite(line, 1, p, out);
                p = 0;
            }
            line[p++] = ' ';
            line[p++] = HEX_UP[(bytes[k] >> 4) & 0xFu];
            line[p++] = HEX_UP[bytes[k] & 0xFu];
        }
    }
    /* 后面还要接两空格 + 文本 + 后缀 + 换行（≤ 2+191+12+1），先腾地方。 */
    if (p + 2 + 191 + 12 + 1 > LINE_CAP) {
        (void)fwrite(line, 1, p, out);
        p = 0;
    }
    line[p++] = ' ';
    line[p++] = ' ';

    /* 文本按 `text` 的 192 上限有界拷贝（不依赖它是否以 NUL 结尾）；
     * 留出后缀 12 + 换行 1，保证 191 字符的文本也不会被截断。 */
    for (const char *s = ins->text; *s && p < LINE_CAP - 13; s++) {
        line[p++] = *s;
    }
    if (ins->rip_rel) {
        for (const char *s = SUFFIX; *s; s++) {
            line[p++] = *s;
        }
    }
    line[p++] = '\n';
    (void)fwrite(line, 1, p, out);
}

/* 带角色的同一版式（ADR-0103 D5）。版式常量必须与 print_row 完全一致；
 * `test_lang_disasm` 用「同一批行分别走两条路径、逐字节比对」把这件事
 * 变成可执行的断言，而不是两处实现靠人眼对齐。 */
void lang_disasm_print_row_themed(FILE *out, const TatumTheme *theme,
                                  int enabled, int digits, uint64_t addr,
                                  const unsigned char *bytes, int len,
                                  const LangDisasmInsn *ins) {
    enum {
        HEX_COLS  = 8,
        HEX_WIDTH = HEX_COLS * 3 - 1,
        TEXT_CAP  = 192
    };
    static const char HEX_LO[] = "0123456789abcdef";
    static const char HEX_UP[] = "0123456789ABCDEF";
    static const char SUFFIX[] = "  ; rip-rel";
    char   addr_buf[17];
    char   hex_buf[HEX_WIDTH + 1];
    char   text[TEXT_CAP];
    size_t p = 0;

    if (digits > 16) {
        digits = 16;
    }
    for (int k = digits - 1; k >= 0; k--) {
        addr_buf[p++] = HEX_LO[(addr >> (4 * k)) & 0xFu];
    }
    addr_buf[p] = '\0';
    theme_put(out, theme, TATUM_ROLE_ADDRESS, enabled != 0, addr_buf);
    fputs("  ", out);

    /* 前 8 字节：`AA BB CC`，不带补齐（补齐的空白单独写，避免给空白
     * 上背景色）。 */
    int shown = len < HEX_COLS ? len : HEX_COLS;
    p = 0;
    for (int k = 0; k < shown; k++) {
        if (k) {
            hex_buf[p++] = ' ';
        }
        hex_buf[p++] = HEX_UP[(bytes[k] >> 4) & 0xFu];
        hex_buf[p++] = HEX_UP[bytes[k] & 0xFu];
    }
    hex_buf[p] = '\0';
    theme_putn(out, theme, TATUM_ROLE_BYTES, enabled != 0, hex_buf, p);

    for (int w = shown > 0 ? shown * 3 - 1 : 0; w < HEX_WIDTH; w++) {
        fputc(' ', out);
    }
    if (len > HEX_COLS) {
        /* 尾巴长度没有上限（`db` 退化行可以是整段输入）：分块写出，
         * 整段只包一次 begin/end，ESC 不会随块数增长。 */
        char   chunk[256];
        size_t cp = 0;
        fputc(' ', out);
        theme_begin(out, theme, TATUM_ROLE_BYTES, enabled != 0);
        for (int k = HEX_COLS; k < len; k++) {
            if (cp + 3 > sizeof chunk) {
                (void)fwrite(chunk, 1, cp, out);
                cp = 0;
            }
            chunk[cp++] = ' ';
            chunk[cp++] = HEX_UP[(bytes[k] >> 4) & 0xFu];
            chunk[cp++] = HEX_UP[bytes[k] & 0xFu];
        }
        if (cp > 0) {
            (void)fwrite(chunk, 1, cp, out);
        }
        theme_end(out, theme, TATUM_ROLE_BYTES, enabled != 0);
    }

    fputs("  ", out);

    /* 文本按 192 上限有界拷贝（与 print_row 同口径，不依赖 ins->text
     * 是否以 NUL 结尾）。 */
    p = 0;
    for (const char *s = ins->text; *s && p < TEXT_CAP - 1; s++) {
        text[p++] = *s;
    }
    text[p] = '\0';
    theme_text(out, theme, enabled != 0, TATUM_TEXT_DISASM, text);

    if (ins->rip_rel) {
        theme_put(out, theme, TATUM_ROLE_COMMENT, enabled != 0, SUFFIX);
    }
    fputc('\n', out);
}
