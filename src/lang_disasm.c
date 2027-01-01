/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

#include "lang_disasm_internal.h"

/* lang_disasm.c: 公共入口、输出缓冲与清单行渲染。 */

void out_init(Out *o, char *buf, size_t cap) {
    o->p = buf;
    o->cap = cap;
    o->n = 0;
    if (cap) {
        buf[0] = '\0';
    }
}

void out_str(Out *o, const char *s) {
    while (*s && o->n + 1 < o->cap) {
        o->p[o->n++] = *s++;
    }
    if (o->cap) {
        o->p[o->n] = '\0';
    }
}

void out_fmt(Out *o, const char *fmt, ...) {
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

void anat_record(Ctx *c, int kind, size_t start, size_t end) {
    if (!c->anat_on || end <= start || c->n_anat >= LANG_DISASM_ANAT_MAX_FIELDS) {
        return;
    }
    AnatSpan *s = &c->anat[c->n_anat++];
    s->kind = kind;
    s->start = (int)start;
    s->end = (int)end;
}

/* 把已记录字段写入输出，并把最后一个字段之后的尾随字节归入 IMM。
 * 调用方只在已知指令（known == 1）的返回路径上调用。 */
static void anatomy_emit(LangDisasmAnat *anat, const AnatSpan *spans, int n_spans, int len) {
    if (!anat) {
        return;
    }
    anat->n_fields = 0;
    int last = 0;
    for (int k = 0; k < n_spans && anat->n_fields < LANG_DISASM_ANAT_MAX_FIELDS; k++) {
        if (spans[k].end <= spans[k].start) {
            continue;
        }
        LangDisasmAnatField *f = &anat->fields[anat->n_fields++];
        f->kind = spans[k].kind;
        f->offset = spans[k].start;
        f->len = spans[k].end - spans[k].start;
        last = spans[k].end;
    }
    if (last < len && anat->n_fields < LANG_DISASM_ANAT_MAX_FIELDS) {
        LangDisasmAnatField *f = &anat->fields[anat->n_fields++];
        f->kind = LANG_DISASM_ANAT_IMM;
        f->offset = last;
        f->len = len - last;
    }
}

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

static bool evex_vex_op_ok(const InsnForm *vf, int i, const InsnForm *ef, bool is_mem, int vec_w) {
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
bool evex_vex_shadow(const InsnDef *d, const InsnForm *ef, int vl, int rm_idx, bool rm_mem) {
    int vec_w = 16 << vl;
    int ef_idx = (int)(ef - INSN_FORMS);
    for (unsigned k = 0; k < d->n_forms; k++) {
        int vi = (int)d->first_form + (int)k;
        if (vi >= ef_idx) {
            break; /* 同组形式按表序连续存放 */
        }
        const InsnForm *vf = &INSN_FORMS[vi];
        if (vf->kind != 0 || vf->nops != ef->nops || vf->ib != ef->ib || vf->ibw != ef->ibw) {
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

/* feat 并集（TC-527）：def 级与形式级要求的位合并。 */
static CpuFeat insn_feat_union(CpuFeat a, CpuFeat b) {
    CpuFeat r;

    for (unsigned i = 0; i < CPU_FEAT_WORDS; i++) {
        r.w[i] = a.w[i] | b.w[i];
    }
    return r;
}

/* 解码核心（TC-527 / ADR-0310）：anat 非 NULL 时输出字节段解剖，gate 非
 * NULL 时输出命中形式的 ISA 门控与 disp8×N 比例。手写族（字符串/描述符/
 * in-out）与未命中路径 gate 恒为全零 / disp8n == 1。 */
static int lang_disasm_one_core(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                                LangDisasmInsn *out, LangDisasmAnat *anat, LangDisasmGate *gate) {
    if (anat) {
        anat->n_fields = 0;
    }
    if (gate) {
        gate->gate = cpu_feat_zero();
        gate->disp8n = 1;
    }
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
    c.anat_on = (anat != NULL);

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
    size_t opc_start = c.i;
    int opc = rd8(&c);
    if (opc < 0) {
        out->reason = LANG_DISASM_TRUNCATED;
        return 0;
    }
    c.map = 0;
    c.opc = opc;
    c.vvvv = -1;
    bool vec_opc = false;
    if ((opc == 0xC5 || opc == 0xC4) && parse_vex(&c, opc)) {
        /* VEX 前缀已经吃掉了操作码，直接进候选循环。 */
        vec_opc = true;
    } else if (opc == 0x62 && parse_evex(&c)) {
        /* EVEX：四个前缀字节 + 操作码都在 parse_evex 里吃完。 */
        vec_opc = true;
    } else if (opc == 0x8F && parse_xop(&c)) {
        /* XOP：三字节前缀 + 操作码都在 parse_xop 里吃完；失败时回退到
         * 传统映射的 `pop r/m`（parse_xop 已把游标复位）。 */
        vec_opc = true;
    } else if (opc == 0xD5 && parse_rex2(&c)) {
        /* APX REX2：payload 与操作码都在 parse_rex2 里吃完（ADR-0171）。
         * payload.W 参与操作数宽度，合成 REX 后要重算一次（ADR-0177 D6）。 */
        vec_opc = true;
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
    if (vec_opc) {
        anat_record(&c, LANG_DISASM_ANAT_OPCODE, c.i - 1, c.i);
    } else {
        anat_record(&c, LANG_DISASM_ANAT_OPCODE, opc_start, c.i);
    }

    {
        size_t opc_end = c.i;

        /* 字符串指令先试：它们没有数据表行，且没有操作数，代价近乎零。
         * REX2 下它们不在 R2OK 白名单里，跳过以免解出无法重编的文本。 */
        if (!c.rex2 && try_string_insn(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            anatomy_emit(anat, c.anat, c.n_anat, out->len);
            return out->len;
        }
        /* 描述符族同样没有数据表行（手写分派），必须在两趟候选之前试：
         * `0F 00` 的 32 位形式要靠 0x66 与模式判定，走两趟会被 66 当
         * SSE 强制前缀剥掉。 */
        if (!c.rex2 && try_desc_family(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            anatomy_emit(anat, c.anat, c.n_anat, out->len);
            return out->len;
        }
        /* in/out 也是手写族（enc_in_out），同样不在数据表里。 */
        if (!c.rex2 && try_io_insn(&c, out->text, sizeof out->text)) {
            out->len = (int)c.i;
            out->known = 1;
            out->rip_rel = 0;
            anatomy_emit(anat, c.anat, c.n_anat, out->len);
            return out->len;
        }
        char best[sizeof out->text];
        int best_len = 0;
        int best_rip = 0;
        int best_rank = 99;
        int best_kind = -1;
        CpuFeat best_gate = cpu_feat_zero();
        int best_disp8n = 1;
        AnatSpan best_anat[LANG_DISASM_ANAT_MAX_FIELDS];
        int best_n_anat = 0;
        unrep_len = 0;

        /* 两趟：先按强制前缀（SSE）匹配；**第一趟一无所获**时才把 66 当
         * 操作数宽度重试。第一趟已经认下的形式多半正是把 66 当宽度用的
         * （`66 90` 的 `xchg ax, ax`、`66 03 00` 的 `add ax, [rax]`），
         * 再跑第二趟会把它们换成丢掉 66 的同编码形式（`66 90` 曾经在
         * 第二趟变成 `nop`，重编回 `90`）。 */
        for (int pass = 0; pass < 2; pass++) {
            Ctx t = c;
            if (pass == 1 && (best_rank != 99 || !(c.has66 || c.rep || c.repne))) {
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
            if (t.rex2 && t.rex2_kind13) {
                /* jmpabs 的 D5 00 A1 与普通 REX2 同前缀，单开 class 5。 */
                cls = 5;
            } else if (t.rex2 && t.rex2_kind12) {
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
            for (int e = bucket_head(cls, t.map, t.opc); e >= 0; e = bucket_next(e)) {
                int form = edge_form_at(e);
                const InsnForm *f = (form >= 0) ? &INSN_FORMS[form] : NULL;
                const InsnDef *d = (form >= 0) ? def_of_form(form) : NULL;
                if (!f || !d) {
                    continue;
                }
                /* 通用 REX2 只允许 R2OK 传统形式参与；kind 12 走独立形状
                 * （ADR-0177 D6）。否则 `D5 00 50`（REX2 push rax）会被
                 * 传统 push 形式误认并渲染成无法重编的文本。 */
                if (t.rex2 && !t.rex2_kind12 && !t.rex2_kind13 && f->kind != 12 && f->kind != 13 &&
                    !f->r2ok) {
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
                Ctx trial = t;
                char tb[sizeof out->text];
                Out o;
                out_init(&o, tb, sizeof tb);
                if (!render_form(&trial, f, d, &o)) {
                    /* 渲染失败时游标停在第一个读不到的字节上，或直接标了
                     * `oob`：这条指令「读不完」而不是「不认识」（`B8 01 00`
                     * 曾报成「没有形式匹配 0xB8」，ADR-0058 D2）。 */
                    if (trial.oob || trial.i >= trial.avail) {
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
                    best_gate = insn_feat_union(d->feat, f->feat);
                    best_disp8n = (f->tuple == 0)     ? 1
                                  : (f->tuple == 255) ? (16 << t.vl)
                                                      : (int)f->tuple;
                    if (c.anat_on) {
                        best_n_anat = trial.n_anat;
                        memcpy(best_anat, trial.anat, sizeof(AnatSpan) * (size_t)trial.n_anat);
                    }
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
            anatomy_emit(anat, best_anat, best_n_anat, out->len);
            if (gate) {
                gate->gate = best_gate;
                gate->disp8n = best_disp8n;
            }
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

int lang_disasm_one_anatomy(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                            LangDisasmInsn *out, LangDisasmAnat *anat) {
    return lang_disasm_one_core(buf, avail, bits, base, out, anat, NULL);
}

int lang_disasm_one_gate(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                         LangDisasmInsn *out, LangDisasmAnat *anat, LangDisasmGate *gate) {
    return lang_disasm_one_core(buf, avail, bits, base, out, anat, gate);
}

int lang_disasm_one(const unsigned char *buf, size_t avail, int bits, uint64_t base,
                    LangDisasmInsn *out) {
    return lang_disasm_one_core(buf, avail, bits, base, out, NULL, NULL);
}

/* ================================================================
 * 输出行（两个出口共用）
 * ================================================================ */

int lang_disasm_addr_digits(int bits) { return bits == 16 ? 4 : (bits == 32 ? 8 : 16); }

void lang_disasm_print_row(FILE *out, int digits, uint64_t addr, const unsigned char *bytes,
                           int len, const LangDisasmInsn *ins) {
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
        HEX_COLS = 8,
        HEX_WIDTH = HEX_COLS * 3 - 1,
        /* 快速路径上界：地址 16 + 2 + 字节列 23 + 尾巴（15-8）×3 + 2 +
         * 文本 192 + 后缀 12 + 换行。 */
        LINE_CAP = 16 + 2 + (HEX_COLS * 3 - 1) + 2 + (15 - HEX_COLS) * 3 + 2 + 192 + 16
    };
    static const char HEX_LO[] = "0123456789abcdef";
    static const char HEX_UP[] = "0123456789ABCDEF";
    static const char SUFFIX[] = "  ; rip-rel";
    char line[LINE_CAP];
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
void lang_disasm_print_row_themed(FILE *out, const TatumTheme *theme, int enabled, int digits,
                                  uint64_t addr, const unsigned char *bytes, int len,
                                  const LangDisasmInsn *ins) {
    enum { HEX_COLS = 8, HEX_WIDTH = HEX_COLS * 3 - 1, TEXT_CAP = 192 };
    static const char HEX_LO[] = "0123456789abcdef";
    static const char HEX_UP[] = "0123456789ABCDEF";
    static const char SUFFIX[] = "  ; rip-rel";
    char addr_buf[17];
    char hex_buf[HEX_WIDTH + 1];
    char text[TEXT_CAP];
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
        char chunk[256];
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
