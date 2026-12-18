#include "ar_internal.h"

#include "diag.h"

#include <stdio.h>
#include <string.h>

/* ar_elf.c: ELF64 ET_REL 成员校验与符号收集（ADR-0248 D1）。
 * 只接受 x86-64 小端 ELF64 可重定位目标；符号表取 SHT_SYMTAB 与它的
 * sh_link 字符串表。收集已定义的 STB_GLOBAL / STB_WEAK 非节/文件符号。 */

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (uint16_t)(p[1] << 8)); }

static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t rd64(const uint8_t *p) { return (uint64_t)rd32(p) | ((uint64_t)rd32(p + 4) << 32); }

static bool bad_elf(const char *path, const char *msg) {
    diag_error_c("AR002", path ? path : "tatum-ar", 0, "%s", msg);
    return false;
}

bool ar_elf_scan(const char *path, ArMember *member) {
    const uint8_t *buf = member->data;
    size_t len = member->len;
    if (!buf || len < 64 ||
        memcmp(buf,
               "\x7f"
               "ELF",
               4) != 0) {
        return bad_elf(path, "not an ELF64 relocatable object");
    }
    if (buf[4] != 2 || buf[5] != 1) {
        return bad_elf(path, "unsupported ELF class or byte order (need ELF64 LE)");
    }
    if (rd16(buf + 16) != 1 || rd16(buf + 18) != 62) {
        return bad_elf(path, "unsupported ELF type or machine (need ET_REL x86-64)");
    }
    uint64_t shoff = rd64(buf + 40);
    uint16_t shentsize = rd16(buf + 58);
    uint16_t shnum = rd16(buf + 60);
    if (shentsize < 64 || shnum == 0 || shoff > len || (uint64_t)shnum * shentsize > len - shoff) {
        return bad_elf(path, "ELF section header table is out of range");
    }
    int symtab = -1;
    for (uint16_t i = 1; i < shnum; i++) {
        const uint8_t *sh = buf + shoff + (size_t)i * shentsize;
        if (rd32(sh + 4) == 2) {
            symtab = i;
            break;
        }
    }
    if (symtab < 0) {
        return bad_elf(path, "ELF object has no symbol table");
    }
    const uint8_t *symsh = buf + shoff + (size_t)symtab * shentsize;
    uint64_t symoff = rd64(symsh + 24);
    uint64_t symsize = rd64(symsh + 32);
    uint32_t strndx = rd32(symsh + 40);
    uint64_t entsize = rd64(symsh + 56);
    if (entsize < 24 || strndx == 0 || strndx >= shnum) {
        return bad_elf(path, "ELF symbol table header is invalid");
    }
    if (symoff > len || symsize > len - symoff) {
        return bad_elf(path, "ELF symbol table is out of range");
    }
    const uint8_t *strsh = buf + shoff + (size_t)strndx * shentsize;
    if (rd32(strsh + 4) != 3) {
        return bad_elf(path, "ELF symbol string table is invalid");
    }
    uint64_t stroff = rd64(strsh + 24);
    uint64_t strsize = rd64(strsh + 32);
    if (stroff > len || strsize > len - stroff) {
        return bad_elf(path, "ELF string table is out of range");
    }
    const uint8_t *strtab = buf + stroff;
    uint64_t nsyms = symsize / entsize;
    if (nsyms > 10000000ull) {
        return bad_elf(path, "ELF symbol table is too large");
    }
    for (uint64_t i = 1; i < nsyms; i++) {
        const uint8_t *se = buf + symoff + (size_t)i * (size_t)entsize;
        uint32_t name_off = rd32(se + 0);
        unsigned info = se[4];
        unsigned bind = info >> 4;
        unsigned type = info & 0xF;
        uint16_t shndx = rd16(se + 6);
        if (bind != 1 && bind != 2) {
            continue;
        }
        if (type == 3 || type == 4) {
            continue; /* STT_SECTION / STT_FILE */
        }
        if (shndx == 0) {
            continue;
        }
        if (name_off >= strsize) {
            return bad_elf(path, "ELF symbol name offset is out of range");
        }
        const char *name = (const char *)strtab + name_off;
        size_t max = (size_t)(strsize - name_off);
        size_t sl = 0;
        while (sl < max && name[sl]) {
            sl++;
        }
        if (sl == max) {
            return bad_elf(path, "ELF symbol name is not terminated");
        }
        if (!name[0]) {
            continue;
        }
        if (!ar_member_add_sym(member, name)) {
            return false;
        }
    }
    return true;
}
