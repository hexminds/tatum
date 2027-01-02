/*
 * Copyright (c) 2026 Hexminds Technology Co., Ltd.
 * SPDX-License-Identifier: Apache-2.0
 */

/* Internal execution engine module: exec_page.c (ADR-0324 M3 / TC-557).
 *
 * Clean-room C11 page translation for:
 *   - 32-bit 2-level paging (4 KiB and PSE 4 MiB pages)
 *   - PAE 3-level paging (4 KiB and 2 MiB pages, NX bit)
 *   - 64-bit 4-level paging (4 KiB, 2 MiB, and 1 GiB pages, NX bit)
 *
 * Semantics follow Intel SDM Vol. 3A Ch. 4. All A/D bit updates are recorded
 * in ExecCpu.step_writes so failed multi-byte/crossing steps roll back
 * atomically while preserving CR2 and last_error_code on #PF. */

#include "exec_internal.h"

#define CR0_WP_BIT (1ULL << 16)
#define CR0_PG_BIT (1ULL << 31)
#define CR4_PSE_BIT (1ULL << 4)
#define CR4_PAE_BIT (1ULL << 5)
#define EFER_LME_BIT (1ULL << 8)
#define EFER_LMA_BIT (1ULL << 10)
#define EFER_NXE_BIT (1ULL << 11)

#define PTE_P (1ULL << 0)
#define PTE_RW (1ULL << 1)
#define PTE_US (1ULL << 2)
#define PTE_A (1ULL << 5)
#define PTE_D (1ULL << 6)
#define PTE_PS (1ULL << 7)
#define PTE_NX (1ULL << 63)

#define PF_ERR_P (1u << 0)
#define PF_ERR_W (1u << 1)
#define PF_ERR_U (1u << 2)
#define PF_ERR_I (1u << 4)

bool exec_i_page_active(const ExecCpu *c) { return c != NULL && (c->cr[0] & CR0_PG_BIT) != 0; }

void exec_i_page_invlpg(ExecCpu *c, uint64_t linear_addr) {
    (void)linear_addr;
    if (c) {
        c->invlpg_count += 1;
    }
}

void exec_i_page_flush_tlb(ExecCpu *c) {
    if (c) {
        c->tlb_flush_count += 1;
    }
}

static bool phys_read_le(const ExecCpu *c, uint64_t pa, int w, uint64_t *out) {
    uint64_t v = 0;
    if (!exec_i_mem_range_ok(c, pa, w)) {
        return false;
    }
    for (int i = 0; i < w; i++) {
        v |= (uint64_t)c->mem[pa + (uint64_t)i] << (8 * i);
    }
    *out = v;
    return true;
}

static bool phys_write_tracked(ExecCpu *c, uint64_t pa, int w, uint64_t val) {
    if (!exec_i_mem_range_ok(c, pa, w)) {
        return false;
    }
    if (c->n_step_writes + (size_t)w > EXEC_STEP_WRITE_CAP) {
        return false;
    }
    for (int i = 0; i < w; i++) {
        uint64_t addr = pa + (uint64_t)i;
        uint8_t old_b = c->mem[addr];
        uint8_t new_b = (uint8_t)(val >> (8 * i));
        c->step_writes[c->n_step_writes].addr = addr;
        c->step_writes[c->n_step_writes].old_byte = old_b;
        c->step_writes[c->n_step_writes].new_byte = new_b;
        c->n_step_writes++;
        c->mem[addr] = new_b;
    }
    return true;
}

static ExecResult pf_fail(ExecCpu *c, uint64_t linear_addr, bool present, bool is_write,
                          bool is_user, bool is_fetch) {
    uint32_t err = 0;
    if (present) {
        err |= PF_ERR_P;
    }
    if (is_write) {
        err |= PF_ERR_W;
    }
    if (is_user) {
        err |= PF_ERR_U;
    }
    if (is_fetch) {
        err |= PF_ERR_I;
    }
    c->cr[2] = linear_addr;
    c->last_error_code = err;
    return EXEC_ERR_PF;
}

