#ifndef TATUM_LANG_DISASM_INTERNAL_H
#define TATUM_LANG_DISASM_INTERNAL_H

/* 反汇编器内部共享类型与跨模块原型（TC-263 拆分后的单一内部头）。
 * 仅供 src/lang_disasm*.c 使用；公共契约仍由 lang_disasm.h 提供。 */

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

typedef struct {
    int  code;   /* 0..15；APX 路径可到 31（EGPR，ADR-0172） */
    int  width;  /* 字节数；0 表示不是通用寄存器 */
    int  cls;    /* 0=gpr、1=sreg、2=cr、3=dr、4=tr、5=mm、6=xmm、7=ymm、8=st、9=k、
                  * 10=zmm、11=tmm */
    bool rex;    /* 本指令带 REX 前缀（影响 ah..bh 与 spl..dil 的取舍） */
} RegRef;


/* class 0 传统、1 VEX/XOP、2 EVEX、3 3DNow!、4 APX REX2（ADR-0171）、
 * 5 APX REX2 立即数（ADR-0201）。REX2 的 50/58 与传统 push/pop 同操作码，
 * `D5 00 A1` 又与普通 REX2 同前缀，必须各开一类。 */
#define BUCKET_CLASSES 6

/* map 0..10：合法值是 1/2/3（0F/0F38/0F3A）、5/6（MAP5/MAP6，ADR-0133）、
 * 7（VEX MAP7，ADR-0205）与 8/9/10（XOP，ADR-0153）；map 4 只用于 EVEX
 * 的 APX 前缀，不进 VEX 桶。桶按 map 直接索引，故上限取 11。 */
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


/* 一个形式可能落在**多个**桶里：
 *   - `/o` 形式（`90+rd`、`B0+rb`、`B8+rd`）低 3 位是寄存器号，占 8 个连续
 *     操作码——只挂基址会让 `93` 查不到桶；
 *   - 分支的短形式（`EB` / `7x`）与长形式共用一行数据，短操作码在 opc2。
 * 所以索引不是「形式 → 一个桶」，而是「(形式, 桶) → 一条边」。
 * 早期版本用 `next[nforms]` 直接挂在形式上，多桶插入会互相覆盖 `next`，
 * 把整条链丢给另一个桶（E9 桶会跳到 EB 的链上）。 */
#define FORM_MAX_KEYS 9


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
    bool                 rex2_kind13;  /* payload=0 且操作码 A1，属于 jmpabs（kind 13） */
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


/* 形式里各角色的操作数下标。 */
typedef struct {
    int imm, reg, rm, opcreg, last;
} Roles;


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

/* ---- lang_disasm.c ---- */
void out_init(Out *o, char *buf, size_t cap);
void out_str(Out *o, const char *s);
void out_fmt(Out *o, const char *fmt, ...);
bool evex_vex_shadow(const InsnDef *d, const InsnForm *ef, int vl,
                            int rm_idx, bool rm_mem);

/* ---- lang_disasm_decode.c ---- */
int fixed_pfx_count(const InsnForm *f);
int fixed_split(const InsnForm *f, int *map, int *opc);
int bucket_head(int cls, int map, int opc);
int bucket_next(int edge);
int edge_form_at(int edge);
const InsnDef *def_of_form(int form);
int rd8(Ctx *c);
bool rd_le(Ctx *c, int n, uint64_t *v);
bool rex_w(const Ctx *c);
int rex_b(const Ctx *c);
bool decode_modrm(Ctx *c);
int form_width(const InsnForm *f);
bool width_ok(const Ctx *c, const InsnForm *f, int w);
int imm_len(const Ctx *c, const InsnForm *f, int w);
bool parse_vex(Ctx *c, int lead);
bool parse_xop(Ctx *c);
bool parse_evex(Ctx *c);
int form_l_expected(const InsnForm *f);
bool form_has_vsib(const InsnForm *f);
bool form_rm_ok(const InsnForm *f, int rm_idx, bool mem);
bool parse_rex2(Ctx *c);
bool scan_prefixes(Ctx *c);
void compute_widths(Ctx *c);
bool store_mem_width_differs(const Ctx *c, const InsnForm *f);

/* ---- lang_disasm_render.c ---- */
bool is_acc_fixreg(unsigned op);
bool pp_matches(const Ctx *c, const InsnForm *f);
void apply_prefixes(const Ctx *c, const char *body, char *dst,
                           size_t cap);
bool try_string_insn(Ctx *c, char *dst, size_t cap);
bool try_io_insn(Ctx *c, char *dst, size_t cap);
bool try_desc_family(Ctx *c, char *dst, size_t cap);
bool render_form(Ctx *c, const InsnForm *f, const InsnDef *d, Out *o);

#endif /* TATUM_LANG_DISASM_INTERNAL_H */
