/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* .eh_frame 合并（ADR-0282 D4）：CIE 去重与 FDE 指针重写。
 *
 * 输入对象各自带一条 CIE（同一 ABI 的 CIE 内容逐字节相同），链接期把它们
 * 按输入顺序拼到一起之后，这里按字节相等去重：保留首次出现的 CIE，删掉
 * 后续重复项，并把每条 FDE 的 CIE 指针改写成「字段新偏移 − 保留 CIE 新
 * 偏移」。CIE 指针在 .eh_frame 里是正向后向距离（与 gas 的写法一致），
 * 因此重写只需要偏移算术，不需要重定位。
 *
 * 记录结构（DWARF 4 §10.5）：4 字节长度（不含自身）+ 4 字节 CIE 指针
 * （CIE 记录里为 0）。长度 0 是节尾终止符；0xffffffff 是 64 位扩展长度，
 * 本模块不展开，遇到即原样保留整节。 */

#include "link_ehframe.h"

#include "alloc.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t off;
    uint32_t total;
    bool cie;
    bool drop; /* 重复 CIE，合并时删掉 */
    uint32_t new_off;
    size_t canon; /* 该 FDE 引用的 CIE 在记录数组中的下标 */
} EhRec;

static int eh_find_section(const LinkImage *img) {
    for (size_t i = 0; i < img->n_secs; i++) {
        if (strcmp(img->secs[i].name, ".eh_frame") == 0) {
            return (int)i;
        }
    }
    return -1;
}

/* 从一个 FDE 记录反查它引用的 CIE 记录下标；找不到返回 -1。 */
static int eh_cie_of(const EhRec *recs, size_t n, const EhRec *fde, uint32_t cid) {
    int64_t cie_off = (int64_t)fde->off + 4 - (int64_t)cid;
    for (size_t i = 0; i < n; i++) {
        if (recs[i].cie && (int64_t)recs[i].off == cie_off) {
            return (int)i;
        }
    }
    return -1;
}

static bool eh_records_equal(const uint8_t *data, const EhRec *a, const EhRec *b) {
    return a->total == b->total && memcmp(data + a->off, data + b->off, a->total) == 0;
}

/* 合并后偏移：减去它之前被删掉的字节数。 */
static uint32_t eh_new_offset(const EhRec *recs, size_t n, uint32_t off) {
    uint32_t removed = 0;
    for (size_t i = 0; i < n; i++) {
        if (recs[i].off < off && recs[i].drop) {
            removed += recs[i].total;
        }
    }
    return off - removed;
}

bool link_ehframe_merge(LinkImage *img) {
    int si = eh_find_section(img);
    if (si < 0) {
        return true;
    }
    LinkOutSection *s = &img->secs[si];
    if (!s->data || s->size < 8) {
        return true;
    }

    /* 1. 解析记录边界。任何异常都原样保留整节（重复 CIE 本身是合法的）。 */
    size_t n = 0, cap = 0;
    EhRec *recs = NULL;
    uint32_t off = 0;
    uint32_t end = 0; /* 终止符之前（或整节）的结束位置 */
    while (off + 4 <= s->size) {
        uint32_t len = link_rd32(s->data + off);
        if (len == 0) {
            end = off;
            break;
        }
        if (len == 0xFFFFFFFFu || len < 4 || (uint64_t)off + 4 + len > s->size) {
            free(recs);
            return true;
        }
        if (n == cap) {
            cap = cap ? cap * 2 : 16;
            recs = (EhRec *)tatum_xrealloc(recs, cap * sizeof *recs);
        }
        EhRec *r = &recs[n];
        memset(r, 0, sizeof *r);
        r->off = off;
        r->total = 4 + len;
        r->cie = link_rd32(s->data + off + 4) == 0;
        n++;
        off += 4 + len;
    }
    if (end == 0) {
        end = off;
    }

    /* 2. CIE 去重（按整条记录字节相等）与 FDE 目标解析。 */
    bool any_drop = false;
    for (size_t i = 0; i < n; i++) {
        EhRec *r = &recs[i];
        r->canon = i;
        if (r->cie) {
            for (size_t j = 0; j < i; j++) {
                if (recs[j].cie && !recs[j].drop && eh_records_equal(s->data, r, &recs[j])) {
                    r->drop = true;
                    any_drop = true;
                    r->canon = j;
                    break;
                }
            }
        } else {
            uint32_t cid = link_rd32(s->data + r->off + 4);
            int ci = eh_cie_of(recs, n, r, cid);
            if (ci < 0) {
                free(recs);
                return true; /* 不是本模块认识的布局：原样保留 */
            }
            r->canon = (size_t)ci;
        }
    }
    if (!any_drop) {
        free(recs);
        return true;
    }

    /* 3. 重建节内容：删掉重复 CIE，重写每条 FDE 的 CIE 指针。 */
    uint32_t removed_total = 0;
    for (size_t i = 0; i < n; i++) {
        if (recs[i].drop) {
            removed_total += recs[i].total;
        }
    }
    size_t new_size = s->size - removed_total;
    uint8_t *buf = (uint8_t *)tatum_xmalloc(new_size ? new_size : 1);
    for (size_t i = 0; i < n; i++) {
        EhRec *r = &recs[i];
        r->new_off = eh_new_offset(recs, n, r->off);
        if (r->drop) {
            continue;
        }
        memcpy(buf + r->new_off, s->data + r->off, r->total);
        if (!r->cie) {
            /* 引用的 CIE 可能本身就是被删掉的重复项，要沿 canon 链取保留者。 */
            uint32_t canon_new = eh_new_offset(recs, n, recs[recs[r->canon].canon].off);
            link_wr32(buf + r->new_off + 4, (uint32_t)((r->new_off + 4) - canon_new));
        }
    }
    /* 终止符与其他尾部字节原样搬到新位置。 */
    if (end < s->size) {
        uint32_t tail_new = eh_new_offset(recs, n, end);
        memcpy(buf + tail_new, s->data + end, s->size - end);
    }

    /* 4. 重定位偏移随记录平移（重复 CIE 不含重定位，直接按删除量折算）。 */
    for (size_t k = 0; k < s->n_relocs; k++) {
        s->relocs[k].offset = eh_new_offset(recs, n, s->relocs[k].offset);
    }

    free(s->data);
    s->data = buf;
    s->size = new_size;
    free(recs);
    return true;
}