static bool check_perm(const ExecCpu *c, bool allow_rw, bool allow_us, bool nx, bool is_write,
                       bool is_user, bool is_fetch) {
    if (is_user && !allow_us) {
        return false;
    }
    if (is_write && !allow_rw) {
        if (is_user || (c->cr[0] & CR0_WP_BIT) != 0) {
            return false;
        }
    }
    if (is_fetch && nx && (c->efer & EFER_NXE_BIT) != 0) {
        return false;
    }
    return true;
}

static ExecResult update_ad(ExecCpu *c, uint64_t entry_pa, int entry_w, uint64_t entry,
                            bool is_leaf, bool is_write) {
    uint64_t next = entry | PTE_A;
    if (is_leaf && is_write) {
        next |= PTE_D;
    }
    if (next != entry) {
        if (!phys_write_tracked(c, entry_pa, entry_w, next)) {
            return EXEC_ERR_MEM_RANGE;
        }
    }
    return EXEC_OK;
}

static ExecResult walk_32bit(ExecCpu *c, uint64_t va, bool is_write, bool is_fetch,
                             uint64_t *out_pa) {
    uint32_t la = (uint32_t)(va & 0xFFFFFFFFULL);
    bool is_user = (c->cpl == 3);
    bool pse = (c->cr[4] & CR4_PSE_BIT) != 0;
    uint64_t pd_base = c->cr[3] & 0xFFFFF000ULL;
    uint64_t pde_pa = pd_base + (uint64_t)((la >> 22) & 0x3FFu) * 4u;
    uint64_t pde = 0;

    if (!phys_read_le(c, pde_pa, 4, &pde)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pde & PTE_P) == 0) {
        return pf_fail(c, la, false, is_write, is_user, is_fetch);
    }
    bool rw = (pde & PTE_RW) != 0;
    bool us = (pde & PTE_US) != 0;

    if (pse && (pde & PTE_PS) != 0) {
        if (!check_perm(c, rw, us, false, is_write, is_user, is_fetch)) {
            return pf_fail(c, la, true, is_write, is_user, is_fetch);
        }
        ExecResult r = update_ad(c, pde_pa, 4, pde, true, is_write);
        if (r != EXEC_OK) {
            return r;
        }
        uint64_t base = (pde & 0xFFC00000ULL) | (((pde >> 13) & 0xFFULL) << 32);
        *out_pa = base | (la & 0x003FFFFFu);
        return EXEC_OK;
    }

    uint64_t pt_base = pde & 0xFFFFF000ULL;
    uint64_t pte_pa = pt_base + (uint64_t)((la >> 12) & 0x3FFu) * 4u;
    uint64_t pte = 0;
    if (!phys_read_le(c, pte_pa, 4, &pte)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pte & PTE_P) == 0) {
        return pf_fail(c, la, false, is_write, is_user, is_fetch);
    }
    rw = rw && ((pte & PTE_RW) != 0);
    us = us && ((pte & PTE_US) != 0);
    if (!check_perm(c, rw, us, false, is_write, is_user, is_fetch)) {
        return pf_fail(c, la, true, is_write, is_user, is_fetch);
    }
    ExecResult r = update_ad(c, pde_pa, 4, pde, false, false);
    if (r != EXEC_OK) {
        return r;
    }
    r = update_ad(c, pte_pa, 4, pte, true, is_write);
    if (r != EXEC_OK) {
        return r;
    }
    *out_pa = (pte & 0xFFFFF000ULL) | (la & 0x0FFFu);
    return EXEC_OK;
}

static ExecResult walk_pae(ExecCpu *c, uint64_t va, bool is_write, bool is_fetch,
                           uint64_t *out_pa) {
    uint32_t la = (uint32_t)(va & 0xFFFFFFFFULL);
    bool is_user = (c->cpl == 3);
    bool nxe = (c->efer & EFER_NXE_BIT) != 0;
    uint64_t pdpt_base = c->cr[3] & 0xFFFFFFE0ULL;
    uint64_t pdpte_pa = pdpt_base + (uint64_t)((la >> 30) & 3u) * 8u;
    uint64_t pdpte = 0;
    const uint64_t addr_mask = 0x000FFFFFFFFFF000ULL;

    if (!phys_read_le(c, pdpte_pa, 8, &pdpte)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pdpte & PTE_P) == 0) {
        return pf_fail(c, la, false, is_write, is_user, is_fetch);
    }

    uint64_t pd_base = pdpte & addr_mask;
    uint64_t pde_pa = pd_base + (uint64_t)((la >> 21) & 0x1FFu) * 8u;
    uint64_t pde = 0;
    if (!phys_read_le(c, pde_pa, 8, &pde)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pde & PTE_P) == 0) {
        return pf_fail(c, la, false, is_write, is_user, is_fetch);
    }
    bool rw = (pde & PTE_RW) != 0;
    bool us = (pde & PTE_US) != 0;
    bool nx = nxe && ((pde & PTE_NX) != 0);

    if ((pde & PTE_PS) != 0) {
        if (!check_perm(c, rw, us, nx, is_write, is_user, is_fetch)) {
            return pf_fail(c, la, true, is_write, is_user, is_fetch);
        }
        ExecResult r = update_ad(c, pde_pa, 8, pde, true, is_write);
        if (r != EXEC_OK) {
            return r;
        }
        *out_pa = (pde & 0x000FFFFFFFE00000ULL) | (la & 0x001FFFFFu);
        return EXEC_OK;
    }

    uint64_t pt_base = pde & addr_mask;
    uint64_t pte_pa = pt_base + (uint64_t)((la >> 12) & 0x1FFu) * 8u;
    uint64_t pte = 0;
    if (!phys_read_le(c, pte_pa, 8, &pte)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pte & PTE_P) == 0) {
        return pf_fail(c, la, false, is_write, is_user, is_fetch);
    }
    rw = rw && ((pte & PTE_RW) != 0);
    us = us && ((pte & PTE_US) != 0);
    nx = nx || (nxe && ((pte & PTE_NX) != 0));
    if (!check_perm(c, rw, us, nx, is_write, is_user, is_fetch)) {
        return pf_fail(c, la, true, is_write, is_user, is_fetch);
    }
    ExecResult r = update_ad(c, pde_pa, 8, pde, false, false);
    if (r != EXEC_OK) {
        return r;
    }
    r = update_ad(c, pte_pa, 8, pte, true, is_write);
    if (r != EXEC_OK) {
        return r;
    }
    *out_pa = (pte & addr_mask) | (la & 0x0FFFu);
    return EXEC_OK;
}

static ExecResult walk_64bit(ExecCpu *c, uint64_t va, bool is_write, bool is_fetch,
                             uint64_t *out_pa) {
    bool is_user = (c->cpl == 3);
    bool nxe = (c->efer & EFER_NXE_BIT) != 0;
    const uint64_t addr_mask = 0x000FFFFFFFFFF000ULL;

    uint64_t pml4e_pa = (c->cr[3] & addr_mask) + ((va >> 39) & 0x1FFULL) * 8u;
    uint64_t pml4e = 0;
    if (!phys_read_le(c, pml4e_pa, 8, &pml4e)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pml4e & PTE_P) == 0) {
        return pf_fail(c, va, false, is_write, is_user, is_fetch);
    }
    bool rw = (pml4e & PTE_RW) != 0;
    bool us = (pml4e & PTE_US) != 0;
    bool nx = nxe && ((pml4e & PTE_NX) != 0);

    uint64_t pdpte_pa = (pml4e & addr_mask) + ((va >> 30) & 0x1FFULL) * 8u;
    uint64_t pdpte = 0;
    if (!phys_read_le(c, pdpte_pa, 8, &pdpte)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pdpte & PTE_P) == 0) {
        return pf_fail(c, va, false, is_write, is_user, is_fetch);
    }
    rw = rw && ((pdpte & PTE_RW) != 0);
    us = us && ((pdpte & PTE_US) != 0);
    nx = nx || (nxe && ((pdpte & PTE_NX) != 0));
    if ((pdpte & PTE_PS) != 0) { /* 1 GiB page */
        if (!check_perm(c, rw, us, nx, is_write, is_user, is_fetch)) {
            return pf_fail(c, va, true, is_write, is_user, is_fetch);
        }
        ExecResult r = update_ad(c, pml4e_pa, 8, pml4e, false, false);
        if (r != EXEC_OK) {
            return r;
        }
        r = update_ad(c, pdpte_pa, 8, pdpte, true, is_write);
        if (r != EXEC_OK) {
            return r;
        }
        *out_pa = (pdpte & 0x000FFFFFC0000000ULL) | (va & 0x3FFFFFFFULL);
        return EXEC_OK;
    }

    uint64_t pde_pa = (pdpte & addr_mask) + ((va >> 21) & 0x1FFULL) * 8u;
    uint64_t pde = 0;
    if (!phys_read_le(c, pde_pa, 8, &pde)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pde & PTE_P) == 0) {
        return pf_fail(c, va, false, is_write, is_user, is_fetch);
    }
    rw = rw && ((pde & PTE_RW) != 0);
    us = us && ((pde & PTE_US) != 0);
    nx = nx || (nxe && ((pde & PTE_NX) != 0));
    if ((pde & PTE_PS) != 0) { /* 2 MiB page */
        if (!check_perm(c, rw, us, nx, is_write, is_user, is_fetch)) {
            return pf_fail(c, va, true, is_write, is_user, is_fetch);
        }
        ExecResult r = update_ad(c, pml4e_pa, 8, pml4e, false, false);
        if (r != EXEC_OK) {
            return r;
        }
        r = update_ad(c, pdpte_pa, 8, pdpte, false, false);
        if (r != EXEC_OK) {
            return r;
        }
        r = update_ad(c, pde_pa, 8, pde, true, is_write);
        if (r != EXEC_OK) {
            return r;
        }
        *out_pa = (pde & 0x000FFFFFFFE00000ULL) | (va & 0x001FFFFFULL);
        return EXEC_OK;
    }

    uint64_t pte_pa = (pde & addr_mask) + ((va >> 12) & 0x1FFULL) * 8u;
    uint64_t pte = 0;
    if (!phys_read_le(c, pte_pa, 8, &pte)) {
        return EXEC_ERR_MEM_RANGE;
    }
    if ((pte & PTE_P) == 0) {
        return pf_fail(c, va, false, is_write, is_user, is_fetch);
    }
    rw = rw && ((pte & PTE_RW) != 0);
    us = us && ((pte & PTE_US) != 0);
    nx = nx || (nxe && ((pte & PTE_NX) != 0));
    if (!check_perm(c, rw, us, nx, is_write, is_user, is_fetch)) {
        return pf_fail(c, va, true, is_write, is_user, is_fetch);
    }
    ExecResult r = update_ad(c, pml4e_pa, 8, pml4e, false, false);
    if (r != EXEC_OK) {
        return r;
    }
    r = update_ad(c, pdpte_pa, 8, pdpte, false, false);
    if (r != EXEC_OK) {
        return r;
    }
    r = update_ad(c, pde_pa, 8, pde, false, false);
    if (r != EXEC_OK) {
        return r;
    }
    r = update_ad(c, pte_pa, 8, pte, true, is_write);
    if (r != EXEC_OK) {
        return r;
    }
    *out_pa = (pte & addr_mask) | (va & 0x0FFFULL);
    return EXEC_OK;
}

ExecResult exec_i_page_walk(ExecCpu *c, uint64_t linear_addr, bool is_write, bool is_fetch,
                            uint64_t *out_pa) {
    if (!exec_i_page_active(c)) {
        *out_pa = linear_addr;
        return EXEC_OK;
    }
    if ((c->efer & EFER_LMA_BIT) != 0 ||
        ((c->efer & EFER_LME_BIT) != 0 && (c->cr[4] & CR4_PAE_BIT) != 0)) {
        if (!exec_i_is_canonical(linear_addr)) {
            return EXEC_ERR_GP;
        }
        return walk_64bit(c, linear_addr, is_write, is_fetch, out_pa);
    }
    if ((c->cr[4] & CR4_PAE_BIT) != 0) {
        return walk_pae(c, linear_addr, is_write, is_fetch, out_pa);
    }
    return walk_32bit(c, linear_addr, is_write, is_fetch, out_pa);
}
